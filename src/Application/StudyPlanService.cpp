#include "StudyPlanService.h"
#include "Application/SubjectGuard.h"

#include <QDate>
#include <QSet>

#include <cmath>

namespace kf
{
namespace application
{

StudyPlanService::StudyPlanService(infra::Database &db) : m_db(db), m_repo(db)
{
}

domain::AppError StudyPlanService::generate(const domain::PlanConfig &config,
                                             domain::PlanGenerationResult *out)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableSubject(m_db, config.subjectId);
        if (!kfGuard.isOk())
            return kfGuard;
    }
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

    // 3. 排课计算（纯内存，不落库）
    QList<domain::DailyTask> scheduled;
    QList<domain::DailyTask> unscheduled;
    QSet<QDate> overloaded;
    err = computeTasks(0, config, QSet<qint64>(), knowledge,
                       &scheduled, &unscheduled, &overloaded);
    if (!err.isOk()) return err;

    // 4. 原子落库：计划行 + 全部任务同一个事务（FIX-05 F-40）。
    //    旧实现 createPlan 与 addTasks 各自开事务，addTasks 失败会留下
    //    一个 active 但没有任务的空计划。
    qint64 planId = 0;
    err = m_repo.createPlanWithTasks(config, scheduled, &planId);
    if (!err.isOk()) return err;

    // 5. 回执（任务带库内 ID）
    QList<domain::DailyTask> persisted;
    err = m_repo.listTasks(planId, &persisted);
    if (!err.isOk()) return err;

    if (out)
    {
        out->planId = planId;
        out->totalKnowledgePoints = totalConfirmed;
        out->tasks = persisted;
    }
    fillMetrics(config, 0, totalConfirmed, scheduled, unscheduled, overloaded, out);
    return domain::AppError::ok();
}

domain::AppError StudyPlanService::regenerate(qint64 planId,
                                               domain::PlanGenerationResult *out)
{
    // 旧入口：沿用计划里已保存的设置（不改动用户的每日时长/天数）。
    domain::StudyPlan plan;
    const domain::AppError findErr = m_repo.findPlan(planId, &plan);
    if (!findErr.isOk())
        return findErr;

    domain::PlanConfig config;
    config.subjectId = plan.subjectId;
    config.startDate = plan.startDate;
    config.endDate = plan.endDate;
    config.dailyMinutes = plan.dailyMinutes;
    config.reviewRatio = plan.reviewRatio;
    config.allowedWeekdays = plan.allowedWeekdays;
    config.allowWeekend = plan.allowWeekend;
    config.maxNewPerDay = plan.maxNewPerDay;
    return regenerate(planId, config, out);
}

domain::AppError StudyPlanService::regenerate(qint64 planId,
                                               const domain::PlanConfig &config,
                                               domain::PlanGenerationResult *out)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritablePlan(m_db, planId);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    if (out) *out = domain::PlanGenerationResult();

    // 1. 取既有计划
    domain::StudyPlan plan;
    domain::AppError err = m_repo.findPlan(planId, &plan);
    if (!err.isOk()) return err;

    if (plan.status != domain::PlanStatus::Active)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                 QStringLiteral("only active plan can be regenerated"));

    // 2. 合并配置：主题永远跟随计划自身；界面没有暴露的项沿用计划里已保存的值
    //    （绝不硬编码覆盖用户的周末/工作日设置）。
    domain::PlanConfig effective = config;
    effective.subjectId = plan.subjectId;
    if (!effective.startDate.isValid())
        effective.startDate = plan.startDate;
    if (effective.allowedWeekdays.isEmpty())
        effective.allowedWeekdays = plan.allowedWeekdays;
    if (!effective.allowWeekend)
        effective.allowWeekend = plan.allowWeekend;
    if (effective.days <= 0 && !effective.endDate.isValid())
        effective.endDate = plan.endDate;

    // 3. 已完成任务涉及的知识点集合（重新生成时用于计划内去重）
    QList<qint64> completedIds;
    err = m_repo.listCompletedKnowledgeIds(planId, &completedIds);
    if (!err.isOk()) return err;
    const QSet<qint64> completedSet(completedIds.begin(), completedIds.end());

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

    // 5. 排课计算（纯内存）
    QList<domain::DailyTask> scheduled;
    QList<domain::DailyTask> unscheduled;
    QSet<QDate> overloaded;
    err = computeTasks(planId, effective, completedSet, knowledge,
                       &scheduled, &unscheduled, &overloaded);
    if (!err.isOk()) return err;

    // 6. 原子替换：删除未完成任务 + 写入新任务同一事务（FIX-05 F-40）。
    //    旧实现删完再写，写入失败会让用户的未完成任务凭空消失。
    err = m_repo.replaceIncompleteTasks(planId, scheduled, &effective);
    if (!err.isOk()) return err;

    // 7. 回执
    QList<domain::DailyTask> persisted;
    err = m_repo.listTasks(planId, &persisted);
    if (!err.isOk()) return err;
    if (out)
    {
        out->planId = planId;
        out->totalKnowledgePoints = totalConfirmed;
        out->tasks = persisted;
    }
    fillMetrics(effective, completedSet.size(), totalConfirmed,
                scheduled, unscheduled, overloaded, out);
    return domain::AppError::ok();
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
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableTask(m_db, taskId);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    return m_repo.updateTaskStatus(taskId, domain::TaskStatus::Completed);
}

domain::AppError StudyPlanService::cancelPlan(qint64 planId)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritablePlan(m_db, planId);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    return m_repo.updatePlanStatus(planId, domain::PlanStatus::Cancelled);
}

domain::AppError StudyPlanService::deletePlan(qint64 planId)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritablePlan(m_db, planId);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    // daily_tasks 由外键 ON DELETE CASCADE 清理；study_records.task_id 为
    // ON DELETE SET NULL，已完成学习记录保留，符合「不删历史」约束。
    if (planId <= 0)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("planId is required"));
    return m_repo.deletePlan(planId);
}

domain::AppError StudyPlanService::deleteAllForSubject(qint64 subjectId, int *deletedCount)
{
    if (deletedCount)
        *deletedCount = 0;
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableSubject(m_db, subjectId);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    if (subjectId <= 0)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("subjectId is required"));

    QList<domain::StudyPlan> plans;
    const domain::AppError listErr = m_repo.listPlansBySubject(subjectId, &plans);
    if (!listErr.isOk())
        return listErr;

    int deleted = 0;
    for (const domain::StudyPlan &plan : plans)
    {
        const domain::AppError err = m_repo.deletePlan(plan.id);
        if (!err.isOk())
            return err;
        ++deleted;
    }
    if (deletedCount)
        *deletedCount = deleted;
    return domain::AppError::ok();
}

domain::AppError StudyPlanService::computeTasks(
    qint64 planId, const domain::PlanConfig &config,
    const QSet<qint64> &completedSet,
    const QList<domain::KnowledgeNode> &knowledge,
    QList<domain::DailyTask> *scheduled,
    QList<domain::DailyTask> *unscheduled,
    QSet<QDate> *overloaded)
{
    if (!scheduled || !unscheduled || !overloaded)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("output pointers must not be null"));
    scheduled->clear();
    unscheduled->clear();
    overloaded->clear();

    const QList<QDate> dates = config.resolvedDates();
    if (dates.isEmpty())
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("no valid study dates in config"));

    const double newRatio = 1.0 - config.reviewRatio;
    const int dailyNewMinutes = qMax(1, static_cast<int>(config.dailyMinutes * newRatio));

    // 构建待分配知识点队列（按 importance/score 已排序；排除本计划已完成任务的知识点）
    QList<domain::DailyTask> pending;
    for (const domain::KnowledgeNode &k : knowledge)
    {
        if (completedSet.contains(k.id))
            continue;
        domain::DailyTask t;
        t.taskType = domain::TaskType::New;
        t.planId = planId;
        t.knowledgeId = k.id;
        t.estimatedMinutes = qMax(5, k.estimatedMinutes);
        pending.append(t);
    }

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
                    overloaded->insert(date);
                idx++;
            }
        }

        // 收集本日已分配任务
        for (const domain::DailyTask &t : pending)
        {
            if (t.date == date)
            {
                domain::DailyTask assigned = t;
                assigned.sortOrder = scheduled->size();
                scheduled->append(assigned);
            }
        }

        // 重新构建 pending（只保留 date 未设置的）
        QList<domain::DailyTask> newPending;
        for (const domain::DailyTask &t : pending)
        {
            if (!t.date.isValid())
                newPending.append(t);
        }
        pending = newPending;
    }

    // 还有剩余 = 超出容量（超载）
    if (!pending.isEmpty())
        overloaded->insert(dates.last());

    *unscheduled = pending;
    return domain::AppError::ok();
}

void StudyPlanService::fillMetrics(const domain::PlanConfig &config,
                                   int preservedCount, int totalConfirmed,
                                   const QList<domain::DailyTask> &scheduled,
                                   const QList<domain::DailyTask> &unscheduled,
                                   const QSet<QDate> &overloaded,
                                   domain::PlanGenerationResult *out)
{
    if (!out)
        return;

    const QList<QDate> dates = config.resolvedDates();
    const int studyDays = qMax(1, dates.size());
    const double newRatio = 1.0 - config.reviewRatio;

    // 本次新建任务数（不含保留下来的 completed 任务）
    out->totalKnowledgePoints = totalConfirmed;
    out->preservedCompletedCount = preservedCount;
    out->scheduledCount = scheduled.size();
    // 未安排数恒 >= 0（旧实现用 totalConfirmed - persisted.size()，可能为负）
    out->skippedCount = unscheduled.size();
    out->hasOverload = !overloaded.isEmpty();
    out->overloadedDates = overloaded.values();
    out->extendedDays = 0;
    out->dailyMinutesNeeded = 0;

    if (unscheduled.isEmpty())
        return;

    // ---- 预计延长天数 ----
    // 以「本次实际排下的任务数 / 学习日」推导每日可承载任务数（向上取整，至少 1），
    // 再向上取整得到容纳剩余任务所需的天数。
    const int dailyCapacity = qMax(1, (out->scheduledCount + studyDays - 1) / studyDays);
    out->extendedDays = qMax(1, (out->skippedCount + dailyCapacity - 1) / dailyCapacity);

    // ---- 若不延长计划，需要的每日分钟数 ----
    // FIX-05 F-41：旧实现只把「未安排任务的分钟数」摊到学习日，
    // 再与 dailyMinutes 取 max——当所有学习日都已被现有任务占满时，
    // 结果会等于 dailyMinutes，等于告诉用户「不用改」。
    // 正确口径：本次全部新知识（已排 + 未排）的总时长摊到现有学习日，
    // 再按复习比例反推每日总时长。
    int totalNewMinutes = 0;
    for (const domain::DailyTask &t : scheduled)
        totalNewMinutes += t.estimatedMinutes;
    for (const domain::DailyTask &t : unscheduled)
        totalNewMinutes += t.estimatedMinutes;

    const int dailyNewNeeded = (totalNewMinutes + studyDays - 1) / studyDays;
    const int dailyTotalNeeded = static_cast<int>(
        std::ceil(static_cast<double>(dailyNewNeeded) / qMax(0.01, newRatio)));
    out->dailyMinutesNeeded = qMax(config.dailyMinutes, dailyTotalNeeded);
}

} // namespace application
} // namespace kf
