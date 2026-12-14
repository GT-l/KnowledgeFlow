#pragma once

#include <QDate>
#include <QList>

#include "Domain/AppError.h"
#include "Domain/Pacing.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/PacingRepository.h"
#include "Infrastructure/PacingSignalCollector.h"
#include "Infrastructure/PlanRepository.h"
#include "Infrastructure/SubjectRepository.h"

namespace kf
{
namespace application
{

/**
 * @brief B12 学习状态识别与调量建议用例编排。
 *
 * 口径（`docs/ALGO_ADAPTIVE_PACING_V1.md`）：
 *  - 只读真实流水（任务/答题/学习记录），窗口默认 14 天；
 *  - 样本不足的信号标记 `insufficient` 且**不参与判定**，绝不编造比例；
 *  - 调量只是**建议**：只降不升、只影响未来日期，落库留痕（可复查可撤销），
 *    不自动改计划——是否采纳由用户在界面上确认；
 *  - 异常记录（负耗时等）剔除并计数，结果与「没有这条记录」一致。
 */
class PacingService
{
public:
    explicit PacingService(infra::Database &db);

    /// 只计算、不落库（页面打开时的展示路径，避免每次翻页写一条评估）。
    domain::AppError preview(qint64 subjectId, const QDate &today,
                             domain::PacingAssessment *out);

    /// 计算并落库（用户显式点「评估」时调用）。
    domain::AppError assess(qint64 subjectId, const QDate &today,
                            domain::PacingAssessment *out);

    /// 最近一次落库的评估；无记录为 NotFound。
    domain::AppError latest(qint64 subjectId, domain::PacingAssessment *out);

    /// 历史评估（新的在前）。
    domain::AppError history(qint64 subjectId, int limit,
                             QList<domain::PacingAssessment> *out);

    /// 按建议重算计划的每日分钟数（**只读**，界面按钮文案用）。
    domain::AppError suggestDailyMinutes(qint64 planId,
                                         const domain::PacingAssessment &assessment,
                                         int *outMinutes);

    /// 用户确认后采纳建议：只改计划的每日分钟数并留痕；
    /// 已完成任务、历史记录与用户锁定任务一律不动（算法文档 §2.5）。
    domain::AppError applyDailyMinutes(qint64 planId, const domain::PacingAssessment &assessment,
                                       int *outMinutes);

    /// 建议分钟数 = round(当前 × factor)，只降不升，并夹在 10..480 分钟。
    static int scaleDailyMinutes(int currentMinutes, double factor);

    /// 当前生效参数（默认值 + `user_settings` 中 `pacing.*` 覆盖）。
    const domain::PacingOptions &options() const { return m_options; }

    /// 测试与后续设置界面用：直接覆盖参数（不改结论结构）。
    void setOptions(const domain::PacingOptions &options) { m_options = options; }

    /// 最近一次计算/评估中被剔除的异常记录数（负耗时等）。
    int lastDroppedAnomalies() const { return m_lastDroppedAnomalies; }

    /// 从 `user_settings` 读取参数覆盖（缺项用默认值）。
    static domain::PacingOptions loadOptions(infra::Database &db);

private:
    domain::AppError run(qint64 subjectId, const QDate &today, bool persist,
                         domain::PacingAssessment *out);

    infra::Database &m_db;
    infra::PacingSignalCollector m_collector;
    infra::PacingRepository m_repo;
    infra::PlanRepository m_plans;
    infra::SubjectRepository m_subjects;
    domain::PacingOptions m_options;
    int m_lastDroppedAnomalies = 0;
};

} // namespace application
} // namespace kf
