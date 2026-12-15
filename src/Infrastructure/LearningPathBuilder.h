#pragma once

#include "Domain/LearningPath.h"

namespace kf
{
namespace infra
{

/**
 * @brief C04 学习路径构建器（纯计算，不碰数据库、不读时间、不用随机）。
 *
 * 输入 PathInput，输出 PathResult。同一输入（含相同顺序）逐字节同结果。
 *
 * 算法：
 *  1. 校验目标：不在主题知识点全集内的目标计入 missingTargets，不静默丢；
 *  2. 前置闭包：从有效目标出发沿边反向 BFS 收集全部前置（可配置关闭）；
 *  3. 已掌握剪枝：非 uncertain 且 mastery ≥ threshold 的节点，连同其
 *     全部上游一起从「待学集合」移除，但保留为 skip 步骤（如实告诉用户跳过了什么）；
 *  4. 拓扑序：在待学集合上 Kahn 排序，同层按 id 升序；环上/被环阻塞的节点
 *     计入 cycleBlocked 并阻断（hasCycle=true），不硬排；
 *  5. 截断：超过 maxSteps 的步骤只计数，不撑爆输出。
 *
 * 已掌握剪枝的「连上游一起跳过」依据：一个知识点已掌握，意味着它的前置
 * 必然已经学过（否则不可能掌握），再去补它的前置是浪费用户时间。
 */
class LearningPathBuilder
{
public:
    static domain::PathResult build(const domain::PathInput &input,
                                    const domain::PathOptions &options);
};

} // namespace infra
} // namespace kf
