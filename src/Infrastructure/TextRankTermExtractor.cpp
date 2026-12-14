#include "TextRankTermExtractor.h"

#include <QMap>
#include <QSet>

#include <algorithm>

namespace kf
{
namespace infra
{

QString TextRankTermExtractor::name() const
{
    return QStringLiteral("textrank");
}

QString TextRankTermExtractor::version() const
{
    return QStringLiteral("1.0.0");
}

QList<domain::TermScore> TextRankTermExtractor::extract(
    const domain::TermStatistics &statistics,
    const domain::TermExtractionOptions &options) const
{
    QList<domain::TermScore> scores;
    if (statistics.documentCount <= 0)
        return scores;

    // ---- 共现图（无向）----
    QMap<QString, QMap<QString, double>> graph;
    for (const QString &term : statistics.termFrequency.keys())
        graph[term];

    for (const QList<domain::TermSpan> &spans : statistics.documentSpans)
    {
        for (int i = 0; i < spans.size(); ++i)
        {
            for (int offset = 1; offset <= kWindowSize; ++offset)
            {
                const int j = i + offset;
                if (j >= spans.size())
                    break;
                const QString &left = spans.at(i).term;
                const QString &right = spans.at(j).term;
                if (left == right)
                    continue;
                graph[left][right] += 1.0;
                graph[right][left] += 1.0;
            }
        }
    }

    // ---- 幂迭代 ----
    const int nodeCount = graph.size();
    if (nodeCount == 0)
        return scores;

    QMap<QString, double> scoresMap;
    for (const QString &node : graph.keys())
        scoresMap[node] = 1.0 / static_cast<double>(nodeCount);

    for (int iteration = 0; iteration < kMaxIterations; ++iteration)
    {
        QMap<QString, double> next = scoresMap;
        double delta = 0.0;
        for (const QString &node : graph.keys())
        {
            double incoming = 0.0;
            for (auto edge = graph.constBegin(); edge != graph.constEnd(); ++edge)
            {
                const QString &neighbour = edge.key();
                if (!edge.value().contains(node))
                    continue;
                double outSum = 0.0;
                for (auto weight = edge.value().constBegin();
                     weight != edge.value().constEnd(); ++weight)
                    outSum += weight.value();
                if (outSum <= 0.0)
                    continue;
                incoming += (edge.value().value(node) / outSum) * scoresMap.value(neighbour);
            }
            const double updated = (1.0 - kDamping) + kDamping * incoming;
            delta += std::abs(updated - scoresMap.value(node));
            next[node] = updated;
        }
        scoresMap = next;
        if (delta < kConvergenceEpsilon)
            break;
    }

    double maxScore = 0.0;
    for (const QString &node : scoresMap.keys())
        maxScore = qMax(maxScore, scoresMap.value(node));

    for (const QString &term : scoresMap.keys())
    {
        const int df = statistics.documentFrequency.value(term);
        if (df < options.minDocumentFrequency)
            continue;
        const int tf = statistics.termFrequency.value(term);
        if (tf < options.minTermFrequency)
            continue;

        domain::TermScore score;
        score.term = term;
        score.textRank = scoresMap.value(term);
        // FIX-02 F-12：额外暴露归一化分（原始 PR 值量级 1e-4，不能直接参与加权）。
        score.textRankNormalized = (maxScore > 0.0) ? score.textRank / maxScore : 0.0;
        score.score = score.textRankNormalized;
        score.termFrequency = tf;
        score.documentFrequency = df;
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
    return scores;
}

} // namespace infra
} // namespace kf
