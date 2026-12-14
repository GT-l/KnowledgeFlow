#pragma once

#include <QList>

#include "Domain/QuizComposition.h"

namespace kf
{
namespace infra
{

/**
 * @brief B09 组卷器（纯计算）。
 *
 * 设计约束（与 B04/B05/B08 的纯计算器一致）：
 *  - **不访问数据库**、不读系统时间、不用随机设备：同输入必得同输出；
 *  - 随机性只来自 options.seed（std::mt19937 是标准算法，跨平台结果一致，
 *    因此试卷可以按 seed 复现，也可以在测试里断言确定的题目序列）；
 *  - 覆盖优先：先把知识点铺开（每个知识点轮流取一道），再回头补题；
 *  - 缺口必须如实报告：题池不足、难度区间为空、题量不足以达标覆盖率，
 *    三种情况都要给出原因与数字，**不允许**静默少给题。
 */
class QuizComposer
{
public:
    /**
     * @param pool              已按范围取出的候选题目（顺序不作为输入语义，内部按 id 排序）
     * @param options           组卷参数
     * @param scopeKnowledge    范围内的知识点总数（覆盖率分母；0 表示无法计算）
     */
    static domain::ComposedPaper compose(QList<domain::Question> pool,
                                         const domain::QuizCompositionOptions &options,
                                         int scopeKnowledge);

    /// 难度蓝图展开成「每题目标难度」序列（长度 = count；蓝图无效时返回空）。
    static QList<int> difficultyTargets(const domain::QuizCompositionOptions &options);
};

} // namespace infra
} // namespace kf
