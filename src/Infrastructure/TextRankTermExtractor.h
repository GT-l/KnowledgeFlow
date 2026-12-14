#pragma once

#include <QList>

#include "Domain/Nlp.h"

namespace kf
{
namespace infra
{

/**
 * @brief A07 TextRank 术语打分（基于共现图的幂迭代）。
 *
 * 公式（透明、可复算）：
 *   PR(i) = (1 - d) + d · Σ_{j ∈ In(i)} [ w(j,i) / Σ_{k ∈ Out(j)} w(j,k) ] · PR(j)
 *   d = 0.85，窗口 window = 5，迭代上限 100，收敛阈值 Σ|ΔPR| < 1e-6。
 * 节点按术语字典序遍历，保证结果可重复。
 * 归一化结果写入 TermScore::textRankNormalized（FIX-02 F-12：混合层必须用归一化分加权）。
 */
class TextRankTermExtractor : public domain::ITermExtractor
{
public:
    static constexpr int kWindowSize = 5;
    static constexpr double kDamping = 0.85;
    static constexpr int kMaxIterations = 100;
    static constexpr double kConvergenceEpsilon = 1e-6;

    QList<domain::TermScore> extract(const domain::TermStatistics &statistics,
                                      const domain::TermExtractionOptions &options) const override;
    QString name() const override;
    QString version() const override;
};

} // namespace infra
} // namespace kf
