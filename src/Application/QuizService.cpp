#include "QuizService.h"
#include "Application/SubjectGuard.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QRandomGenerator>
#include <QSet>
#include <QUuid>
#include <algorithm>

namespace kf
{
namespace application
{

namespace
{

/// 审核状态归一：空 → draft；非法词表值 → InvalidArgument。
/// **不**自动升级为 verified：只有显式传入 verified 才算已审核（F-01）。
domain::AppError normalizeVerificationStatus(domain::Question &question)
{
    domain::VerificationStatus status = domain::VerificationStatus::Draft;
    if (!domain::verificationStatusNormalize(question.verificationStatus, &status))
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("invalid verification_status: %1")
                                    .arg(question.verificationStatus));
    }
    question.verificationStatus = domain::verificationStatusToString(status);
    return domain::AppError::ok();
}

/// 文本规范化（填空题比较用）：折叠内部空白 + 去首尾空白 + 忽略大小写。
QString normalizeText(const QString &text)
{
    return text.simplified().toLower();
}

/// 解析单个选项下标；非法返回 false。
bool parseIndex(const QString &text, int *out)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return false;
    bool ok = false;
    const int value = trimmed.toInt(&ok);
    if (!ok || value < 0)
        return false;
    if (out)
        *out = value;
    return true;
}

/// 解析布尔作答：true/false、1/0、是/否（忽略大小写）。
bool parseBool(const QString &text, bool *out)
{
    const QString value = text.trimmed().toLower();
    if (value == QStringLiteral("true") || value == QStringLiteral("1")
        || value == QStringLiteral("是"))
    {
        if (out)
            *out = true;
        return true;
    }
    if (value == QStringLiteral("false") || value == QStringLiteral("0")
        || value == QStringLiteral("否"))
    {
        if (out)
            *out = false;
        return true;
    }
    return false;
}

/// 读取 JSON 里的整数下标；非整数返回 false。
bool readIndex(const QJsonValue &value, int *out)
{
    if (!value.isDouble())
        return false;
    const double raw = value.toDouble(-1.0);
    const int index = static_cast<int>(raw);
    if (qAbs(raw - static_cast<double>(index)) > 1e-9)
        return false;
    if (out)
        *out = index;
    return true;
}

domain::AppError parseError(const QString &detail)
{
    return domain::AppError(domain::ErrorCode::ParseError, detail);
}

domain::AppError invalidAnswer(const QString &detail)
{
    return domain::AppError(domain::ErrorCode::InvalidArgument, detail);
}

} // namespace

QuizService::QuizService(infra::Database &db) : m_db(db), m_repo(db)
{
}

domain::AppError QuizService::createQuestion(const domain::Question &q, qint64 *outId)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableSubject(m_db, q.subjectId);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    // FIX-03 F-16：业务层显式校验必填字段，空值返回 InvalidArgument，
    // 不让空串触发 SQLite NOT NULL 错误（数据库故障 ≠ 参数校验错误）。
    if (q.content.isEmpty() || q.answerData.isEmpty())
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("question content and answerData are required"));
    domain::Question normalized = q;
    const domain::AppError err = normalizeVerificationStatus(normalized);
    if (!err.isOk())
        return err;
    return m_repo.createQuestion(normalized, outId);
}

domain::AppError QuizService::findQuestion(qint64 id, domain::Question *out)
{
    return m_repo.findQuestion(id, out);
}

domain::AppError QuizService::updateQuestion(qint64 id, const domain::Question &q)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableQuestion(m_db, id);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    // FIX-03 F-16：同 createQuestion，必填字段在业务层校验。
    if (q.content.isEmpty() || q.answerData.isEmpty())
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("question content and answerData are required"));
    domain::Question normalized = q;
    const domain::AppError err = normalizeVerificationStatus(normalized);
    if (!err.isOk())
        return err;
    return m_repo.updateQuestion(id, normalized);
}

domain::AppError QuizService::deleteQuestion(qint64 id)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableQuestion(m_db, id);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    return m_repo.deleteQuestion(id);
}

domain::AppError QuizService::listBySubject(qint64 subjectId, QList<domain::Question> *out)
{
    return m_repo.listBySubject(subjectId, out);
}

domain::AppError QuizService::composeQuiz(qint64 subjectId, int questionCount,
                                           QString *outSessionId,
                                           QList<domain::Question> *outQuestions,
                                           int seed)
{
    if (questionCount <= 0)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                 QStringLiteral("questionCount must be positive"));

    // FIX-04 F-21：仓储返回确定序（ORDER BY id）的题目池，这里按 seed 洗牌。
    QList<domain::Question> pool;
    domain::AppError err = m_repo.listVerified(subjectId, questionCount, &pool);
    if (!err.isOk()) return err;

    if (pool.isEmpty())
        return domain::AppError(domain::ErrorCode::NotFound,
                                 QStringLiteral("no verified questions for subject"));

    // 固定种子洗牌：同 seed + 同池 → 同顺序（可复现考试）。
    QRandomGenerator rng(static_cast<quint32>(seed));
    for (int i = pool.size() - 1; i > 0; --i)
    {
        const int j = static_cast<int>(rng.bounded(i + 1));
        if (i != j)
            std::swap(pool[i], pool[j]);
    }

    if (outSessionId)
    {
        // seed 编入 sessionId：会话记录按 session_id 可追溯组卷种子（F-21 验收点）。
        *outSessionId = QUuid::createUuid().toString(QUuid::WithoutBraces)
                      + QStringLiteral("-s%1").arg(seed);
    }
    if (outQuestions)
        *outQuestions = pool;
    return domain::AppError::ok();
}

domain::AppError QuizService::checkAnswer(const domain::Question &q, const QString &userAnswer,
                                           bool *outCorrect)
{
    if (outCorrect)
        *outCorrect = false;

    // answerData 是 JSON 契约：解析失败必须报错，**不得**退化成「判错」
    // （数据问题伪装成学生答错会让正确率统计全部失真）。
    QJsonParseError jsonError{};
    const QJsonDocument doc = QJsonDocument::fromJson(q.answerData.toUtf8(), &jsonError);
    if (jsonError.error != QJsonParseError::NoError)
    {
        return parseError(QStringLiteral("answer_data is not valid JSON: %1")
                              .arg(jsonError.errorString()));
    }
    if (!doc.isObject())
    {
        return parseError(QStringLiteral("answer_data must be a JSON object"));
    }
    const QJsonObject object = doc.object();
    if (!object.contains(QStringLiteral("answer")))
    {
        return parseError(QStringLiteral("answer_data misses the 'answer' field"));
    }
    const QJsonValue answerValue = object.value(QStringLiteral("answer"));

    switch (q.questionType)
    {
    case domain::QuestionType::Single:
    {
        const QJsonValue optionsValue = object.value(QStringLiteral("options"));
        if (!optionsValue.isArray() || optionsValue.toArray().isEmpty())
            return parseError(QStringLiteral("single question requires a non-empty options array"));
        const int optionCount = optionsValue.toArray().size();

        int correctIndex = 0;
        if (!readIndex(answerValue, &correctIndex))
            return parseError(QStringLiteral("single answer must be an option index"));
        if (correctIndex < 0 || correctIndex >= optionCount)
            return parseError(QStringLiteral("single answer index out of range"));

        int userIndex = 0;
        if (!parseIndex(userAnswer, &userIndex))
            return invalidAnswer(QStringLiteral("user answer must be a single option index"));
        if (userIndex < 0 || userIndex >= optionCount)
            return invalidAnswer(QStringLiteral("user answer index out of range"));

        if (outCorrect)
            *outCorrect = (userIndex == correctIndex);
        return domain::AppError::ok();
    }
    case domain::QuestionType::Multiple:
    {
        const QJsonValue optionsValue = object.value(QStringLiteral("options"));
        if (!optionsValue.isArray() || optionsValue.toArray().isEmpty())
            return parseError(QStringLiteral("multiple question requires a non-empty options array"));
        const int optionCount = optionsValue.toArray().size();

        if (!answerValue.isArray())
            return parseError(QStringLiteral("multiple answer must be an index array"));
        const QJsonArray answerArray = answerValue.toArray();
        if (answerArray.isEmpty())
            return parseError(QStringLiteral("multiple answer array must not be empty"));

        QSet<int> correctIndexes;
        for (const QJsonValue &item : answerArray)
        {
            int index = 0;
            if (!readIndex(item, &index))
                return parseError(QStringLiteral("multiple answer must contain option indexes"));
            if (index < 0 || index >= optionCount)
                return parseError(QStringLiteral("multiple answer index out of range"));
            correctIndexes.insert(index);
        }

        const QStringList parts = userAnswer.split(QLatin1Char(','), Qt::SkipEmptyParts);
        if (parts.isEmpty())
            return invalidAnswer(QStringLiteral("user answer must list option indexes"));
        QSet<int> userIndexes;
        for (const QString &part : parts)
        {
            int index = 0;
            if (!parseIndex(part, &index))
                return invalidAnswer(QStringLiteral("user answer must list option indexes"));
            if (index < 0 || index >= optionCount)
                return invalidAnswer(QStringLiteral("user answer index out of range"));
            userIndexes.insert(index);
        }

        if (outCorrect)
            *outCorrect = (userIndexes == correctIndexes);
        return domain::AppError::ok();
    }
    case domain::QuestionType::TrueFalse:
    {
        if (!answerValue.isBool())
            return parseError(QStringLiteral("judge answer must be a boolean"));
        bool userValue = false;
        if (!parseBool(userAnswer, &userValue))
            return invalidAnswer(QStringLiteral("user answer must be true/false"));
        if (outCorrect)
            *outCorrect = (userValue == answerValue.toBool());
        return domain::AppError::ok();
    }
    case domain::QuestionType::FillBlank:
    {
        if (!answerValue.isString())
            return parseError(QStringLiteral("blank answer must be a string"));
        if (outCorrect)
            *outCorrect = (normalizeText(userAnswer) == normalizeText(answerValue.toString()));
        return domain::AppError::ok();
    }
    }

    return parseError(QStringLiteral("unsupported question type"));
}

domain::AppError QuizService::submitAnswer(const QString &sessionId, qint64 questionId,
                                            const QString &userAnswer,
                                            int durationSeconds,
                                            domain::QuestionRecord *outRecord)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableQuestion(m_db, questionId);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    if (sessionId.isEmpty())
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                 QStringLiteral("sessionId is required"));

    // 取题目
    domain::Question q;
    domain::AppError err = m_repo.findQuestion(questionId, &q);
    if (!err.isOk()) return err;

    // 评分（JSON 契约）：数据/输入异常直接返回错误，不落记录。
    bool correct = false;
    err = checkAnswer(q, userAnswer, &correct);
    if (!err.isOk()) return err;

    domain::QuestionRecord rec;
    rec.questionId = questionId;
    rec.sessionId = sessionId;
    rec.userAnswer = userAnswer;
    rec.isCorrect = correct;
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
