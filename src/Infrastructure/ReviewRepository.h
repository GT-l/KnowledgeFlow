#pragma once

#include <QDate>
#include <QList>

#include "Domain/AppError.h"
#include "Domain/Review.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace infra
{

/**
 * @brief B06 复习状态与记录仓储。
 *
 * 一致性约束：
 *  - `review_records` 是事实流水（每次评分一行，永不更新）；
 *  - `review_states` 是当前状态（一个知识点一行，UPSERT 更新）；
 *  - 两者必须**同一事务**写入：只写流水会让到期队列不变，只写状态会丢历史。
 */
class ReviewRepository
{
public:
    explicit ReviewRepository(Database &db);

    AppError findState(qint64 knowledgeId, domain::ReviewState *out, bool *found);
    AppError listStates(qint64 subjectId, QList<domain::ReviewState> *out);
    AppError upsertState(const domain::ReviewState &state);

    /// 单事务：插入 review_records 一行 + 更新 review_states。
    AppError saveReview(const domain::ReviewState &state, int quality,
                        int previousInterval, int nextInterval, double easeFactor,
                        const QString &reviewedAt);

    /// 到期队列：只取已确认、未合并知识点；`due_date <= date`，按到期日、重要性排序。
    AppError listDue(qint64 subjectId, const QDate &date, int limit,
                     QList<domain::ReviewQueueItem> *out);
    AppError countDue(qint64 subjectId, const QDate &date, int *out);
    AppError stats(qint64 subjectId, const QDate &date, domain::ReviewStats *out);

    /// 为尚未建立复习状态的已确认知识点建初始状态（到期日 = dueDate）。
    /// 幂等：已有状态的不动，返回本次新建数量。
    AppError enroll(qint64 subjectId, const QDate &dueDate,
                    const QString &algorithm, const QString &version, int *created);

    /// 某知识点的复习流水（B07 掌握度消费）。
    AppError listReviews(qint64 knowledgeId, int limit, QList<int> *qualities,
                         QList<QString> *reviewedAt) const;

private:
    Database &m_db;
};

} // namespace infra
} // namespace kf
