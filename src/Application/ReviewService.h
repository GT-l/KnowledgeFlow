#pragma once

#include <QDate>
#include <QList>

#include "Domain/AppError.h"
#include "Domain/Review.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/ReviewRepository.h"

namespace kf
{
namespace application
{

/**
 * @brief B06 SM-2 复习用例编排。
 *
 * 产品口径：
 *  - 只有**已确认**知识点进入复习调度（候选点还在改，复习它没有意义）；
 *  - 评分写 review_records（流水）+ review_states（当前状态）同一事务；
 *  - 日期一律由调用方传入（今天/指定日），Service 不隐式读系统时间，
 *    唯一例外是 last_reviewed_at 的 UTC 时间戳；
 *  - 到期队列只返回真实到期项，不为了「看起来有内容」塞未到期知识点。
 */
class ReviewService
{
public:
    explicit ReviewService(infra::Database &db);

    /// 试算：不落库，供界面预览「如果评 4 分，下次什么时候」。
    domain::AppError preview(qint64 knowledgeId, int quality, const QDate &reviewDate,
                             domain::Sm2Outcome *out);

    /// 正式评分：写流水 + 更新状态（单事务）。
    domain::AppError grade(qint64 knowledgeId, int quality, const QDate &reviewDate,
                           domain::Sm2Outcome *out);

    domain::AppError dueQueue(qint64 subjectId, const QDate &date, int limit,
                              QList<domain::ReviewQueueItem> *out);
    domain::AppError dueCount(qint64 subjectId, const QDate &date, int *out);
    domain::AppError state(qint64 knowledgeId, domain::ReviewState *out, bool *found);
    domain::AppError stats(qint64 subjectId, const QDate &date, domain::ReviewStats *out);

    /// 为已确认知识点建立初始复习状态（到期日 = dueDate），幂等。
    domain::AppError enroll(qint64 subjectId, const QDate &dueDate, int *created);

private:
    /// C00：仅用于归档主题只读门禁（见 SubjectGuard.h）。
    infra::Database &m_db;
    domain::AppError loadOrCreateState(qint64 knowledgeId, const QDate &reviewDate,
                                       domain::ReviewState *out);

    infra::ReviewRepository m_repo;
    infra::KnowledgeRepository m_knowledge;
    domain::Sm2Options m_options;
};

} // namespace application
} // namespace kf
