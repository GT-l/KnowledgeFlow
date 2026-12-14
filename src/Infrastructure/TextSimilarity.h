#pragma once

#include "Domain/Dedup.h"

namespace kf
{
namespace infra
{

/**
 * @brief B01 文本相似度（纯函数，无状态，可离线复现）。
 *
 * 输入：两段待比较文本；输出：SimilarityResult（分数 + 命中方式）。
 * 算法（b01-sim-v2）：
 *  - 先做 B01 术语归一（b01-norm-v2，保留 + # . / 等有语义符号）；
 *  - 归一后完全相同记 1.0；
 *  - 中文/无空格文本：字符二元组 Dice 系数；
 *  - 含空格文本：词元 Jaccard；
 *  - 最终分数取两者最大值，避免单一路径对混合语言失真；
 *  - **符号记号不一致时降权**（FIX-02 F-07）：两侧带符号词元集合不同
 *    （如 C++ 与 C、C# 与 C、.NET 与 NET）说明指向不同技术实体，
 *    相似度乘 0.5，使其低于默认阈值 0.72，不再生成满分「可能重复」建议。
 *
 * 前置条件：输入可为空（返回 0）。复杂度 O(n+m)。
 * 失败/低置信度：分数接近阈值时只代表「可能重复」，必须由用户确认；
 * 别名表未覆盖的同义表达可能漏检，不做猜测性合并。
 */
class TextSimilarity
{
public:
    static QString version();
    static domain::SimilarityResult score(const QString &left, const QString &right,
                                          bool aliasesEnabled = true);
    static double scoreValue(const QString &left, const QString &right,
                             bool aliasesEnabled = true);

private:
    TextSimilarity() = delete;
};

} // namespace infra
} // namespace kf
