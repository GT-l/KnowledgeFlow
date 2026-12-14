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
    : m_db(db), m_repo(db), m_access(db)
{
}

QString SubjectService::currentSubjectKey()
{
    return QStringLiteral("app.current_subject_id");
}

AppError SubjectService::currentSubject(qint64 *out)
{
    if (!out)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("currentSubject: out is null"));
    *out = 0;
    QString value;
    const AppError err = m_access.setting(currentSubjectKey(), &value);
    if (err.code() == ErrorCode::NotFound)
        return AppError::ok(); // 从未设置：不是错误
    if (!err.isOk())
        return err;

    bool ok = false;
    const qint64 id = value.toLongLong(&ok);
    if (!ok || id <= 0)
        return AppError::ok();

    // 主题被删除后旧 id 会悬空：这里按「不存在」回落，而不是报数据库错误。
    domain::Subject subject;
    const AppError found = m_repo.findById(id, &subject);
    if (found.code() == ErrorCode::NotFound)
        return AppError::ok();
    if (!found.isOk())
        return found;
    *out = id;
    return AppError::ok();
}

AppError SubjectService::setCurrentSubject(qint64 subjectId)
{
    if (subjectId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("setCurrentSubject: invalid id"));
    domain::Subject subject;
    const AppError found = m_repo.findById(subjectId, &subject);
    if (!found.isOk())
        return found;
    return m_access.setSetting(currentSubjectKey(), QString::number(subjectId));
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
    // FIX-05 F-37：统计 SQL 下沉到 SubjectRepository（Application 层不再手写 SQL）。
    return m_repo.deletionImpact(id, resourceCount, knowledgeCount);
}

} // namespace application
} // namespace kf
