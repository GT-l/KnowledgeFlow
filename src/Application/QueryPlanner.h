#pragma once

#include <QList>

#include "Domain/AppError.h"
#include "Domain/Discovery.h"

namespace kf
{
namespace application
{

/**
 * @brief E11-B 多意图多语言查询规划器。
 *
 * 输入主题理解结果（画像/维度/关键词）、可用来源描述（Provider 元数据/能力，由上层提供）
 * 和发现配置（每节点查询预算 maxQueriesPerNode）。
 * 输出按「维度模板 × 意图 × 语言 × 来源」生成的查询计划：
 *  - 根主题：按参与根查询的维度模板（appliesToRoot）生成中/英文查询 + 根主题原始查询；
 *  - 其他关键词：按自身维度模板生成同语言查询 + 关键词推荐查询；
 *  - 按来源声明的语言能力过滤；不支持的来源（keywordSearch=false）不分配查询；
 *  - 同一来源下按归一化查询文本去重（保留优先级更高者）；
 *  - 每个关键词（节点）最多 maxQueriesPerNode 条查询，高优先级优先并在多来源间均衡；
 *  - 结果按优先级降序、来源、查询文本确定性排序，可复现。
 *
 * 不访问网络；不依赖具体来源名称（来源仅以 QueryProviderTarget 数据传入）。
 */
class QueryPlanner
{
public:
    QueryPlanner() = default;

    domain::AppError plan(const domain::TopicUnderstandingResult &understanding,
                          const QList<domain::QueryProviderTarget> &targets,
                          const domain::DiscoveryConfig &config,
                          QList<domain::PlannedQuery> *outPlan) const;
};

} // namespace application
} // namespace kf
