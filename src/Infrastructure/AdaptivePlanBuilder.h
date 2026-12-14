#pragma once

#include "Domain/AdaptivePlan.h"

namespace kf
{
namespace infra
{

/**
 * @brief B08 自适应计划重排（纯计算，不碰数据库）。
 *
 * 规则（版本 b08-adaptive-v1）：
 *  - **保留**已完成任务与用户锁定任务：不删除、不改期，并占用当日预算；
 *  - 到期复习优先：先按复习预算排复习，复习排不下时**硬排并标记超载**
 *    （复习有时效性，宁可超载也不静默丢掉）；
 *  - 新知识按「重要性高 → 掌握度低 → 时长小 → id 升序」排序；
 *  - 依赖约束：前置必须已完成、已掌握、或排在**更早**的日期；
 *  - 已有循环依赖的节点不排，统计 `blockedByCycle`（需先在 B04 修复）；
 *  - 掌握度已达标（非不确定且 ≥ 阈值）不再排新学，计入 `skippedMastered`；
 *  - 排不下的新知识如实计数，不静默丢弃。
 */
class AdaptivePlanBuilder
{
public:
    static domain::AdaptivePlanResult build(const domain::AdaptivePlanInput &input,
                                            const domain::AdaptivePlanOptions &options);

    /// 差异的人类可读摘要（预览/历史共用）。
    static QString describeDiff(const domain::PlanDiff &diff);
};

} // namespace infra
} // namespace kf
