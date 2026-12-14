#pragma once

#include "Domain/Mastery.h"

namespace kf
{
namespace infra
{

/**
 * @brief B07 掌握度计算（纯函数）。
 *
 * 公式（版本 b07-mastery-v1）：
 *    accuracy       = (correct + prior×priorWeight) / (attempts + priorWeight)
 *    recentAccuracy = (recentCorrect + prior) / (recentAttempts + 1)
 *    reviewQuality  = avgQuality / 5（无复习记录 → prior）
 *    base = 0.55×accuracy + 0.30×recentAccuracy + 0.15×reviewQuality
 *    score = prior + (base − prior) × recencyFactor
 *
 *  - 贝叶斯收缩：2 次全对不会直接给 1.0（证据少就该靠近先验）；
 *  - 近期表现单独一项：早期正确、最近全错不该仍显示「熟练」；
 *  - 衰减：超过 staleDays 未活动，按 21 天半衰期把分数拉回先验；
 *  - 置信度：答题证据权重最高，复习与学习只是补充；答题不足时封顶 0.6。
 */
class MasteryCalculator
{
public:
    static domain::MasteryScore compute(const domain::MasteryEvidence &evidence,
                                        const domain::MasteryOptions &options);

    /// 等级标签（与 uncertain 联动：证据不足优先）。
    static QString levelFor(double score, bool uncertain);

    /// 把若干条证据算成一次批量结果（不做持久化）。
    static domain::MasteryResult computeAll(const QList<domain::MasteryEvidence> &evidence,
                                            const domain::MasteryOptions &options,
                                            qint64 subjectId);
};

} // namespace infra
} // namespace kf
