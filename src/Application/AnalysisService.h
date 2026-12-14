#pragma once

#include <QDate>

#include "Application/MasteryService.h"
#include "Application/ReviewService.h"
#include "Application/StatsService.h"
#include "Domain/Analysis.h"
#include "Domain/AppError.h"
#include "Infrastructure/AnalysisRepository.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/SubjectRepository.h"

namespace kf
{
namespace application
{

/**
 * @brief B10 学习分析用例编排（热力图 / 正确率趋势 / 薄弱项 / 复习统计）。
 *
 * 口径：
 *  - 热力图是**记录聚合**，无活动日补 0 属于「确定没有学习」，不是编造；
 *  - 趋势只画**答题正确率**：B07 只存掌握度快照，没有历史序列，
 *    所以不画「掌握度曲线」，避免把代理指标冒充模型输出；
 *  - 样本不足的日期不出点，缺口写进 `gaps`；
 *  - 薄弱项直接复用 B07 的判定（非证据不足且分数 < 0.55），
 *    不在分析层重新定义「薄弱」。
 */
class AnalysisService
{
public:
    explicit AnalysisService(infra::Database &db);

    /// @param days 统计区间天数（含今天），取值 1..365。
    domain::AppError analyze(qint64 subjectId, const QDate &today, int days,
                             domain::AnalysisResult *out);

    /// 便捷重载：最近 30 天。
    domain::AppError analyze(qint64 subjectId, domain::AnalysisResult *out);

    /// 趋势点所需的最小答题样本数（低于该值的日期不出点）。
    static int minSamplesPerPoint() { return 3; }

private:
    infra::AnalysisRepository m_repo;
    infra::SubjectRepository m_subjects;
    MasteryService m_mastery;
    ReviewService m_review;
    StatsService m_stats;
};

} // namespace application
} // namespace kf
