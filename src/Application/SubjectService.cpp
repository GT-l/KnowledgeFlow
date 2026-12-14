#include "SubjectService.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

#include "Infrastructure/Database.h"

namespace kf
{
namespace application
{

using domain::AppError;
using domain::ErrorCode;

namespace
{
constexpr int kMaxNameLength = 60;
constexpr int kMaxDescriptionLength = 500;
} // namespace

SubjectService::SubjectService(infra::Database &db)
    : m_repo(db), m_db(db)
{
}

AppError SubjectService::validate(const QString &name, qint64 excludeId)
{
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty())
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("主题名称不能为空"));
    if (trimmed.length() > kMaxNameLength)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("主题名称过长（最多 %1 个字符）").arg(kMaxNameLength));

    bool exists = false;
    const AppError dup = m_repo.nameExists(trimmed, excludeId, &exists);
    if (!dup.isOk())
        return dup;
    if (exists)
        return AppError(ErrorCode::AlreadyExists,
                        QStringLiteral("已存在同名主题：%1").arg(trimmed));
    return AppError::ok();
}

AppError SubjectService::create(const QString &name, const QString &keyword,
                                const QString &description, qint64 *outId)
{
    if (description.length() > kMaxDescriptionLength)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("描述过长（最多 %1 个字符）").arg(kMaxDescriptionLength));

    const AppError v = validate(name, 0);
    if (!v.isOk())
        return v;
    return m_repo.create(name.trimmed(), keyword.trimmed(), description, outId);
}

AppError SubjectService::edit(qint64 id, const QString &name, const QString &keyword,
                              const QString &description)
{
    domain::Subject s;
    const AppError load = m_repo.findById(id, &s);
    if (!load.isOk())
        return load;

    const AppError v = validate(name, id);
    if (!v.isOk())
        return v;

    s.name = name.trimmed();
    s.keyword = keyword.trimmed();
    s.description = description;
    return m_repo.update(s);
}

AppError SubjectService::pause(qint64 id)
{
    domain::Subject s;
    const AppError load = m_repo.findById(id, &s);
    if (!load.isOk())
        return load;
    s.status = domain::SubjectStatus::Paused;
    return m_repo.update(s);
}

AppError SubjectService::archive(qint64 id)
{
    domain::Subject s;
    const AppError load = m_repo.findById(id, &s);
    if (!load.isOk())
        return load;
    s.status = domain::SubjectStatus::Archived;
    return m_repo.update(s);
}

AppError SubjectService::resume(qint64 id)
{
    domain::Subject s;
    const AppError load = m_repo.findById(id, &s);
    if (!load.isOk())
        return load;
    s.status = domain::SubjectStatus::Active;
    return m_repo.update(s);
}

AppError SubjectService::remove(qint64 id)
{
    return m_repo.remove(id);
}

AppError SubjectService::list(QList<domain::Subject> *out)
{
    return m_repo.listAll(out);
}

AppError SubjectService::list(int *count, QList<domain::Subject> *out)
{
    const AppError err = m_repo.listAll(out);
    if (err.isOk() && count)
        *count = out->size();
    return err;
}

AppError SubjectService::findById(qint64 id, domain::Subject *out)
{
    return m_repo.findById(id, out);
}

AppError SubjectService::deletionImpact(qint64 id, int *resourceCount, int *knowledgeCount)
{
    *resourceCount = 0;
    *knowledgeCount = 0;

    QSqlQuery q(m_db.connection());
    q.prepare(QStringLiteral("SELECT count(*) FROM resources WHERE subject_id = ?"));
    q.addBindValue(id);
    // FIX-04 F-22：exec 失败与无行分开（虽然都归 DatabaseError，但原因不同）。
    if (!q.exec())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("统计资料数失败: %1").arg(q.lastError().text()));
    if (!q.next())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("统计资料数失败：查询未返回行"));
    *resourceCount = q.value(0).toInt();

    q.prepare(QStringLiteral("SELECT count(*) FROM knowledge_points WHERE subject_id = ?"));
    q.addBindValue(id);
    if (!q.exec())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("统计知识点数失败: %1").arg(q.lastError().text()));
    if (!q.next())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("统计知识点数失败：查询未返回行"));
    *knowledgeCount = q.value(0).toInt();
    return AppError::ok();
}

} // namespace application
} // namespace kf
