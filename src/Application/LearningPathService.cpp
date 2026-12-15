#include "Application/LearningPathService.h"
#include "Application/SubjectGuard.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QSqlQuery>

#include "Infrastructure/DependencyGraphBuilder.h"
#include "Infrastructure/EffortRepository.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/LearningPathBuilder.h"
#include "Infrastructure/MasteryRepository.h"
#include "Infrastructure/RelationRepository.h"
#include "Infrastructure/SubjectRepository.h"

namespace kf
{
namespace application
{

LearningPathService::LearningPathService(infra::Database &db)
    : m_db(db), m_paths(db)
{
}

domain::AppError LearningPathService::buildInput(qint64 subjectId,
                                                 const QList<qint64> &targetIds,
                                                 domain::PathInput *out,
                                                 QString *subjectName)
{
    infra::SubjectRepository subjects(m_db);
    infra::KnowledgeRepository knowledge(m_db);
    infra::RelationRepository relations(m_db);
    infra::MasteryRepository mastery(m_db);
    infra::EffortRepository efforts(m_db);

    domain::Subject subject;
    domain::AppError err = subjects.findById(subjectId, &subject);
    if (!err.isOk())
        return err;
    if (subjectName)
        *subjectName = subject.name;

    QList<domain::KnowledgeNode> nodes;
    err = knowledge.listNodes(subjectId, &nodes);
    if (!err.isOk())
        return err;

    QList<domain::KnowledgeRelation> relationList;
    err = relations.list(subjectId, -1, &relationList);
    if (!err.isOk())
        return err;

    QList<domain::MasteryScore> masteryList;
    err = mastery.listBySubject(subjectId, &masteryList);
    if (!err.isOk())
        return err;
    QHash<qint64, domain::MasteryScore> masteryById;
    for (const domain::MasteryScore &score : masteryList)
        masteryById.insert(score.knowledgeId, score);

    QList<domain::EffortEstimate> effortList;
    err = efforts.listBySubject(subjectId, &effortList);
    if (!err.isOk())
        return err;
    QHash<qint64, domain::EffortEstimate> effortById;
    for (const domain::EffortEstimate &estimate : effortList)
        effortById.insert(estimate.knowledgeId, estimate);

    // 依赖边与环都复用 B04 的准入结果，不在本批次重复实现规则。
    infra::DependencyGraphBuilder graphBuilder;
    const domain::DependencyGraph graph = graphBuilder.build(subjectId, nodes, relationList);

    domain::PathInput input;
    input.subjectId = subjectId;
    input.subjectName = subject.name;
    input.targetIds = targetIds;
    for (const domain::DependencyEdge &edge : graph.edges)
        input.edges.append(qMakePair(edge.fromId, edge.toId));
    for (const domain::DependencyCycle &cycle : graph.cycles)
        input.cycleNodeIds.append(cycle.nodeIds);

    for (const domain::KnowledgeNode &node : nodes)
    {
        if (node.reviewStatus != domain::KnowledgeReviewStatus::Confirmed)
            continue; // 只排已确认知识点（B04 同口径）
        domain::PathStep step;
        step.knowledgeId = node.id;
        step.name = node.name;
        step.estimatedMinutes = node.estimatedMinutes > 0 ? node.estimatedMinutes : 15;
        const auto effort = effortById.constFind(node.id);
        if (effort != effortById.constEnd() && effort->userMinutes > 0)
            step.estimatedMinutes = effort->userMinutes; // B05 人工覆盖优先
        else if (effort != effortById.constEnd() && effort->algorithmMinutes > 0)
            step.estimatedMinutes = effort->algorithmMinutes;
        const auto masteryScore = masteryById.constFind(node.id);
        if (masteryScore != masteryById.constEnd())
        {
            step.mastery = masteryScore->score;
            step.masteryUncertain = masteryScore->uncertain;
        }
        input.knowledge.append(step);
    }

    if (out)
        *out = input;
    return domain::AppError::ok();
}

domain::AppError LearningPathService::preview(qint64 subjectId,
                                              const QList<qint64> &targetIds,
                                              const domain::PathOptions &options,
                                              domain::PathResult *out,
                                              const QString &name,
                                              const QString &goal)
{
    Q_UNUSED(name)
    Q_UNUSED(goal)
    domain::PathInput input;
    const domain::AppError err = buildInput(subjectId, targetIds, &input, nullptr);
    if (!err.isOk())
        return err;
    if (out)
        *out = infra::LearningPathBuilder::build(input, options);
    return domain::AppError::ok();
}

domain::AppError LearningPathService::apply(qint64 subjectId,
                                            const QList<qint64> &targetIds,
                                            const domain::PathOptions &options,
                                            domain::PathResult *out, qint64 *pathId,
                                            const QString &name, const QString &goal)
{
    if (pathId)
        *pathId = 0;
    const domain::AppError guardErr = guard::requireWritableSubject(m_db, subjectId);
    if (!guardErr.isOk())
        return guardErr;

    domain::PathInput input;
    QString subjectName;
    domain::AppError err = buildInput(subjectId, targetIds, &input, &subjectName);
    if (!err.isOk())
        return err;
    const domain::PathResult result = infra::LearningPathBuilder::build(input, options);
    if (result.steps.isEmpty())
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("没有可生成的路径步骤（目标不存在或全部被跳过）"));

    QJsonArray targetArray;
    for (qint64 id : targetIds)
        targetArray.append(id);

    domain::LearningPath path;
    path.subjectId = subjectId;
    path.name = name.isEmpty() ? QStringLiteral("学习路径") : name;
    path.goal = goal;
    path.targetIdsJson = QString::fromUtf8(QJsonDocument(targetArray).toJson(QJsonDocument::Compact));
    path.status = domain::PathStatus::Active;
    path.stepCount = result.steps.size();
    path.algorithm = options.algorithm;
    path.algorithmVersion = options.version;
    path.summary = result.summary;
    path.steps = result.steps;

    // 快照与校验在同连接上：事务包住插入，失败整体回滚。
    QSqlDatabase connection = m_db.acquireForCurrentThread();
    if (!connection.transaction())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("learning path apply: BEGIN failed"));
    qint64 newId = 0;
    err = m_paths.insertInTransaction(connection, path, &newId);
    if (!err.isOk())
    {
        connection.rollback();
        return err;
    }
    if (!connection.commit())
    {
        connection.rollback();
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("learning path apply: COMMIT failed"));
    }
    if (pathId)
        *pathId = newId;
    if (out)
        *out = result;
    return domain::AppError::ok();
}

domain::AppError LearningPathService::revoke(qint64 pathId)
{
    domain::LearningPath existing;
    domain::AppError err = m_paths.find(pathId, &existing);
    if (!err.isOk())
        return err;
    const domain::AppError guardErr = guard::requireWritableSubject(m_db, existing.subjectId);
    if (!guardErr.isOk())
        return guardErr;
    return m_paths.revoke(pathId);
}

domain::AppError LearningPathService::find(qint64 pathId, domain::LearningPath *out)
{
    return m_paths.find(pathId, out);
}

domain::AppError LearningPathService::list(qint64 subjectId, QList<domain::LearningPath> *out)
{
    return m_paths.listBySubject(subjectId, out);
}

} // namespace application
} // namespace kf
