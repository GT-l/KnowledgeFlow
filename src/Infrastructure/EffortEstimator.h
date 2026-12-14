#pragma once

#include "Domain/Effort.h"

namespace kf
{
namespace infra
{

/**
 * @brief B05 难度/工作量评估的纯算法实现（不碰数据库）。
 *
 * 设计约束：
 *  - 单调：任何特征变大，score 不减；score 变大，难度不降、分钟不减。
 *  - 可解释：每个特征的 raw / normalized / weight / contribution 全部输出。
 *  - 诚实：数据缺口不只影响分数，还直接压低 confidence 并列出缺口原因。
 *  - 确定性：无随机、无时间依赖（时间戳仅作记录），同一输入必然同一输出。
 */
class EffortEstimator
{
public:
    /// 权重归一化；非法配置（全 0/负数）退回默认权重并在 explanation 中说明。
    static domain::EffortWeights normalizedWeights(const domain::EffortWeights &weights);

    /// 1–5 难度分档（阈值固定，便于回归）。
    static int difficultyForScore(double score);

    /// 单条评估。
    static domain::EffortEstimate estimate(const domain::EffortFacts &facts,
                                           const domain::EffortOptions &options);
};

} // namespace infra
} // namespace kf
