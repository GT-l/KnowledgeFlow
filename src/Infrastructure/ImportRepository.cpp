#include "Infrastructure/ImportRepository.h"

#include <QSqlError>
#include <QSqlQuery>

namespace kf
{
namespace infra
{

namespace
{

const char *const kColumns =
    "id, subject_id, file_path, file_name, file_type, state, error_code, error_message, "
    "resource_id, duplicate, attempts, bytes, created_at, updated_at";

domain::ImportJob readRow(const QSqlQuery &q)
{
    domain::ImportJob job;
    job.id = q.value(0).toLongLong();
    job.subjectId = q.value(1).toLongLong();
    job.filePath = q.value(2).toString();
    job.fileName = q.value(3).toString();
    job.fileType = domain::importFileTypeFromString(q.value(4).toString());
    job.state = domain::importStateFromString(q.value(5).toString());
    job.errorCode = domain::importErrorFromString(q.value(6).toString());
    job.errorMessage = q.value(7).toString();
    job.resourceId = q.value(8).toLongLong();
    job.duplicate = q.value(9).toInt() != 0;
    job.attempts = q.value(10).toInt();
    job.bytes = q.value(11).toLongLong();
    job.createdAt = q.value(12).toString();
    job.updatedAt = q.value(13).toString();
    return job;
}

AppError sqlFailure(const QSqlQuery &q, const char *what)
{
    return AppError(ErrorCode::DatabaseError,
                    QStringLiteral("%1 failed: %2").arg(QLatin1String(what),
                                                         q.lastError().text()));
}

} // namespace

ImportRepository::ImportRepository(Database &db)
    : m_db(db)
{
}

AppError ImportRepository::insert(const domain::ImportJob &job, qint64 *outId)
{
    if (job.subjectId <= 0 || job.filePath.isEmpty())
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("import insert: subject and path required"));

    const QString now = Database::nowIsoUtc();
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "INSERT INTO import_jobs (subject_id, file_path, file_name, file_type, state, "
        "error_code, error_message, resource_id, duplicate, attempts, bytes, created_at, "
        "updated_at) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?)"));
    q.addBindValue(job.subjectId);
    q.addBindValue(job.filePath);
    q.addBindValue(job.fileName);
    q.addBindValue(domain::importFileTypeToString(job.fileType));
    q.addBindValue(domain::importStateToString(job.state));
    q.addBindValue(domain::importErrorToString(job.errorCode));
    q.addBindValue(job.errorMessage.isNull() ? QStringLiteral("") : job.errorMessage);
    q.addBindValue(job.resourceId > 0 ? QVariant(job.resourceId) : QVariant());
    q.addBindValue(job.duplicate ? 1 : 0);
    q.addBindValue(job.attempts);
    q.addBindValue(job.bytes);
    q.addBindValue(job.createdAt.isEmpty() ? now : job.createdAt);
    q.addBindValue(now);
    if (!q.exec())
        return sqlFailure(q, "insert import job");
    if (outId)
        *outId = q.lastInsertId().toLongLong();
    return AppError::ok();
}

AppError ImportRepository::find(qint64 id, domain::ImportJob *out)
{
    if (!out)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("import find: out is null"));
    *out = domain::ImportJob();
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral("SELECT %1 FROM import_jobs WHERE id = ?")
                  .arg(QString::fromUtf8(kColumns)));
    q.addBindValue(id);
    if (!q.exec())
        return sqlFailure(q, "find import job");
    if (!q.next())
        return AppError(ErrorCode::NotFound, QStringLiteral("import job %1 not found").arg(id));
    *out = readRow(q);
    return AppError::ok();
}

AppError ImportRepository::listBySubject(qint64 subjectId, QList<domain::ImportJob> *out)
{
    if (!out)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("import list: out is null"));
    out->clear();
    if (subjectId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("import list: invalid subject"));

    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral("SELECT %1 FROM import_jobs WHERE subject_id = ? "
                             "ORDER BY id DESC")
                  .arg(QString::fromUtf8(kColumns)));
    q.addBindValue(subjectId);
    if (!q.exec())
        return sqlFailure(q, "list import jobs");
    while (q.next())
        out->append(readRow(q));
    return AppError::ok();
}

AppError ImportRepository::update(const domain::ImportJob &job)
{
    if (job.id <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("import update: invalid id"));

    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "UPDATE import_jobs SET file_type = ?, state = ?, error_code = ?, error_message = ?, "
        "resource_id = ?, duplicate = ?, attempts = ?, bytes = ?, updated_at = ? WHERE id = ?"));
    q.addBindValue(domain::importFileTypeToString(job.fileType));
    q.addBindValue(domain::importStateToString(job.state));
    q.addBindValue(domain::importErrorToString(job.errorCode));
    q.addBindValue(job.errorMessage.isNull() ? QStringLiteral("") : job.errorMessage);
    q.addBindValue(job.resourceId > 0 ? QVariant(job.resourceId) : QVariant());
    q.addBindValue(job.duplicate ? 1 : 0);
    q.addBindValue(job.attempts);
    q.addBindValue(job.bytes);
    q.addBindValue(Database::nowIsoUtc());
    q.addBindValue(job.id);
    if (!q.exec())
        return sqlFailure(q, "update import job");
    if (q.numRowsAffected() == 0)
        return AppError(ErrorCode::NotFound, QStringLiteral("import job %1 not found").arg(job.id));
    return AppError::ok();
}

AppError ImportRepository::countBySubject(qint64 subjectId, int *out)
{
    if (!out)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("import count: out is null"));
    *out = 0;
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral("SELECT COUNT(*) FROM import_jobs WHERE subject_id = ?"));
    q.addBindValue(subjectId);
    if (!q.exec())
        return sqlFailure(q, "count import jobs");
    if (q.next())
        *out = q.value(0).toInt();
    return AppError::ok();
}

} // namespace infra
} // namespace kf
