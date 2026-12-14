#include "Infrastructure/RelationExtractor.h"

#include <QHash>
#include <QPair>
#include <QSet>
#include <QStringList>

#include <algorithm>

#include "Infrastructure/TextSimilarity.h"

namespace kf
{
namespace infra
{

namespace
{

constexpr int kMaxEvidenceTextChars = 160;

/// 提及：某个知识点名称在片段中的一次出现。
struct Mention
{
    qint64 knowledgeId = 0;
    int start = 0;
    int end = 0;
};

struct CueMatch
{
    QString cue;
    int position = -1;
};

const QStringList &prerequisiteCues()
{
    static const QStringList cues = {
        QStringLiteral("基础"), QStringLiteral("前提"), QStringLiteral("前置"),
        QStringLiteral("依赖"), QStringLiteral("建立在"), QStringLiteral("先学"),
        QStringLiteral("先掌握"), QStringLiteral("入门"), QStringLiteral("需要先"),
    };
    return cues;
}

const QStringList &followUpCues()
{
    // 只保留明确的「后续/进阶」语义；"然后/接着/进一步" 等普通衔接词不算依赖线索，
    // 否则一段流水叙述就会把「先后提到」误判成「学习依赖」。
    static const QStringList cues = {
        QStringLiteral("后续"), QStringLiteral("进阶"), QStringLiteral("延伸"),
        QStringLiteral("深入学习"), QStringLiteral("再学"),
    };
    return cues;
}

const QStringList &contrastCues()
{
    static const QStringList cues = {
        QStringLiteral("相比"), QStringLiteral("不同于"), QStringLiteral("区别"),
        QStringLiteral("相反"), QStringLiteral("对比"), QStringLiteral("差异"),
        QStringLiteral("容易混淆"),
    };
    return cues;
}

const QStringList &applyCues()
{
    static const QStringList cues = {
        QStringLiteral("应用于"), QStringLiteral("用于"), QStringLiteral("应用到"),
        QStringLiteral("用在"), QStringLiteral("实践"), QStringLiteral("案例"),
        QStringLiteral("场景"), QStringLiteral("落地"),
    };
    return cues;
}

/// 在 text 中查找任一 clue，返回最先出现的那一个（位置 + 词）。
CueMatch findFirstCue(const QString &text, const QStringList &cues)
{
    CueMatch match;
    for (const QString &cue : cues)
    {
        const int index = text.indexOf(cue);
        if (index < 0)
            continue;
        if (match.position < 0 || index < match.position)
        {
            match.cue = cue;
            match.position = index;
        }
    }
    return match;
}

QString truncatedEvidence(const QString &segmentText, int start, int end)
{
    if (start < 0)
        start = 0;
    if (end < start)
        end = start;
    const int length = std::min(kMaxEvidenceTextChars, end - start);
    return segmentText.mid(start, length);
}

/// 关系累积器：同一条 (source,target,type) 只保留最高置信度，证据合并去重。
class Accumulator
{
public:
    void add(domain::KnowledgeRelation relation)
    {
        const QString key = keyOf(relation);
        const auto it = m_items.constFind(key);
        if (it == m_items.constEnd())
        {
            m_items.insert(key, relation);
            return;
        }
        domain::KnowledgeRelation merged = it.value();
        if (relation.confidence > merged.confidence)
            merged.confidence = relation.confidence;
        for (const domain::RelationEvidence &evidence : relation.evidence)
        {
            bool duplicated = false;
            for (const domain::RelationEvidence &existing : merged.evidence)
            {
                if (existing.resourceId == evidence.resourceId
                    && existing.segmentId == evidence.segmentId
                    && existing.start == evidence.start)
                {
                    duplicated = true;
                    break;
                }
            }
            if (!duplicated)
                merged.evidence.append(evidence);
        }
        m_items.insert(key, merged);
    }

    bool contains(domain::RelationType type, qint64 sourceId, qint64 targetId) const
    {
        domain::KnowledgeRelation probe;
        probe.type = type;
        probe.sourceId = sourceId;
        probe.targetId = targetId;
        return m_items.contains(keyOf(probe));
    }

    QList<domain::KnowledgeRelation> values() const
    {
        QList<domain::KnowledgeRelation> out;
        out.reserve(m_items.size());
        for (auto it = m_items.cbegin(); it != m_items.cend(); ++it)
            out.append(it.value());
        // 稳定排序：置信度降序，类型→source→target 兜底，避免 QHash 迭代顺序影响输出。
        std::sort(out.begin(), out.end(),
                  [](const domain::KnowledgeRelation &a, const domain::KnowledgeRelation &b) {
                      if (a.confidence != b.confidence)
                          return a.confidence > b.confidence;
                      if (a.type != b.type)
                          return static_cast<int>(a.type) < static_cast<int>(b.type);
                      if (a.sourceId != b.sourceId)
                          return a.sourceId < b.sourceId;
                      return a.targetId < b.targetId;
                  });
        return out;
    }

private:
    static QString keyOf(const domain::KnowledgeRelation &relation)
    {
        return QStringLiteral("%1|%2|%3")
            .arg(static_cast<int>(relation.type))
            .arg(relation.sourceId)
            .arg(relation.targetId);
    }

    QHash<QString, domain::KnowledgeRelation> m_items;
};

} // namespace

QString RelationExtractor::algorithmName()
{
    return QStringLiteral("b03-relation");
}

QString RelationExtractor::algorithmVersion()
{
    return QStringLiteral("b03-relation-v1");
}

domain::RelationResult RelationExtractor::extract(
    const QList<domain::KnowledgeNode> &nodes,
    const QList<domain::StoredSegment> &segments,
    const domain::RelationOptions &options) const
{
    domain::RelationResult result;

    // 1. 有效节点：合并/归档/空名称不参与；同名节点有歧义，整体跳过（不猜）。
    QList<domain::KnowledgeNode> usable;
    usable.reserve(nodes.size());
    for (const domain::KnowledgeNode &node : nodes)
    {
        if (node.reviewStatus == domain::KnowledgeReviewStatus::Merged
            || node.reviewStatus == domain::KnowledgeReviewStatus::Archived)
            continue;
        if (node.name.trimmed().size() < 2)
            continue;
        usable.append(node);
    }
    std::sort(usable.begin(), usable.end(),
              [](const domain::KnowledgeNode &a, const domain::KnowledgeNode &b) {
                  return a.id < b.id;
              });
    result.consideredNodes = usable.size();
    if (usable.size() < 2)
    {
        result.notes.append(QStringLiteral("可比较知识点不足 2 个，无法抽取关系"));
        return result;
    }

    QHash<qint64, const domain::KnowledgeNode *> nodeById;
    nodeById.reserve(usable.size());
    for (const domain::KnowledgeNode &node : usable)
        nodeById.insert(node.id, &node);

    QHash<QString, qint64> idByName;
    QSet<QString> ambiguousNames;
    for (const domain::KnowledgeNode &node : usable)
    {
        if (idByName.contains(node.name))
            ambiguousNames.insert(node.name);
        else
            idByName.insert(node.name, node.id);
    }
    if (!ambiguousNames.isEmpty())
    {
        result.notes.append(
            QStringLiteral("%1 个知识点名称重复，已排除（有歧义，不猜指向）")
                .arg(ambiguousNames.size()));
        for (const QString &name : ambiguousNames)
            idByName.remove(name);
    }

    // 2. contains：名称严格包含（长名包含短名，短名 ≥ 2 字）。
    for (const domain::KnowledgeNode &outer : usable)
    {
        if (!idByName.contains(outer.name))
            continue;
        for (const domain::KnowledgeNode &inner : usable)
        {
            if (outer.id == inner.id || !idByName.contains(inner.name))
                continue;
            if (inner.name.size() < 2 || inner.name.size() >= outer.name.size())
                continue;
            if (!outer.name.contains(inner.name))
                continue;

            domain::KnowledgeRelation relation;
            relation.subjectId = outer.subjectId;
            relation.sourceId = outer.id;
            relation.targetId = inner.id;
            relation.type = domain::RelationType::Contains;
            relation.confidence = 0.6;
            relation.reason = QStringLiteral("名称包含：「%1」⊃「%2」")
                                  .arg(outer.name, inner.name);
            relation.algorithm = options.algorithm;
            relation.algorithmVersion = options.algorithmVersion;
            relation.sourceType = QStringLiteral("rule");

            domain::RelationEvidence evidence;
            evidence.resourceId = 0;
            evidence.text = QStringLiteral("%1 ⊃ %2").arg(outer.name, inner.name);
            evidence.cue = QStringLiteral("名称包含");
            evidence.weight = relation.confidence;
            relation.evidence.append(evidence);

            result.relations.append(relation);
            // contains 是规则型确定关系，后续片段扫描不再为同一对升级。
        }
    }

    // 3. 片段扫描：共现 + 显式线索。
    // 按 (resourceId, index) 稳定排序，保证结果与输入顺序无关。
    QList<domain::StoredSegment> ordered = segments;
    std::sort(ordered.begin(), ordered.end(),
              [](const domain::StoredSegment &a, const domain::StoredSegment &b) {
                  if (a.resourceId != b.resourceId)
                      return a.resourceId < b.resourceId;
                  if (a.index != b.index)
                      return a.index < b.index;
                  return a.id < b.id;
              });

    Accumulator accumulator;
    for (const domain::KnowledgeRelation &relation : result.relations)
        accumulator.add(relation);

    // 只用于「前置 vs 后续」互斥：同一对知识点不并存两个方向的依赖边。
    // contains 不参与这个集合——「A 包含 B」与「B 是 A 的前置」可以同时成立。
    QSet<QString> dependencyPairs;

    for (const domain::StoredSegment &segment : ordered)
    {
        const QString &text = segment.text;
        if (text.trimmed().isEmpty())
            continue;
        ++result.examinedSegments;

        // 3.1 找出所有节点提及；长名优先占位，避免「数据库索引」与「索引」重叠重复计数。
        struct NamedNode
        {
            QString name;
            qint64 id = 0;
        };
        QList<NamedNode> candidates;
        candidates.reserve(idByName.size());
        for (auto it = idByName.cbegin(); it != idByName.cend(); ++it)
            candidates.append({it.key(), it.value()});
        std::sort(candidates.begin(), candidates.end(),
                  [](const NamedNode &a, const NamedNode &b) {
                      if (a.name.size() != b.name.size())
                          return a.name.size() > b.name.size();
                      return a.id < b.id;
                  });

        QList<Mention> mentions;
        QList<QPair<int, int>> occupied;
        for (const NamedNode &candidate : candidates)
        {
            const QString &name = candidate.name;
            if (name.isEmpty())
                continue;

            int from = 0;
            while (from < text.size())
            {
                const int index = text.indexOf(name, from);
                if (index < 0)
                    break;
                const int end = index + name.size();
                bool overlaps = false;
                for (const QPair<int, int> &range : occupied)
                {
                    if (index < range.second && end > range.first)
                    {
                        overlaps = true;
                        break;
                    }
                }
                if (!overlaps)
                {
                    mentions.append({candidate.id, index, end});
                    occupied.append({index, end});
                }
                from = end;
            }
        }
        if (mentions.size() < 2)
            continue;

        std::sort(mentions.begin(), mentions.end(),
                  [](const Mention &a, const Mention &b) {
                      if (a.start != b.start)
                          return a.start < b.start;
                      return a.knowledgeId < b.knowledgeId;
                  });

        // 3.2 两两比较（只看向后 maxMentionGap 内的提及）。
        for (int i = 0; i < mentions.size(); ++i)
        {
            for (int j = i + 1; j < mentions.size(); ++j)
            {
                const Mention &first = mentions.at(i);
                const Mention &second = mentions.at(j);
                if (first.knowledgeId == second.knowledgeId)
                    continue;
                const int gap = second.start - first.end;
                if (gap > options.maxMentionGap)
                    break; // 后续更远，直接换下一个 first

                // 窗口：从 first 结束到 second 结束后的线索区（线索常跟在被修饰词之后）。
                const int windowStart = std::max(0, first.end - 1);
                const int windowEnd = std::min(static_cast<int>(text.size()),
                                               second.end + options.cueWindow);
                const QString window = text.mid(windowStart, windowEnd - windowStart);

                const domain::KnowledgeNode *firstNode =
                    nodeById.value(first.knowledgeId, nullptr);
                const domain::KnowledgeNode *secondNode =
                    nodeById.value(second.knowledgeId, nullptr);
                if (!firstNode || !secondNode)
                    continue;
                if (firstNode->subjectId != secondNode->subjectId)
                {
                    ++result.droppedCrossSubject;
                    continue;
                }

                const qint64 subjectId = firstNode->subjectId;
                const qint64 lowId = std::min(first.knowledgeId, second.knowledgeId);
                const qint64 highId = std::max(first.knowledgeId, second.knowledgeId);
                const QString pairKey = QStringLiteral("%1-%2").arg(lowId).arg(highId);

                auto makeEvidence = [&](const QString &cue, double weight) {
                    domain::RelationEvidence evidence;
                    evidence.resourceId = segment.resourceId;
                    evidence.segmentId = segment.id;
                    evidence.text = truncatedEvidence(text, windowStart, windowEnd);
                    evidence.start = windowStart;
                    evidence.end = windowEnd;
                    evidence.cue = cue;
                    evidence.weight = weight;
                    return evidence;
                };

                // 3.2.1 前置 / 后续：必须有显式线索，共现本身不构成依赖。
                if (!dependencyPairs.contains(pairKey))
                {
                    const CueMatch prerequisite = findFirstCue(window, prerequisiteCues());
                    const CueMatch followUp = findFirstCue(window, followUpCues());

                    if (prerequisite.position >= 0)
                    {
                        domain::KnowledgeRelation relation;
                        relation.subjectId = subjectId;
                        relation.sourceId = first.knowledgeId;
                        relation.targetId = second.knowledgeId;
                        relation.type = domain::RelationType::Prerequisite;
                        relation.confidence = 0.62;
                        relation.reason = QStringLiteral("线索词「%1」：%2 先于 %3")
                                              .arg(prerequisite.cue, firstNode->name,
                                                   secondNode->name);
                        relation.algorithm = options.algorithm;
                        relation.algorithmVersion = options.algorithmVersion;
                        relation.sourceType = QStringLiteral("auto");
                        relation.evidence.append(makeEvidence(prerequisite.cue, 0.62));
                        accumulator.add(relation);
                        dependencyPairs.insert(pairKey);
                        continue;
                    }
                    if (followUp.position >= 0)
                    {
                        // 「A 之后 … 后续 B」：B 是 A 的后续。
                        domain::KnowledgeRelation relation;
                        relation.subjectId = subjectId;
                        relation.sourceId = second.knowledgeId;
                        relation.targetId = first.knowledgeId;
                        relation.type = domain::RelationType::FollowUp;
                        relation.confidence = 0.6;
                        relation.reason = QStringLiteral("线索词「%1」：%2 是 %3 的后续")
                                              .arg(followUp.cue, secondNode->name,
                                                   firstNode->name);
                        relation.algorithm = options.algorithm;
                        relation.algorithmVersion = options.algorithmVersion;
                        relation.sourceType = QStringLiteral("auto");
                        relation.evidence.append(makeEvidence(followUp.cue, 0.6));
                        accumulator.add(relation);
                        dependencyPairs.insert(pairKey);
                        continue;
                    }
                }

                // 3.2.2 对比：共现 + 对比线索。
                const CueMatch contrast = findFirstCue(window, contrastCues());
                if (contrast.position >= 0)
                {
                    domain::KnowledgeRelation relation;
                    relation.subjectId = subjectId;
                    relation.sourceId = lowId;
                    relation.targetId = highId;
                    relation.type = domain::RelationType::Contrast;
                    relation.confidence = 0.5;
                    relation.reason = QStringLiteral("线索词「%1」：%2 与 %3 常被对比")
                                          .arg(contrast.cue, firstNode->name,
                                               secondNode->name);
                    relation.algorithm = options.algorithm;
                    relation.algorithmVersion = options.algorithmVersion;
                    relation.sourceType = QStringLiteral("auto");
                    relation.evidence.append(makeEvidence(contrast.cue, 0.5));
                    accumulator.add(relation);
                    continue;
                }

                // 3.2.3 应用：方法（first）紧跟应用线索，作用于场景（second）。
                const CueMatch apply = findFirstCue(window, applyCues());
                if (apply.position >= 0)
                {
                    domain::KnowledgeRelation relation;
                    relation.subjectId = subjectId;
                    relation.sourceId = first.knowledgeId;
                    relation.targetId = second.knowledgeId;
                    relation.type = domain::RelationType::AppliesTo;
                    relation.confidence = 0.48;
                    relation.reason = QStringLiteral("线索词「%1」：%2 应用于 %3")
                                          .arg(apply.cue, firstNode->name, secondNode->name);
                    relation.algorithm = options.algorithm;
                    relation.algorithmVersion = options.algorithmVersion;
                    relation.sourceType = QStringLiteral("auto");
                    relation.evidence.append(makeEvidence(apply.cue, 0.48));
                    accumulator.add(relation);
                    continue;
                }

                // 3.2.4 相似：名称相似度达阈值（同片段共现即视为讨论语境）。
                const double similarity =
                    TextSimilarity::scoreValue(firstNode->name, secondNode->name);
                if (similarity >= options.similarThreshold)
                {
                    domain::KnowledgeRelation relation;
                    relation.subjectId = subjectId;
                    relation.sourceId = lowId;
                    relation.targetId = highId;
                    relation.type = domain::RelationType::Similar;
                    relation.confidence = std::min(0.85, 0.4 + similarity * 0.5);
                    relation.reason = QStringLiteral("名称相似度 %1（阈值 %2）")
                                          .arg(similarity, 0, 'f', 2)
                                          .arg(options.similarThreshold, 0, 'f', 2);
                    relation.algorithm = options.algorithm;
                    relation.algorithmVersion = options.algorithmVersion;
                    relation.sourceType = QStringLiteral("auto");
                    relation.evidence.append(makeEvidence(QStringLiteral("名称相似"),
                                                          relation.confidence));
                    accumulator.add(relation);
                    continue;
                }

                // 3.2.5 兜底：只有共现，没有任何线索 → 明确不生成依赖。
                ++result.droppedNoDependencyCue;
            }
        }
    }
    // 4. 过滤与限额。
    QList<domain::KnowledgeRelation> all = accumulator.values();
    QHash<qint64, int> perSource;
    QList<domain::KnowledgeRelation> kept;
    for (domain::KnowledgeRelation relation : all)
    {
        if (relation.confidence < options.minConfidence)
        {
            ++result.droppedLowConfidence;
            continue;
        }
        if (relation.evidence.size() > options.maxEvidencePerRelation)
            relation.evidence = relation.evidence.mid(0, options.maxEvidencePerRelation);
        if (perSource.value(relation.sourceId, 0) >= options.maxPerSource)
        {
            ++result.droppedLowConfidence;
            continue;
        }
        perSource[relation.sourceId] += 1;
        kept.append(relation);
        if (kept.size() >= options.maxRelations)
            break;
    }
    result.relations = kept;

    if (result.droppedNoDependencyCue > 0)
    {
        result.notes.append(
            QStringLiteral("%1 处知识点共现没有依赖线索，未生成前置/后续关系"
                           "（仅共现不构成依赖）")
                .arg(result.droppedNoDependencyCue));
    }
    return result;
}

} // namespace infra
} // namespace kf
