#include "Infrastructure/KnowledgeClusterer.h"

#include <QHash>

#include <algorithm>
#include <cmath>

#include "Infrastructure/KnowledgeVectorizer.h"

namespace kf
{
namespace infra
{

namespace
{

constexpr int kMaxEvidenceTerms = 6;

struct WorkingCluster
{
    QHash<QString, double> centroidSum;
    double centroidNorm = 0.0;
    QList<int> memberIndexes;

    void add(const domain::DocumentVector &vec, int index)
    {
        for (auto it = vec.weights.cbegin(); it != vec.weights.cend(); ++it)
            centroidSum[it.key()] += it.value();
        double squareSum = 0.0;
        for (auto it = centroidSum.cbegin(); it != centroidSum.cend(); ++it)
            squareSum += it.value() * it.value();
        centroidNorm = std::sqrt(squareSum);
        memberIndexes.append(index);
    }
};

} // namespace

QString KnowledgeClusterer::algorithmName()
{
    return QStringLiteral("b02-cluster");
}

QString KnowledgeClusterer::algorithmVersion()
{
    return QStringLiteral("b02-cluster-v1");
}

QList<domain::ClassificationCluster> KnowledgeClusterer::cluster(
    const QList<domain::DocumentVector> &vectors,
    const domain::ClassificationOptions &options) const
{
    QList<domain::ClassificationCluster> result;

    // 1. 排序：特征多的先做种子；平局按 id，保证可复现。
    QList<int> order;
    order.reserve(vectors.size());
    for (int i = 0; i < vectors.size(); ++i)
    {
        if (!vectors.at(i).isEmpty())
            order.append(i);
    }
    if (order.isEmpty())
        return result;

    std::sort(order.begin(), order.end(), [&vectors](int a, int b) {
        const domain::DocumentVector &va = vectors.at(a);
        const domain::DocumentVector &vb = vectors.at(b);
        if (va.weights.size() != vb.weights.size())
            return va.weights.size() > vb.weights.size();
        return va.knowledgeId < vb.knowledgeId;
    });

    // 2. 贪心分配。
    QList<WorkingCluster> clusters;
    for (const int index : order)
    {
        const domain::DocumentVector &vec = vectors.at(index);
        int bestCluster = -1;
        double bestSimilarity = 0.0;

        for (int c = 0; c < clusters.size(); ++c)
        {
            if (clusters.at(c).memberIndexes.size() >= options.maxClusterSize)
                continue;
            const double similarity = KnowledgeVectorizer::cosine(
                vec.weights, vec.norm, clusters.at(c).centroidSum,
                clusters.at(c).centroidNorm);
            if (similarity > bestSimilarity)
            {
                bestSimilarity = similarity;
                bestCluster = c;
            }
        }

        if (bestCluster >= 0 && bestSimilarity >= options.minSimilarity)
        {
            clusters[bestCluster].add(vec, index);
        }
        else
        {
            WorkingCluster created;
            created.add(vec, index);
            clusters.append(created);
        }
    }

    // 3. 统计凝聚度、代表与共有术语；4. 过滤单例簇。
    for (const WorkingCluster &working : clusters)
    {
        if (working.memberIndexes.size() < std::max(2, options.minClusterSize))
            continue;

        domain::ClassificationCluster out;
        out.memberIds.reserve(working.memberIndexes.size());
        double similaritySum = 0.0;
        double bestSimilarity = -1.0;
        qint64 bestId = 0;

        for (const int index : working.memberIndexes)
        {
            const domain::DocumentVector &vec = vectors.at(index);
            const double similarity = KnowledgeVectorizer::cosine(
                vec.weights, vec.norm, working.centroidSum, working.centroidNorm);
            out.memberIds.append(vec.knowledgeId);
            out.similarityToCentroid.insert(vec.knowledgeId, similarity);
            similaritySum += similarity;
            if (similarity > bestSimilarity
                || (similarity == bestSimilarity && vec.knowledgeId < bestId))
            {
                bestSimilarity = similarity;
                bestId = vec.knowledgeId;
            }
        }

        out.representativeId = bestId;
        out.cohesion = similaritySum / static_cast<double>(working.memberIndexes.size());
        out.key = QStringLiteral("cluster-%1").arg(out.representativeId);

        // 共有术语：质心权重最高的词，优先要求出现在至少两个成员中
        // （只在一个成员里出现的词不能解释「为什么归为一类」）。
        QList<QPair<QString, double>> terms;
        terms.reserve(working.centroidSum.size());
        for (auto it = working.centroidSum.cbegin(); it != working.centroidSum.cend(); ++it)
        {
            int documents = 0;
            for (const int index : working.memberIndexes)
            {
                if (vectors.at(index).weights.contains(it.key()))
                    ++documents;
            }
            if (documents >= 2)
                terms.append({it.key(), it.value()});
        }
        if (terms.isEmpty())
        {
            for (auto it = working.centroidSum.cbegin(); it != working.centroidSum.cend(); ++it)
                terms.append({it.key(), it.value()});
        }
        std::sort(terms.begin(), terms.end(),
                  [](const QPair<QString, double> &a, const QPair<QString, double> &b) {
                      if (a.second != b.second)
                          return a.second > b.second;
                      return a.first < b.first;
                  });
        for (int i = 0; i < terms.size() && i < kMaxEvidenceTerms; ++i)
            out.terms.append(terms.at(i).first);

        result.append(out);
    }

    // 5. 稳定排序：成员多的优先；同规模按凝聚度；再按代表 id。
    std::sort(result.begin(), result.end(),
              [](const domain::ClassificationCluster &a,
                 const domain::ClassificationCluster &b) {
                  if (a.memberIds.size() != b.memberIds.size())
                      return a.memberIds.size() > b.memberIds.size();
                  if (a.cohesion != b.cohesion)
                      return a.cohesion > b.cohesion;
                  return a.representativeId < b.representativeId;
              });
    return result;
}

} // namespace infra
} // namespace kf
