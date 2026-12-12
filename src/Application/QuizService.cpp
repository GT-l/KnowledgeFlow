#include "QuizService.h"

#include <QUuid>

namespace kf
{
namespace application
{

QuizService::QuizService(infra::Database &db) : m_repo(db)
{
}

domain::AppError QuizService::createQuestion(const domain::Question &q, qint64 *outId)
{
    return m_repo.createQuestion(q, outId);
}

domain::AppError QuizService::findQuestion(qint64 id, domain::Question *out)
{
    return m_repo.findQuestion(id, out);
}

domain::AppError QuizService::updateQuestion(qint64 id, const domain::Question &q)
{
    return m_repo.updateQuestion(id, q);
}

domain::AppError QuizService::deleteQuestion(qint64 id)
{
    return m_repo.deleteQuestion(id);
}

domain::AppError QuizService::listBySubject(qint64 subjectId, QList<domain::Question> *out)
{
    return m_repo.listBySubject(subjectId, out);
}

domain::AppError QuizService::composeQuiz(qint64 subjectId, int questionCount,
                                           QString *outSessionId,
                                           QList<domain::Question> *outQuestions)
{
    if (questionCount <= 0)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                 QStringLiteral("questionCount must be positive"));

    QList<domain::Question> pool;
    domain::AppError err = m_repo.listVerified(subjectId, questionCount, &pool);
    if (!err.isOk()) return err;

    if (pool.isEmpty())
        return domain::AppError(domain::ErrorCode::NotFound,
                                 QStringLiteral("no verified questions for subject"));

    if (outSessionId)
        *outSessionId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (outQuestions)
        *outQuestions = pool;
    return domain::AppError::ok();
}

bool QuizService::checkAnswer(const domain::Question &q, const QString &userAnswer)
{
    // 简化评分：直接字符串比较（answerData 可能是 JSON 或简单值）
    // 后续可以引入 QJsonDocument 做结构化比较
    if (q.questionType == domain::QuestionType::Multiple)
    {
        // 多选：集合比较
        QStringList correct = q.answerData.split(',', Qt::SkipEmptyParts);
        QStringList user = userAnswer.split(',', Qt::SkipEmptyParts);
        if (correct.size() != user.size()) return false;
        for (const QString &c : correct)
            if (!user.contains(c)) return false;
        return true;
    }
    // Single / TrueFalse / FillBlank: 大小写不敏感比较
    return q.answerData.trimmed().compare(userAnswer.trimmed(),
                                          Qt::CaseInsensitive) == 0;
}

domain::AppError QuizService::submitAnswer(const QString &sessionId, qint64 questionId,
                                            const QString &userAnswer,
                                            int durationSeconds,
                                            domain::QuestionRecord *outRecord)
{
    if (sessionId.isEmpty())
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                 QStringLiteral("sessionId is required"));

    // 取题目
    domain::Question q;
    domain::AppError err = m_repo.findQuestion(questionId, &q);
    if (!err.isOk()) return err;

    // 评分
    domain::QuestionRecord rec;
    rec.questionId = questionId;
    rec.sessionId = sessionId;
    rec.userAnswer = userAnswer;
    rec.isCorrect = checkAnswer(q, userAnswer);
    rec.durationSeconds = qMax(0, durationSeconds);

    qint64 rid = 0;
    err = m_repo.submitRecord(rec, &rid);
    if (!err.isOk()) return err;
    if (outRecord)
    {
        rec.id = rid;
        *outRecord = rec;
    }
    return domain::AppError::ok();
}

domain::AppError QuizService::getSession(const QString &sessionId,
                                          domain::QuizSession *out)
{
    if (out) *out = domain::QuizSession();
    QList<domain::QuestionRecord> records;
    domain::AppError err = m_repo.listBySession(sessionId, &records);
    if (!err.isOk()) return err;
    if (!out) return domain::AppError::ok();

    out->sessionId = sessionId;
    out->records = records;
    out->totalQuestions = records.size();
    for (const domain::QuestionRecord &r : records)
    {
        if (r.isCorrect) out->correctCount++;
        out->totalSeconds += r.durationSeconds;
    }
    return domain::AppError::ok();
}

} // namespace application
} // namespace kf
