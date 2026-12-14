#include "HybridTermExtractor.h"

#include <algorithm>

namespace kf
{
namespace infra
{

HybridTermExtractor::HybridTermExtractor()
    : m_tfidf(), m_textRank()
{
}

QString HybridTermExtractor::name() const
{
    return QStringLiteral("hybrid-tfidf-textrank");
}

QString HybridTermExtractor::version() const
{
    // FIX-02 F-12：评分口径改为「归一化分加权 + 最终归一到 [0,1]」，语义变化 → 主版本升级。
    return QStringLiteral("2.0.0");
}

QList<domain::TermScore> HybridTermExtractor::extract(
    const domain::TermStatistics &statistics,
    const domain::TermExtractionOptions &options) const
{
    const QList<domain::TermScore> tfidfScores = m_tfidf.extract(statistics, options);
    const QList<domain::TermScore> textRankScores = m_textRank.extract(statistics, options);

    QHash<QString, domain::TermScore> merged;
    for (const domain::TermScore &score : tfidfScores)
        merged.insert(score.term, score);
    for (const domain::TermScore &score : textRankScores)
    {
        auto it = merged.find(score.term);
        if (it == merged.end())
        {
            merged.insert(score.term, score);
            continue;
        }
        it->textRank = score.textRank;
        it->textRankNormalized = score.textRankNormalized;
    }

    double weightTfidf = options.tfidfWeight;
    double weightTextRank = options.textRankWeight;
    if (textRankScores.isEmpty())
    {
        // 共现图不可用：退化为纯 TF-IDF，并在算法名里如实标注
        weightTfidf = 1.0;
        weightTextRank = 0.0;
    }
    else
    {
        const double sum = weightTfidf + weightTextRank;
        if (sum > 0.0)
        {
            weightTfidf /= sum;
            weightTextRank /= sum;
        }
        else
        {
            weightTfidf = 1.0;
            weightTextRank = 0.0;
        }
    }

    QList<domain::TermScore> scores;
    scores.reserve(merged.size());
    for (auto it = merged.constBegin(); it != merged.constEnd(); ++it)
    {
        domain::TermScore score = it.value();
        // FIX-02 F-12：用两个子提取器的**归一化分**加权。
        // 旧实现取原始分：TF-IDF 量级 1~10、TextRank PR 值量级 1e-4，
        // TextRank 项被淹没两个数量级，混合评分退化成纯 TF-IDF。
        score.score = weightTfidf * score.tfidfNormalized
                    + weightTextRank * score.textRankNormalized;
        score.algorithm = name();
        score.algorithmVersion = version();
        scores.append(score);
    }

    // FIX-02 F-12：最终分数归一到 [0,1]（最高分 = 1），与 confidence 口径一致。
    // 归一化是等比缩放，不改变排序。
    double maxScore = 0.0;
    for (const domain::TermScore &score : scores)
        maxScore = qMax(maxScore, score.score);
    if (maxScore > 0.0)
    {
        for (domain::TermScore &score : scores)
            score.score = score.score / maxScore;
    }

    // minScore 过滤放在归一化之后：过滤口径与对外分数（0~1）一致。
    if (options.minScore > 0.0)
    {
        QList<domain::TermScore> kept;
        for (const domain::TermScore &score : scores)
            if (score.score >= options.minScore)
                kept.append(score);
        scores = kept;
    }

    std::sort(scores.begin(), scores.end(),
              [](const domain::TermScore &a, const domain::TermScore &b) {
                  if (a.score != b.score)
                      return a.score > b.score;
                  return a.term < b.term;
              });

    if (options.maxTerms > 0 && scores.size() > options.maxTerms)
        scores = scores.mid(0, options.maxTerms);
    return scores;
}

} // namespace infra
} // namespace kf
