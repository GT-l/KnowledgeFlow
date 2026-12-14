#pragma once

#include <QList>
#include <QString>

#include "Domain/AppError.h"
#include "Domain/Pacing.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace infra
{

/**
 * @brief B12 学习状态评估仓储（`pacing_assessments`，schema v14）。
 *
 * 每次评估全量落库（窗口、信号原始值、结论、调量建议、算法版本）：
 * 「为什么调量」必须能回看，不留无法解释的结论（`ALGO_ADAPTIVE_PACING_V1.md` §2.5-3）。
 */
class PacingRepository
{
public:
    explicit PacingRepository(Database &db);

    /// 写入一次评估；`createdAt` 为空时用当前 UTC 时间。
    AppError insert(const domain::PacingAssessment &assessment, qint64 *outId = nullptr);

    /// 最近一次评估；无记录返回 NotFound（调用方据此显示「尚未评估」）。
    AppError latest(qint64 subjectId, domain::PacingAssessment *out);

    /// 历史评估（新的在前）；用于「可撤销 / 可复查」。
    AppError list(qint64 subjectId, int limit, QList<domain::PacingAssessment> *out);

    /// 某主题的评估条数（测试与统计用）。
    AppError count(qint64 subjectId, int *out);

private:
    Database &m_db;
};

} // namespace infra
} // namespace kf
