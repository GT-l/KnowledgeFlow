#include "TfidfTermExtractor.h"

#include <algorithm>
#include <cmath>

namespace kf
{
namespace infra
{

QString TfidfTermExtractor::name() const
{
    return QStringLiteral("tfidf");
}

QString TfidfTermExtractor::version() const
{
    return QStringLiteral("1.0.0");
}

QList<domain::TermScore> TfidfTermExtractor::extract(
    const domain::TermStatistics &statistics,
    const domain::TermExtractionOptions &options) const
{
    QList<domain::TermScore> scores;
    const int documentCount = statistics.documentCount;
    if (documentCount <= 0)
        return scores;

    QList<int> documentTotals;
    documentTotals.reserve(statistics.documentTermCounts.size());
    for (const QHash<QString, int> &counts : statistics.documentTermCounts)
    {
        int total = 0;
        for (auto it = counts.constBegin(); it != counts.constEnd(); ++it)
            total += it.value();
        documentTotals.append(total);
    }

    double maxScore = 0.0;
    for (auto it = statistics.termFrequency.constBegin();
         it != statistics.termFrequency.constEnd(); ++it)
    {
        const QString &term = it.key();
        const int df = statistics.documentFrequency.value(term);
        if (df < options.minDocumentFrequency)
            continue;
        if (it.value() < options.minTermFrequency)
            continue;

        const double idf = std::log((static_cast<double>(documentCount) + 1.0)
                                    / (static_cast<double>(df) + 1.0))
                                   + 1.0;
        double tfidf = 0.0;
        for (int docIndex = 0; docIndex < documentCount; ++docIndex)
        {
            const int count = statistics.documentTermCounts.at(docIndex).value(term);
            if (count == 0)
                continue;
            const int total = qMax(1, documentTotals.at(docIndex));
            tfidf += (static_cast<double>(count) / static_cast<double>(total)) * idf;
        }
        if (tfidf < options.minScore)
            continue;

        domain::TermScore score;
        score.term = term;
        score.tfidf = tfidf;
        score.score = tfidf;
        score.termFrequency = it.value();
        score.documentFrequency = df;
        score.algorithm = name();
        score.algorithmVersion = version();
        scores.append(score);
        maxScore = qMax(maxScore, tfidf);
    }

    if (maxScore > 0.0)
    {
        for (domain::TermScore &score : scores)
        {
            // FIX-02 F-12：额外暴露归一化分，混合层必须用它加权（原始分量级 1~10）。
            score.tfidfNormalized = score.tfidf / maxScore;
            score.score = score.tfidfNormalized;
        }
    }

    std::sort(scores.begin(), scores.end(),
              [](const domain::TermScore &a, const domain::TermScore &b) {
                  if (a.score != b.score)
                      return a.score > b.score;
                  return a.term < b.term;
              });
    return scores;
}

} // namespace infra
} // namespace kf
