#pragma once

#include <QList>

#include "Domain/AppError.h"
#include "Domain/Dedup.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace infra
{

/**
 * @brief B01 重复候选审核表仓储（knowledge_duplicates，schema v4）。
 *
 * INSERT OR IGNORE 保证已审核（confirmed/rejected/merged）的同一对不会被算法重新建议；
 * 所有写入使用参数绑定，批量写入使用事务。
 */
class DuplicateRepository
{
public:
    explicit DuplicateRepository(Database &db);

    AppError upsertSuggestions(qint64 subjectId,
                               const QList<domain::DuplicateCandidate> &items,
                               int *inserted);
    /// statusFilter < 0 表示不过滤；否则按 DuplicateStatus 整数值过滤。
    AppError list(qint64 subjectId, int statusFilter,
                  QList<domain::DuplicateCandidate> *out);
    AppError find(qint64 id, domain::DuplicateCandidate *out);
    AppError setReview(qint64 id, domain::DuplicateStatus status, const QString &reviewedAt);
    AppError markMerged(qint64 id, qint64 targetId, const QString &reviewedAt);
    /// 合并后清理所有涉及 source 的悬挂建议，统一记去向。
    AppError resolveAfterMerge(qint64 sourceId, qint64 targetId, const QString &reviewedAt);

private:
    Database &m_db;
};

} // namespace infra
} // namespace kf
