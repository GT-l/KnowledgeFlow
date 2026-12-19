#pragma once

#include <QList>

#include "Domain/AppError.h"
#include "Domain/Discovery.h"
#include "Domain/Llm.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace application
{

class ProviderRegistry;

/**
 * E12-B 统一发现规划入口：主题理解 → QueryPlanner → PlannedQuery 落库。
 * 首页与采集页共用本服务；QueryPlanner 是唯一的查询规划组件，HomePage 不再有私有 planKeywords。
 */
class DiscoveryPlanService
{
public:
    explicit DiscoveryPlanService(infra::Database &db, const ProviderRegistry *registry = nullptr);

    /// 可选外部增强器（测试注入）；为空时由本机 LLM 配置创建（默认关闭）。
    void setEnhancer(std::shared_ptr<domain::ISemanticEnhancer> enhancer);

    /// 产出理解结果与查询计划；不访问网络。
    domain::AppError plan(const QString &topic, const QString &language,
                          const domain::DiscoveryConfig &config,
                          domain::TopicUnderstandingResult *understanding,
                          QList<domain::PlannedQuery> *outQueries) const;

    /// 将计划写入 discovery_queries（status=Planned），并把计划关键词作为 depth=1 节点入队。
    /// 返回根节点 id 与是否使用了计划；legacyFallback 仅旧任务续跑时允许非零。
    domain::AppError persist(qint64 taskId, qint64 subjectId,
                             const domain::TopicUnderstandingResult &understanding,
                             const QList<domain::PlannedQuery> &queries,
                             qint64 *rootNodeId, int *legacyFallback) const;

private:
    infra::Database &m_db;
    const ProviderRegistry *m_registry = nullptr;
    std::shared_ptr<domain::ISemanticEnhancer> m_enhancer;
};

} // namespace application
} // namespace kf
