#include "ResourceRepository.h"

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

#include "Database.h"

namespace kf
{
namespace infra
{

namespace
{
QString nz(const QString &s) { return s.isNull() ? QStringLiteral("") : s; }

AppError queryError(const QSqlQuery &q, const char *what)
{
    return AppError(ErrorCode::DatabaseError,
                    QStringLiteral("%1 failed: %2")
                        .arg(QString::fromUtf8(what), q.lastError().text()));
}

domain::Resource readResource(const QSqlQuery &q)
{
    domain::Resource r;
    r.id = q.value(0).toLongLong();
    r.subjectId = q.value(1).toLongLong();
    r.title = q.value(2).toString();
    r.url = q.value(3).toString();
    r.sourceName = q.value(4).toString();
    r.author = q.value(5).toString();
    r.publishedAt = q.value(6).toString();
    r.fetchedAt = q.value(7).toString();
    r.content = q.value(8).toString();
    r.contentHash = q.value(9).toString();
    r.language = q.value(10).toString();
    bool ok = false;
    r.status = domain::resourceStatusFromString(q.value(11).toString(), &ok);
    r.errorMessage = q.value(12).toString();
    r.createdAt = q.value(13).toString();
    r.updatedAt = q.value(14).toString();
    return r;
}

const char *kResourceColumns =
    "id, subject_id, title, url, source_name, author, published_at, fetched_at, "
    "content, content_hash, language, status, error_message, created_at, updated_at";
} // namespace

ResourceRepository::ResourceRepository(Database &db) : m_db(db)
{
}

AppError ResourceRepository::insert(const domain::Resource &r, qint64 *outId)
{
    if (r.subjectId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("resource subjectId missing"));
    if (r.url.trimmed().isEmpty())
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("resource url empty"));

    QSqlQuery q(m_db.connection());
    q.prepare(QStringLiteral(
        "INSERT INTO resources (subject_id, title, url, source_name, author, published_at, "
        "fetched_at, content, content_hash, language, status, error_message, "
        "created_at, updated_at) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?)"));
    q.addBindValue(r.subjectId);
    q.addBindValue(nz(r.title));
    q.addBindValue(nz(r.url));
    q.addBindValue(nz(r.sourceName));
    q.addBindValue(nz(r.author));
    q.addBindValue(nz(r.publishedAt));
    q.addBindValue(nz(r.fetchedAt));
    q.addBindValue(nz(r.content));
    q.addBindValue(nz(r.contentHash));
    q.addBindValue(nz(r.language));
    q.addBindValue(domain::resourceStatusToString(r.status));
    q.addBindValue(nz(r.errorMessage));
    q.addBindValue(Database::nowIsoUtc());
    q.addBindValue(Database::nowIsoUtc());
    if (!q.exec())
        return queryError(q, "resource insert");
    if (outId)
        *outId = q.lastInsertId().toLongLong();
    return AppError::ok();
}

AppError ResourceRepository::urlExists(qint64 subjectId, const QString &url, bool *out)
{
    QSqlQuery q(m_db.connection());
    q.prepare(QStringLiteral(
        "SELECT 1 FROM resources WHERE subject_id = ? AND url = ? LIMIT 1"));
    q.addBindValue(subjectId);
    q.addBindValue(url);
    if (!q.exec())
        return queryError(q, "resource urlExists");
    *out = q.next();
    return AppError::ok();
}

AppError ResourceRepository::findById(qint64 id, domain::Resource *out)
{
    QSqlQuery q(m_db.connection());
    q.prepare(QStringLiteral("SELECT %1 FROM resources WHERE id = ?").arg(kResourceColumns));
    q.addBindValue(id);
    if (!q.exec())
        return queryError(q, "resource select");
    if (!q.next())
        return AppError(ErrorCode::NotFound, QStringLiteral("resource %1 not found").arg(id));
    *out = readResource(q);
    return AppError::ok();
}

AppError ResourceRepository::listBySubject(qint64 subjectId, QList<domain::Resource> *out)
{
    QSqlQuery q(m_db.connection());
    q.prepare(QStringLiteral(
        "SELECT %1 FROM resources WHERE subject_id = ? ORDER BY id DESC").arg(kResourceColumns));
    q.addBindValue(subjectId);
    if (!q.exec())
        return queryError(q, "resource list");
    out->clear();
    while (q.next())
        out->push_back(readResource(q));
    return AppError::ok();
}

AppError ResourceRepository::countByStatus(qint64 subjectId, domain::ResourceStatus status,
                                           int *out)
{
    QSqlQuery q(m_db.connection());
    q.prepare(QStringLiteral(
        "SELECT count(*) FROM resources WHERE subject_id = ? AND status = ?"));
    q.addBindValue(subjectId);
    q.addBindValue(domain::resourceStatusToString(status));
    if (!q.exec() || !q.next())
        return queryError(q, "resource count");
    *out = q.value(0).toInt();
    return AppError::ok();
}

} // namespace infra
} // namespace kf
