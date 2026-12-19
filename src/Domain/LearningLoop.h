#pragma once

#include <QDate>
#include <QList>
#include <QString>
#include <QStringList>

#include "Domain/LessonProgress.h"

namespace kf
{
namespace domain
{

/// 一次练习作答流水（exercise_attempts 的领域镜像；只增不改，闭环判定依据）。
struct AttemptRecord
{
    qint64 id = 0;
    qint64 lessonId = 0;
    qint64 exerciseId = 0;
    qint64 knowledgeId = 0;
    bool correct = false;
    bool partial = false;
    int score = 0;
    QString wrongReason;
    QString attemptDate; ///< yyyy-MM-dd（由调用方传入，不隐式取系统时间）
    QString createdAt;
};

/// E12-H：一次作答/课后闭环的判定结果（可解释：列出每条规则的依据）。
struct LoopEvaluation
{
    qint64 lessonId = 0;
    qint64 subjectId = 0;
    qint64 knowledgeId = 0;
    LessonProgressStatus status = LessonProgressStatus::Unvisited;
    double masteryScore = 0.0;      ///< 0–100
    int accuracyPercent = 0;        ///< 最近 10 次加权正确率（正确 100 / 部分 50 / 错误 0）
    int gradedCount = 0;            ///< 参与判定的最近作答数（最多 10）
    int totalAttempts = 0;          ///< 课时累计作答数
    int consecutiveWrong = 0;       ///< 末尾连续未答对次数
    bool completed = false;         ///< 是否已学完一遍（completedAt 非空）
    bool overrun = false;           ///< 学习耗时超预估 2 倍
    bool reviewScheduled = false;   ///< 本次是否写入复习调度
    QString reviewDueDate;          ///< 写入/查询到的下次复习日
    QString reason;                 ///< 判定结论依据（中文）
    QStringList notes;              ///< 附加说明（如未关联已确认知识点、未落复习）
};

/// 已逾期未复习的复习状态（知识点 + 到期日）。
struct OverdueReview
{
    qint64 knowledgeId = 0;
    QString dueDate;
};

/// E12-H：每日学习总结（落库 daily_summaries.payload_json，可重复生成覆盖）。
struct DailySummary
{
    qint64 subjectId = 0;
    QDate date;
    int tasksPlanned = 0;
    int tasksCompleted = 0;
    int lessonsCompleted = 0;
    int attemptCount = 0;
    int correctAttempts = 0;
    int accuracyPercent = 0; ///< 当日无作答时为 0，另以 hasAttempts 区分
    bool hasAttempts = false;
    int dueReviews = 0;      ///< 截至当日到期（含逾期）
    int overdueReviews = 0;  ///< 当日之前已逾期
    int lessonsMastered = 0; ///< 主题累计已掌握课时
    int lessonsNeedsReview = 0; ///< 主题累计需回顾课时
    QStringList weakKnowledge;  ///< 薄弱知识点（名称，来自 MasteryService）
    QStringList recommendations;
    QString payloadJson;
};

} // namespace domain
} // namespace kf
