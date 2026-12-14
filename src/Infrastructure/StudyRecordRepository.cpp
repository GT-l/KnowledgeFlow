#include "StudyRecordRepository.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace kf
{
namespace infra
{

StudyRecordRepository::StudyRecordRepository(Database &db) : m_db(db)
{
}

AppError StudyRecordRepository::hydrate(const QSqlQuery &q, domain::StudyRecord *out)
{
    if (!out) return AppError::ok();
    out->id = q.value(0).toLongLong();
    out->knowledgeId = q.value(1).toLongLong();
    out->taskId = q.value(2).toLongLong();
    out->startedAt = q.value(3).toString();
    out->completedAt = q.value(4).toString();
    out->durationSeconds = q.value(5).toInt();
    out->result = q.value(6).toString();
    return AppError::ok();
}

AppError StudyRecordRepository::startRecord(qint64 knowledgeId, qint64 taskId,
                                             qint64 *outId)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(R"(INSERT INTO study_records
        (knowledge_id, task_id, started_at, completed_at, duration_seconds, result)
        VALUES (?, ?, ?, NULL, 0, ''))");
    q.addBindValue(knowledgeId ? QVariant(knowledgeId) : QVariant());
    q.addBindValue(taskId ? QVariant(taskId) : QVariant());
    q.addBindValue(Database::nowIsoUtc());

    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("insert study_record failed: %1")
                            .arg(q.lastError().text()));
    }
    if (outId) *outId = q.lastInsertId().toLongLong();
    return AppError::ok();
}

AppError StudyRecordRepository::completeRecord(qint64 recordId, int durationSeconds,
                                                 const QString &result)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(R"(UPDATE study_records
        SET completed_at = ?, duration_seconds = ?, result = ?
        WHERE id = ? AND completed_at IS NULL)");
    q.addBindValue(Database::nowIsoUtc());
    q.addBindValue(qMax(0, durationSeconds));
    q.addBindValue(result.isEmpty() ? QStringLiteral("") : result);
    q.addBindValue(recordId);

    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("complete study_record failed: %1")
                            .arg(q.lastError().text()));
    }
    if (q.numRowsAffected() == 0)
    {
        return AppError(ErrorCode::NotFound,
                        QStringLiteral("study_record %1 not found or already completed")
                            .arg(recordId));
    }
    return AppError::ok();
}

AppError StudyRecordRepository::abandonRecord(qint64 recordId)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(R"(DELETE FROM study_records WHERE id = ? AND completed_at IS NULL)");
    q.addBindValue(recordId);

    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("abandon study_record failed: %1")
                            .arg(q.lastError().text()));
    }
    return AppError::ok();
}

AppError StudyRecordRepository::listByTask(qint64 taskId, QList<domain::StudyRecord> *out)
{
    if (out) out->clear();
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(R"(SELECT id, knowledge_id, task_id, started_at, completed_at,
                        duration_seconds, result
                 FROM study_records
                 WHERE task_id = ?
                 ORDER BY started_at DESC)");
    q.addBindValue(taskId);
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("list study_records by task failed: %1")
                            .arg(q.lastError().text()));
    }
    if (out)
    {
        while (q.next())
        {
            out->append(domain::StudyRecord());
            hydrate(q, &out->last());
        }
    }
    return AppError::ok();
}

AppError StudyRecordRepository::listByKnowledge(qint64 knowledgeId,
                                                  QList<domain::StudyRecord> *out)
{
    if (out) out->clear();
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(R"(SELECT id, knowledge_id, task_id, started_at, completed_at,
                        duration_seconds, result
                 FROM study_records
                 WHERE knowledge_id = ?
                 ORDER BY started_at DESC)");
    q.addBindValue(knowledgeId);
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("list study_records by knowledge failed: %1")
                            .arg(q.lastError().text()));
    }
    if (out)
    {
        while (q.next())
        {
            out->append(domain::StudyRecord());
            hydrate(q, &out->last());
        }
    }
    return AppError::ok();
}

AppError StudyRecordRepository::listByPlan(qint64 planId, QList<domain::StudyRecord> *out)
{
    if (out) out->clear();
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(R"(SELECT sr.id, sr.knowledge_id, sr.task_id, sr.started_at,
                        sr.completed_at, sr.duration_seconds, sr.result
                 FROM study_records sr
                 JOIN daily_tasks dt ON sr.task_id = dt.id
                 WHERE dt.plan_id = ?
                 ORDER BY sr.started_at DESC)");
    q.addBindValue(planId);
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("list study_records by plan failed: %1")
                            .arg(q.lastError().text()));
    }
    if (out)
    {
        while (q.next())
        {
            out->append(domain::StudyRecord());
            hydrate(q, &out->last());
        }
    }
    return AppError::ok();
}

AppError StudyRecordRepository::summary(qint64 subjectId, domain::LearningSummary *out)
{
    if (out) *out = domain::LearningSummary();
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(R"(SELECT COUNT(*),
                        COUNT(completed_at),
                        COALESCE(SUM(duration_seconds), 0)
                 FROM study_records sr
                 JOIN knowledge_points kp ON sr.knowledge_id = kp.id
                 WHERE kp.subject_id = ?)");
    q.addBindValue(subjectId);
    // FIX-04 F-22：exec 失败与无行分开。
    if (!q.exec())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("summary study_records failed: %1")
                            .arg(q.lastError().text()));
    if (!q.next())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("summary study_records failed: no row returned"));
    if (out)
    {
        out->totalRecords = q.value(0).toInt();
        out->completedRecords = q.value(1).toInt();
        out->totalDurationSeconds = q.value(2).toLongLong();
        if (out->completedRecords > 0)
            out->avgDurationSeconds = static_cast<double>(out->totalDurationSeconds)
                                          / out->completedRecords;
    }
    return AppError::ok();
}


// FIX-05 F-37：学习时长统计下沉到仓储。
AppError StudyRecordRepository::totalCompletedSeconds(qint64 subjectId, qint64 *out)
{
    if (out)
        *out = 0;
    QSqlQuery q(m_db.acquireForCurrentThread());
    if (!q.prepare(R"(SELECT COALESCE(SUM(sr.duration_seconds), 0)
                     FROM study_records sr
                     JOIN knowledge_points kp ON sr.knowledge_id = kp.id
                     WHERE kp.subject_id = ? AND sr.completed_at IS NOT NULL)"))
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("prepare total study seconds failed: %1")
                            .arg(q.lastError().text()));
    }
    q.addBindValue(subjectId);
    if (!q.exec())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("total study seconds failed: %1").arg(q.lastError().text()));
    if (q.next() && out)
        *out = q.value(0).toLongLong();
    return AppError::ok();
}

} // namespace infra
} // namespace kf
