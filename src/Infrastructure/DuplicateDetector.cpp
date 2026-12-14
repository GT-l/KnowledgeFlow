#include "DuplicateDetector.h"

#include <algorithm>
#include <QHash>

#include "Infrastructure/TextSimilarity.h"

namespace kf
{
namespace infra
{

namespace
{

bool participates(const domain::KnowledgeNode &node)
{
    return !node.name.trimmed().isEmpty()
        && node.reviewStatus != domain::KnowledgeReviewStatus::Merged
        && node.reviewStatus != domain::KnowledgeReviewStatus::Archived;
}

QString comparableText(const domain::KnowledgeNode &node)
{
    QString text = node.name;
    if (!node.keywords.isEmpty())
        text += QLatin1Char(' ') + node.keywords.join(QLatin1Char(' '));
    if (!node.description.isEmpty())
        text += QLatin1Char(' ') + node.description.left(120);
    return text;
}

} // namespace

QString DuplicateDetector::version()
{
    // FIX-04 F-20：限流改为 source/target 双向计数（语义变化 → 版本升级）。
    return QStringLiteral("b01-dedup-v3");
}

QString DuplicateDetector::algorithm()
{
    return QStringLiteral("b01-dedup");
}

QList<domain::DuplicateCandidate> DuplicateDetector::detect(
    const QList<domain::KnowledgeNode> &nodes, const domain::DedupOptions &options)
{
    QList<domain::DuplicateCandidate> result;
    for (int i = 0; i < nodes.size(); ++i)
    {
        const domain::KnowledgeNode &left = nodes.at(i);
        if (!participates(left))
            continue;
        for (int j = i + 1; j < nodes.size(); ++j)
        {
            const domain::KnowledgeNode &right = nodes.at(j);
            if (!participates(right) || left.subjectId != right.subjectId)
                continue;

            domain::SimilarityResult nameSim =
                TextSimilarity::score(left.name, right.name, options.aliasesEnabled);
            domain::SimilarityResult textSim =
                TextSimilarity::score(comparableText(left), comparableText(right),
                                      options.aliasesEnabled);
            if (textSim.score > nameSim.score)
                nameSim = textSim;

            if (nameSim.score + 1e-9 < options.suggestThreshold)
                continue;

            domain::DuplicateCandidate item;
            item.subjectId = left.subjectId;
            item.sourceId = qMin(left.id, right.id);
            item.targetId = qMax(left.id, right.id);
            item.score = nameSim.score > 1.0 ? 1.0 : nameSim.score;
            item.reason = nameSim.reason;
            item.algorithm = algorithm();
            item.algorithmVersion = version();
            item.status = domain::DuplicateStatus::Suggested;
            result.append(item);
        }
    }

    std::sort(result.begin(), result.end(),
              [](const domain::DuplicateCandidate &a, const domain::DuplicateCandidate &b) {
                  if (qAbs(a.score - b.score) > 1e-9)
                      return a.score > b.score;
                  if (a.sourceId != b.sourceId)
                      return a.sourceId < b.sourceId;
                  return a.targetId < b.targetId;
              });

    // FIX-04 F-20：limit 语义是「单个知识点最多保留多少条建议」——一个知识点可能
    // 出现在 source 侧也可能出现在 target 侧（item.sourceId 固定为较小 id），
    // 旧实现只按 sourceId 计数，导致作为 target 的知识点建议数无上限。
    // 改为双向计数：每条建议给 source 和 target 各记一次。
    QHash<qint64, int> perNode;
    QList<domain::DuplicateCandidate> capped;
    for (const domain::DuplicateCandidate &item : result)
    {
        if (perNode.value(item.sourceId, 0) >= options.maxCandidatesPerSource ||
            perNode.value(item.targetId, 0) >= options.maxCandidatesPerSource)
        {
            continue;
        }
        perNode.insert(item.sourceId, perNode.value(item.sourceId, 0) + 1);
        perNode.insert(item.targetId, perNode.value(item.targetId, 0) + 1);
        capped.append(item);
        if (capped.size() >= options.maxCandidates)
            break;
    }
    return capped;
}

} // namespace infra
} // namespace kf
