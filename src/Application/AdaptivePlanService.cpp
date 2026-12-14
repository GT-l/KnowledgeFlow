#include "Application/AdaptivePlanService.h"
#include "Application/SubjectGuard.h"

#include <QHash>
#include <QSet>

#include "Infrastructure/AdaptivePlanBuilder.h"
#include "Infrastructure/DependencyGraphBuilder.h"

namespace kf
{
namespace application
{

AdaptivePlanService::AdaptivePlanService(infra::Database &db)
    : m_db(db)
    , m_plans(db)
    , m_mastery(db)
    , m_reviews(db)
    , m_relations(db)
    , m_subjects(db)
{
}

domain::AppError AdaptivePlanService::buildInput(qint64 planId, domain::AdaptivePlanInput *out,
                                                 domain::StudyPlan *plan)
{
    if (planId <= 0)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("plan id must be positive"));
    }

    domain::StudyPlan current;
    domain::AppError err = m_plans.findPlan(planId, &current);
    if (!err.isOk())
        return err;
    if (current.status != domain::PlanStatus::Active)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("only active plans can be replanned"));
    }
    if (!current.startDate.isValid() || !current.endDate.isValid()
        || current.startDate > current.endDate)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("plan has invalid date range"));
    }

    domain::Subject subject;
    err = m_subjects.findById(current.subjectId, &subject);
    if (!err.isOk())
        return err;

    QList<domain::KnowledgeNode> nodes;
    err = m_plans.listConfirmedKnowledge(current.subjectId, &nodes);
    if (!err.isOk())
        return err;

    QList<domain::DailyTask> tasks;
    err = m_plans.listTasks(planId, &tasks);
    if (!err.isOk())
        return err;

    QList<domain::MasteryScore> mastery;
    err = m_mastery.listBySubject(current.subjectId, &mastery);
    if (!err.isOk())
        return err;
    QHash<qint64, domain::MasteryScore> masteryByKnowledge;
    for (const domain::MasteryScore &score : mastery)
        masteryByKnowledge.insert(score.knowledgeId, score);

    QList<domain::ReviewQueueItem> due;
    err = m_reviews.listDue(current.subjectId, current.endDate, 0, &due);
    if (!err.isOk())
        return err;

    QList<domain::KnowledgeRelation> relations;
    err = m_relations.list(current.subjectId, -1, &relations);
    if (!err.isOk())
        return err;
    infra::DependencyGraphBuilder graphBuilder;
    const domain::DependencyGraph graph = graphBuilder.build(current.subjectId, nodes, relations);

    QHash<qint64, QList<qint64>> prerequisites;
    for (const domain::DependencyEdge &edge : graph.edges)
        prerequisites[edge.toId].append(edge.fromId);
    QSet<qint64> cycleNodes;
    for (const domain::DependencyCycle &cycle : graph.cycles)
    {
        for (const qint64 id : cycle.nodeIds)
            cycleNodes.insert(id);
    }

    domain::AdaptivePlanInput input;
    input.subjectId = current.subjectId;
    input.subjectName = subject.name;
    input.config.subjectId = current.subjectId;
    input.config.startDate = current.startDate;
    input.config.endDate = current.endDate;
    input.config.dailyMinutes = current.dailyMinutes;
    input.config.reviewRatio = current.reviewRatio;
    input.config.allowedWeekdays = current.allowedWeekdays;
    input.config.allowWeekend = current.allowWeekend;
    input.config.maxNewPerDay = current.maxNewPerDay;
    input.existingTasks = tasks;
    input.dueReviews = due;
    input.prerequisites = prerequisites;
    input.cycleNodes = cycleNodes;

    for (const domain::KnowledgeNode &node : nodes)
    {
        domain::AdaptiveKnowledge item;
        item.id = node.id;
        item.name = node.name;
        item.minutes = node.estimatedMinutes > 0 ? node.estimatedMinutes : 15;
        item.difficulty = node.difficulty;
        item.importance = node.importance;
        const auto found = masteryByKnowledge.constFind(node.id);
        if (found != masteryByKnowledge.constEnd())
        {
            item.mastery = found->score;
            item.masteryUncertain = found->uncertain;
        }
        input.knowledge.append(item);
    }

    if (out) *out = input;
    if (plan) *plan = current;
    return domain::AppError::ok();
}

domain::AppError AdaptivePlanService::preview(qint64 planId,
                                              const domain::AdaptivePlanOptions &options,
                                              domain::AdaptivePlanResult *out)
{
    domain::AdaptivePlanInput input;
    domain::AppError err = buildInput(planId, &input, nullptr);
    if (!err.isOk())
        return err;
    const domain::AdaptivePlanResult result = infra::AdaptivePlanBuilder::build(input, options);
    if (out) *out = result;
    return domain::AppError::ok();
}

domain::AppError AdaptivePlanService::apply(qint64 planId,
                                            const domain::AdaptivePlanOptions &options,
                                            domain::AdaptivePlanResult *out,
                                            qint64 *revisionId)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritablePlan(m_db, planId);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    if (revisionId) *revisionId = 0;
    domain::AdaptivePlanInput input;
    domain::AppError err = buildInput(planId, &input, nullptr);
    if (!err.isOk())
        return err;

    const domain::AdaptivePlanResult result = infra::AdaptivePlanBuilder::build(input, options);
    err = m_plans.applyAdaptive(planId, result.tasks, result.diff, options.algorithm,
                                options.version, revisionId);
    if (!err.isOk())
        return err;
    if (out) *out = result;
    return domain::AppError::ok();
}

domain::AppError AdaptivePlanService::listRevisions(qint64 planId,
                                                    QList<domain::PlanRevision> *out)
{
    return m_plans.listRevisions(planId, out);
}

} // namespace application
} // namespace kf
