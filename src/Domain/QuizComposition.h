#pragma once

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QList>
#include <QMap>
#include <QString>

#include "Domain/Question.h"

namespace kf
{
namespace domain
{

/**
 * @brief B09 组卷模式。
 *
 * 四种模式对应四种不同的题池与排序规则，**不是**同一份题池换文案：
 *   topic         专项：整个主题的题池，均衡覆盖知识点；
 *   chapter       章节：限定在某棵知识子树内（knowledgeId 为子树根）；
 *   comprehensive 综合：整个主题 + 难度蓝图（易/中/难按比例配题）；
 *   wrong_retry   错题强化：只取「错过且尚未掌握」的题，按错误次数优先。
 */
enum class QuizMode
{
    Topic = 0,
    Chapter,
    Comprehensive,
    WrongRetry
};

inline QString quizModeToString(QuizMode mode)
{
    switch (mode)
    {
    case QuizMode::Topic:         return QStringLiteral("topic");
    case QuizMode::Chapter:       return QStringLiteral("chapter");
    case QuizMode::Comprehensive: return QStringLiteral("comprehensive");
    case QuizMode::WrongRetry:    return QStringLiteral("wrong_retry");
    }
    return QString();
}

/// 解析组卷模式；非法值返回 false（不静默回落为 Topic）。
inline bool quizModeFromString(const QString &text, QuizMode *out)
{
    if (!out)
        return false;
    const QString trimmed = text.trimmed();
    if (trimmed == QStringLiteral("topic"))
    {
        *out = QuizMode::Topic;
        return true;
    }
    if (trimmed == QStringLiteral("chapter"))
    {
        *out = QuizMode::Chapter;
        return true;
    }
    if (trimmed == QStringLiteral("comprehensive"))
    {
        *out = QuizMode::Comprehensive;
        return true;
    }
    if (trimmed == QStringLiteral("wrong_retry"))
    {
        *out = QuizMode::WrongRetry;
        return true;
    }
    return false;
}

inline QString quizModeLabel(QuizMode mode)
{
    switch (mode)
    {
    case QuizMode::Topic:         return QStringLiteral("专项测试");
    case QuizMode::Chapter:       return QStringLiteral("章节测试");
    case QuizMode::Comprehensive: return QStringLiteral("综合测试");
    case QuizMode::WrongRetry:    return QStringLiteral("错题强化");
    }
    return QString();
}

/**
 * @brief 组卷缺口原因（**必须如实说明**，不允许静默少给题）。
 */
enum class PaperShortfall
{
    None = 0,
    NoVerifiedQuestions,   ///< 范围内没有已审核题目
    NoWrongQuestions,      ///< 错题强化：没有符合条件的错题
    DifficultyBandEmpty,   ///< 有题，但难度区间内没有
    TypeFilterEmpty,       ///< 有题，但所选题型在范围内没有
    PoolTooSmall,          ///< 题池可用数少于请求数
    CoverageUnreachable    ///< 题量不足以达到要求的覆盖率
};

inline QString paperShortfallToString(PaperShortfall reason)
{
    switch (reason)
    {
    case PaperShortfall::None:                return QStringLiteral("none");
    case PaperShortfall::NoVerifiedQuestions: return QStringLiteral("no_verified_questions");
    case PaperShortfall::NoWrongQuestions:    return QStringLiteral("no_wrong_questions");
    case PaperShortfall::DifficultyBandEmpty: return QStringLiteral("difficulty_band_empty");
    case PaperShortfall::TypeFilterEmpty:     return QStringLiteral("type_filter_empty");
    case PaperShortfall::PoolTooSmall:        return QStringLiteral("pool_too_small");
    case PaperShortfall::CoverageUnreachable: return QStringLiteral("coverage_unreachable");
    }
    return QString();
}

/// 解析缺口原因词表；非法值返回 false（不静默回落为 None，避免「有缺口当无缺口」）。
inline bool paperShortfallFromString(const QString &text, PaperShortfall *out)
{
    if (!out)
        return false;
    const QString trimmed = text.trimmed();
    if (trimmed == QStringLiteral("none"))                     { *out = PaperShortfall::None; return true; }
    if (trimmed == QStringLiteral("no_verified_questions"))     { *out = PaperShortfall::NoVerifiedQuestions; return true; }
    if (trimmed == QStringLiteral("no_wrong_questions"))        { *out = PaperShortfall::NoWrongQuestions; return true; }
    if (trimmed == QStringLiteral("difficulty_band_empty"))     { *out = PaperShortfall::DifficultyBandEmpty; return true; }
    if (trimmed == QStringLiteral("type_filter_empty"))         { *out = PaperShortfall::TypeFilterEmpty; return true; }
    if (trimmed == QStringLiteral("pool_too_small"))            { *out = PaperShortfall::PoolTooSmall; return true; }
    if (trimmed == QStringLiteral("coverage_unreachable"))      { *out = PaperShortfall::CoverageUnreachable; return true; }
    return false;
}

/**
 * @brief 组卷参数。
 *
 * 默认值即「最保守可用」配置：只取已审核题目、难度 1–5、覆盖率不设硬指标。
 * 难度蓝图 difficultyMix 是长度 5 的权重表（下标 0..4 对应难度 1..5），
 * 为空表示不限难度分布（覆盖率优先，组内按种子顺序取值）。
 */
struct QuizCompositionOptions
{
    QuizMode mode = QuizMode::Topic;
    qint64 subjectId = 0;
    qint64 knowledgeId = 0;       ///< chapter 模式的子树根；0 = 不限定章节
    int count = 10;               ///< 请求题量 1–100
    int seed = 0;                 ///< 同 seed + 同题池 → 同一份试卷
    int minDifficulty = 1;
    int maxDifficulty = 5;
    QList<QuestionType> types;    ///< 空 = 不限题型
    bool includeUnverified = false;
    bool coverageFirst = true;    ///< 先铺满知识点再补题
    double coverageTarget = 0.0;  ///< 0 = 不强制；>0 时未达标要如实报缺口
    int wrongRetryMinWrong = 1;   ///< 错题强化：至少错过的次数
    double wrongRetrySkipMastered = 0.85; ///< 掌握度 ≥ 该值且非不确定 → 跳过（0 = 不跳过）
    QList<double> difficultyMix;  ///< 空 = 不限；长度 5 的难度权重

    QString algorithm = QStringLiteral("b09-quiz");
    QString version = QStringLiteral("b09-quiz-v1");
};

/// 试卷覆盖统计（用于界面展示「这份卷子铺了多少知识点」）。
struct PaperCoverage
{
    int scopeKnowledge = 0;    ///< 范围内知识点总数（分母）
    int coveredKnowledge = 0;  ///< 试卷实际覆盖的知识点数
    double coverageRatio = 0.0;
    QMap<QString, int> typeCounts;  ///< 题型 → 题数（键为 single/multiple/judge/blank）
    QMap<int, int> difficultyCounts; ///< 难度 → 题数
    bool targetMet = true;
};

/// 试卷（组卷结果）。
struct ComposedPaper
{
    qint64 id = 0;             ///< quiz_papers.id（未落库为 0）
    QString sessionId;         ///< 答题记录的 session_id（含 seed，可复现）
    QuizMode mode = QuizMode::Topic;
    qint64 subjectId = 0;
    qint64 knowledgeId = 0;
    int seed = 0;
    int requestedCount = 0;
    int actualCount = 0;
    QList<Question> questions;
    PaperCoverage coverage;
    PaperShortfall shortfall = PaperShortfall::None;
    QString explanation;       ///< 缺口/覆盖说明（中文，可直接展示）
    QString createdAt;
    QString algorithm;
    QString algorithmVersion;
};

/// 试卷历史行（不含题目正文，列表用）。
struct PaperSummary
{
    qint64 id = 0;
    QString sessionId;
    QuizMode mode = QuizMode::Topic;
    qint64 subjectId = 0;
    qint64 knowledgeId = 0;
    int seed = 0;
    int requestedCount = 0;
    int actualCount = 0;
    double coverageRatio = 0.0;
    QString createdAt;
};

/**
 * @brief 选择题的选项文本（界面渲染用；**不参与评分**）。
 *
 * 评分一律走 QuizService::checkAnswer 的 JSON 契约，绝不复用本函数，
 * 否则「界面显示的选项」与「判分读的选项」会变成两套解析。
 * 非选择题或 answerData 非法时返回空列表（界面据此退化为纯文本作答）。
 */
inline QStringList questionOptions(const Question &question)
{
    QStringList options;
    if (question.questionType != QuestionType::Single
        && question.questionType != QuestionType::Multiple)
    {
        return options;
    }
    QJsonParseError error{};
    const QJsonDocument doc = QJsonDocument::fromJson(question.answerData.toUtf8(), &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject())
        return options;
    const QJsonValue value = doc.object().value(QStringLiteral("options"));
    if (!value.isArray())
        return options;
    for (const QJsonValue &item : value.toArray())
        options.append(item.toString());
    return options;
}

} // namespace domain
} // namespace kf
