#include "Application/KnowledgeTreeBuilder.h"

#include <QHash>
#include <QSet>

#include "Application/SubjectGuard.h"
#include "Domain/Discovery.h"
#include "Domain/Nlp.h"
#include "Infrastructure/DiscoveryRepository.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/TermNormalizer.h"

namespace kf
{
namespace application
{

using domain::AppError;
using domain::DiscoveryNodeRecord;
using domain::DiscoveryTaskRecord;
using domain::ErrorCode;
using domain::KnowledgeCandidate;
using domain::KnowledgeNode;
using domain::KnowledgeReviewStatus;

namespace
{

int estimateDifficulty(int depth)
{
    return qBound(1, 1 + qMin(depth, 4), 5);
}

int estimateImportance(double priority)
{
    if (priority >= 0.9)
        return 3;
    if (priority >= 0.6)
        return 2;
    return 1;
}

int estimateMinutes(int depth)
{
    return qBound(10, 15 + 5 * depth, 120);
}

QString normalizedName(const QString &name)
{
    return infra::TermNormalizer::normalize(name, false).normalized;
}

} // namespace

KnowledgeTreeBuilder::KnowledgeTreeBuilder(infra::Database &db)
    : m_db(db)
{
}

QString KnowledgeTreeBuilder::algorithmVersion()
{
    return QStringLiteral("e11-tree-v1");
}

AppError KnowledgeTreeBuilder::build(qint64 subjectId, qint64 taskId,
                                     const TreeBuildOptions &options, TreeBuildStats *outStats)
{
    TreeBuildStats local;
    if (outStats)
        *outStats = TreeBuildStats();
    if (subjectId <= 0 || taskId <= 0)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("tree build requires positive subjectId and taskId"));

    AppError err = guard::requireWritableSubject(m_db, subjectId);
    if (!err.isOk())
        return err;

    infra::DiscoveryRepository discovery(m_db);
    infra::KnowledgeRepository knowledge(m_db);

    DiscoveryTaskRecord task;
    err = discovery.findTask(taskId, &task);
    if (!err.isOk())
        return err;
    if (task.subjectId != subjectId)
        return AppError(ErrorCode::NotFound,
                        QStringLiteral("discovery task %1 not in subject %2")
                            .arg(taskId).arg(subjectId));

    QList<DiscoveryNodeRecord> nodes;
    err = discovery.listNodes(taskId, -1, 1000, &nodes);
    if (!err.isOk())
        return err;
    // listNodes 已按 depth ASC, priority DESC, id ASC 排序：父节点先于子节点处理。
    QList<KnowledgeNode> existing;
    err = knowledge.listNodes(subjectId, &existing);
    if (!err.isOk())
        return err;

    QHash<qint64, KnowledgeNode> knowledgeById;
    QHash<QString, qint64> knowledgeByNormName;
    QHash<QString, qint64> knowledgeByExactName;
    for (const KnowledgeNode &kn : existing)
    {
        knowledgeById.insert(kn.id, kn);
        knowledgeByExactName.insert(kn.name, kn.id);
        const QString key = normalizedName(kn.name);
        if (!key.isEmpty() && !knowledgeByNormName.contains(key))
            knowledgeByNormName.insert(key, kn.id);
    }

    QHash<qint64, qint64> nodeKnowledge; // discovery node id → knowledge id
    for (const DiscoveryNodeRecord &node : nodes)
    {
        ++local.examinedNodes;
        if (node.knowledgeId > 0)
            nodeKnowledge.insert(node.id, node.knowledgeId);

        qint64 parentKnowledgeId = 0;
        if (node.parentNodeId > 0)
        {
            if (nodeKnowledge.contains(node.parentNodeId))
                parentKnowledgeId = nodeKnowledge.value(node.parentNodeId);
            else if (node.parentKnowledgeId > 0)
                parentKnowledgeId = node.parentKnowledgeId;
        }

        // 引擎（LLM 资料校对）已经写入正文/非通用简介的知识点：构建树时只补挂父子关系，
        // 绝不用「知识发现候选」占位简介覆盖已有学习内容。
        if (node.knowledgeId > 0)
        {
            KnowledgeNode existingNode;
            bool haveNode = false;
            if (knowledgeById.contains(node.knowledgeId))
            {
                existingNode = knowledgeById.value(node.knowledgeId);
                haveNode = true;
            }
            else if (knowledge.findNode(node.knowledgeId, &existingNode).isOk())
            {
                knowledgeById.insert(node.knowledgeId, existingNode);
                haveNode = true;
            }
            const QString desc = existingNode.description.trimmed();
            const bool meaningful = haveNode
                && (!existingNode.content.trimmed().isEmpty()
                    || (!desc.isEmpty() && !desc.startsWith(QStringLiteral("知识发现候选"))
                        && !desc.startsWith(QStringLiteral("来自知识发现任务"))));
            if (meaningful)
            {
                nodeKnowledge.insert(node.id, node.knowledgeId);
                if (options.assignParents && parentKnowledgeId > 0
                    && node.knowledgeId != parentKnowledgeId)
                {
                    const bool isAutoCandidate =
                        existingNode.reviewStatus == KnowledgeReviewStatus::Candidate
                        && existingNode.sourceType == QStringLiteral("auto");
                    if (isAutoCandidate && existingNode.parentId != parentKnowledgeId)
                    {
                        if (knowledge.setParent(node.knowledgeId, parentKnowledgeId).isOk())
                        {
                            existingNode.parentId = parentKnowledgeId;
                            knowledgeById.insert(node.knowledgeId, existingNode);
                            ++local.parentAssigned;
                        }
                    }
                }
                ++local.updated;
                continue;
            }
        }

        const QString nameKey = options.mergeNormalizedNames ? normalizedName(node.keyword)
                                                            : QString();
        if (!nameKey.isEmpty() && !knowledgeByExactName.contains(node.keyword.trimmed())
            && knowledgeByNormName.contains(nameKey))
        {
            const qint64 targetId = knowledgeByNormName.value(nameKey);
            nodeKnowledge.insert(node.id, targetId);
            if (node.knowledgeId != targetId)
                (void)discovery.setNodeKnowledgeId(node.id, targetId);
            ++local.mergedDuplicates;
            continue;
        }

        KnowledgeCandidate candidate;
        candidate.name = node.keyword;
        candidate.summary = QStringLiteral("知识发现候选（任务主题：%1）").arg(task.rootTopic);
        candidate.keywords = QStringList{node.keyword};
        candidate.algorithm = QStringLiteral("e11-tree-builder");
        candidate.algorithmVersion = algorithmVersion();
        candidate.score = node.priority;
        candidate.confidence = 0.45;
        candidate.parentId = parentKnowledgeId;
        candidate.contentOrigin = QStringLiteral("system_summary");
        candidate.difficulty = estimateDifficulty(node.depth);
        candidate.importance = estimateImportance(node.priority);
        candidate.estimatedMinutes = estimateMinutes(node.depth);
        if (!node.reason.trimmed().isEmpty() || !node.sourceOrigin.trimmed().isEmpty())
        {
            domain::CandidateEvidence ev;
            ev.resourceId = 0;
            ev.segmentId = 0;
            ev.evidenceText = QStringLiteral("发现节点：%1 / %2")
                                  .arg(node.keyword, node.reason);
            if (ev.evidenceText.size() > 160)
                ev.evidenceText = ev.evidenceText.left(160);
            ev.weight = node.priority;
            ev.relationType = QStringLiteral("discovery_tree");
            ev.originType = QStringLiteral("system_summary");
            candidate.evidence.append(ev);
        }

        qint64 kid = 0;
        infra::KnowledgeRepository::UpsertOutcome outcome =
            infra::KnowledgeRepository::UpsertOutcome::Created;
        err = knowledge.upsertCandidate(subjectId, candidate, &outcome, &kid);
        if (!err.isOk())
            return err;
        if (outcome == infra::KnowledgeRepository::UpsertOutcome::Created)
            ++local.created;
        else if (outcome == infra::KnowledgeRepository::UpsertOutcome::Updated)
            ++local.updated;
        else
            ++local.protectedCount;

        if (kid > 0)
        {
            nodeKnowledge.insert(node.id, kid);
            if (node.knowledgeId != kid)
                (void)discovery.setNodeKnowledgeId(node.id, kid);
            if (!nameKey.isEmpty() && !knowledgeByNormName.contains(nameKey))
                knowledgeByNormName.insert(nameKey, kid);
            knowledgeByExactName.insert(candidate.name, kid);

            if (options.assignParents && parentKnowledgeId > 0 && kid != parentKnowledgeId)
            {
                KnowledgeNode current;
                const bool known = knowledgeById.contains(kid);
                if (known)
                    current = knowledgeById.value(kid);
                else if (knowledge.findNode(kid, &current).isOk())
                    knowledgeById.insert(kid, current);
                const bool isAutoCandidate =
                    current.reviewStatus == KnowledgeReviewStatus::Candidate
                    && current.sourceType == QStringLiteral("auto");
                if (isAutoCandidate && current.parentId != parentKnowledgeId)
                {
                    const AppError perr = knowledge.setParent(kid, parentKnowledgeId);
                    if (perr.isOk())
                    {
                        current.parentId = parentKnowledgeId;
                        knowledgeById.insert(kid, current);
                        ++local.parentAssigned;
                    }
                }
            }
        }
    }

    if (outStats)
        *outStats = local;
    return AppError::ok();
}

} // namespace application
} // namespace kf
