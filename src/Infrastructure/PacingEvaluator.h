#pragma once

#include "Domain/Pacing.h"
#include "Infrastructure/PacingSignalCollector.h"

namespace kf
{
namespace infra
{

/**
 * @brief B12 学习状态判定（纯函数，不读库、不读系统时间）。
 *
 * 输入 = 采集好的样本，输出 = 状态 + 置信度 + 全量信号 + 调量建议。
 * 同一输入必然同一输出；任何结论都能在 `signals` 里指到原始数字
 * （`docs/ALGO_ADAPTIVE_PACING_V1.md` §2）。
 */
class PacingEvaluator
{
public:
    static domain::PacingAssessment evaluate(const PacingInputs &inputs,
                                            const domain::PacingOptions &options);
};

} // namespace infra
} // namespace kf
