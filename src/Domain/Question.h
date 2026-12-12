#pragma once

#include <QList>
#include <QString>

namespace kf
{
namespace domain
{

/**
 * @brief A11 题目类型（questions.question_type CHECK 约束）。
 */
enum class QuestionType
{
    Single = 0,   ///< 单选
    Multiple,     ///< 多选
    TrueFalse,    ///< 判断
    FillBlank     ///< 填空
};

inline QString questionTypeToString(QuestionType t)
{
    switch (t)
    {
    case QuestionType::Single:    return QStringLiteral("single");
    case QuestionType::Multiple:  return QStringLiteral("multiple");
    case QuestionType::TrueFalse: return QStringLiteral("judge");
    case QuestionType::FillBlank: return QStringLiteral("blank");
    }
    return QString();
}

inline QuestionType questionTypeFromString(const QString &s)
{
    if (s == QStringLiteral("multiple"))  return QuestionType::Multiple;
    if (s == QStringLiteral("judge"))     return QuestionType::TrueFalse;
    if (s == QStringLiteral("blank"))      return QuestionType::FillBlank;
    return QuestionType::Single;
}

/**
 * @brief 一道题目（questions 的领域镜像）。
 *
 * answerData 是 JSON 字符串，根据题型结构不同：
 *   Single/Multiple: {"options": ["A","B","C"], "answer": [0,1]}
 *   TrueFalse:       {"answer": true}
 *   FillBlank:       {"answer": "答案"}
 */
struct Question
{
    qint64 id = 0;
    qint64 subjectId = 0;
    qint64 knowledgeId = 0;
    QuestionType questionType = QuestionType::Single;
    QString content;
    QString answerData;     ///< JSON
    QString explanation;
    int difficulty = 1;     ///< 1-5
    qint64 sourceId = 0;    ///< 关联 acquisition 来源（可空）
    QString verificationStatus; ///< "pending"/"verified"/"rejected"
};

/**
 * @brief 一次答题记录（question_records 的领域镜像）。
 */
struct QuestionRecord
{
    qint64 id = 0;
    qint64 questionId = 0;
    QString sessionId;       ///< 本地生成的 session UUID
    QString userAnswer;      ///< JSON（用户答案）
    bool isCorrect = false;
    int durationSeconds = 0;
    QString answeredAt;      ///< ISO 8601 UTC
};

/**
 * @brief 答题 Session（聚合多个 QuestionRecord）。
 */
struct QuizSession
{
    QString sessionId;
    QList<QuestionRecord> records;
    int totalQuestions = 0;
    int correctCount = 0;
    int totalSeconds = 0;
};

} // namespace domain
} // namespace kf
