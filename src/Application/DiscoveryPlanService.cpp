#include "Application/DiscoveryPlanService.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>

#include "Application/KnowledgeCandidateExtractor.h"
#include "Application/ProviderRegistry.h"
#include "Application/QueryPlanner.h"
#include "Application/TopicUnderstandingService.h"
#include "Infrastructure/DiscoveryRepository.h"
#include "Infrastructure/OpenAiCompatibleEnhancer.h"
#include "Infrastructure/DomainProfileStore.h"
#include "Infrastructure/LlmConfigStore.h"

namespace kf
{
namespace application
{

using domain::AppError;
using domain::ErrorCode;

DiscoveryPlanService::DiscoveryPlanService(infra::Database &db, const ProviderRegistry *registry)
    : m_db(db), m_registry(registry)
{
}

void DiscoveryPlanService::setEnhancer(std::shared_ptr<domain::ISemanticEnhancer> enhancer)
{
    m_enhancer = std::move(enhancer);
}

AppError DiscoveryPlanService::plan(const QString &topic, const QString &language,
                                     const domain::DiscoveryConfig &config,
                                     domain::TopicUnderstandingResult *understanding,
                                     QList<domain::PlannedQuery> *outQueries) const
{
    if (!understanding || !outQueries || topic.trimmed().isEmpty())
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("plan 参数非法"));
    outQueries->clear();

    std::shared_ptr<domain::ISemanticEnhancer> enhancer = m_enhancer;
    if (!enhancer)
        enhancer = infra::createSemanticEnhancerFromEnvironment();
    const bool llmActive = enhancer && enhancer->available();

    infra::DomainProfileStore store;
    TopicUnderstandingService understandingService(store, llmActive ? enhancer.get() : nullptr);
    domain::TopicUnderstandingRequest request;
    request.topic = topic;
    request.language = language;
    request.llmEnhanced = llmActive;
    const AppError analyzeErr = understandingService.analyze(request, understanding);
    if (!analyzeErr.isOk())
        return analyzeErr;

    QList<domain::QueryProviderTarget> targets;
    if (m_registry)
    {
        for (const domain::ProviderInfo &info : m_registry->infos())
        {
            const auto provider = m_registry->find(info.id);
            if (!provider || !provider->capabilities().keywordSearch)
                continue;
            domain::QueryProviderTarget target;
            target.providerId = info.id;
            target.sourceType = info.sourceType;
            target.languages = provider->capabilities().languages;
            target.keywordSearch = true;
            target.credibility = info.credibility;
            targets.append(target);
        }
    }
    QueryPlanner planner;
    return planner.plan(*understanding, targets, config, outQueries);
}

AppError DiscoveryPlanService::persist(qint64 taskId, qint64 subjectId,
                                        const domain::TopicUnderstandingResult &understanding,
                                        const QList<domain::PlannedQuery> &queries,
                                        qint64 *rootNodeId, int *legacyFallback) const
{
    if (taskId <= 0 || subjectId <= 0 || !rootNodeId)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("persist 参数非法"));
    if (legacyFallback)
        *legacyFallback = 0;

    infra::DiscoveryRepository repo(m_db);
    domain::DiscoveryNodeRecord root;
    root.taskId = taskId;
    root.subjectId = subjectId;
    root.keyword = understanding.profile.topic.isEmpty() ? QStringLiteral("主题")
                                                          : understanding.profile.topic;
    root.normalizedKeyword = KnowledgeCandidateExtractor::normalizeKeyword(root.keyword);
    root.depth = 0;
    root.priority = 1.0;
    root.status = domain::DiscoveryNodeStatus::Pending;
    root.sourceOrigin = QStringLiteral("root");
    root.reason = QStringLiteral("用户输入的主题");
    bool inserted = false;
    AppError err = repo.addNode(root, rootNodeId, &inserted);
    if (!err.isOk())
        return err;

    // 根节点也必须有计划查询，保证新任务零 legacy_fallback。
    domain::DiscoveryQueryRecord rootQuery;
    rootQuery.taskId = taskId;
    rootQuery.nodeId = *rootNodeId;
    rootQuery.provider = QStringLiteral("multi");
    rootQuery.queryText = root.keyword;
    rootQuery.language = QStringLiteral("zh");
    rootQuery.dimension = QStringLiteral("root");
    rootQuery.intent = QStringLiteral("root");
    rootQuery.priority = 1.0;
    rootQuery.status = domain::DiscoveryQueryStatus::Pending;
    rootQuery.planned = true;
    qint64 rootQueryId = 0;
    err = repo.addQuery(rootQuery, &rootQueryId);
    if (!err.isOk())
        return err;

    // 规划关键词也占用节点预算。预留一半给检索后从正文中发现的知识点，
    // 否则大领域包会在第一条查询前就触发 MaxNodes。
    domain::DiscoveryTaskRecord task;
    err = repo.findTask(taskId, &task);
    if (!err.isOk())
        return err;
    const auto config = QJsonDocument::fromJson(task.configJson.toUtf8()).object();
    const int maxNodes = config.value(QStringLiteral("maxNodes")).toInt(domain::DiscoveryConfig().maxNodes);
    const int seedLimit = qMax(1, maxNodes / 2);
    QSet<QString> seen;
    seen.insert(KnowledgeCandidateExtractor::normalizeKeyword(root.keyword));
    for (const domain::PlannedQuery &pq : queries)
    {
        if (seen.size() >= seedLimit)
            break;
        const QString key = pq.normalizedKeyword.isEmpty()
                                ? KnowledgeCandidateExtractor::normalizeKeyword(pq.keyword)
                                : pq.normalizedKeyword;
        if (key.isEmpty() || seen.contains(key))
            continue;
        seen.insert(key);

        domain::DiscoveryNodeRecord node;
        node.taskId = taskId;
        node.subjectId = subjectId;
        node.parentNodeId = *rootNodeId;
        node.keyword = pq.keyword;
        node.normalizedKeyword = key;
        node.depth = 1;
        node.priority = pq.priority;
        node.status = domain::DiscoveryNodeStatus::Pending;
        node.sourceOrigin = pq.dimension.isEmpty() ? QStringLiteral("query-planner")
                                                   : pq.dimension;
        node.reason = pq.reason;
        qint64 nodeId = 0;
        bool nodeInserted = false;
        err = repo.addNode(node, &nodeId, &nodeInserted);
        if (!err.isOk())
            return err;

        domain::DiscoveryQueryRecord query;
        query.taskId = taskId;
        query.nodeId = nodeId;
        query.provider = pq.providerId.isEmpty() ? QStringLiteral("multi") : pq.providerId;
        query.queryText = pq.queryText;
        query.language = pq.language.isEmpty() ? QStringLiteral("zh") : pq.language;
        query.dimension = pq.dimension;
        query.intent = pq.intent;
        query.normalizedQuery = pq.normalizedQuery;
        query.planReason = pq.reason;
        query.sourceType = pq.sourceType;
        query.priority = pq.priority;
        query.status = domain::DiscoveryQueryStatus::Pending;
        query.planned = true;
        qint64 queryId = 0;
        err = repo.addQuery(query, &queryId);
        if (!err.isOk())
            return err;
    }
    return AppError::ok();
}

} // namespace application
} // namespace kf
