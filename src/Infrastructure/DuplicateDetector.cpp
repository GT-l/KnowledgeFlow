#include "DuplicateDetector.h"

#include <algorithm>
#include <QHash>

#include "Infrastructure/TextSimilarity.h"

namespace kf
{
namespace infra
{

namespace
{

bool participates(const domain::KnowledgeNode &node)
{
    return !node.name.trimmed().isEmpty()
        && node.reviewStatus != domain::KnowledgeReviewStatus::Merged
        && node.reviewStatus != domain::KnowledgeReviewStatus::Archived;
}

QString comparableText(const domain::KnowledgeNode &node)
{
    QString text = node.name;
    if (!node.keywords.isEmpty())
        text += QLatin1Char(' ') + node.keywords.join(QLatin1Char(' '));
    if (!node.description.isEmpty())
        text += QLatin1Char(' ') + node.description.left(120);
    return text;
}

} // namespace

QString DuplicateDetector::version()
{
    return QStringLiteral("b01-dedup-v2");
}

QString DuplicateDetector::algorithm()
{
    return QStringLiteral("b01-dedup");
}

QList<domain::DuplicateCandidate> DuplicateDetector::detect(
    const QList<domain::KnowledgeNode> &nodes, const domain::DedupOptions &options)
{
    QList<domain::DuplicateCandidate> result;
    for (int i = 0; i < nodes.size(); ++i)
    {
        const domain::KnowledgeNode &left = nodes.at(i);
        if (!participates(left))
            continue;
        for (int j = i + 1; j < nodes.size(); ++j)
        {
            const domain::KnowledgeNode &right = nodes.at(j);
            if (!participates(right) || left.subjectId != right.subjectId)
                continue;

            domain::SimilarityResult nameSim =
                TextSimilarity::score(left.name, right.name, options.aliasesEnabled);
            domain::SimilarityResult textSim =
                TextSimilarity::score(comparableText(left), comparableText(right),
                                      options.aliasesEnabled);
            if (textSim.score > nameSim.score)
                nameSim = textSim;

            if (nameSim.score + 1e-9 < options.suggestThreshold)
                continue;

            domain::DuplicateCandidate item;
            item.subjectId = left.subjectId;
            item.sourceId = qMin(left.id, right.id);
            item.targetId = qMax(left.id, right.id);
            item.score = nameSim.score > 1.0 ? 1.0 : nameSim.score;
            item.reason = nameSim.reason;
            item.algorithm = algorithm();
            item.algorithmVersion = version();
            item.status = domain::DuplicateStatus::Suggested;
            result.append(item);
        }
    }

    std::sort(result.begin(), result.end(),
              [](const domain::DuplicateCandidate &a, const domain::DuplicateCandidate &b) {
                  if (qAbs(a.score - b.score) > 1e-9)
                      return a.score > b.score;
                  if (a.sourceId != b.sourceId)
                      return a.sourceId < b.sourceId;
                  return a.targetId < b.targetId;
              });

    QHash<qint64, int> perSource;
    QList<domain::DuplicateCandidate> capped;
    for (const domain::DuplicateCandidate &item : result)
    {
        const int used = perSource.value(item.sourceId, 0);
        if (used >= options.maxCandidatesPerSource)
            continue;
        perSource.insert(item.sourceId, used + 1);
        capped.append(item);
        if (capped.size() >= options.maxCandidates)
            break;
    }
    return capped;
}

} // namespace infra
} // namespace kf
