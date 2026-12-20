#include "Infrastructure/GenerationTaskRepository.h"

#include <QSqlError>
#include <QSqlQuery>

namespace kf
{
namespace infra
{

using domain::AppError;
using domain::ErrorCode;

namespace
{

AppError dbError(const QSqlQuery &q, const QString &what)
{
    return AppError(ErrorCode::DatabaseError,
                    QStringLiteral("%1 failed: %2").arg(what, q.lastError().text()));
}

GenerationTaskRepository::TaskRow readRow(const QSqlQuery &q)
{
    GenerationTaskRepository::TaskRow row;
    row.id = q.value(0).toLongLong();
    row.subjectId = q.value(1).toLongLong();
    row.stage = q.value(2).toString();
    row.status = domain::generationStatusFrom(q.value(3).toString());
    row.progressPct = q.value(4).toInt();
    row.retryCount = q.value(5).toInt();
    row.maxRetries = q.value(6).toInt();
    row.errorMessage = q.value(7).toString();
    row.payloadJson = q.value(8).toString();
    row.createdAt = q.value(9).toString();
    row.updatedAt = q.value(10).toString();
    row.finishedAt = q.value(11).toString();
    return row;
}

const char *const kSelectColumns =
    "id, subject_id, stage, status, progress_pct, retry_count, max_retries, "
    "error_message, payload_json, created_at, updated_at, finished_at";

} // namespace

GenerationTaskRepository::GenerationTaskRepository(Database &db) : m_db(db)
{
}

AppError GenerationTaskRepository::enqueue(qint64 subjectId, const QString &stage,
                                           const QString &payloadJson, qint64 *outId)
{
    if (subjectId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("subjectId 非法"));
    const QString now = Database::nowIsoUtc();
    QSqlQuery q(m_db.acquireForCurrentThread());
    // 幂等：存在则重置为 pending（保留 retryCount 与 maxRetries），不新建行。
    if (!q.prepare(QStringLiteral("UPDATE content_generation_tasks SET status='pending', "
                                  "progress_pct=0, error_message='', payload_json=?, "
                                  "updated_at=?, finished_at='' WHERE subject_id=? AND stage=?")))
        return dbError(q, QStringLiteral("enqueue prepare update"));
    q.addBindValue(payloadJson.isNull() ? QStringLiteral("{}") : payloadJson);
    q.addBindValue(now);
    q.addBindValue(subjectId);
    q.addBindValue(stage);
    if (!q.exec())
        return dbError(q, QStringLiteral("enqueue update"));
    if (q.numRowsAffected() > 0)
    {
        if (!q.prepare(QStringLiteral("SELECT id FROM content_generation_tasks "
                                      "WHERE subject_id=? AND stage=?")))
            return dbError(q, QStringLiteral("enqueue prepare select id"));
        q.addBindValue(subjectId);
        q.addBindValue(stage);
        if (!q.exec() || !q.next())
            return dbError(q, QStringLiteral("enqueue select id"));
        if (outId)
            *outId = q.value(0).toLongLong();
        return AppError::ok();
    }

    if (!q.prepare(QStringLiteral("INSERT INTO content_generation_tasks "
                                  "(subject_id, stage, status, progress_pct, retry_count, "
                                  "max_retries, error_message, payload_json, created_at, "
                                  "updated_at, finished_at) "
                                  "VALUES (?, ?, 'pending', 0, 0, 2, '', ?, ?, ?, '')")))
        return dbError(q, QStringLiteral("enqueue prepare insert"));
    q.addBindValue(subjectId);
    q.addBindValue(stage);
    q.addBindValue(payloadJson.isNull() ? QStringLiteral("{}") : payloadJson);
    q.addBindValue(now);
    q.addBindValue(now);
    if (!q.exec())
        return dbError(q, QStringLiteral("enqueue insert"));
    if (outId)
        *outId = q.lastInsertId().toLongLong();
    return AppError::ok();
}

AppError GenerationTaskRepository::updateState(qint64 taskId, domain::GenerationStatus status,
                                               int progressPct, const QString &errorMessage,
                                               const QString &payloadJson)
{
    const QString now = Database::nowIsoUtc();
    // finished_at 为 NOT NULL DEFAULT ''：必须绑定空串而非 null QVariant，否则约束失败。
    const QString finished = (status == domain::GenerationStatus::Completed
                              || status == domain::GenerationStatus::Failed)
                                 ? now : QStringLiteral("");
    QSqlQuery q(m_db.acquireForCurrentThread());
    if (!q.prepare(QStringLiteral("UPDATE content_generation_tasks SET status=?, "
                                  "progress_pct=?, error_message=?, payload_json=?, "
                                  "updated_at=?, finished_at=? WHERE id=?")))
        return dbError(q, QStringLiteral("updateState prepare"));
    q.addBindValue(toString(status));
    q.addBindValue(qBound(0, progressPct, 100));
    // error_message/payload_json 为 NOT NULL：null QString 会绑定成 SQL NULL 触发约束失败。
    q.addBindValue(errorMessage.isNull() ? QStringLiteral("") : errorMessage);
    q.addBindValue(payloadJson.isNull() ? QStringLiteral("{}") : payloadJson);
    q.addBindValue(now);
    q.addBindValue(finished);
    q.addBindValue(taskId);
    if (!q.exec())
        return dbError(q, QStringLiteral("updateState exec"));
    return AppError::ok();
}

AppError GenerationTaskRepository::markFailed(qint64 taskId, const QString &errorMessage,
                                              const QString &payloadJson)
{
    TaskRow row;
    QSqlQuery q(m_db.acquireForCurrentThread());
    if (!q.prepare(QStringLiteral("SELECT retry_count, max_retries FROM "
                                  "content_generation_tasks WHERE id=?")))
        return dbError(q, QStringLiteral("markFailed prepare select"));
    q.addBindValue(taskId);
    if (!q.exec() || !q.next())
        return dbError(q, QStringLiteral("markFailed select"));
    const int retry = q.value(0).toInt() + 1; // 本次失败计一次重试
    const int maxRetry = q.value(1).toInt();
    const domain::GenerationStatus status = retry < maxRetry
        ? domain::GenerationStatus::NeedsRetry
        : domain::GenerationStatus::Failed;

    const QString now = Database::nowIsoUtc();
    QSqlQuery upd(m_db.acquireForCurrentThread());
    if (!upd.prepare(QStringLiteral("UPDATE content_generation_tasks SET status=?, "
                                    "progress_pct=0, retry_count=?, error_message=?, "
                                    "payload_json=?, updated_at=?, finished_at=? WHERE id=?")))
        return dbError(upd, QStringLiteral("markFailed prepare"));
    upd.addBindValue(domain::toString(status));
    upd.addBindValue(retry);
    upd.addBindValue(errorMessage.isNull() ? QStringLiteral("") : errorMessage);
    upd.addBindValue(payloadJson.isNull() ? QStringLiteral("{}") : payloadJson);
    upd.addBindValue(now);
    upd.addBindValue(status == domain::GenerationStatus::Failed ? now : QStringLiteral(""));
    upd.addBindValue(taskId);
    if (!upd.exec())
        return dbError(upd, QStringLiteral("markFailed exec"));
    return AppError::ok();
}

AppError GenerationTaskRepository::find(qint64 subjectId, const QString &stage,
                                        TaskRow *out) const
{
    if (!out)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("out 为空"));
    QSqlQuery q(m_db.acquireForCurrentThread());
    if (!q.prepare(QStringLiteral("SELECT ") + QString::fromLatin1(kSelectColumns) +
                   QStringLiteral(" FROM content_generation_tasks "
                                  "WHERE subject_id=? AND stage=?")))
        return dbError(q, QStringLiteral("find prepare"));
    q.addBindValue(subjectId);
    q.addBindValue(stage);
    if (!q.exec())
        return dbError(q, QStringLiteral("find exec"));
    if (!q.next())
        return AppError(ErrorCode::NotFound, QStringLiteral("编排任务不存在"));
    *out = readRow(q);
    return AppError::ok();
}

AppError GenerationTaskRepository::listByStatus(domain::GenerationStatus status,
                                                QList<TaskRow> *out) const
{
    if (!out)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("out 为空"));
    out->clear();
    QSqlQuery q(m_db.acquireForCurrentThread());
    if (!q.prepare(QStringLiteral("SELECT ") + QString::fromLatin1(kSelectColumns) +
                   QStringLiteral(" FROM content_generation_tasks WHERE status=? "
                                  "ORDER BY id")))
        return dbError(q, QStringLiteral("listByStatus prepare"));
    q.addBindValue(toString(status));
    if (!q.exec())
        return dbError(q, QStringLiteral("listByStatus exec"));
    while (q.next())
        out->append(readRow(q));
    return AppError::ok();
}

AppError GenerationTaskRepository::listBySubject(qint64 subjectId,
                                                 QList<TaskRow> *out) const
{
    if (!out)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("out 为空"));
    out->clear();
    QSqlQuery q(m_db.acquireForCurrentThread());
    if (!q.prepare(QStringLiteral("SELECT ") + QString::fromLatin1(kSelectColumns) +
                   QStringLiteral(" FROM content_generation_tasks WHERE subject_id=? "
                                  "ORDER BY id")))
        return dbError(q, QStringLiteral("listBySubject prepare"));
    q.addBindValue(subjectId);
    if (!q.exec())
        return dbError(q, QStringLiteral("listBySubject exec"));
    while (q.next())
        out->append(readRow(q));
    return AppError::ok();
}

AppError GenerationTaskRepository::hasActive(qint64 subjectId, bool *out) const
{
    if (!out)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("out 为空"));
    *out = false;
    QSqlQuery q(m_db.acquireForCurrentThread());
    if (!q.prepare(QStringLiteral("SELECT COUNT(*) FROM content_generation_tasks "
                                  "WHERE subject_id=? AND status IN "
                                  "('pending','generating','needs_retry')")))
        return dbError(q, QStringLiteral("hasActive prepare"));
    q.addBindValue(subjectId);
    if (!q.exec() || !q.next())
        return dbError(q, QStringLiteral("hasActive exec"));
    *out = q.value(0).toInt() > 0;
    return AppError::ok();
}

} // namespace infra
} // namespace kf
