#pragma once

#include "Domain/AppError.h"
#include "Domain/Report.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace application
{

/**
 * @brief C06 学习报告生成（复用 B10 的真实统计，不重算）。
 *
 * 周期口径：day = 1 天、week = 7 天、month = 30 天（固定窗口，含今天）。
 * 所有数字来自 AnalysisService::analyze，报告层只做投影与格式组装。
 */
class ReportService
{
public:
    explicit ReportService(infra::Database &db);

    /// 生成报告（不落库）。today 显式传入保证可复现。
    domain::AppError generate(qint64 subjectId, domain::ReportPeriod period,
                              const QDate &today, domain::StudyReport *out);

    /// 周期对应的窗口天数（1 / 7 / 30）。
    static int windowDays(domain::ReportPeriod period);

private:
    infra::Database &m_db;
};

} // namespace application
} // namespace kf
