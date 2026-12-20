#include "StudyPlanService.h"
#include "Application/SubjectGuard.h"

#include <QDate>
#include <QHash>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace kf
{
namespace application
{

namespace
{

/**
 * E12-E：课程排课的未完成任务顺延——起点早于今天时以今天重新起算，保留原有跨度。
 * 旧主题（知识点排课）不走该逻辑，避免改变历史行为。
 */
domain::PlanConfig rollForwardForToday(domain::PlanConfig cfg)
{
    const QDate today = QDate::currentDate();
    if (!cfg.startDate.isValid() || cfg.startDate >= today)
        return cfg;
    if (cfg.endDate.isValid())
    {
        if (cfg.endDate < today)
        {
            const qint64 span = cfg.startDate.daysTo(cfg.endDate);
            cfg.endDate = today.addDays(span);
        }
        cfg.startDate = today;
    }
    else
    {
        cfg.startDate = today;
        if (cfg.days > 0)
            cfg.endDate = today.addDays(cfg.days - 1);
    }
    return cfg;
}

/// 课程排课的到期复习/练习/测试任务（dueDay 为学习日序号）。
struct DueTask
{
    int dueDay = 0;
    int order = 0;
    domain::TaskType type = domain::TaskType::Review;
    qint64 lessonId = 0;
    qint64 knowledgeId = 0;
    int minutes = 5;
};

int countOfType(const QList<domain::DailyTask> &tasks, domain::TaskType type)
{
    int count = 0;
    for (const domain::DailyTask &t : tasks)
        if (t.taskType == type)
            ++count;
    return count;
}

} // namespace

StudyPlanService::StudyPlanService(infra::Database &db)
    : m_db(db), m_repo(db), m_curriculum(db), m_reviews(db)
{
}

QString StudyPlanService::curriculumAlgorithm()
{
    return QStringLiteral("e12e-curriculum-plan");
}

QString StudyPlanService::curriculumAlgorithmVersion()
{
    return QStringLiteral("e12e-curriculum-v1");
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

    // 1'. E12-E：主题有 ready 课时时走课时级课程排课（依赖 DAG 顺序）；
    //     没有课程的主题仍走下方旧知识点路径（兼容旧数据，行为不变）。
    {
        QList<domain::DailyTask> scheduledC;
        QList<domain::DailyTask> unscheduledC;
        QSet<QDate> overloadedC;
        domain::PlanGenerationResult curriculumResult;
        bool used = false;
        const domain::AppError curriculumErr =
            computeCurriculumTasks(config, QSet<qint64>(), &scheduledC, &unscheduledC,
                                   &overloadedC, &curriculumResult, &used);
        if (!curriculumErr.isOk())
            return curriculumErr;
        if (used)
        {
            qint64 planId = 0;
            domain::AppError cErr = m_repo.createPlanWithTasks(config, scheduledC, &planId);
            if (!cErr.isOk())
                return cErr;
            QList<domain::DailyTask> persisted;
            cErr = m_repo.listTasks(planId, &persisted);
            if (!cErr.isOk())
                return cErr;

            const int lessonTotal = curriculumResult.totalKnowledgePoints;
            if (out)
            {
                *out = domain::PlanGenerationResult();
                out->planId = planId;
                out->tasks = persisted;
                fillMetrics(config, 0, lessonTotal, scheduledC, unscheduledC, overloadedC, out);
                out->usedCurriculum = true;
                out->algorithm = curriculumAlgorithm();
                fillTaskTypeCounts(scheduledC, out);
            }
            // 修改留痕：本次排课四类任务数量与算法版本，可回看可解释。
            const QString summary = QStringLiteral(
                "课程排课：新学 %1 / 练习 %2 / 测试 %3 / 复习 %4（共 %5 个任务）")
                .arg(countOfType(scheduledC, domain::TaskType::New))
                .arg(countOfType(scheduledC, domain::TaskType::Practice))
                .arg(countOfType(scheduledC, domain::TaskType::Quiz))
                .arg(countOfType(scheduledC, domain::TaskType::Review))
                .arg(scheduledC.size());
            cErr = m_repo.recordRevision(planId, scheduledC.size(), 0, 0, 0, 0, summary,
                                         curriculumAlgorithm(), curriculumAlgorithmVersion());
            if (!cErr.isOk())
                return cErr;
            return domain::AppError::ok();
        }
    }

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

    // 3'. E12-E：已完成课时集合 + 未完成任务快照（顺延计数与修改留痕）。
    QList<qint64> completedLessonIds;
    err = m_repo.listCompletedLessonIds(planId, &completedLessonIds);
    if (!err.isOk()) return err;
    const QSet<qint64> completedLessonSet(completedLessonIds.begin(), completedLessonIds.end());

    QList<domain::DailyTask> beforeTasks;
    err = m_repo.listTasks(planId, &beforeTasks);
    if (!err.isOk()) return err;
    int removedIncomplete = 0;
    int keptCompleted = 0;
    int keptLocked = 0;
    int movedFromPast = 0;
    const QDate today = QDate::currentDate();
    for (const domain::DailyTask &t : beforeTasks)
    {
        if (t.status == domain::TaskStatus::Completed)
        {
            ++keptCompleted;
            continue;
        }
        ++removedIncomplete;
        if (t.date.isValid() && t.date < today)
            ++movedFromPast;
        if (t.lockedByUser)
            ++keptLocked;
    }

    // 课程排课优先：主题有 ready 课时时以课时为单位重排（含复习/练习/测试）。
    {
        const domain::PlanConfig rolled = rollForwardForToday(effective);
        QList<domain::DailyTask> scheduledC;
        QList<domain::DailyTask> unscheduledC;
        QSet<QDate> overloadedC;
        domain::PlanGenerationResult curriculumResult;
        bool used = false;
        const domain::AppError curriculumErr =
            computeCurriculumTasks(rolled, completedLessonSet, &scheduledC, &unscheduledC,
                                   &overloadedC, &curriculumResult, &used);
        if (!curriculumErr.isOk())
            return curriculumErr;
        if (used)
        {
            domain::AppError cErr = m_repo.replaceIncompleteTasks(planId, scheduledC, &rolled);
            if (!cErr.isOk())
                return cErr;
            QList<domain::DailyTask> persisted;
            cErr = m_repo.listTasks(planId, &persisted);
            if (!cErr.isOk())
                return cErr;
            const int lessonTotal = curriculumResult.totalKnowledgePoints;
            if (out)
            {
                *out = domain::PlanGenerationResult();
                out->planId = planId;
                out->tasks = persisted;
                fillMetrics(rolled, keptCompleted, lessonTotal, scheduledC, unscheduledC,
                            overloadedC, out);
                out->usedCurriculum = true;
                out->algorithm = curriculumAlgorithm();
                fillTaskTypeCounts(scheduledC, out);
                out->rescheduledCount = movedFromPast;
            }
            const QString summary = QStringLiteral(
                "课程重排：新学 %1 / 练习 %2 / 测试 %3 / 复习 %4；未完成顺延 %5")
                .arg(countOfType(scheduledC, domain::TaskType::New))
                .arg(countOfType(scheduledC, domain::TaskType::Practice))
                .arg(countOfType(scheduledC, domain::TaskType::Quiz))
                .arg(countOfType(scheduledC, domain::TaskType::Review))
                .arg(movedFromPast);
            cErr = m_repo.recordRevision(planId, scheduledC.size(), removedIncomplete, movedFromPast,
                                         keptCompleted, keptLocked, summary,
                                         curriculumAlgorithm(), curriculumAlgorithmVersion());
            if (!cErr.isOk())
                return cErr;
            return domain::AppError::ok();
        }
    }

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

domain::AppError StudyPlanService::lessonTitleFor(qint64 lessonId, QString *outTitle) const
{
    if (!outTitle)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("outTitle pointer must not be null"));
    outTitle->clear();
    if (lessonId <= 0)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("lessonId must be positive"));
    infra::CurriculumRepository::LessonRow row;
    const domain::AppError err = m_curriculum.findLesson(lessonId, &row);
    if (!err.isOk())
        return err;
    *outTitle = row.title;
    return domain::AppError::ok();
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

domain::AppError StudyPlanService::generateSimplified(
    qint64 subjectId, int dailyMinutes, int days, domain::PlanGenerationResult *out)
{
    domain::PlanConfig cfg;
    cfg.subjectId = subjectId;
    cfg.startDate = QDate::currentDate();
    cfg.days = days;
    cfg.dailyMinutes = dailyMinutes;
    cfg.reviewRatio = 0.3;
    cfg.allowedWeekdays = {1, 2, 3, 4, 5, 6, 7}; // 简化参数：连续每天学习
    cfg.allowWeekend = true;
    return generate(cfg, out);
}

void StudyPlanService::fillTaskTypeCounts(const QList<domain::DailyTask> &tasks,
                                          domain::PlanGenerationResult *out)
{
    if (!out)
        return;
    out->newTaskCount = countOfType(tasks, domain::TaskType::New);
    out->practiceTaskCount = countOfType(tasks, domain::TaskType::Practice);
    out->quizTaskCount = countOfType(tasks, domain::TaskType::Quiz);
    out->reviewTaskCount = countOfType(tasks, domain::TaskType::Review);
    out->summaryTaskCount = countOfType(tasks, domain::TaskType::Summary);
}

domain::AppError StudyPlanService::computeCurriculumTasks(
    const domain::PlanConfig &config,
    const QSet<qint64> &completedLessonIds,
    QList<domain::DailyTask> *scheduled,
    QList<domain::DailyTask> *unscheduled,
    QSet<QDate> *overloaded,
    domain::PlanGenerationResult *out,
    bool *used)
{
    if (!scheduled || !unscheduled || !overloaded || !used)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                 QStringLiteral("output pointers must not be null"));
    scheduled->clear();
    unscheduled->clear();
    overloaded->clear();
    *used = false;

    // 唯一的课时来源：ready 课时，顺序 = 模块 order_index → 课时 order_index（DAG 拓扑序派生）。
    QList<infra::CurriculumRepository::LessonRow> lessons;
    const domain::AppError listErr = m_curriculum.listReadyLessons(config.subjectId, &lessons);
    if (!listErr.isOk())
        return listErr;
    if (lessons.isEmpty())
        return domain::AppError::ok(); // 无课程 → 调用方回落知识点路径

    *used = true;
    // 顺延只由重排入口传入已顺延的配置决定；首次生成尊重用户给定的起始日期。
    const domain::PlanConfig &cfg = config;
    const QList<QDate> dates = cfg.resolvedDates();
    if (dates.isEmpty())
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                 QStringLiteral("no valid study dates in config"));
    const int dayCount = dates.size();

    // 待学课时：跳过已完成课时。主知识点 id 用于任务的知识点回指。
    QHash<qint64, qint64> primaryKnowledge;
    QHash<qint64, qint64> lessonByKnowledge; // E12-R-F：到期复习知识点 → 可打开的课时
    QList<infra::CurriculumRepository::LessonRow> pendingLessons;
    for (const infra::CurriculumRepository::LessonRow &lesson : lessons)
    {
        QList<qint64> ids;
        (void)m_curriculum.listLessonKnowledgeIds(lesson.id, &ids);
        primaryKnowledge.insert(lesson.id, ids.isEmpty() ? 0 : ids.first());
        for (qint64 kid : ids)
            if (kid > 0 && !lessonByKnowledge.contains(kid))
                lessonByKnowledge.insert(kid, lesson.id);
        if (!completedLessonIds.contains(lesson.id))
            pendingLessons.append(lesson);
    }

    const int daily = qMax(1, cfg.dailyMinutes);
    // 复习/测试计入每日预算：reviewRatio=0 表示明确不排复习类任务。
    const int reviewBudget = cfg.reviewRatio > 0.0
                                 ? qMax(1, static_cast<int>(std::lround(daily * cfg.reviewRatio)))
                                 : 0;
    const int newBudget = qMax(1, daily - reviewBudget);

    QList<DueTask> dueQueue;
    int dueSeq = 0;
    QList<int> quizWindowMinutes;
    int pendingIdx = 0;
    QSet<qint64> scheduledReviewKnowledge; // E12-R-F：同一次排课里每个到期知识点只排一次

    for (int d = 0; d < dayCount; ++d)
    {
        const QDate &date = dates.at(d);
        int sortOrder = 0;
        int usedReview = 0;
        int usedNew = 0;

        // 0) E12-R-F：SM-2 到期复习（已确认知识点）优先占用复习预算——
        //    按真实 review_states 到期日排队，逾期项排在最前，不重复排同一天。
        if (reviewBudget > 0)
        {
            QList<domain::ReviewQueueItem> dueItems;
            if (m_reviews.dueQueue(cfg.subjectId, date, 50, &dueItems).isOk())
            {
                for (const domain::ReviewQueueItem &item : dueItems)
                {
                    if (item.knowledgeId <= 0
                        || scheduledReviewKnowledge.contains(item.knowledgeId))
                        continue;
                    const int est = qMax(5, item.estimatedMinutes / 3);
                    if (usedReview > 0 && usedReview + est > reviewBudget)
                        break;
                    domain::DailyTask t;
                    t.taskType = domain::TaskType::Review;
                    t.date = date;
                    t.lessonId = lessonByKnowledge.value(item.knowledgeId, 0);
                    t.knowledgeId = item.knowledgeId;
                    t.estimatedMinutes = est;
                    t.sortOrder = sortOrder++;
                    scheduled->append(t);
                    usedReview += est;
                    scheduledReviewKnowledge.insert(item.knowledgeId);
                }
            }
        }

        // 1) 先排到期的复习/练习/测试：按 dueDay、生成序确定性排序，装入 reviewBudget。
        std::sort(dueQueue.begin(), dueQueue.end(), [](const DueTask &a, const DueTask &b) {
            if (a.dueDay != b.dueDay)
                return a.dueDay < b.dueDay;
            return a.order < b.order;
        });
        for (int i = 0; i < dueQueue.size() && reviewBudget > 0;)
        {
            const DueTask &due = dueQueue.at(i);
            if (due.dueDay > d)
            {
                ++i;
                continue;
            }
            // E12-R-F：同一知识点的 SM-2 到期复习已排入时，不再重复排通用课时复习。
            if (due.type == domain::TaskType::Review && due.knowledgeId > 0
                && scheduledReviewKnowledge.contains(due.knowledgeId))
            {
                dueQueue.removeAt(i);
                continue;
            }
            if (usedReview == 0 || usedReview + due.minutes <= reviewBudget)
            {
                domain::DailyTask t;
                t.taskType = due.type;
                t.date = date;
                t.lessonId = due.lessonId;
                t.knowledgeId = due.knowledgeId;
                t.estimatedMinutes = due.minutes;
                t.sortOrder = sortOrder++;
                scheduled->append(t);
                usedReview += due.minutes;
                dueQueue.removeAt(i);
            }
            else
            {
                ++i;
            }
        }
        // 当天装不下的到期任务顺延到下一个学习日（过去没排上的同样顺延）。
        for (DueTask &due : dueQueue)
            if (due.dueDay <= d)
                due.dueDay = d + 1;

        // 2) 再排新课时：严格按课程顺序，不跳过前面的课时去塞后面的小课时。
        while (pendingIdx < pendingLessons.size())
        {
            const infra::CurriculumRepository::LessonRow &lesson = pendingLessons.at(pendingIdx);
            const int est = qMax(5, lesson.estimatedMinutes);
            if (usedNew > 0 && usedNew + est > newBudget)
                break;
            domain::DailyTask t;
            t.taskType = domain::TaskType::New;
            t.date = date;
            t.lessonId = lesson.id;
            t.knowledgeId = primaryKnowledge.value(lesson.id, 0);
            t.estimatedMinutes = est;
            t.sortOrder = sortOrder++;
            scheduled->append(t);
            usedNew += est;
            ++pendingIdx;

            // 首次复习：学后第 1 个学习日；练习：学后第 3 个学习日。
            if (d + 1 < dayCount)
                dueQueue.append({ d + 1, dueSeq++, domain::TaskType::Review, lesson.id,
                                  t.knowledgeId, qMax(5, est / 4) });
            if (d + 3 < dayCount)
                dueQueue.append({ d + 3, dueSeq++, domain::TaskType::Practice, lesson.id,
                                  t.knowledgeId, qMax(8, est / 2) });
            // 阶段测试：每学满 3 个课时，在下一个学习日安排 1 次 quiz。
            quizWindowMinutes.append(est);
            if (quizWindowMinutes.size() >= 3)
            {
                int sum = 0;
                for (int m : quizWindowMinutes)
                    sum += m;
                if (d + 1 < dayCount)
                    dueQueue.append({ d + 1, dueSeq++, domain::TaskType::Quiz, lesson.id,
                                      t.knowledgeId, qMax(10, sum / 4) });
                quizWindowMinutes.clear();
            }
        }

        if (usedReview + usedNew > daily)
            overloaded->insert(date);
    }

    // 剩余待学课时：超出计划容量，如实进入 unscheduled（不丢、不挤占已排日期）。
    for (; pendingIdx < pendingLessons.size(); ++pendingIdx)
    {
        const infra::CurriculumRepository::LessonRow &lesson = pendingLessons.at(pendingIdx);
        domain::DailyTask t;
        t.taskType = domain::TaskType::New;
        t.lessonId = lesson.id;
        t.knowledgeId = primaryKnowledge.value(lesson.id, 0);
        t.estimatedMinutes = qMax(5, lesson.estimatedMinutes);
        unscheduled->append(t);
    }

    if (out)
    {
        out->usedCurriculum = true;
        out->algorithm = curriculumAlgorithm();
        out->totalKnowledgePoints = lessons.size();
        fillTaskTypeCounts(*scheduled, out);
    }
    return domain::AppError::ok();
}

} // namespace application
} // namespace kf
