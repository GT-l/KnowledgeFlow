#pragma once

#include <QList>
#include <QString>

#include "Domain/AppError.h"
#include "Domain/CrossSubject.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/SubjectAccess.h"

namespace kf
{
namespace application
{

/**
 * @brief C00 受控的跨主题引用。
 *
 * 主题隔离是硬约束；引用是**例外**，因此必须同时满足：
 *  1. 开关已打开（`app.cross_subject_refs_enabled`，默认关闭）；
 *  2. 引用方主题不是归档态（归档只读）；
 *  3. 必须写明理由（空理由一律拒绝——「为什么引用」是隔离例外的一部分）；
 *  4. 被引用的知识点确实属于目标主题（不按 id 猜归属）。
 *
 * 引用本身只是**记录关系**，不会把目标主题的数据复制或混进来源主题：
 * 任何跨主题的父子/合并仍然被拒绝（见 KnowledgeService）。
 */
class CrossSubjectService
{
public:
    explicit CrossSubjectService(infra::Database &db);

    static QString enabledKey();

    domain::AppError isEnabled(bool *out);
    domain::AppError setEnabled(bool enabled);

    domain::AppError createRef(qint64 fromSubjectId, qint64 toSubjectId, qint64 knowledgeId,
                               const QString &reason, qint64 *outId);
    domain::AppError listRefs(qint64 subjectId, QList<domain::CrossSubjectRef> *out);
    domain::AppError confirm(qint64 refId);
    domain::AppError reject(qint64 refId);

private:
    infra::Database &m_db;
    infra::SubjectAccess m_access;
};

} // namespace application
} // namespace kf
