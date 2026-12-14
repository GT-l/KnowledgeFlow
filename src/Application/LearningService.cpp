#include "LearningService.h"
#include "Application/SubjectGuard.h"

#include <QDate>
#include <QSqlDatabase>

namespace kf
{
namespace application
{

LearningService::LearningService(infra::Database &db)
    : m_db(db), m_planRepo(db), m_recordRepo(db)
{
}

domain::AppError LearningService::startTask(qint64 taskId, qint64 *outRecordId)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableTask(m_db, taskId);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    // 1. 取任务（存在性检查）
    domain::DailyTask task;
    domain::AppError err = m_planRepo.findTask(taskId, &task);
    if (!err.isOk()) return err;

    // 2. 如果已经是 completed，拒绝再次 start
    if (task.status == domain::TaskStatus::Completed)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("task already completed"));
    }

    // 3. 检查是否已有未完成 record（避免重复 start）
    QList<domain::StudyRecord> existing;
    err = m_recordRepo.listByTask(taskId, &existing);
    if (!err.isOk()) return err;
    for (const domain::StudyRecord &r : existing)
    {
        if (r.completedAt.isEmpty())
        {
            return domain::AppError(domain::ErrorCode::InvalidArgument,
                                    QStringLiteral("task already in progress"));
        }
    }

    // 4. 创建 study_record
    qint64 rid = 0;
    err = m_recordRepo.startRecord(task.knowledgeId, taskId, &rid);
    if (!err.isOk()) return err;
    if (outRecordId) *outRecordId = rid;

    // 5. 任务状态 → in_progress
    return m_planRepo.updateTaskStatus(taskId, domain::TaskStatus::InProgress);
}

domain::AppError LearningService::completeTask(qint64 taskId, int durationSeconds,
                                                const QString &note)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableTask(m_db, taskId);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    // 取任务关联的未完成 record
    QList<domain::StudyRecord> records;
    domain::AppError err = m_recordRepo.listByTask(taskId, &records);
    if (!err.isOk()) return err;

    // 找到未完成的（completedAt 为空）
    qint64 pendingRecordId = 0;
    for (const domain::StudyRecord &r : records)
    {
        if (r.completedAt.isEmpty())
        {
            pendingRecordId = r.id;
            break;
        }
    }

    if (pendingRecordId == 0)
    {
        // 没有在进行中的 record — 直接创建完成记录（允许补录）
        domain::DailyTask task;
        domain::AppError findErr = m_planRepo.findTask(taskId, &task);
        if (!findErr.isOk()) return findErr;

        qint64 rid = 0;
        err = m_recordRepo.startRecord(task.knowledgeId, taskId, &rid);
        if (!err.isOk()) return err;
        pendingRecordId = rid;
    }

    // 完成记录
    err = m_recordRepo.completeRecord(pendingRecordId, durationSeconds, note);
    if (!err.isOk()) return err;

    // 更新任务状态为 completed
    return m_planRepo.updateTaskStatus(taskId, domain::TaskStatus::Completed);
}

domain::AppError LearningService::abandonTask(qint64 taskId)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableTask(m_db, taskId);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    // 1. 先读取任务状态：已完成的任务不得回退，也不得删除学习记录。
    domain::DailyTask task;
    domain::AppError err = m_planRepo.findTask(taskId, &task);
    if (!err.isOk()) return err;

    if (task.status == domain::TaskStatus::Completed)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("completed task cannot be abandoned"));
    }
    if (task.status == domain::TaskStatus::Skipped)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("skipped task cannot be abandoned"));
    }

    // 2. 状态变更与记录删除必须在**同一事务**（同一连接）内完成：
    //    任一步失败即整体回滚，不允许出现「记录删了但状态没改」的中间态。
    //    FIX-03 F-15 联动：PlanRepository / StudyRecordRepository 已改用线程私有连接，
    //    事务必须开在同一 acquireForCurrentThread() 连接上，否则事务覆盖不到仓储语句，
    //    F-03 的「同事务」保证会被静默破坏。BEGIN 失败原因入错误链（F-11）。
    const QSqlDatabase txDb = m_db.acquireForCurrentThread();
    infra::DbTransaction tx(txDb);
    if (!tx.isActive())
    {
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("cannot begin transaction for abandon task: %1")
                                    .arg(tx.errorText()));
    }

    QList<domain::StudyRecord> records;
    err = m_recordRepo.listByTask(taskId, &records);
    if (!err.isOk()) return err;

    // 删除未完成的 records；删除失败必须向上返回（不得吞掉错误码）。
    for (const domain::StudyRecord &r : records)
    {
        if (r.completedAt.isEmpty())
        {
            err = m_recordRepo.abandonRecord(r.id);
            if (!err.isOk()) return err;
        }
    }

    // 3. 只有 in_progress → pending；pending 本身就是幂等无操作。
    if (task.status == domain::TaskStatus::InProgress)
    {
        err = m_planRepo.updateTaskStatus(taskId, domain::TaskStatus::Pending);
        if (!err.isOk()) return err;
    }

    if (!tx.commit())
    {
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("abandon task commit failed"));
    }
    return domain::AppError::ok();
}

domain::AppError LearningService::todayTasks(qint64 planId,
                                              QList<domain::DailyTask> *out)
{
    return m_planRepo.listTasksByDate(planId, QDate::currentDate(), out);
}

domain::AppError LearningService::recordsByTask(qint64 taskId,
                                                 QList<domain::StudyRecord> *out)
{
    return m_recordRepo.listByTask(taskId, out);
}

domain::AppError LearningService::recordsByPlan(qint64 planId,
                                                 QList<domain::StudyRecord> *out)
{
    return m_recordRepo.listByPlan(planId, out);
}

domain::AppError LearningService::summary(qint64 subjectId,
                                           domain::LearningSummary *out)
{
    return m_recordRepo.summary(subjectId, out);
}

} // namespace application
} // namespace kf
