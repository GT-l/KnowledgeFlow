#include "StudyPlanService.h"

#include <QDate>
#include <QSet>

namespace kf
{
namespace application
{

StudyPlanService::StudyPlanService(infra::Database &db) : m_repo(db)
{
}

domain::AppError StudyPlanService::generate(const domain::PlanConfig &config,
                                             domain::PlanGenerationResult *out)
{
    if (out) *out = domain::PlanGenerationResult();

    // 1. 校验输入
    if (config.subjectId <= 0)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                 QStringLiteral("subjectId is required"));
    if (config.dailyMinutes <= 0)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                 QStringLiteral("dailyMinutes must be positive"));
    if (config.reviewRatio < 0.0 || config.reviewRatio >= 1.0)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                 QStringLiteral("reviewRatio must be in [0, 1)"));

    QList<QDate> dates = config.resolvedDates();
    if (dates.isEmpty())
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                 QStringLiteral("no valid study dates in config"));

    // 2. 查询已确认知识点
    int totalConfirmed = 0;
    domain::AppError err = m_repo.countConfirmedKnowledge(config.subjectId,
                                                           &totalConfirmed);
    if (!err.isOk()) return err;

    if (totalConfirmed == 0)
    {
        if (out)
        {
            out->errorMessage = QStringLiteral(
                "no confirmed knowledge points for this subject");
            out->totalKnowledgePoints = 0;
        }
        return domain::AppError::ok(); // 不报错，返回空结果 + 提示
    }

    QList<domain::KnowledgeNode> knowledge;
    err = m_repo.listConfirmedKnowledge(config.subjectId, &knowledge);
    if (!err.isOk()) return err;

    // 3. 创建计划
    qint64 planId = 0;
    err = m_repo.createPlan(config, &planId);
    if (!err.isOk()) return err;

    // 4. 构建任务
    return buildTasks(planId, config, totalConfirmed, knowledge, out);
}

domain::AppError StudyPlanService::regenerate(qint64 planId,
                                               domain::PlanGenerationResult *out)
{
    if (out) *out = domain::PlanGenerationResult();

    // 1. 取既有计划
    domain::StudyPlan plan;
    domain::AppError err = m_repo.findPlan(planId, &plan);
    if (!err.isOk()) return err;

    if (plan.status != domain::PlanStatus::Active)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                 QStringLiteral("only active plan can be regenerated"));

    // 2. 删除未完成任务（保留 completed）
    err = m_repo.deleteIncompleteTasks(planId);
    if (!err.isOk()) return err;

    // 3. 构建新配置（从现有计划）
    domain::PlanConfig config;
    config.subjectId = plan.subjectId;
    config.startDate = plan.startDate;
    config.endDate = plan.endDate;
    config.dailyMinutes = plan.dailyMinutes;
    config.reviewRatio = plan.reviewRatio;
    config.allowedWeekdays = {1, 2, 3, 4, 5}; // 重新生成默认工作日
    config.allowWeekend = false;

    // 4. 查询知识点
    int totalConfirmed = 0;
    err = m_repo.countConfirmedKnowledge(plan.subjectId, &totalConfirmed);
    if (!err.isOk()) return err;

    if (totalConfirmed == 0)
    {
        if (out)
        {
            out->errorMessage = QStringLiteral(
                "no confirmed knowledge points for this subject");
            out->totalKnowledgePoints = 0;
        }
        return domain::AppError::ok();
    }

    QList<domain::KnowledgeNode> knowledge;
    err = m_repo.listConfirmedKnowledge(plan.subjectId, &knowledge);
    if (!err.isOk()) return err;

    return buildTasks(planId, config, totalConfirmed, knowledge, out);
}

domain::AppError StudyPlanService::find(qint64 planId, domain::StudyPlan *out)
{
    return m_repo.findPlan(planId, out);
}

domain::AppError StudyPlanService::listBySubject(qint64 subjectId,
                                                   QList<domain::StudyPlan> *out)
{
    return m_repo.listPlansBySubject(subjectId, out);
}

domain::AppError StudyPlanService::listTasks(qint64 planId,
                                               QList<domain::DailyTask> *out)
{
    return m_repo.listTasks(planId, out);
}

domain::AppError StudyPlanService::listTodayTasks(qint64 planId,
                                                   QList<domain::DailyTask> *out)
{
    return m_repo.listTasksByDate(planId, QDate::currentDate(), out);
}

domain::AppError StudyPlanService::completeTask(qint64 taskId)
{
    return m_repo.updateTaskStatus(taskId, domain::TaskStatus::Completed);
}

domain::AppError StudyPlanService::cancelPlan(qint64 planId)
{
    return m_repo.updatePlanStatus(planId, domain::PlanStatus::Cancelled);
}

domain::AppError StudyPlanService::buildTasks(
    qint64 planId, const domain::PlanConfig &config,
    int totalConfirmed, const QList<domain::KnowledgeNode> &knowledge,
    domain::PlanGenerationResult *out)
{
    QList<QDate> dates = config.resolvedDates();
    if (out)
    {
        out->planId = planId;
        out->totalKnowledgePoints = totalConfirmed;
    }

    const double newRatio = 1.0 - config.reviewRatio;
    const int dailyNewMinutes = qMax(1, static_cast<int>(config.dailyMinutes * newRatio));

    // 构建待分配知识点队列（按 importance/score 已排序）
    QList<domain::DailyTask> pending;
    for (const domain::KnowledgeNode &k : knowledge)
    {
        domain::DailyTask t;
        t.taskType = domain::TaskType::New;
        t.knowledgeId = k.id;
        t.estimatedMinutes = qMax(5, k.estimatedMinutes);
        pending.append(t);
    }

    QList<domain::DailyTask> allTasks;
    QSet<QDate> overloaded;

    for (const QDate &date : dates)
    {
        if (pending.isEmpty()) break;

        int used = 0;
        int assignedOnThisDay = 0;
        const int maxNew = config.maxNewPerDay > 0 ? config.maxNewPerDay : pending.size();

        // 逐个尝试分配：能装下就放，装不下跳过（后续日期可能能装）
        int idx = 0;
        while (idx < pending.size() && assignedOnThisDay < maxNew)
        {
            domain::DailyTask &candidate = pending[idx];
            if (used + candidate.estimatedMinutes <= dailyNewMinutes)
            {
                candidate.planId = planId;
                candidate.date = date;
                used += candidate.estimatedMinutes;
                assignedOnThisDay++;
                idx++;
            }
            else
            {
                // 当前装不下 → 标记超载（但不跳过，后续更小的可能能装）
                if (used == 0)
                    overloaded.insert(date);
                idx++;
            }
        }

        // 把已分配的从 pending 移出并收集
        int remaining = 0;
        for (int i = 0; i < pending.size(); ++i)
        {
            domain::DailyTask &t = pending[i];
            if (t.date == date)
            {
                t.sortOrder = allTasks.size();
                allTasks.append(t);
            }
            else
            {
                remaining++;
            }
        }

        // 重新构建 pending（只保留 date 未设置的）
        QList<domain::DailyTask> newPending;
        for (const domain::DailyTask &t : pending)
            if (!t.date.isValid())
                newPending.append(t);
        pending = newPending;
        Q_UNUSED(remaining);
    }

    // 还有剩余 = 超出容量（超载）
    if (!pending.isEmpty())
    {
        if (!dates.isEmpty())
            overloaded.insert(dates.last());
    }

    // 持久化
    domain::AppError err = m_repo.addTasks(planId, allTasks);
    if (!err.isOk()) return err;

    // 从数据库取回带完整 ID 的任务列表
    QList<domain::DailyTask> persisted;
    err = m_repo.listTasks(planId, &persisted);
    if (!err.isOk()) return err;

    // 回填结果
    if (out)
    {
        out->tasks = persisted;
        out->scheduledCount = persisted.size();
        out->skippedCount = totalConfirmed - persisted.size();
        out->hasOverload = !overloaded.isEmpty();
        out->overloadedDates = overloaded.values();

        // 计算延长天数
        if (out->skippedCount > 0 && !persisted.isEmpty())
        {
            double ratio = static_cast<double>(totalConfirmed) / persisted.size();
            out->extendedDays = static_cast<int>(
                (totalConfirmed - persisted.size()) / ratio);
            out->extendedDays = qMax(1, out->extendedDays);
        }
    }

    return domain::AppError::ok();
}

} // namespace application
} // namespace kf
