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
 * @brief 题型中文标签（界面展示用）。
 */
inline QString questionTypeLabel(QuestionType t)
{
    switch (t)
    {
    case QuestionType::Single:    return QStringLiteral("单选");
    case QuestionType::Multiple:  return QStringLiteral("多选");
    case QuestionType::TrueFalse: return QStringLiteral("判断");
    case QuestionType::FillBlank: return QStringLiteral("填空");
    }
    return QString();
}

/**
 * @brief A11 题目审核状态（questions.verification_status CHECK 词表）。
 *
 * 单一事实来源：审核状态词表只在此处定义，Domain / Application / Infrastructure
 * 一律通过 verificationStatusToString / verificationStatusFromString 转换，
 * 禁止各处硬编码字面量（否则词表会再次漂移）。
 *
 * 词表（与 schema CHECK 约束完全一致）：
 *   draft          草稿，**空状态的默认值**
 *   pending_review 待审核
 *   verified       已审核（只有显式传入该值才允许，未审核的题目不得自动升级）
 *   disabled       停用
 */
enum class VerificationStatus
{
    Draft = 0,
    PendingReview,
    Verified,
    Disabled
};

inline QString verificationStatusToString(VerificationStatus status)
{
    switch (status)
    {
    case VerificationStatus::Draft:         return QStringLiteral("draft");
    case VerificationStatus::PendingReview: return QStringLiteral("pending_review");
    case VerificationStatus::Verified:      return QStringLiteral("verified");
    case VerificationStatus::Disabled:      return QStringLiteral("disabled");
    }
    return QString();
}

/// 解析审核状态词表；非法值返回 false（**不静默回落为 draft**，调用方必须显式处理）。
inline bool verificationStatusFromString(const QString &text, VerificationStatus *out)
{
    if (!out)
        return false;
    const QString trimmed = text.trimmed();
    if (trimmed == QStringLiteral("draft"))
    {
        *out = VerificationStatus::Draft;
        return true;
    }
    if (trimmed == QStringLiteral("pending_review"))
    {
        *out = VerificationStatus::PendingReview;
        return true;
    }
    if (trimmed == QStringLiteral("verified"))
    {
        *out = VerificationStatus::Verified;
        return true;
    }
    if (trimmed == QStringLiteral("disabled"))
    {
        *out = VerificationStatus::Disabled;
        return true;
    }
    return false;
}

/**
 * @brief 审核状态归一化：空值 → Draft（与 schema DEFAULT 'draft' 一致）；
 *        非法词表值 → false（由调用方决定返回 InvalidArgument，不静默改写）。
 */
inline bool verificationStatusNormalize(const QString &text, VerificationStatus *out)
{
    if (!out)
        return false;
    if (text.trimmed().isEmpty())
    {
        *out = VerificationStatus::Draft;
        return true;
    }
    return verificationStatusFromString(text, out);
}

/// 审核状态标签（UI 用）。
inline QString verificationStatusLabel(VerificationStatus status)
{
    switch (status)
    {
    case VerificationStatus::Draft:         return QStringLiteral("草稿");
    case VerificationStatus::PendingReview: return QStringLiteral("待审核");
    case VerificationStatus::Verified:      return QStringLiteral("已审核");
    case VerificationStatus::Disabled:      return QStringLiteral("已停用");
    }
    return QStringLiteral("草稿");
}

/**
 * @brief 一道题目（questions 的领域镜像）。
 *
 * answerData 是 **JSON 字符串**，评分一律按 JSON 契约解析，禁止按纯文本比较
 * （否则按契约写入的题目恒判错，正确率统计全部失真）。
 * JSON 结构按题型分支：
 *   Single   : {"options":["A","B","C"],"answer":0}      answer = 选项下标
 *   Multiple : {"options":["A","B","C"],"answer":[0,2]}   answer = 选项下标数组
 *   TrueFalse: {"answer":true}                           answer = 布尔值
 *   FillBlank: {"answer":"答案"}                          answer = 文本
 *
 * 用户作答（userAnswer）的格式约定：
 *   Single   : 单个选项下标，例如 "0"
 *   Multiple : 逗号分隔的选项下标，例如 "0,2"（容忍空格，如 "0, 2"）
 *   TrueFalse: "true"/"false"（容忍 "1"/"0"、"是"/"否"，忽略大小写）
 *   FillBlank: 原始文本（比较时 trim + 忽略大小写 + 折叠内部空白）
 *
 * 审核状态（verificationStatus）为空时按 draft 处理；只有显式写入 verified 才算已审核。
 */
struct Question
{
    qint64 id = 0;
    qint64 subjectId = 0;
    qint64 knowledgeId = 0;
    QuestionType questionType = QuestionType::Single;
    QString content;
    QString answerData;     ///< JSON（契约见上）
    QString explanation;
    int difficulty = 1;     ///< 1-5
    qint64 sourceId = 0;    ///< 关联 acquisition 来源（可空）
    QString verificationStatus; ///< 词表：draft/pending_review/verified/disabled；空 → draft
};

/**
 * @brief 一次答题记录（question_records 的领域镜像）。
 */
struct QuestionRecord
{
    qint64 id = 0;
    qint64 questionId = 0;
    QString sessionId;       ///< 本地生成的 session UUID
    QString userAnswer;      ///< 用户作答原文（格式约定见 Question 契约）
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
