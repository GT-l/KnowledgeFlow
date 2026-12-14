#pragma once

#include "Domain/AppError.h"
#include "Domain/Review.h"

namespace kf
{
namespace infra
{

/**
 * @brief B06 SM-2 调度器（纯函数，不碰数据库、不读当前时间）。
 *
 * 规则（经典 SM-2，版本 b06-sm2-v1）：
 *  - quality ∈ [0,5]，< 3 视为失败：repetition 清零、间隔回到 1 天、lapses+1；
 *  - 成功：repetition 1→1 天、2→6 天、之后 `round(上次间隔 × 新 EF)`；
 *  - EF 每次更新：`EF' = EF + (0.1 − (5−q)×(0.08 + (5−q)×0.02))`，下限 1.3；
 *  - 间隔上限 `maxIntervalDays`；到期日 = 复习日 + 间隔（由调用方传入日期，
 *    不用系统时间，便于测试跨月/闰日）。
 *
 * 失败时也会更新 EF：SM-2 的 EF 是「这个知识点对你有多难」的长期量，
 * 一次失败不应把它清零；这是与「间隔归零」不同的两件事。
 */
class Sm2Scheduler
{
public:
    static domain::AppError next(const domain::ReviewState &state, int quality,
                                 const QDate &reviewDate, const domain::Sm2Options &options,
                                 domain::Sm2Outcome *out);
};

} // namespace infra
} // namespace kf
