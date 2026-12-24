#include "Application/KnowledgeDiscoveryEngine.h"

#include <algorithm>
#include <functional>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QUrl>

#include "Application/KnowledgeCandidateExtractor.h"
#include "Infrastructure/HtmlContentParser.h"
#include "Infrastructure/ResourceRepository.h"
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
    if (obj.contains(QStringLiteral("useLlmEnhancement")))
        config.useLlmEnhancement = obj.value(QStringLiteral("useLlmEnhancement")).toBool(false);
    else if (obj.contains(QStringLiteral("llmEnhanced")))
        config.useLlmEnhancement = obj.value(QStringLiteral("llmEnhanced")).toBool(false);
    if (obj.contains(QStringLiteral("providers")) && obj.value(QStringLiteral("providers")).isArray())
    {
        for (const QJsonValue &v : obj.value(QStringLiteral("providers")).toArray())
            config.providers.append(v.toString());
    }
    if (config.useLlmEnhancement)
    {
        // LLM 校对逐页串行调用大模型，免费模型单次约 10-30 秒；
        // 收紧发现预算，避免一次生成拖到几小时且仍然只产出碎片。
        config.maxDepth = qBound(1, config.maxDepth, 3);
        config.maxNodes = qBound(1, config.maxNodes, 30);
        config.maxPages = qBound(1, config.maxPages, 6);
        config.maxTotalQueries = qBound(1, config.maxTotalQueries, 12);
        config.maxQueriesPerNode = qBound(1, config.maxQueriesPerNode, 3);
        config.maxResultsPerQuery = qBound(1, config.maxResultsPerQuery, 5);
        // 免费模型逐页串行校对，单页 30-60 秒；限制总时长保证一次生成几分钟内结束。
        // 未被校对的关键词节点会在用户打开任务时按需生成微课（LessonGenerationJob）。
        if (config.maxRuntimeSeconds <= 0 || config.maxRuntimeSeconds > 120)
            config.maxRuntimeSeconds = 120;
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

// 复用资料库和段落主键。重复采集不能删除已被引用的旧段落。
AppError storePage(infra::Database &db, qint64 subjectId, const QString &url,
                   const QString &title, const QString &html,
                   const domain::CleanDocument &clean, qint64 *id)
{
    infra::ResourceRepository resources(db);
    domain::ResourceRecord record;
    record.subjectId = subjectId;
    record.url = url;
    record.sourceName = QUrl(url).host();
    record.title = clean.title.isEmpty() ? title : clean.title;
    record.fetchedAt = infra::Database::nowIsoUtc();
    record.content = html;
    record.contentHash = clean.contentHash;
    AppError err = resources.save(record, id);
    if (err.code() == ErrorCode::AlreadyExists)
    {
        domain::ResourceRecord existing;
        err = resources.findByUrl(subjectId, url, &existing);
        if (!err.isOk())
            return err;
        // 同 URL 新版本或其他 URL 的相同内容不能冒充本次来源。
        if (existing.id <= 0 || existing.contentHash != clean.contentHash)
            return AppError::ok();
        *id = existing.id;
        if (existing.status == QStringLiteral("cleaned"))
            return AppError::ok();
    }
    if (!err.isOk())
        return err;
    return resources.applyCleaned(*id, record.title, clean.language, clean.contentHash, clean.segments);
}

// 在完成扩展后统一匹配，先抓到的页面也能为后发现的子节点提供正文。
// 只摘录能在资料库按段落核对的文本。未命中时保留目录候选，不补写模板。
AppError attachPassages(infra::Database &db, const DiscoveryTaskRecord &task,
                        const std::shared_ptr<DiscoveryControl> &control)
{
    QList<DiscoveryNodeRecord> nodes;
    infra::DiscoveryRepository discovery(db);
    AppError err = discovery.listNodes(task.id, -1, 1000, &nodes);
    if (!err.isOk())
        return err;
    QHash<qint64, QList<domain::StoredSegment>> documents;
    err = infra::ResourceRepository(db).listCleanedSegmentsBySubject(
        task.subjectId, &documents, /*includeBuiltIn=*/false);
    if (!err.isOk() || documents.isEmpty())
        return err;
    auto ids = documents.keys();
    std::sort(ids.begin(), ids.end(), std::greater<qint64>());
    infra::KnowledgeRepository knowledge(db);
    for (const auto &node : nodes)
    {
        if (!control->waitWhilePaused() || control->isCancelled())
            return AppError::ok();
        const QString term = node.keyword.trimmed();
        if (term.size() < 2)
            continue;
        if (node.knowledgeId > 0)
        {
            domain::KnowledgeNode existing;
            err = knowledge.findNode(node.knowledgeId, &existing);
            if (!err.isOk())
                return err;
            if (existing.reviewStatus != domain::KnowledgeReviewStatus::Candidate
                || !existing.content.trimmed().isEmpty())
                continue;
        }
        KnowledgeCandidate candidate = makeNodeCandidate(node, task, node.parentKnowledgeId,
                                                          QString(), node.priority);
        QStringList excerpts;
        for (qint64 id : ids)
        {
            const auto doc = documents.constFind(id);
            int nextExample = -1;
            for (const auto &segment : doc.value())
            {
                // HTML 的标题行本身不算正文。TXT、Markdown、PDF 的正文会继承标题。
                if (segment.text.trimmed() == segment.heading.trimmed() || segment.text.size() < 12)
                    continue;
                const int hit = segment.text.indexOf(term, 0, Qt::CaseInsensitive);
                const bool adjacentExample = segment.index == nextExample
                    && (segment.text.startsWith(QStringLiteral("#include"))
                        || segment.text.startsWith(QStringLiteral("def "))
                        || segment.text.startsWith(QStringLiteral("print("))
                        || segment.text.endsWith(QLatin1Char(';'))
                        || segment.text.contains(QStringLiteral("int main(")));
                const QString section = segment.sectionPath.section(QStringLiteral(" > "), -1);
                const bool inSection = section.contains(term, Qt::CaseInsensitive)
                    || segment.heading.contains(term, Qt::CaseInsensitive);
                if (!adjacentExample && hit < 0 && !inSection)
                    continue;
                domain::CandidateEvidence ev;
                ev.resourceId = id;
                ev.segmentId = segment.id;
                ev.evidenceStart = qMax(0, hit - 120);
                ev.evidenceText = segment.text.mid(ev.evidenceStart, 600);
                if (excerpts.contains(ev.evidenceText))
                    continue;
                ev.evidenceEnd = ev.evidenceStart + ev.evidenceText.size();
                ev.weight = hit >= 0 ? 1.0 : 0.8;
                nextExample = adjacentExample ? -1 : segment.index + 1;
                excerpts.append(ev.evidenceText);
                candidate.evidence.append(ev);
                if (excerpts.size() == 3)
                    break;
            }
            if (excerpts.size() == 3)
                break;
        }
        if (excerpts.isEmpty())
            continue;
        candidate.summary = excerpts.first().left(140);
        candidate.content = excerpts.join(QStringLiteral("\n\n"));
        candidate.contentOrigin = QStringLiteral("source_quote");
        candidate.algorithmVersion = QStringLiteral("passages-v1");
        qint64 kid = 0;
        infra::KnowledgeRepository::UpsertOutcome outcome;
        err = knowledge.upsertCandidate(task.subjectId, candidate, &outcome, &kid);
        if (!err.isOk())
            return err;
        if (kid != node.knowledgeId)
        {
            err = discovery.setNodeKnowledgeId(node.id, kid);
            if (!err.isOk())
                return err;
        }
    }
    return AppError::ok();
}

KnowledgeCandidate makeLlmCandidate(const DiscoveryNodeRecord &node, qint64 parentKnowledgeId,
                                      const domain::ResourceKnowledgePoint &point,
                                      const QString &pageUrl, double priority)
{
    KnowledgeCandidate kc;
    kc.name = node.keyword;
    kc.summary = point.summary;
    // 微课正文：讲解 + 示例 + 常见误区 + 自测（保留多行分段）。
    kc.content = domain::formatLessonContent(point);
    kc.keywords = QStringList{node.keyword};
    kc.parentId = parentKnowledgeId;
    kc.algorithm = QStringLiteral("e11-llm-proofreader");
    kc.algorithmVersion = QStringLiteral("e11-llm-v1");
    kc.confidence = qBound(0.3, point.confidence, 0.95);
    kc.score = priority;
    kc.contentOrigin = QStringLiteral("model_generated");
    kc.difficulty = qBound(1, 1 + qMin(node.depth, 4), 5);
    kc.importance = priority >= 0.75 ? 3 : (priority >= 0.55 ? 2 : 1);
    kc.estimatedMinutes = qBound(10, 15 + 5 * node.depth, 90);
    if (!point.evidence.trimmed().isEmpty())
    {
        domain::CandidateEvidence ev;
        ev.resourceId = 0;
        ev.segmentId = 0;
        ev.evidenceText = point.evidence.trimmed().left(220);
        if (!pageUrl.trimmed().isEmpty())
            ev.evidenceText += QStringLiteral("（来源页面：%1）").arg(pageUrl.trimmed());
        ev.weight = priority;
        ev.relationType = QStringLiteral("evidence");
        ev.originType = QStringLiteral("source_quote");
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
    const std::shared_ptr<domain::ISemanticEnhancer> enhancer =
        (config.useLlmEnhancement && m_source.enhancer && m_source.enhancer->available())
            ? m_source.enhancer
            : nullptr;
    QStringList learnedDigestLines;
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

    // E12-B：加载 QueryPlanner 预置计划。新任务必须消费 Planned 查询；
    // 仅旧任务续跑（无计划记录）允许 node.keyword 回退并显式标记 legacy_fallback。
    QHash<qint64, QList<DiscoveryQueryRecord>> plannedByNode;
    {
        QList<DiscoveryQueryRecord> allQueries;
        if (repo.listQueries(taskId, &allQueries).isOk())
        {
            for (const DiscoveryQueryRecord &q : allQueries)
                if (q.planned && q.status == DiscoveryQueryStatus::Pending && q.nodeId > 0)
                    plannedByNode[q.nodeId].append(q);
        }
    }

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
        if (totalNodes >= config.maxNodes && node.depth != 0)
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
            qint64 queryId = 0;
            QString effectiveQuery = node.keyword;
            QString effectiveLanguage = config.language;
            QStringList effectiveProviders = config.providers;
            const QList<DiscoveryQueryRecord> planned = plannedByNode.value(node.id);
            if (!planned.isEmpty())
            {
                const DiscoveryQueryRecord &pq = planned.first();
                queryId = pq.id;
                effectiveQuery = pq.queryText;
                effectiveLanguage = pq.language;
                if (!pq.provider.isEmpty() && pq.provider != QStringLiteral("multi"))
                    effectiveProviders = QStringList{pq.provider};
                // 其余计划查询保留在库中，作为可审计的计划快照；本轮按查询预算逐条消费。
                for (int i = 1; i < planned.size(); ++i)
                    repo.finishQuery(planned.at(i).id, DiscoveryQueryStatus::Skipped, 0, 0,
                                     QStringLiteral("deferred by maxQueriesPerNode"));
            }
            else
            {
                DiscoveryQueryRecord query;
                query.taskId = taskId;
                query.nodeId = node.id;
                query.provider = QStringLiteral("multi");
                query.queryText = node.keyword;
                query.language = config.language;
                query.dimension = QStringLiteral("discovery");
                query.intent = QStringLiteral("legacy_fallback");
                query.priority = node.priority;
                query.status = DiscoveryQueryStatus::Pending;
                const AppError qerr = repo.addQuery(query, &queryId);
                if (!qerr.isOk())
                {
                    fatalError = qerr;
                    errorText = qerr.message();
                    stop = DiscoveryStopReason::Failed;
                    break;
                }
            }
            ++queriesExecuted;

            QList<SearchResultItem> items;
            const AppError serr = m_source.search(effectiveQuery, effectiveLanguage,
                                                  config.maxResultsPerQuery, effectiveProviders,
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
                        if (recordId <= 0 || seenRecordIds.contains(recordId))
                            continue;
                        seenRecordIds.insert(recordId);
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
                        const QString pageUrl = effectiveUrl.trimmed().isEmpty() ? page.url : effectiveUrl;
                        domain::CleanDocument clean;
                        const bool readable = infra::HtmlContentParser().parse(content, &clean).isOk();
                        const QString plainText = clean.fullText;
                        qint64 resourceId = 0;
                        err = AppError::ok();
                        if (readable)
                            err = storePage(m_db, task.subjectId, pageUrl, title, content, clean, &resourceId);
                        if (err.isOk() && recordId > 0)
                            err = repo.markResultCollection(recordId, DiscoveryResultStatus::Fetched,
                                                            resourceId, hash, QString());
                        if (!err.isOk())
                        {
                            fatalError = err;
                            errorText = err.message();
                            stop = DiscoveryStopReason::Failed;
                            break;
                        }
                        QList<domain::ResourceKnowledgePoint> llmPoints;
                        bool usedLlm = false;
                        if (enhancer && plainText.trimmed().size() >= 20)
                        {
                            const AppError perr = enhancer->proofreadResource(
                                node.keyword, title, plainText, &llmPoints);
                            if (perr.isOk() && !llmPoints.isEmpty())
                                usedLlm = true;
                        }
                        if (usedLlm)
                        {
                            // LLM 校对路径：把页面整理成若干条带标题/简介/正文/示例/依据的知识点，
                            // 不再把页面里的导航标题、仓库菜单等碎片当成知识点。
                            for (const domain::ResourceKnowledgePoint &point : llmPoints)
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
                                const QString titleText = point.title.trimmed();
                                const QString norm =
                                    KnowledgeCandidateExtractor::normalizeKeyword(titleText);
                                if (norm.isEmpty() || norm == node.normalizedKeyword)
                                    continue;
                                DiscoveryNodeRecord child;
                                child.taskId = taskId;
                                child.subjectId = task.subjectId;
                                child.parentNodeId = node.id;
                                child.parentKnowledgeId = nodeKnowledgeId;
                                child.keyword = titleText;
                                child.normalizedKeyword = norm;
                                child.depth = childDepth;
                                child.priority = qBound(0.45, 0.55 + point.confidence * 0.35, 0.9);
                                child.status = DiscoveryNodeStatus::Pending;
                                child.sourceOrigin = QStringLiteral("llm_proofread");
                                child.reason = QStringLiteral("LLM 校对资料：%1")
                                                   .arg(title.trimmed().isEmpty()
                                                            ? QUrl(pageUrl).host()
                                                            : title.trimmed());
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

                                const KnowledgeCandidate kc = makeLlmCandidate(
                                    child, nodeKnowledgeId, point, pageUrl, child.priority);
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
                                if (learnedDigestLines.size() < 80)
                                    learnedDigestLines.append(
                                        QStringLiteral("- %1：%2").arg(titleText, point.summary));
                            }
                        }
                        else
                        {
                        QList<DiscoveredCandidate> candidates;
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

    if (onlyNodeId == 0 && stop != DiscoveryStopReason::Failed
        && stop != DiscoveryStopReason::Cancelled)
    {
        fatalError = attachPassages(m_db, task, ctl);
        if (ctl->isCancelled())
            stop = DiscoveryStopReason::Cancelled;
        if (!fatalError.isOk())
        {
            stop = DiscoveryStopReason::Failed;
            errorText = fatalError.message();
        }
    }

    // LLM 模式：用本次校对出的知识点摘要为根主题生成总览（简介/内容/示例），
    // 让「今日任务」里的第一个任务（主题总览）也有可学习内容，而不是占位句。
    if (enhancer && onlyNodeId == 0 && stop != DiscoveryStopReason::Failed
        && stop != DiscoveryStopReason::Cancelled && !learnedDigestLines.isEmpty())
    {
        QList<DiscoveryNodeRecord> allNodes;
        DiscoveryNodeRecord rootNode;
        bool hasRoot = false;
        if (repo.listNodes(taskId, -1, 1000, &allNodes).isOk())
        {
            for (const DiscoveryNodeRecord &n : allNodes)
            {
                if (n.depth == 0)
                {
                    rootNode = n;
                    hasRoot = true;
                    break;
                }
            }
        }
        const QString digest = learnedDigestLines.join(QLatin1Char('\n')).left(6000);
        QList<domain::ResourceKnowledgePoint> overview;
        if (hasRoot && rootNode.knowledgeId > 0 && digest.size() >= 16
            && enhancer->proofreadResource(QString(), task.rootTopic, digest, &overview).isOk()
            && !overview.isEmpty())
        {
            const domain::ResourceKnowledgePoint &pt = overview.first();
            const QString content = domain::formatLessonContent(pt);
            domain::KnowledgeCandidate kc;
            kc.name = task.rootTopic;
            kc.summary = pt.summary;
            kc.content = content;
            kc.keywords = QStringList{task.rootTopic};
            kc.parentId = 0;
            kc.algorithm = QStringLiteral("e11-llm-proofreader");
            kc.algorithmVersion = QStringLiteral("e11-llm-v1");
            kc.confidence = 0.8;
            kc.score = 1.0;
            kc.contentOrigin = QStringLiteral("model_generated");
            kc.difficulty = 1;
            kc.importance = 3;
            kc.estimatedMinutes = 15;
            domain::CandidateEvidence ev;
            ev.evidenceText = pt.evidence.trimmed().left(220);
            ev.weight = 1.0;
            ev.relationType = QStringLiteral("summary");
            ev.originType = QStringLiteral("system_summary");
            kc.evidence.append(ev);
            qint64 rootKid = 0;
            infra::KnowledgeRepository::UpsertOutcome rootOutcome =
                infra::KnowledgeRepository::UpsertOutcome::Created;
            const AppError oerr =
                knowledge.upsertCandidate(task.subjectId, kc, &rootOutcome, &rootKid);
            if (oerr.isOk()
                && rootOutcome == infra::KnowledgeRepository::UpsertOutcome::Protected)
            {
                // 根主题此前已被确认且只是占位描述时，补上总览内容（保留用户已填内容）。
                domain::KnowledgeNode existing;
                if (knowledge.findNode(rootNode.knowledgeId, &existing).isOk())
                {
                    const QString desc = existing.description.trimmed();
                    const bool placeholder =
                        desc.isEmpty() || desc.startsWith(QStringLiteral("知识发现候选"))
                        || desc.startsWith(QStringLiteral("来自知识发现任务"));
                    if (existing.content.trimmed().isEmpty() && placeholder)
                    {
                        (void)knowledge.updateNode(existing.id, existing.name, pt.summary, content,
                                                   existing.difficulty, existing.estimatedMinutes,
                                                   existing.importance);
                    }
                }
            }
        }
    }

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
