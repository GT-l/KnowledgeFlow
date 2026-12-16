#include "Application/DiscoveryRelationInferrer.h"

#include <QHash>
#include <QSet>

#include <utility>

#include "Application/SubjectGuard.h"
#include "Infrastructure/TermNormalizer.h"

namespace kf
{
namespace application
{

using domain::AppError;
using domain::ErrorCode;
using domain::KnowledgeNode;
using domain::KnowledgeRelation;
using domain::RelationEvidence;
using domain::RelationReviewStatus;
using domain::RelationType;

namespace
{

struct CueRule
{
    RelationType type;
    QStringList cues;
};

const QList<CueRule> &cueRules()
{
    static const QList<CueRule> kRules = {
        {RelationType::IsA,
         {QStringLiteral("是一种"), QStringLiteral("是一个"), QStringLiteral("属于"),
          QStringLiteral("is a"), QStringLiteral("is an"), QStringLiteral("type of"),
          QStringLiteral("kind of")}},
        {RelationType::Implements,
         {QStringLiteral("实现了"), QStringLiteral("implements"), QStringLiteral("实现接口")}},
        {RelationType::Extends,
         {QStringLiteral("扩展自"), QStringLiteral("扩展了"), QStringLiteral("extends"),
          QStringLiteral("派生自"), QStringLiteral("继承自")}},
        {RelationType::Prerequisite,
         {QStringLiteral("前置"), QStringLiteral("先修"), QStringLiteral("前提"),
          QStringLiteral("prerequisite"), QStringLiteral("requires"),
          QStringLiteral("depends on")}},
        {RelationType::Contains,
         {QStringLiteral("包含"), QStringLiteral("包括"), QStringLiteral("includes"),
          QStringLiteral("consists of")}},
        {RelationType::Uses,
         {QStringLiteral("使用了"), QStringLiteral("使用"), QStringLiteral("uses"),
          QStringLiteral("using"), QStringLiteral("调用")}},
        {RelationType::Contrast,
         {QStringLiteral("对比"), QStringLiteral("区别"), QStringLiteral("不同"),
          QStringLiteral("versus"), QStringLiteral("contrasts with"), QStringLiteral(" vs ")}},
        {RelationType::AppliesTo,
         {QStringLiteral("应用于"), QStringLiteral("用于"), QStringLiteral("applied to"),
          QStringLiteral("application of"), QStringLiteral("applies to")}},
        {RelationType::Similar,
         {QStringLiteral("相关"), QStringLiteral("类似"), QStringLiteral("related to"),
          QStringLiteral("similar to")}},
    };
    return kRules;
}

QString normName(const QString &name)
{
    return infra::TermNormalizer::normalize(name, false).normalized;
}

struct Sentence
{
    QString text;
    int start = 0;
    int end = 0;
};

QList<Sentence> splitSentences(const QString &text)
{
    QList<Sentence> out;
    int start = 0;
    for (int i = 0; i < text.size(); ++i)
    {
        const QChar ch = text.at(i);
        const bool delim = ch == QChar(0x3002) || ch == QChar(0xFF01) || ch == QChar(0xFF1F)
                           || ch == QChar(0xFF1B) || ch == QChar(';') || ch == QChar('!')
                           || ch == QChar('?') || ch == QChar('\n') || ch == QChar('\r')
                           || ch == QChar('.');
        if (!delim)
            continue;
        const QString raw = text.mid(start, i - start);
        const QString trimmed = raw.trimmed();
        if (!trimmed.isEmpty())
        {
            const int leading = raw.indexOf(trimmed);
            Sentence s;
            s.text = trimmed;
            s.start = start + (leading < 0 ? 0 : leading);
            s.end = s.start + trimmed.size();
            out.append(s);
        }
        start = i + 1;
    }
    if (start < text.size())
    {
        const QString raw = text.mid(start);
        const QString trimmed = raw.trimmed();
        if (!trimmed.isEmpty())
        {
            const int leading = raw.indexOf(trimmed);
            Sentence s;
            s.text = trimmed;
            s.start = start + (leading < 0 ? 0 : leading);
            s.end = s.start + trimmed.size();
            out.append(s);
        }
    }
    return out;
}

QString relationKey(RelationType type, qint64 sourceId, qint64 targetId)
{
    return QStringLiteral("%1|%2|%3")
        .arg(domain::relationTypeToString(type))
        .arg(sourceId)
        .arg(targetId);
}

} // namespace

DiscoveryRelationInferrer::DiscoveryRelationInferrer(infra::Database &db)
    : m_db(db)
{
}

QString DiscoveryRelationInferrer::algorithmVersion()
{
    return QStringLiteral("e11-relations-v1");
}

AppError DiscoveryRelationInferrer::infer(qint64 subjectId, const QList<KnowledgeNode> &nodes,
                                          const QList<RelationDocument> &documents,
                                          const RelationInferOptions &options,
                                          QList<KnowledgeRelation> *outRelations,
                                          RelationInferStats *outStats) const
{
    RelationInferStats local;
    if (outStats)
        *outStats = RelationInferStats();
    if (outRelations)
        outRelations->clear();
    if (!outRelations)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("null relation output"));
    if (subjectId <= 0)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("subjectId must be positive"));
    if (options.minConfidence <= 0.0 || options.minConfidence > 1.0 || options.maxRelations < 1
        || options.maxEvidencePerRelation < 1 || options.maxEvidenceLength < 8)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("invalid relation infer options"));

    QList<KnowledgeNode> validNodes;
    for (const KnowledgeNode &n : nodes)
    {
        if (n.id > 0 && !n.name.trimmed().isEmpty())
            validNodes.append(n);
    }
    if (validNodes.isEmpty() || documents.isEmpty())
    {
        if (outStats)
            *outStats = local;
        return AppError::ok();
    }

    QList<KnowledgeRelation> relations;
    QHash<QString, int> indexByKey;
    QSet<QString> examinedPairKeys; // 已统计过的无序节点对（跨句去重计数）
    const double cueConfidence = 0.78;
    const double containmentConfidence = 0.62;

    const auto addRelation = [&](RelationType type, const KnowledgeNode &source,
                                 const KnowledgeNode &target, double confidence,
                                 const QString &reason, const RelationEvidence &evidence) {
        if (confidence < options.minConfidence)
        {
            ++local.droppedLowConfidence;
            return;
        }
        qint64 sourceId = source.id;
        qint64 targetId = target.id;
        if (domain::relationTypeIsSymmetric(type) && sourceId > targetId)
        {
            std::swap(sourceId, targetId);
        }
        const QString key = relationKey(type, sourceId, targetId);
        if (indexByKey.contains(key))
        {
            KnowledgeRelation &existing = relations[indexByKey.value(key)];
            if (existing.evidence.size() < options.maxEvidencePerRelation)
                existing.evidence.append(evidence);
            existing.confidence = qMax(existing.confidence, confidence);
            return;
        }
        if (relations.size() >= options.maxRelations)
            return;
        KnowledgeRelation rel;
        rel.subjectId = subjectId;
        rel.sourceId = sourceId;
        rel.targetId = targetId;
        rel.sourceName = sourceId == source.id ? source.name : target.name;
        rel.targetName = sourceId == source.id ? target.name : source.name;
        rel.type = type;
        rel.confidence = confidence;
        rel.reason = reason;
        rel.algorithm = QStringLiteral("e11-relations");
        rel.algorithmVersion = algorithmVersion();
        rel.sourceType = QStringLiteral("auto");
        rel.reviewStatus = RelationReviewStatus::Pending;
        rel.evidence.append(evidence);
        indexByKey.insert(key, relations.size());
        relations.append(rel);
    };

    for (const RelationDocument &doc : documents)
    {
        if (doc.text.trimmed().isEmpty())
            continue;
        const QList<Sentence> sentences = splitSentences(doc.text);
        for (const Sentence &sentence : sentences)
        {
            const QString lowered = sentence.text.toLower();
            QList<int> present;
            QList<int> positions;
            for (int i = 0; i < validNodes.size(); ++i)
            {
                const QString name = validNodes.at(i).name.trimmed();
                const int pos = lowered.indexOf(name.toLower());
                if (pos >= 0)
                {
                    present.append(i);
                    positions.append(pos);
                }
            }
            if (present.size() < 2)
                continue;

            QString matchedCue;
            RelationType matchedType = RelationType::Prerequisite;
            bool hasCue = false;
            for (const CueRule &rule : cueRules())
            {
                for (const QString &cue : rule.cues)
                {
                    const int cuePos = lowered.indexOf(cue.toLower());
                    if (cuePos >= 0)
                    {
                        matchedCue = cue;
                        matchedType = rule.type;
                        hasCue = true;
                        break;
                    }
                }
                if (hasCue)
                    break;
            }

            for (int a = 0; a < present.size(); ++a)
            {
                for (int b = a + 1; b < present.size(); ++b)
                {
                    const KnowledgeNode &na = validNodes.at(present.at(a));
                    const KnowledgeNode &nb = validNodes.at(present.at(b));
                    if (normName(na.name) == normName(nb.name))
                        continue;
                    const QString pairKey = na.id < nb.id
                                                ? QStringLiteral("%1|%2").arg(na.id).arg(nb.id)
                                                : QStringLiteral("%1|%2").arg(nb.id).arg(na.id);
                    if (!examinedPairKeys.contains(pairKey))
                    {
                        examinedPairKeys.insert(pairKey);
                        ++local.examinedPairs;
                    }
                    if (!hasCue)
                    {
                        ++local.droppedNoCue;
                        continue;
                    }
                    const bool aBeforeB = positions.at(a) <= positions.at(b);
                    const KnowledgeNode &source = aBeforeB ? na : nb;
                    const KnowledgeNode &target = aBeforeB ? nb : na;

                    QString evidenceText = sentence.text;
                    if (evidenceText.size() > options.maxEvidenceLength)
                        evidenceText = evidenceText.left(options.maxEvidenceLength);
                    RelationEvidence ev;
                    ev.resourceId = doc.resourceId;
                    ev.segmentId = doc.segmentId;
                    ev.text = evidenceText;
                    ev.start = sentence.start;
                    ev.end = qMin(sentence.end, sentence.start + evidenceText.size());
                    ev.cue = matchedCue;
                    ev.weight = cueConfidence;
                    addRelation(matchedType, source, target, cueConfidence,
                                QStringLiteral("线索词：%1").arg(matchedCue), ev);
                }
            }
        }
    }

    // 名称包含（A 名称包含 B 且 A≠B）→ Contains；证据为名称包含说明（无资料片段）。
    for (const KnowledgeNode &a : validNodes)
    {
        const QString normA = normName(a.name);
        for (const KnowledgeNode &b : validNodes)
        {
            if (a.id == b.id)
                continue;
            const QString normB = normName(b.name);
            if (normB.size() < 2 || normA == normB || !normA.contains(normB))
                continue;
            RelationEvidence ev;
            ev.resourceId = 0;
            ev.segmentId = 0;
            ev.text = QStringLiteral("名称包含：%1 ⊃ %2").arg(a.name, b.name);
            ev.start = -1;
            ev.end = -1;
            ev.cue = QStringLiteral("名称包含");
            ev.weight = containmentConfidence;
            addRelation(RelationType::Contains, a, b, containmentConfidence,
                        QStringLiteral("名称包含"), ev);
        }
    }

    for (const KnowledgeRelation &rel : relations)
    {
        if (rel.evidence.isEmpty())
            ++local.droppedNoEvidence;
    }
    local.emitted = relations.size();
    *outRelations = relations;
    if (outStats)
        *outStats = local;
    return AppError::ok();
}

AppError DiscoveryRelationInferrer::inferAndPersist(
    qint64 subjectId, const QList<KnowledgeNode> &nodes, const QList<RelationDocument> &documents,
    const RelationInferOptions &options, QList<KnowledgeRelation> *outRelations,
    RelationInferStats *outStats, infra::RelationRepository::UpsertStat *outUpsert)
{
    QList<KnowledgeRelation> relations;
    AppError err = infer(subjectId, nodes, documents, options, &relations, outStats);
    if (!err.isOk())
        return err;
    if (outRelations)
        *outRelations = relations;
    if (outUpsert)
        *outUpsert = infra::RelationRepository::UpsertStat();
    if (relations.isEmpty())
        return AppError::ok();

    err = guard::requireWritableSubject(m_db, subjectId);
    if (!err.isOk())
        return err;

    infra::RelationRepository repo(m_db);
    return repo.upsert(subjectId, relations, outUpsert);
}

} // namespace application
} // namespace kf
