#pragma once

#include <QDate>
#include <QList>
#include <QString>
#include <QStringList>

#include "Domain/Mastery.h"
#include "Domain/Review.h"
#include "Domain/Stats.h"

namespace kf
{
namespace domain
{

/**
 * @brief B10 单日学习活动（热力图单元格的真实数据来源）。
 *
 * 口径：
 *  - `studySeconds` / `tasksCompleted` 只统计**已完成**的学习记录与任务；
 *  - `answered` / `correct` 来自 question_records（答题流水），不是题目自身字段；
 *  - 日期按记录时间戳的 **UTC 日期** 聚合（`date(started_at)`）。跨时区用户可能
 *    看到 ±1 天的偏移，这是已知限制，不用本地时间猜测以避免「同一数据库在不同
 *    机器上热力图不同」。
 */
struct ActivityDay
{
    QDate date;
    int studySeconds = 0;
    int studyMinutes = 0;   ///< studySeconds / 60（向下取整，展示用）
    int tasksCompleted = 0;
    int answered = 0;
    int correct = 0;
};

/**
 * @brief B10 掌握趋势点。
 *
 * **诚实边界**：B07 只持久化「当前掌握度快照」，没有历史序列。因此这里给出的是
 * **每日答题正确率**（掌握度的可观测代理），不是「掌握度历史曲线」。样本不足的
 * 日期不出点，缺口写进 `AnalysisResult::gaps`，不为了曲线连续而插值。
 */
struct AccuracyPoint
{
    QDate date;
    int answered = 0;
    int correct = 0;
    double accuracyPercent = 0.0;
};

/**
 * @brief B10 学习分析结果（热力图 + 趋势 + 薄弱项 + 复习统计 + 总览）。
 */
struct AnalysisResult
{
    qint64 subjectId = 0;
    QDate fromDate;
    QDate toDate;

    QList<ActivityDay> days;        ///< 区间内**每一天**（无活动日补 0，不是编造数据）
    int maxStudyMinutes = 0;
    int activeDays = 0;             ///< 有学习或答题活动的天数
    int totalStudyMinutes = 0;
    int totalCompletedTasks = 0;

    QList<AccuracyPoint> accuracyTrend;
    QList<MasteryScore> weakPoints;
    ReviewStats review;
    StatsSummary summary;

    QStringList gaps;               ///< 数据缺口说明（空 = 无明显缺口）
    QString algorithm;
    QString algorithmVersion;
};

} // namespace domain
} // namespace kf
