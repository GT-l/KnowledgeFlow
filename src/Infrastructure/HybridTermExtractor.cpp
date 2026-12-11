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
    return QStringLiteral("1.0.0");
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
        score.score = weightTfidf * score.tfidf + weightTextRank * score.textRank;
        score.algorithm = name();
        score.algorithmVersion = version();
        if (score.score < options.minScore)
            continue;
        scores.append(score);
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
