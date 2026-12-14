#pragma once

#include <QList>
#include <QString>

#include "Domain/AppError.h"
#include "Domain/Question.h"
#include "Domain/QuizComposition.h"
#include "Infrastructure/Database.h"

class QSqlQuery;

namespace kf
{
namespace infra
{

/**
 * @brief B09 组卷仓储：候选题池 + 试卷留痕（quiz_papers）。
 *
 * 取池**只做范围裁剪**（主题 / 知识子树 / 错题集合），审核状态、难度区间、
 * 题型过滤全部交给 QuizComposer：这样「为什么这题没进卷」才能被如实计数，
 * 而不是在 SQL 里被无声丢掉。
 */
class QuizPaperRepository
{
public:
    explicit QuizPaperRepository(Database &db);

    /// 主题是否存在（不存在应返回 NotFound，而不是「没有题目」）。
    AppError subjectExists(qint64 subjectId, bool *out);

    /// 范围内知识点总数（覆盖率分母，只算 confirmed 的正式知识点）。
    AppError countScopeKnowledge(qint64 subjectId, qint64 knowledgeId, int *out);

    /// 专项/章节/综合的候选题池（范围内全部题目，按 id 升序）。
    AppError listCandidates(const domain::QuizCompositionOptions &options,
                            QList<domain::Question> *out);

    /// 错题强化题池：错过的题，按「错误次数↓、最后错的时间↓、id↑」。
    AppError listWrongRetryCandidates(const domain::QuizCompositionOptions &options,
                                      QList<domain::Question> *out);

    // ---- 试卷留痕 ----
    AppError insertPaper(const domain::ComposedPaper &paper, qint64 *outId);
    AppError findPaper(const QString &sessionId, domain::ComposedPaper *out);
    AppError listPapers(qint64 subjectId, int limit, QList<domain::PaperSummary> *out);

private:
    AppError hydrate(const QSqlQuery &query, domain::Question *out, int columnOffset);
    AppError questionsByIds(const QList<qint64> &ids, QList<domain::Question> *out,
                            int *missingCount);

    Database &m_db;
};

} // namespace infra
} // namespace kf
