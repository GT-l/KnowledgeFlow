#pragma once

#include <QHash>
#include <QList>

#include "Domain/Nlp.h"
#include "Infrastructure/TextRankTermExtractor.h"
#include "Infrastructure/TfidfTermExtractor.h"

namespace kf
{
namespace infra
{

/**
 * @brief A07 混合术语打分：TF-IDF 与 TextRank 的加权组合（hybrid-tfidf-textrank 2.0.0）。
 *
 *   score(t) = w₁ · tfidf_norm(t) + w₂ · textrank_norm(t)
 *
 * 默认权重 w₁ = 0.6、w₂ = 0.4（TermExtractionOptions 可配置）。
 * tfidf_norm / textrank_norm 取自两个子提取器额外暴露的归一化字段
 * （TermScore::tfidfNormalized / TermScore::textRankNormalized，0~1）；
 * FIX-02 F-12 之前实现取的是原始分（TF-IDF 量级 1~10、TextRank PR 值量级 1e-4），
 * TextRank 项被淹没两个数量级，混合评分退化成纯 TF-IDF。
 * 最终 score 再按语料内最大值归一到 [0,1]（最高分 = 1），与 confidence 同口径。
 * 当语料无法构造共现图（TextRank 结果为空）时自动退化为纯 TF-IDF，
 * 不伪造 TextRank 贡献。
 */
class HybridTermExtractor : public domain::ITermExtractor
{
public:
    HybridTermExtractor();

    QList<domain::TermScore> extract(const domain::TermStatistics &statistics,
                                      const domain::TermExtractionOptions &options) const override;
    QString name() const override;
    QString version() const override;

private:
    TfidfTermExtractor m_tfidf;
    TextRankTermExtractor m_textRank;
};

} // namespace infra
} // namespace kf
