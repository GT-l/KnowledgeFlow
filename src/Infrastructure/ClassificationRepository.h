#pragma once

#include <QList>

#include "Domain/AppError.h"
#include "Domain/Classification.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace infra
{

/**
 * @brief B02 分类建议仓储（knowledge_classifications，schema v7）。
 *
 * 保护语义（与 B01 的 knowledge_duplicates 一致）：
 *  - `INSERT ... ON CONFLICT(subject_id,knowledge_id) DO NOTHING` 只忽略唯一键冲突，
 *    其它约束（外键/CHECK）照常报错，不会被静默吞掉；
 *  - 只有 `status='suggested'` 的行允许被后续运行更新，
 *    用户 confirmed / rejected 的结论永不被算法改写；
 *  - 所有写入使用参数绑定，批量写入在单个事务内完成。
 */
class ClassificationRepository
{
public:
    struct UpsertStat
    {
        int inserted = 0;
        int updated = 0;
        int protectedCount = 0;   ///< 命中 confirmed/rejected，未改动
    };

    explicit ClassificationRepository(Database &db);

    AppError upsertSuggestions(qint64 subjectId,
                               const QList<domain::ClassificationSuggestion> &items,
                               UpsertStat *stat);

    /// statusFilter < 0 表示不过滤；否则按 ClassificationStatus 整数值过滤。
    /// 结果回填 knowledgeName / parentName（JOIN knowledge_points）。
    AppError list(qint64 subjectId, int statusFilter,
                  QList<domain::ClassificationSuggestion> *out);
    AppError find(qint64 id, domain::ClassificationSuggestion *out);
    AppError countByStatus(qint64 subjectId, const QString &status, int *out);

    AppError setReview(qint64 id, domain::ClassificationStatus status,
                       const QString &decidedAt);
    /// 在调用方事务连接上执行（供 accept 把「改父节点 + 审核」纳入同一事务）。
    AppError setReviewInTransaction(const QSqlDatabase &db, qint64 id,
                                    domain::ClassificationStatus status,
                                    const QString &decidedAt);

private:
    Database &m_db;
};

} // namespace infra
} // namespace kf
