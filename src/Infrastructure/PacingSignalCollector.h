#pragma once

#include <QDate>
#include <QList>
#include <QString>

#include "Domain/AppError.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace infra
{

/**
 * @brief B12 一条任务样本（计划 vs 实际）。
 *
 * `actualSeconds = 0` 表示没有已完成的学习记录：它参与「完成率」，
 * 但**不参与**「耗时比」——没有实际耗时就不能声称任务吃力。
 */
struct PacingTaskSample
{
    QDate date;
    int plannedMinutes = 0;
    bool completed = false;
    int actualSeconds = 0;
};

/// 一条答题样本（窗口内）。
struct PacingAnswerSample
{
    QDate date;
    bool correct = false;
    qint64 knowledgeId = 0;
};

/// 一次学习会话样本（窗口内）。
struct PacingSessionSample
{
    QDate date;
    int seconds = 0;
};

/// 一个知识点的窗口内错误聚合。
struct PacingFailSample
{
    qint64 knowledgeId = 0;
    QString knowledgeName;
    int estimatedMinutes = 0;
    int failures = 0;
};

/**
 * @brief 评估所需的全部原始数据（由 SQL 取一次，计算层纯函数消费）。
 */
struct PacingInputs
{
    qint64 subjectId = 0;
    QDate windowStart;
    QDate windowEnd;
    int dailyMinutes = 45;       ///< 当前 active 计划的每日分钟；无计划时用默认 45

    QList<PacingTaskSample> tasks;
    QList<PacingAnswerSample> answers;
    QList<PacingSessionSample> sessions;
    QList<PacingFailSample> fails;

    int baselineAttempts = 0;    ///< 全量答题数（不限窗口）
    int baselineCorrect = 0;
    int learningDaysLast7 = 0;
    int learningDaysPrev7 = 0;
    bool hasActivePlan = false;
};

/**
 * @brief B12 原始数据采集（只读 SQL）。
 *
 * 异常数据（负耗时、时间倒流）在 SQL 层就被排除，并计入 `droppedAnomalies`，
 * 让「结果为什么和记录数不一致」有据可查（算法文档 §2.8）。
 */
class PacingSignalCollector
{
public:
    explicit PacingSignalCollector(Database &db);

    domain::AppError collect(qint64 subjectId, const QDate &today, int windowDays,
                             PacingInputs *out, int *droppedAnomalies = nullptr);

private:
    Database &m_db;
};

} // namespace infra
} // namespace kf
