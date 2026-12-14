#pragma once

#include <QList>

#include "Domain/Nlp.h"

namespace kf
{
namespace infra
{

/**
 * @brief A07 TF-IDF 术语打分。
 *
 * 公式（透明、可复算）：
 *   tf(t,d)  = count(t,d) / Σ_t' count(t',d)
 *   idf(t)   = ln((N + 1) / (df(t) + 1)) + 1
 *   tfidf(t) = Σ_d tf(t,d) · idf(t)
 * 最终按语料内最大值归一化到 [0,1]。
 * 归一化结果同时写入 TermScore::tfidfNormalized（FIX-02 F-12：混合层必须用归一化分加权）。
 */
class TfidfTermExtractor : public domain::ITermExtractor
{
public:
    QList<domain::TermScore> extract(const domain::TermStatistics &statistics,
                                      const domain::TermExtractionOptions &options) const override;
    QString name() const override;
    QString version() const override;
};

} // namespace infra
} // namespace kf
