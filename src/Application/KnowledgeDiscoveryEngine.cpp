#include "Application/KnowledgeDiscoveryEngine.h"

#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include "Application/KnowledgeCandidateExtractor.h"
#include "Application/SearchFusion.h"
#include "Application/SubjectGuard.h"
#include "Infrastructure/DiscoveryRepository.h"
#include "Infrastructure/KnowledgeRepository.h"

namespace kf
{
namespace application
{

using domain::AppError;
using domain::DiscoveredCandidate;
using domain::DiscoveryConfig;
using domain::DiscoveryNodeRecord;
using domain::DiscoveryNodeStatus;
using domain::DiscoveryProgress;
using domain::DiscoveryQueryRecord;
using domain::DiscoveryQueryStatus;
using domain::DiscoveryResultRecord;
using domain::DiscoveryResultStatus;
using domain::DiscoveryRunRecord;
using domain::DiscoveryRunStatus;
using domain::DiscoveryRunSummary;
using domain::DiscoveryStopReason;
using domain::DiscoveryTaskRecord;
using domain::DiscoveryTaskStatus;
using domain::ErrorCode;
using domain::FusionInput;
using domain::FusionOptions;
using domain::FusionOutcome;
using domain::FusedResult;
using domain::KnowledgeCandidate;
using domain::SearchResultItem;

namespace
{

DiscoveryConfig parseConfig(const QString &configJson, const QString &language)
{
    DiscoveryConfig config;
    config.language = language;
    if (configJson.trimmed().isEmpty())
        return config;
    const QJsonDocument doc = QJsonDocument::fromJson(configJson.toUtf8());
    if (!doc.isObject())
        return config;
    const QJsonObject obj = doc.object();
    if (obj.contains(QStringLiteral("language")))
        config.language = obj.value(QStringLiteral("language")).toString(config.language);
    if (obj.contains(QStringLiteral("maxDepth")))
        config.maxDepth = obj.value(QStringLiteral("maxDepth")).toInt(config.maxDepth);
    if (obj.contains(QStringLiteral("maxNodes")))
        config.maxNodes = obj.value(QStringLiteral("maxNodes")).toInt(config.maxNodes);
    if (obj.contains(QStringLiteral("maxPages")))
        config.maxPages = obj.value(QStringLiteral("maxPages")).toInt(config.maxPages);
    if (obj.contains(QStringLiteral("maxQueriesPerNode")))
        config.maxQueriesPerNode =
            obj.value(QStringLiteral("maxQueriesPerNode")).toInt(config.maxQueriesPerNode);
    if (obj.contains(QStringLiteral("maxTotalQueries")))
        config.maxTotalQueries =
            obj.value(QStringLiteral("maxTotalQueries")).toInt(config.maxTotalQueries);
    if (obj.contains(QStringLiteral("maxResultsPerQuery")))
        config.maxResultsPerQuery =
            obj.value(QStringLiteral("maxResultsPerQuery")).toInt(config.maxResultsPerQuery);
    if (obj.contains(QStringLiteral("maxRuntimeSeconds")))
        config.maxRuntimeSeconds =
            obj.value(QStringLiteral("maxRuntimeSeconds")).toInt(config.maxRuntimeSeconds);
    if (obj.contains(QStringLiteral("minPriority")))
        config.minPriority = obj.value(QStringLiteral("minPriority")).toDouble(config.minPriority);
    if (obj.contains(QStringLiteral("staleRoundsToStop")))
        config.staleRoundsToStop =
            obj.value(QStringLiteral("staleRoundsToStop")).toInt(config.staleRoundsToStop);
    if (obj.contains(QStringLiteral("providers")) && obj.value(QStringLiteral("providers")).isArray())
    {
        for (const QJsonValue &v : obj.value(QStringLiteral("providers")).toArray())
            config.providers.append(v.toString());
    }
    return config;
}

KnowledgeCandidate makeNodeCandidate(const DiscoveryNodeRecord &node, const DiscoveryTaskRecord &task,
                                     qint64 parentKnowledgeId, const QString &evidenceText,
                                     double weight)
{
    KnowledgeCandidate kc;
    kc.name = node.keyword;
    kc.summary = QStringLiteral("来自知识发现任务（%1）").arg(task.rootTopic);
    kc.keywords = QStringList{node.keyword};
    kc.parentId = parentKnowledgeId;
    kc.algorithm = QStringLiteral("e11-discovery-engine");
    kc.algorithmVersion = KnowledgeDiscoveryEngine::algorithmVersion();
    kc.confidence = 0.4;
    kc.score = node.priority;
    if (!evidenceText.trimmed().isEmpty())
    {
        domain::CandidateEvidence ev;
        ev.resourceId = 0;
        ev.segmentId = 0;
        ev.evidenceText = evidenceText.trimmed();
        ev.weight = weight;
        ev.relationType = QStringLiteral("evidence");
        kc.evidence.append(ev);
    }
    return kc;
}

} // namespace

KnowledgeDiscoveryEngine::KnowledgeDiscoveryEngine(infra::Database &db,
                                                   DiscoverySourceCallbacks source)
    : m_db(db)
    , m_source(std::move(source))
{
}

QString KnowledgeDiscoveryEngine::algorithmVersion()
{
    return QStringLiteral("e11-engine-v1");
}

AppError KnowledgeDiscoveryEngine::run(qint64 taskId,
                                       const std::shared_ptr<DiscoveryControl> &control,
                                       const ProgressCallback &progress,
                                       DiscoveryRunSummary *outSummary)
{
    return runInternal(taskId, 0, control, progress, outSummary);
}

AppError KnowledgeDiscoveryEngine::expandSingleNode(qint64 taskId, qint64 nodeId,
                                                    const std::shared_ptr<DiscoveryControl> &control,
                                                    const ProgressCallback &progress,
                                                    DiscoveryRunSummary *outSummary)
{
    if (taskId <= 0 || nodeId <= 0)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("expandSingleNode requires positive taskId and nodeId"));
    return runInternal(taskId, nodeId, control, progress, outSummary);
}

AppError KnowledgeDiscoveryEngine::runInternal(qint64 taskId, qint64 onlyNodeId,
                                               const std::shared_ptr<DiscoveryControl> &control,
                                               const ProgressCallback &progress,
                                               DiscoveryRunSummary *outSummary)
{
    DiscoveryRunSummary localSummary;
    if (outSummary)
        *outSummary = DiscoveryRunSummary();
    if (taskId <= 0)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("discovery taskId must be positive"));
    std::shared_ptr<DiscoveryControl> ctl = control;
    if (!ctl)
        ctl = std::make_shared<DiscoveryControl>();

    infra::DiscoveryRepository repo(m_db);
    infra::KnowledgeRepository knowledge(m_db);

    DiscoveryTaskRecord task;
    AppError err = repo.findTask(taskId, &task);
    if (!err.isOk())
        return err;
    err = guard::requireWritableSubject(m_db, task.subjectId);
    if (!err.isOk())
        return err;

    const DiscoveryConfig config = parseConfig(task.configJson, task.language);
    if (config.maxDepth < 0 || config.maxNodes < 1 || config.maxPages < 0
        || config.maxTotalQueries < 1 || config.staleRoundsToStop < 1)
    {
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("invalid discovery config budget"));
    }

    err = repo.updateTaskStatus(taskId, DiscoveryTaskStatus::Running,
                                QStringLiteral("discovering"), QString(), QString());
    if (!err.isOk())
        return err;

    DiscoveryRunRecord run;
    err = repo.startRun(taskId, &run);
    if (!err.isOk())
    {
        repo.updateTaskStatus(taskId, DiscoveryTaskStatus::Failed,
                              QStringLiteral("discovering"), QStringLiteral("failed"),
                              err.message());
        return err;
    }

    int totalNodes = 0;
    int expandedNodes = 0;
    int pendingNodes = 0;
    int nodesAdded = 0;
    int nodesDuplicate = 0;
    int pagesFetched = 0;
    int pagesFailed = 0;
    int queriesExecuted = 0;
    int resultsUnique = 0;
    int resultsDuplicate = 0;
    int resultsSkipped = 0;
    int candidatesCreated = 0;
    int maxDepthReached = 0;
    int staleRounds = 0;

    const auto refreshCounters = [&]() {
        QList<DiscoveryNodeRecord> all;
        if (repo.listNodes(taskId, -1, 1000, &all).isOk())
        {
            totalNodes = all.size();
            expandedNodes = 0;
            pendingNodes = 0;
            for (const DiscoveryNodeRecord &n : all)
            {
                if (n.status == DiscoveryNodeStatus::Expanded)
                    ++expandedNodes;
                else if (n.status == DiscoveryNodeStatus::Pending)
                    ++pendingNodes;
            }
        }
        domain::DiscoveryTaskCounters counters = task.counters;
        counters.totalNodes = totalNodes;
        counters.expandedNodes = expandedNodes;
        counters.discoveredNodes = nodesAdded;
        counters.duplicateNodes = nodesDuplicate;
        counters.pagesFetched = pagesFetched;
        counters.pagesFailed = pagesFailed;
        repo.updateTaskCounters(taskId, counters);
    };

    const auto makeProgress = [&](const QString &stage, const DiscoveryNodeRecord *node) {
        DiscoveryProgress p;
        p.stage = stage;
        if (node)
        {
            p.currentKeyword = node->keyword;
            p.currentNodeId = node->id;
            p.depth = node->depth;
        }
        p.nodesTotal = totalNodes;
        p.nodesExpanded = expandedNodes;
        p.nodesPending = pendingNodes;
        p.nodesDiscovered = nodesAdded;
        p.nodesDuplicate = nodesDuplicate;
        p.pagesFetched = pagesFetched;
        p.pagesFailed = pagesFailed;
        p.queriesExecuted = queriesExecuted;
        if (progress)
            progress(p);
    };

    // 根节点幂等入队（仅完整 run，不用于单节点重扩展）。
    if (onlyNodeId == 0)
    {
        QList<DiscoveryNodeRecord> existing;
        err = repo.listNodes(taskId, -1, 1, &existing);
        if (!err.isOk())
            return err;
        if (existing.isEmpty())
        {
            DiscoveryNodeRecord root;
            root.taskId = taskId;
            root.subjectId = task.subjectId;
            root.keyword = task.rootTopic.trimmed();
            root.normalizedKeyword = KnowledgeCandidateExtractor::normalizeKeyword(root.keyword);
            root.depth = 0;
            root.priority = 1.0;
            root.status = DiscoveryNodeStatus::Pending;
            root.sourceOrigin = QStringLiteral("root");
            root.reason = QStringLiteral("根主题");
            qint64 rootId = 0;
            bool inserted = false;
            err = repo.addNode(root, &rootId, &inserted);
            if (!err.isOk())
                return err;
        }
    }
    else
    {
        DiscoveryNodeRecord target;
        err = repo.findNode(onlyNodeId, &target);
        if (!err.isOk())
            return err;
        if (target.taskId != taskId)
            return AppError(ErrorCode::InvalidArgument,
                            QStringLiteral("discovery node %1 not in task %2")
                                .arg(onlyNodeId).arg(taskId));
        // 重置为 pending，允许重新扩展；子节点因 UNIQUE 约束不会重复创建。
        err = repo.setNodeStatus(onlyNodeId, DiscoveryNodeStatus::Pending, QString());
        if (!err.isOk())
            return err;
    }

    refreshCounters();
    makeProgress(QStringLiteral("understanding"), nullptr);

    QElapsedTimer timer;
    timer.start();

    DiscoveryStopReason stop = DiscoveryStopReason::None;
    QString errorText;
    AppError fatalError;
    bool depthLimited = false;
    bool pagesBudgetHit = false;
    bool nodesBudgetHit = false;

    while (true)
    {
        if (stop != DiscoveryStopReason::None)
            break;
        if (!ctl->waitWhilePaused() || ctl->isCancelled())
        {
            stop = DiscoveryStopReason::Cancelled;
            break;
        }
        if (config.maxRuntimeSeconds > 0
            && timer.elapsed() >= static_cast<qint64>(config.maxRuntimeSeconds) * 1000)
        {
            stop = DiscoveryStopReason::MaxRuntime;
            break;
        }

        DiscoveryNodeRecord node;
        if (onlyNodeId > 0)
        {
            err = repo.findNode(onlyNodeId, &node);
            if (!err.isOk())
                break;
            if (node.status != DiscoveryNodeStatus::Pending)
                break;
        }
        else
        {
            QList<DiscoveryNodeRecord> pending;
            err = repo.listNodes(taskId, static_cast<int>(DiscoveryNodeStatus::Pending), 1,
                                 &pending);
            if (!err.isOk())
            {
                fatalError = err;
                stop = DiscoveryStopReason::Failed;
                errorText = err.message();
                break;
            }
            if (pending.isEmpty())
                break;
            node = pending.first();
        }

        if (node.priority < config.minPriority)
        {
            repo.setNodeStatus(node.id, DiscoveryNodeStatus::Skipped,
                               QStringLiteral("below min priority"));
            refreshCounters();
            continue;
        }
        if (node.depth > config.maxDepth)
        {
            repo.setNodeStatus(node.id, DiscoveryNodeStatus::Skipped,
                               QStringLiteral("max depth exceeded"));
            depthLimited = true;
            refreshCounters();
            continue;
        }
        if (totalNodes >= config.maxNodes)
        {
            stop = DiscoveryStopReason::MaxNodes;
            break;
        }
        if (queriesExecuted >= config.maxTotalQueries)
        {
            stop = DiscoveryStopReason::MaxQueries;
            break;
        }
        if (pagesFetched >= config.maxPages)
        {
            stop = DiscoveryStopReason::MaxPages;
            break;
        }

        err = repo.markNodeExpanding(node.id);
        if (!err.isOk())
        {
            fatalError = err;
            stop = DiscoveryStopReason::Failed;
            errorText = err.message();
            break;
        }
        node.status = DiscoveryNodeStatus::Expanding;
        const int addedBeforeNode = nodesAdded;
        makeProgress(QStringLiteral("searching"), &node);

        // 确保节点对应的知识点候选存在（保护用户数据由 upsertCandidate 负责）。
        qint64 nodeKnowledgeId = node.knowledgeId;
        if (nodeKnowledgeId <= 0)
        {
            qint64 parentKnowledgeId = 0;
            if (node.parentNodeId > 0)
            {
                DiscoveryNodeRecord parent;
                if (repo.findNode(node.parentNodeId, &parent).isOk())
                    parentKnowledgeId = parent.knowledgeId;
            }
            const KnowledgeCandidate kc = makeNodeCandidate(node, task, parentKnowledgeId,
                                                            QString(), node.priority);
            infra::KnowledgeRepository::UpsertOutcome outcome =
                infra::KnowledgeRepository::UpsertOutcome::Created;
            qint64 kid = 0;
            const AppError kerr = knowledge.upsertCandidate(task.subjectId, kc, &outcome, &kid);
            if (!kerr.isOk())
            {
                fatalError = kerr;
                errorText = kerr.message();
                stop = DiscoveryStopReason::Failed;
                break;
            }
            if (kid > 0)
            {
                nodeKnowledgeId = kid;
                repo.setNodeKnowledgeId(node.id, kid);
                if (outcome == infra::KnowledgeRepository::UpsertOutcome::Created)
                    ++candidatesCreated;
            }
        }

        bool canceled = false;
        bool nodeFailed = false;

        if (m_source.search)
        {
            DiscoveryQueryRecord query;
            query.taskId = taskId;
            query.nodeId = node.id;
            query.provider = QStringLiteral("multi");
            query.queryText = node.keyword;
            query.language = config.language;
            query.dimension = QStringLiteral("discovery");
            query.intent = QStringLiteral("expansion");
            query.priority = node.priority;
            query.status = DiscoveryQueryStatus::Pending;
            qint64 queryId = 0;
            const AppError qerr = repo.addQuery(query, &queryId);
            if (!qerr.isOk())
            {
                fatalError = qerr;
                errorText = qerr.message();
                stop = DiscoveryStopReason::Failed;
                break;
            }
            ++queriesExecuted;

            QList<SearchResultItem> items;
            const AppError serr = m_source.search(node.keyword, config.language,
                                                  config.maxResultsPerQuery, config.providers,
                                                  domain::CancellationToken(), &items);
            if (!serr.isOk())
            {
                repo.finishQuery(queryId, DiscoveryQueryStatus::Failed, 0, 0, serr.message());
                repo.setNodeStatus(node.id, DiscoveryNodeStatus::Failed, serr.message());
                nodeFailed = true;
            }
            else
            {
                repo.finishQuery(queryId, DiscoveryQueryStatus::Done, items.size(), 0, QString());

                QList<FusionInput> inputs;
                inputs.reserve(items.size());
                for (const SearchResultItem &item : items)
                {
                    inputs.append(SearchFusion::makeInput(item, taskId, node.id, queryId,
                                                          config.language, node.keyword,
                                                          QStringLiteral("discovery")));
                }
                QList<DiscoveryResultRecord> existing;
                repo.listResults(taskId, &existing);
                FusionOutcome outcome;
                const AppError ferr = SearchFusion::fuse(inputs, existing, FusionOptions(), &outcome);
                if (!ferr.isOk())
                {
                    fatalError = ferr;
                    errorText = ferr.message();
                    stop = DiscoveryStopReason::Failed;
                    break;
                }
                resultsUnique += outcome.stats.uniqueCount;
                resultsDuplicate += outcome.stats.duplicateUrlCount
                                    + outcome.stats.duplicateHashCount
                                    + outcome.stats.duplicateSimilarCount;
                resultsSkipped += outcome.stats.skippedCount;

                QList<qint64> recordIds;
                const AppError berr = repo.addResultsBatch(outcome.records, &recordIds);
                if (!berr.isOk())
                {
                    fatalError = berr;
                    errorText = berr.message();
                    stop = DiscoveryStopReason::Failed;
                    break;
                }

                makeProgress(QStringLiteral("fetching"), &node);

                if (m_source.fetch)
                {
                    struct PageRef
                    {
                        QString url;
                        qint64 recordId = 0;
                    };
                    QList<PageRef> pagesToFetch;
                    QSet<qint64> seenRecordIds;
                    for (const FusedResult &group : outcome.groups)
                    {
                        qint64 recordId = 0;
                        for (int i = 0; i < outcome.records.size() && i < recordIds.size(); ++i)
                        {
                            const DiscoveryResultRecord &rec = outcome.records.at(i);
                            if (rec.dedupGroupKey == group.dedupGroupKey
                                && rec.collectionStatus == DiscoveryResultStatus::New)
                            {
                                recordId = recordIds.at(i);
                                break;
                            }
                        }
                        if (recordId > 0)
                        {
                            if (seenRecordIds.contains(recordId))
                                continue;
                            seenRecordIds.insert(recordId);
                        }
                        pagesToFetch.append(PageRef{group.url, recordId});
                    }
                    // 续跑：本节点此前已落库但尚未采集的 new 结果（中断/取消前已入队）继续处理。
                    for (const DiscoveryResultRecord &r : existing)
                    {
                        if (r.taskId != taskId || r.nodeId != node.id || r.id <= 0)
                            continue;
                        if (r.collectionStatus != DiscoveryResultStatus::New
                            || r.url.trimmed().isEmpty())
                            continue;
                        if (seenRecordIds.contains(r.id))
                            continue;
                        seenRecordIds.insert(r.id);
                        pagesToFetch.append(PageRef{r.url, r.id});
                    }

                    for (const PageRef &page : pagesToFetch)
                    {
                        if (!ctl->waitWhilePaused() || ctl->isCancelled())
                        {
                            canceled = true;
                            break;
                        }
                        if (pagesFetched >= config.maxPages)
                        {
                            pagesBudgetHit = true;
                            break;
                        }
                        const qint64 recordId = page.recordId;

                        QString content;
                        QString title;
                        QString effectiveUrl;
                        const AppError fetchErr = m_source.fetch(page.url,
                                                                 domain::CancellationToken(),
                                                                 &content, &title, &effectiveUrl);
                        if (!fetchErr.isOk())
                        {
                            ++pagesFailed;
                            if (recordId > 0)
                                repo.updateResultStatus(recordId,
                                                        DiscoveryResultStatus::FetchFailed,
                                                        fetchErr.message());
                            continue;
                        }
                        if (!ctl->waitWhilePaused() || ctl->isCancelled())
                        {
                            // 取消：结果保持 new，恢复时继续采集该页。
                            canceled = true;
                            break;
                        }
                        ++pagesFetched;
                        const QString hash = SearchFusion::contentHash(content);
                        if (recordId > 0)
                        {
                            (void)repo.markResultCollection(recordId, DiscoveryResultStatus::Fetched,
                                                            0, hash, QString());
                        }

                        QList<DiscoveredCandidate> candidates;
                        const QString pageUrl = effectiveUrl.trimmed().isEmpty() ? page.url
                                                                                  : effectiveUrl;
                        const AppError xerr = KnowledgeCandidateExtractor::extract(
                            content, pageUrl, node.keyword, m_source.extraction, &candidates);
                        if (!xerr.isOk())
                        {
                            fatalError = xerr;
                            errorText = xerr.message();
                            stop = DiscoveryStopReason::Failed;
                            break;
                        }

                        for (const DiscoveredCandidate &cand : candidates)
                        {
                            const int childDepth = node.depth + 1;
                            if (childDepth > config.maxDepth)
                            {
                                depthLimited = true;
                                continue;
                            }
                            if (totalNodes >= config.maxNodes)
                            {
                                nodesBudgetHit = true;
                                break;
                            }
                            DiscoveryNodeRecord child;
                            child.taskId = taskId;
                            child.subjectId = task.subjectId;
                            child.parentNodeId = node.id;
                            child.parentKnowledgeId = nodeKnowledgeId;
                            child.keyword = cand.keyword;
                            child.normalizedKeyword = cand.normalizedKeyword;
                            child.depth = childDepth;
                            child.priority = cand.priority;
                            child.status = DiscoveryNodeStatus::Pending;
                            child.sourceOrigin = cand.sourceOrigin;
                            child.reason = cand.reason;
                            qint64 childId = 0;
                            bool inserted = false;
                            const AppError addErr = repo.addNode(child, &childId, &inserted);
                            if (!addErr.isOk())
                            {
                                fatalError = addErr;
                                errorText = addErr.message();
                                stop = DiscoveryStopReason::Failed;
                                break;
                            }
                            if (!inserted)
                            {
                                ++nodesDuplicate;
                                continue;
                            }
                            ++nodesAdded;
                            ++totalNodes;
                            if (childDepth > maxDepthReached)
                                maxDepthReached = childDepth;

                            const KnowledgeCandidate kc = makeNodeCandidate(
                                child, task, nodeKnowledgeId,
                                QStringLiteral("%1（来源页面：%2）").arg(cand.evidenceText, pageUrl),
                                cand.priority);
                            qint64 childKid = 0;
                            infra::KnowledgeRepository::UpsertOutcome uo =
                                infra::KnowledgeRepository::UpsertOutcome::Created;
                            const AppError kerr2 =
                                knowledge.upsertCandidate(task.subjectId, kc, &uo, &childKid);
                            if (!kerr2.isOk())
                            {
                                fatalError = kerr2;
                                errorText = kerr2.message();
                                stop = DiscoveryStopReason::Failed;
                                break;
                            }
                            if (childKid > 0)
                            {
                                repo.setNodeKnowledgeId(childId, childKid);
                                if (uo == infra::KnowledgeRepository::UpsertOutcome::Created)
                                    ++candidatesCreated;
                            }
                        }
                        if (stop == DiscoveryStopReason::Failed)
                            break;
                        if (ctl->isCancelled())
                        {
                            // 当前页候选已完整写入（不丢候选），循环顶部在下一页前退出。
                            canceled = true;
                        }
                    }
                }
            }
        }

        if (stop == DiscoveryStopReason::Failed || stop == DiscoveryStopReason::Cancelled)
            break;

        if (canceled || ctl->isCancelled())
        {
            // 取消保留已得结果；当前节点退回 pending，恢复时继续。
            repo.setNodeStatus(node.id, DiscoveryNodeStatus::Pending, QStringLiteral("cancelled"));
            refreshCounters();
            makeProgress(QStringLiteral("cancelled"), &node);
            stop = DiscoveryStopReason::Cancelled;
            break;
        }
        if (nodeFailed)
        {
            refreshCounters();
            makeProgress(QStringLiteral("failed"), &node);
            if (onlyNodeId > 0)
                break;
            continue;
        }

        err = repo.setNodeStatus(node.id, DiscoveryNodeStatus::Expanded, QString());
        if (!err.isOk())
        {
            fatalError = err;
            errorText = err.message();
            stop = DiscoveryStopReason::Failed;
            break;
        }
        node.status = DiscoveryNodeStatus::Expanded;
        refreshCounters();
        makeProgress(QStringLiteral("extracting"), &node);

        if (nodesAdded > addedBeforeNode)
            staleRounds = 0;
        else
            ++staleRounds;

        if (onlyNodeId > 0)
            break;

        if (nodesBudgetHit || totalNodes >= config.maxNodes)
            stop = DiscoveryStopReason::MaxNodes;
        else if (pagesBudgetHit || pagesFetched >= config.maxPages)
            stop = DiscoveryStopReason::MaxPages;
        else if (queriesExecuted >= config.maxTotalQueries)
            stop = DiscoveryStopReason::MaxQueries;
        else if (config.maxRuntimeSeconds > 0
                 && timer.elapsed() >= static_cast<qint64>(config.maxRuntimeSeconds) * 1000)
            stop = DiscoveryStopReason::MaxRuntime;
        else if (staleRounds >= config.staleRoundsToStop)
            stop = DiscoveryStopReason::NoNewKnowledge;
        else if (depthLimited)
        {
            QList<DiscoveryNodeRecord> remaining;
            repo.listNodes(taskId, static_cast<int>(DiscoveryNodeStatus::Pending), 1, &remaining);
            if (remaining.isEmpty())
                stop = DiscoveryStopReason::MaxDepth;
        }
        if (stop != DiscoveryStopReason::None)
            break;
    }

    if (stop == DiscoveryStopReason::None && !fatalError.isOk())
        stop = DiscoveryStopReason::Failed;
    if (stop == DiscoveryStopReason::None)
        stop = DiscoveryStopReason::Completed;
    if (stop == DiscoveryStopReason::Failed && errorText.isEmpty())
        errorText = fatalError.isOk() ? QStringLiteral("discovery run failed")
                                      : fatalError.message();

    refreshCounters();
    const DiscoveryTaskStatus taskStatus =
        stop == DiscoveryStopReason::Cancelled
            ? DiscoveryTaskStatus::Cancelled
            : (stop == DiscoveryStopReason::Failed ? DiscoveryTaskStatus::Failed
                                                   : DiscoveryTaskStatus::Completed);
    const DiscoveryRunStatus runStatus =
        stop == DiscoveryStopReason::Cancelled
            ? DiscoveryRunStatus::Cancelled
            : (stop == DiscoveryStopReason::Failed ? DiscoveryRunStatus::Failed
                                                   : DiscoveryRunStatus::Completed);
    const QString stopText = domain::discoveryStopReasonToString(stop);
    repo.updateTaskStatus(taskId, taskStatus, QStringLiteral("done"), stopText, errorText);
    repo.finishRun(run.id, runStatus, stopText, nodesAdded, nodesDuplicate, pagesFetched,
                   pagesFailed, queriesExecuted, errorText);
    makeProgress(QStringLiteral("done"), nullptr);

    DiscoveryRunSummary &summary = outSummary ? *outSummary : localSummary;
    summary.taskId = taskId;
    summary.runId = run.id;
    summary.stopReason = stop;
    summary.nodesAdded = nodesAdded;
    summary.nodesDuplicate = nodesDuplicate;
    summary.pagesFetched = pagesFetched;
    summary.pagesFailed = pagesFailed;
    summary.queriesExecuted = queriesExecuted;
    summary.resultsUnique = resultsUnique;
    summary.resultsDuplicate = resultsDuplicate;
    summary.resultsSkipped = resultsSkipped;
    summary.candidatesCreated = candidatesCreated;
    summary.maxDepthReached = maxDepthReached;
    summary.errorMessage = errorText;

    if (stop == DiscoveryStopReason::Failed)
    {
        if (!fatalError.isOk())
            return fatalError;
        return AppError(ErrorCode::DatabaseError, errorText);
    }
    return AppError::ok();
}

} // namespace application
} // namespace kf
