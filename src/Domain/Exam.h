#pragma once

#include <QList>
#include <QString>

namespace kf
{
namespace domain
{

/**
 * @brief C05 限时考试领域类型。
 *
 * 考试 = B09 组好的一份试卷 + 时间限制 + 开始/交卷/超时状态。
 * 评分一律复用 QuizService（JSON 契约），本模块不重新解析答案；
 * 成绩分析只从真实答题流水聚合，样本不足如实标记，不报虚假精度。
 */

enum class ExamStatus
{
    Active = 0,
    Submitted,
    Expired
};

inline QString examStatusToString(ExamStatus status)
{
    switch (status)
    {
    case ExamStatus::Active:    return QStringLiteral("active");
    case ExamStatus::Submitted: return QStringLiteral("submitted");
    case ExamStatus::Expired:   return QStringLiteral("expired");
    }
    return QStringLiteral("active");
}

inline ExamStatus examStatusFromString(const QString &text)
{
    if (text == QStringLiteral("submitted")) return ExamStatus::Submitted;
    if (text == QStringLiteral("expired")) return ExamStatus::Expired;
    return ExamStatus::Active;
}

struct ExamOptions
{
    qint64 subjectId = 0;
    int questionCount = 10;       ///< 请求题量（题库不足时如实报告，不伪造题目）
    int timeLimitMinutes = 30;    ///< 限时（分钟），1–240
    int seed = 0;                 ///< 同 seed 同题池 → 同卷
    QString name;                 ///< 考试名称（可空，回落默认）
    QString algorithm = QStringLiteral("c05-exam");
    QString version = QStringLiteral("c05-exam-v1");
};

/// 一次考试（exams 表）。paperSessionId 关联 B09 的 quiz_papers。
struct Exam
{
    qint64 id = 0;
    qint64 subjectId = 0;
    QString name;
    QString paperSessionId;   ///< 组卷 session_id（试卷与答题记录靠它关联）
    int timeLimitMinutes = 30;
    int questionCount = 0;    ///< 实际题量（题库不足时小于请求量）
    ExamStatus status = ExamStatus::Active;
    QString startedAt;        ///< ISO 8601 UTC
    QString endedAt;          ///< 交卷/超时时间；未结束为空
    int score = 0;            ///< 得分（0–100），未结束为 0
    int correctCount = 0;
    int answeredCount = 0;
    int totalSeconds = 0;     ///< 实际用时
    QString shortfall;        ///< 组卷缺口原因（题库不足如实标注）
};

/// 成绩的一维分布（按难度/知识点）。
struct ScoreBucket
{
    QString key;              ///< 难度 1–5 或知识点名称/id
    int total = 0;
    int correct = 0;
    double correctRate = 0.0;
};

/// 一次考试的成绩分析。
struct ExamResult
{
    qint64 examId = 0;
    QString examName;
    ExamStatus status = ExamStatus::Active;
    int questionCount = 0;
    int answeredCount = 0;
    int correctCount = 0;
    double correctRate = 0.0;
    int score = 0;
    int totalSeconds = 0;
    int timeLimitMinutes = 0;
    bool withinTimeLimit = true;
    QList<ScoreBucket> byDifficulty;
    QList<ScoreBucket> byKnowledge;
    QString summary;
};

/// 考试历史行（列表用，不含逐题明细）。
struct ExamSummary
{
    qint64 id = 0;
    qint64 subjectId = 0;
    QString name;
    QString startedAt;
    QString endedAt;
    ExamStatus status = ExamStatus::Active;
    int score = 0;
    int questionCount = 0;
    int correctCount = 0;
};

/// 整个主题的考试成绩趋势分析（样本不足如实说明）。
struct ExamAnalytics
{
    qint64 subjectId = 0;
    int examCount = 0;          ///< 已交卷/超时（有成绩）的考试数
    double averageScore = 0.0;
    double bestScore = 0.0;
    double worstScore = 0.0;
    double recentAverage = 0.0; ///< 最近 5 场平均
    QList<double> scoreSeries;  ///< 按开始时间升序
    bool insufficientData = false;
    QString summary;
};

} // namespace domain
} // namespace kf
