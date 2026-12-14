#pragma once

#include <QList>

#include "Domain/Classification.h"

namespace kf
{
namespace infra
{

/**
 * @brief B02 知识点聚类（贪心 leader 聚类，`b02-cluster-v1`）。
 *
 * 为什么不用 k-means：
 *  - 类别数未知，k-means 需要人工指定 k；主题里「没有明显类别」时必须能返回空，
 *    而不是强行切出 k 个簇；
 *  - 单遍 leader 聚类结果只取决于输入顺序与阈值，完全可复现，
 *    且天然支持「噪声点保持单例」（随后被 minClusterSize 过滤）。
 *
 * 算法：
 *  1. 按「特征数降序、知识点 id 升序」排序（特征丰富的文档先做种子，结果确定）；
 *  2. 依次与各簇质心比较余弦，取最相似且 ≥ minSimilarity 的簇并入（受 maxClusterSize 限制）；
 *     都不满足则自成一簇；
 *  3. 每个簇算成员与质心的余弦、平均凝聚度（cohesion），
 *     取与质心最相近的成员为代表（并列取 id 小者）；
 *  4. 丢弃成员数 < minClusterSize 的簇（单例=噪声，不作为类别建议）；
 *  5. 输出按「成员数降序、凝聚度降序、代表 id 升序」稳定排序。
 */
class KnowledgeClusterer
{
public:
    static QString algorithmName();
    static QString algorithmVersion();

    /// 输入应为已过滤掉空向量、且每个知识点唯一的向量列表。
    QList<domain::ClassificationCluster> cluster(
        const QList<domain::DocumentVector> &vectors,
        const domain::ClassificationOptions &options) const;
};

} // namespace infra
} // namespace kf
