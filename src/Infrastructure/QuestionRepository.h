#pragma once

#include <QList>
#include <QString>

#include "Domain/AppError.h"
#include "Domain/Question.h"
#include "Domain/Stats.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace infra
{

using domain::AppError;
using domain::ErrorCode;

/**
 * @brief questions / question_records 仓储（A11 题库与答题）。
 */
class QuestionRepository
{
public:
    explicit QuestionRepository(Database &db);

    // ---- questions ----
    AppError createQuestion(const domain::Question &q, qint64 *outId);
    AppError findQuestion(qint64 id, domain::Question *out);
    AppError updateQuestion(qint64 id, const domain::Question &q);
    AppError deleteQuestion(qint64 id);
    AppError listBySubject(qint64 subjectId, QList<domain::Question> *out);
    AppError listByKnowledge(qint64 knowledgeId, QList<domain::Question> *out);
    AppError listVerified(qint64 subjectId, int limit, QList<domain::Question> *out);

    // ---- question_records ----
    AppError submitRecord(const domain::QuestionRecord &rec, qint64 *outId);
    AppError listBySession(const QString &sessionId,
                            QList<domain::QuestionRecord> *out);
    AppError listByQuestion(qint64 questionId,
                            QList<domain::QuestionRecord> *out);
    AppError deleteRecordsBySession(const QString &sessionId);

    // ---- FIX-05 F-37：统计查询下沉到仓储（Application 层不再手写 SQL）----
    /// 主题下题目总数。
    AppError countBySubject(qint64 subjectId, int *out);
    /// 主题下答题总数与答对数（question_records JOIN questions）。
    AppError answerStats(qint64 subjectId, int *total, int *correct);
    /// 主题下错题聚合（按题目分组，含最后作答与错误次数）。
    AppError wrongQuestions(qint64 subjectId, QList<domain::WrongQuestion> *out);

private:
    AppError hydrate(const QSqlQuery &q, domain::Question *out);
    AppError hydrateRecord(const QSqlQuery &q, domain::QuestionRecord *out);

    Database &m_db;
};

} // namespace infra
} // namespace kf
