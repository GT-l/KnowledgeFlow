#include "LearningService.h"

#include <QDate>

namespace kf
{
namespace application
{

LearningService::LearningService(infra::Database &db)
    : m_planRepo(db), m_recordRepo(db)
{
}

domain::AppError LearningService::startTask(qint64 taskId, qint64 *outRecordId)
{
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
    QList<domain::StudyRecord> records;
    domain::AppError err = m_recordRepo.listByTask(taskId, &records);
    if (!err.isOk()) return err;

    // 删除未完成的 records
    for (const domain::StudyRecord &r : records)
    {
        if (r.completedAt.isEmpty())
        {
            m_recordRepo.abandonRecord(r.id); // 忽略单个失败，继续处理
        }
    }

    // 任务状态回退（从 in_progress → pending；如果已经是 completed 则不回退）
    return m_planRepo.updateTaskStatus(taskId, domain::TaskStatus::Pending);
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
