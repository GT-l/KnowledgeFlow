#pragma once

#include <QDate>
#include <QList>

#include "Domain/Analysis.h"
#include "Domain/AppError.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace infra
{

using domain::AppError;
using domain::ErrorCode;

/**
 * @brief B10 学习分析聚合查询（只读）。
 *
 * 所有聚合都在 SQL 里完成，Application 层不再手写 SQL（沿用 FIX-05 F-37 的分层口径）。
 * 时间戳列（study_records.started_at / question_records.answered_at）是 ISO 8601 UTC，
 * 用 SQLite 的 `date()` 取日期部分；daily_tasks.date 本身即 `YYYY-MM-DD`。
 *
 * 三个来源分开取（学习时长 / 完成任务 / 答题），由上层按日期合并：
 * 合成一条 UNION 会让「某天只有答题没有学习」这类事实难以如实表达。
 */
class AnalysisRepository
{
public:
    explicit AnalysisRepository(Database &db);

    /// 区间内每个有学习记录的日期的已完成学习秒数。
    AppError dailyStudySeconds(qint64 subjectId, const QDate &from, const QDate &to,
                               QList<domain::ActivityDay> *out);

    /// 区间内每个日期的**已完成**任务数（daily_tasks.status='completed'）。
    AppError dailyCompletedTasks(qint64 subjectId, const QDate &from, const QDate &to,
                                 QList<domain::ActivityDay> *out);

    /// 区间内每个日期的答题数与答对数。
    AppError dailyAnswers(qint64 subjectId, const QDate &from, const QDate &to,
                          QList<domain::ActivityDay> *out);

    /// 区间内是否有任何学习记录或答题流水（用于「完全没有数据」的说明）。
    AppError hasAnyActivity(qint64 subjectId, const QDate &from, const QDate &to,
                            bool *out);

private:
    Database &m_db;
};

} // namespace infra
} // namespace kf
