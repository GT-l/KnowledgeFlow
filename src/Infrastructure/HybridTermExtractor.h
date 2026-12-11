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
 * @brief A07 混合术语打分：TF-IDF 与 TextRank 的加权组合。
 *
 *   score(t) = w₁ · tfidf_norm(t) + w₂ · textrank_norm(t)
 *
 * 默认权重 w₁ = 0.6、w₂ = 0.4（TermExtractionOptions 可配置）。
 * 当语料无法构造共现图（TextRank 结果为空）时自动退化为纯 TF-IDF，
 * 并把实际权重记录在 algorithm 字段里，不伪造 TextRank 贡献。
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
