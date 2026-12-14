#pragma once

#include "Domain/AppError.h"
#include "Domain/Subject.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/SubjectAccess.h"

namespace kf
{
namespace application
{

/**
 * @brief C00 主题写入门禁（归档主题只读）。
 *
 * 主题级权限的**唯一**判定点：任何会改数据的用例在动手前先过这里。
 *  - 主题不存在 → NotFound（不猜、不静默继续）；
 *  - 主题已归档 → PermissionDenied（归档 = 只读，可随时 `resume` 恢复）；
 *  - 暂停（paused）不拦：暂停只是「暂时不学」，数据仍可维护。
 *
 * 之所以放在 Application 而不是各仓储：仓储层只负责 SQL，
 * 权限语义属于用例层；也避免同一个判断散落在二十个仓储方法里。
 */
namespace guard
{

inline domain::AppError requireWritableSubject(infra::Database &db, qint64 subjectId)
{
    infra::SubjectAccess access(db);
    domain::SubjectStatus status = domain::SubjectStatus::Active;
    const domain::AppError err = access.status(subjectId, &status);
    if (!err.isOk())
        return err;
    if (status == domain::SubjectStatus::Archived)
        return domain::AppError(domain::ErrorCode::PermissionDenied,
                                QStringLiteral("subject %1 is archived (read-only)").arg(subjectId));
    return domain::AppError::ok();
}

/// 反查对象所属主题后再判定；对象不存在按 NotFound 返回。
#define KF_DEFINE_SUBJECT_GUARD(name, resolver)                                          \
    inline domain::AppError name(infra::Database &db, qint64 objectId)                   \
    {                                                                                    \
        infra::SubjectAccess access(db);                                                  \
        qint64 subjectId = 0;                                                            \
        const domain::AppError resolved = access.resolver(objectId, &subjectId);         \
        if (!resolved.isOk())                                                            \
            return resolved;                                                             \
        return requireWritableSubject(db, subjectId);                                    \
    }

KF_DEFINE_SUBJECT_GUARD(requireWritableKnowledge, subjectIdOfKnowledge)
KF_DEFINE_SUBJECT_GUARD(requireWritablePlan, subjectIdOfPlan)
KF_DEFINE_SUBJECT_GUARD(requireWritableTask, subjectIdOfTask)
KF_DEFINE_SUBJECT_GUARD(requireWritableQuestion, subjectIdOfQuestion)
KF_DEFINE_SUBJECT_GUARD(requireWritableDuplicate, subjectIdOfDuplicate)
KF_DEFINE_SUBJECT_GUARD(requireWritableRelation, subjectIdOfRelation)
KF_DEFINE_SUBJECT_GUARD(requireWritableSuggestion, subjectIdOfSuggestion)

#undef KF_DEFINE_SUBJECT_GUARD

} // namespace guard
} // namespace application
} // namespace kf
