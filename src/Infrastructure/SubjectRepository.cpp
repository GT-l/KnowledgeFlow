#include "SubjectRepository.h"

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
/// null QString 绑定为 SQL NULL，会违反 NOT NULL 约束；统一归一为空串。
QString nz(const QString &s)
{
    return s.isNull() ? QStringLiteral("") : s;
}

AppError queryError(const QSqlQuery &q, const char *what)
{
    return AppError(ErrorCode::DatabaseError,
                    QStringLiteral("%1 failed: %2")
                        .arg(QString::fromUtf8(what), q.lastError().text()));
}

domain::Subject readSubject(const QSqlQuery &q)
{
    domain::Subject s;
    s.id = q.value(0).toLongLong();
    s.name = q.value(1).toString();
    s.keyword = q.value(2).toString();
    s.description = q.value(3).toString();
    bool ok = false;
    s.status = domain::subjectStatusFromString(q.value(4).toString(), &ok);
    s.createdAt = q.value(5).toString();
    s.updatedAt = q.value(6).toString();
    return s;
}
} // namespace

SubjectRepository::SubjectRepository(Database &db) : m_db(db)
{
}

AppError SubjectRepository::nameExists(const QString &name, qint64 excludeId, bool *out)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    if (excludeId > 0)
    {
        q.prepare(QStringLiteral(
            "SELECT 1 FROM subjects WHERE name = ? AND id <> ? LIMIT 1"));
        q.addBindValue(name);
        q.addBindValue(excludeId);
    }
    else
    {
        q.prepare(QStringLiteral("SELECT 1 FROM subjects WHERE name = ? LIMIT 1"));
        q.addBindValue(name);
    }
    if (!q.exec())
        return queryError(q, "subject nameExists");
    if (out) *out = q.next();
    return AppError::ok();
}

AppError SubjectRepository::create(const QString &name, const QString &keyword,
                                   const QString &description, qint64 *outId)
{
    if (name.trimmed().isEmpty())
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("empty subject name"));

    // 重名检查（A04 产品规则：重名拒绝创建）。唯一索引兜底并发/漏网情形。
    bool exists = false;
    const AppError dup = nameExists(name, 0, &exists);
    if (!dup.isOk())
        return dup;
    if (exists)
        return AppError(ErrorCode::AlreadyExists,
                        QStringLiteral("subject name already exists: %1").arg(name));

    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "INSERT INTO subjects (name, keyword, description, status, created_at, updated_at) "
        "VALUES (?, ?, ?, 'active', ?, ?)"));
    // 新建时 created_at / updated_at 必须是同一时刻：两次调用 nowIsoUtc()
    // 在快机器上可能相差 1ms，导致"重启后时间戳一致"的断言随机失败。
    const QString now = Database::nowIsoUtc();
    q.addBindValue(nz(name));
    q.addBindValue(nz(keyword));
    q.addBindValue(nz(description));
    q.addBindValue(now);
    q.addBindValue(now);
    if (!q.exec())
    {
        if (q.lastError().nativeErrorCode() == QLatin1String("19") ||
            q.lastError().nativeErrorCode() == QLatin1String("2067"))
            return AppError(ErrorCode::AlreadyExists,
                            QStringLiteral("subject name already exists: %1").arg(name));
        return queryError(q, "subject insert");
    }
    if (outId)
        *outId = q.lastInsertId().toLongLong();
    return AppError::ok();
}

AppError SubjectRepository::findById(qint64 id, domain::Subject *out)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "SELECT id, name, keyword, description, status, created_at, updated_at "
        "FROM subjects WHERE id = ?"));
    q.addBindValue(id);
    if (!q.exec())
        return queryError(q, "subject select");
    if (!q.next())
        return AppError(ErrorCode::NotFound, QStringLiteral("subject %1 not found").arg(id));
    *out = readSubject(q);
    return AppError::ok();
}

AppError SubjectRepository::listAll(QList<domain::Subject> *out)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    if (!q.exec(QStringLiteral(
            "SELECT id, name, keyword, description, status, created_at, updated_at "
            "FROM subjects ORDER BY updated_at DESC, id DESC")))
        return queryError(q, "subject list");
    out->clear();
    while (q.next())
        out->push_back(readSubject(q));
    return AppError::ok();
}

AppError SubjectRepository::update(const domain::Subject &subject)
{
    if (subject.id <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("subject id missing"));

    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "UPDATE subjects SET name = ?, keyword = ?, description = ?, status = ?, "
        "updated_at = ? WHERE id = ?"));
    q.addBindValue(nz(subject.name));
    q.addBindValue(nz(subject.keyword));
    q.addBindValue(nz(subject.description));
    q.addBindValue(domain::subjectStatusToString(subject.status));
    q.addBindValue(Database::nowIsoUtc());
    q.addBindValue(subject.id);
    if (!q.exec())
    {
        if (q.lastError().nativeErrorCode() == QLatin1String("19") ||
            q.lastError().nativeErrorCode() == QLatin1String("2067"))
            return AppError(ErrorCode::AlreadyExists,
                            QStringLiteral("subject name already exists: %1")
                                .arg(subject.name));
        return queryError(q, "subject update");
    }
    if (q.numRowsAffected() == 0)
        return AppError(ErrorCode::NotFound,
                        QStringLiteral("subject %1 not found").arg(subject.id));
    return AppError::ok();
}

AppError SubjectRepository::remove(qint64 id)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral("DELETE FROM subjects WHERE id = ?"));
    q.addBindValue(id);
    if (!q.exec())
        return queryError(q, "subject delete");
    if (q.numRowsAffected() == 0)
        return AppError(ErrorCode::NotFound, QStringLiteral("subject %1 not found").arg(id));
    return AppError::ok();
}


// FIX-05 F-37：删除影响统计的 SQL 从此只出现在仓储层（原在 SubjectService 手写）。
AppError SubjectRepository::deletionImpact(qint64 subjectId, int *resources, int *knowledge)
{
    if (resources)
        *resources = 0;
    if (knowledge)
        *knowledge = 0;
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for subjects"));
    }

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral("SELECT COUNT(*) FROM resources WHERE subject_id = ?")))
        return queryError(q, "prepare count subject resources");
    q.addBindValue(subjectId);
    if (!q.exec())
        return queryError(q, "count subject resources");
    if (!q.next())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("count subject resources returned no row"));
    if (resources)
        *resources = q.value(0).toInt();

    if (!q.prepare(QStringLiteral("SELECT COUNT(*) FROM knowledge_points WHERE subject_id = ?")))
        return queryError(q, "prepare count subject knowledge");
    q.addBindValue(subjectId);
    if (!q.exec())
        return queryError(q, "count subject knowledge");
    if (!q.next())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("count subject knowledge returned no row"));
    if (knowledge)
        *knowledge = q.value(0).toInt();
    return AppError::ok();
}

} // namespace infra
} // namespace kf
