#include "Application/CrossSubjectService.h"

#include "Application/SubjectGuard.h"

namespace kf
{
namespace application
{

CrossSubjectService::CrossSubjectService(infra::Database &db)
    : m_db(db), m_access(db)
{
}

QString CrossSubjectService::enabledKey()
{
    return QStringLiteral("app.cross_subject_refs_enabled");
}

domain::AppError CrossSubjectService::isEnabled(bool *out)
{
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("isEnabled: out is null"));
    *out = false; // 默认关闭：隔离是硬约束，引用是例外。
    QString value;
    const domain::AppError err = m_access.setting(enabledKey(), &value);
    if (err.code() == domain::ErrorCode::NotFound)
        return domain::AppError::ok();
    if (!err.isOk())
        return err;
    *out = value == QStringLiteral("1") || value.compare(QStringLiteral("true"),
                                                        Qt::CaseInsensitive) == 0;
    return domain::AppError::ok();
}

domain::AppError CrossSubjectService::setEnabled(bool enabled)
{
    return m_access.setSetting(enabledKey(), enabled ? QStringLiteral("1")
                                                     : QStringLiteral("0"));
}

domain::AppError CrossSubjectService::createRef(qint64 fromSubjectId, qint64 toSubjectId,
                                                qint64 knowledgeId, const QString &reason,
                                                qint64 *outId)
{
    if (outId)
        *outId = 0;
    if (fromSubjectId <= 0 || toSubjectId <= 0 || knowledgeId <= 0)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("createRef: invalid ids"));
    if (fromSubjectId == toSubjectId)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("createRef: 同主题不需要跨主题引用"));

    bool enabled = false;
    const domain::AppError enabledErr = isEnabled(&enabled);
    if (!enabledErr.isOk())
        return enabledErr;
    if (!enabled)
        return domain::AppError(domain::ErrorCode::PermissionDenied,
                                QStringLiteral("跨主题引用默认关闭，需先在设置中开启"));

    if (reason.trimmed().isEmpty())
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("createRef: 必须写明引用理由"));

    // 引用方主题必须存在且可写；目标主题必须存在（归档目标可以读，故只校验存在）。
    const domain::AppError writable = guard::requireWritableSubject(m_db, fromSubjectId);
    if (!writable.isOk())
        return writable;
    domain::SubjectStatus toStatus = domain::SubjectStatus::Active;
    const domain::AppError toErr = m_access.status(toSubjectId, &toStatus);
    if (!toErr.isOk())
        return toErr;

    qint64 ownerSubjectId = 0;
    const domain::AppError ownerErr = m_access.subjectIdOfKnowledge(knowledgeId, &ownerSubjectId);
    if (!ownerErr.isOk())
        return ownerErr;
    if (ownerSubjectId != toSubjectId)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("知识点 %1 不属于目标主题 %2（实际属于 %3）")
                                    .arg(knowledgeId)
                                    .arg(toSubjectId)
                                    .arg(ownerSubjectId));

    domain::CrossSubjectRef ref;
    ref.fromSubjectId = fromSubjectId;
    ref.toSubjectId = toSubjectId;
    ref.knowledgeId = knowledgeId;
    ref.reason = reason.trimmed();
    ref.status = domain::CrossRefStatus::Pending;
    return m_access.insertRef(ref, outId);
}

domain::AppError CrossSubjectService::listRefs(qint64 subjectId,
                                               QList<domain::CrossSubjectRef> *out)
{
    return m_access.listRefs(subjectId, out);
}

domain::AppError CrossSubjectService::confirm(qint64 refId)
{
    domain::CrossSubjectRef ref;
    const domain::AppError found = m_access.findRef(refId, &ref);
    if (!found.isOk())
        return found;
    // 确认引用等于在来源主题里建立一条对外关系，来源主题归档后不得再改。
    const domain::AppError writable = guard::requireWritableSubject(m_db, ref.fromSubjectId);
    if (!writable.isOk())
        return writable;
    return m_access.setRefStatus(refId, domain::CrossRefStatus::Confirmed);
}

domain::AppError CrossSubjectService::reject(qint64 refId)
{
    domain::CrossSubjectRef ref;
    const domain::AppError found = m_access.findRef(refId, &ref);
    if (!found.isOk())
        return found;
    const domain::AppError writable = guard::requireWritableSubject(m_db, ref.fromSubjectId);
    if (!writable.isOk())
        return writable;
    return m_access.setRefStatus(refId, domain::CrossRefStatus::Rejected);
}

} // namespace application
} // namespace kf
