#include "EvaluationMetrics.h"

#include <QSet>
#include <QString>

namespace kf
{
namespace infra
{

namespace
{

struct PredictionSpan
{
    QString docId;
    QString term;
    int start = 0;
    int length = 0;
    bool used = false;
};

double overlapRatio(const domain::EvaluationLabel &label, const PredictionSpan &prediction)
{
    if (label.length <= 0 || prediction.length <= 0)
        return 0.0;
    const int labelStart = label.start;
    const int labelEnd = label.start + label.length;
    const int predStart = prediction.start;
    const int predEnd = prediction.start + prediction.length;
    const int intersection = qMax(0, qMin(labelEnd, predEnd) - qMax(labelStart, predStart));
    return static_cast<double>(intersection) / static_cast<double>(label.length);
}

} // namespace

domain::EvaluationConfusion EvaluationMetrics::evaluateTerms(
    const QList<domain::TermDocument> &documents,
    const domain::TermStatistics &statistics,
    const QList<domain::TermScore> &predicted,
    const QList<domain::EvaluationLabel> &labels,
    double overlapThreshold)
{
    QSet<QString> predictedTerms;
    for (const domain::TermScore &score : predicted)
    {
        if (!score.term.isEmpty())
            predictedTerms.insert(score.term);
    }

    QList<PredictionSpan> spans;
    const int docCount = qMin(documents.size(), statistics.documentSpans.size());
    for (int i = 0; i < docCount; ++i)
    {
        for (const domain::TermSpan &span : statistics.documentSpans.at(i))
        {
            if (predictedTerms.contains(span.term))
            {
                PredictionSpan item;
                item.docId = documents.at(i).id;
                item.term = span.term;
                item.start = span.start;
                item.length = span.length;
                spans.append(item);
            }
        }
    }

    int tp = 0;
    int fn = 0;
    for (const domain::EvaluationLabel &label : labels)
    {
        if (!label.isKnowledgePoint)
            continue;
        bool matched = false;
        for (PredictionSpan &span : spans)
        {
            if (span.used || span.docId != label.docId || span.term != label.term)
                continue;
            if (overlapRatio(label, span) >= overlapThreshold)
            {
                span.used = true;
                matched = true;
                break;
            }
        }
        if (matched)
            ++tp;
        else
            ++fn;
    }

    int fp = 0;
    for (const PredictionSpan &span : spans)
        if (!span.used)
            ++fp;

    return domain::EvaluationConfusion::fromCounts(tp, fp, fn);
}

} // namespace infra
} // namespace kf
