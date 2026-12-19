#include "Infrastructure/DiscoveryRepository.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace kf
{
namespace infra
{

namespace
{

domain::AppError sqlError(const QString &context, const QSqlError &error)
{
    return domain::AppError(domain::ErrorCode::DatabaseError,
                            QStringLiteral("%1: %2").arg(context, error.text()));
}

domain::AppError invalid(const QString &message)
{
    return domain::AppError(domain::ErrorCode::InvalidArgument, message);
}

domain::AppError notFound(const QString &message)
{
    return domain::AppError(domain::ErrorCode::NotFound, message);
}

QSqlDatabase openConnection(Database &db, const QString &feature)
{
    const QSqlDatabase sqlDb = db.acquireForCurrentThread();
    if (!sqlDb.isValid() || !sqlDb.isOpen())
        return QSqlDatabase();
    Q_UNUSED(feature);
    return sqlDb;
}

/// 0 或负值 → SQL NULL（可空外键/引用列）。
QVariant nullableId(qint64 value)
{
    return value > 0 ? QVariant(value) : QVariant();
}

/// 空串 → SQL NULL（可空时间文本列）。
QVariant nullableText(const QString &text)
{
    return text.isEmpty() ? QVariant() : QVariant(text);
}

/// NOT NULL 文本列：默认构造的 QString 是 null，直接绑定会变成 SQL NULL；
/// 统一归一为空串，避免 NOT NULL 约束误报。
QVariant requiredText(const QString &value)
{
    return value.isNull() ? QVariant(QStringLiteral("")) : QVariant(value);
}

const char *const kTaskColumns =
    "id, subject_id, root_topic, language, profile_json, config_json, status, stage, "
    "stop_reason, total_nodes, expanded_nodes, discovered_nodes, duplicate_nodes, "
    "pages_fetched, pages_failed, error_message, started_at, finished_at, created_at, "
    "updated_at";

void fillTask(const QSqlQuery &q, domain::DiscoveryTaskRecord *out)
{
    out->id = q.value(QStringLiteral("id")).toLongLong();
    out->subjectId = q.value(QStringLiteral("subject_id")).toLongLong();
    out->rootTopic = q.value(QStringLiteral("root_topic")).toString();
    out->language = q.value(QStringLiteral("language")).toString();
    out->profileJson = q.value(QStringLiteral("profile_json")).toString();
    out->configJson = q.value(QStringLiteral("config_json")).toString();
    out->status = domain::discoveryTaskStatusFromString(
        q.value(QStringLiteral("status")).toString());
    out->stage = q.value(QStringLiteral("stage")).toString();
    out->stopReason = q.value(QStringLiteral("stop_reason")).toString();
    out->counters.totalNodes = q.value(QStringLiteral("total_nodes")).toInt();
    out->counters.expandedNodes = q.value(QStringLiteral("expanded_nodes")).toInt();
    out->counters.discoveredNodes = q.value(QStringLiteral("discovered_nodes")).toInt();
    out->counters.duplicateNodes = q.value(QStringLiteral("duplicate_nodes")).toInt();
    out->counters.pagesFetched = q.value(QStringLiteral("pages_fetched")).toInt();
    out->counters.pagesFailed = q.value(QStringLiteral("pages_failed")).toInt();
    out->errorMessage = q.value(QStringLiteral("error_message")).toString();
    out->startedAt = q.value(QStringLiteral("started_at")).toString();
    out->finishedAt = q.value(QStringLiteral("finished_at")).toString();
    out->createdAt = q.value(QStringLiteral("created_at")).toString();
    out->updatedAt = q.value(QStringLiteral("updated_at")).toString();
}

const char *const kNodeColumns =
    "id, task_id, subject_id, parent_node_id, parent_knowledge_id, knowledge_id, keyword, "
    "normalized_keyword, depth, priority, status, expand_count, retry_count, source_origin, "
    "reason, last_error, created_at, updated_at";

void fillNode(const QSqlQuery &q, domain::DiscoveryNodeRecord *out)
{
    out->id = q.value(QStringLiteral("id")).toLongLong();
    out->taskId = q.value(QStringLiteral("task_id")).toLongLong();
    out->subjectId = q.value(QStringLiteral("subject_id")).toLongLong();
    out->parentNodeId = q.value(QStringLiteral("parent_node_id")).toLongLong();
    out->parentKnowledgeId = q.value(QStringLiteral("parent_knowledge_id")).toLongLong();
    out->knowledgeId = q.value(QStringLiteral("knowledge_id")).toLongLong();
    out->keyword = q.value(QStringLiteral("keyword")).toString();
    out->normalizedKeyword = q.value(QStringLiteral("normalized_keyword")).toString();
    out->depth = q.value(QStringLiteral("depth")).toInt();
    out->priority = q.value(QStringLiteral("priority")).toDouble();
    out->status = domain::discoveryNodeStatusFromString(
        q.value(QStringLiteral("status")).toString());
    out->expandCount = q.value(QStringLiteral("expand_count")).toInt();
    out->retryCount = q.value(QStringLiteral("retry_count")).toInt();
    out->sourceOrigin = q.value(QStringLiteral("source_origin")).toString();
    out->reason = q.value(QStringLiteral("reason")).toString();
    out->lastError = q.value(QStringLiteral("last_error")).toString();
    out->createdAt = q.value(QStringLiteral("created_at")).toString();
    out->updatedAt = q.value(QStringLiteral("updated_at")).toString();
}

const char *const kQueryColumns =
    "id, task_id, node_id, provider, query_text, language, dimension, intent, priority, "
    "status, result_count, fetched_count, error_message, executed_at, created_at, "
    "normalized_query, plan_reason, source_type, is_planned";

void fillQuery(const QSqlQuery &q, domain::DiscoveryQueryRecord *out)
{
    out->id = q.value(QStringLiteral("id")).toLongLong();
    out->taskId = q.value(QStringLiteral("task_id")).toLongLong();
    out->nodeId = q.value(QStringLiteral("node_id")).toLongLong();
    out->provider = q.value(QStringLiteral("provider")).toString();
    out->queryText = q.value(QStringLiteral("query_text")).toString();
    out->language = q.value(QStringLiteral("language")).toString();
    out->dimension = q.value(QStringLiteral("dimension")).toString();
    out->intent = q.value(QStringLiteral("intent")).toString();
    out->priority = q.value(QStringLiteral("priority")).toDouble();
    out->status = domain::discoveryQueryStatusFromString(
        q.value(QStringLiteral("status")).toString());
    out->resultCount = q.value(QStringLiteral("result_count")).toInt();
    out->fetchedCount = q.value(QStringLiteral("fetched_count")).toInt();
    out->errorMessage = q.value(QStringLiteral("error_message")).toString();
    out->executedAt = q.value(QStringLiteral("executed_at")).toString();
    out->createdAt = q.value(QStringLiteral("created_at")).toString();
    out->normalizedQuery = q.value(QStringLiteral("normalized_query")).toString();
    out->planReason = q.value(QStringLiteral("plan_reason")).toString();
    out->sourceType = q.value(QStringLiteral("source_type")).toString();
    out->planned = q.value(QStringLiteral("is_planned")).toBool();
}

const char *const kResultColumns =
    "id, task_id, node_id, query_id, provider, source_name, source_type, credibility, title, "
    "normalized_title, url, normalized_url, snippet, language, published_at, content_hash, "
    "collection_status, error_message, dedup_group_key, resource_id, fetched_at, created_at";

void fillResult(const QSqlQuery &q, domain::DiscoveryResultRecord *out)
{
    out->id = q.value(QStringLiteral("id")).toLongLong();
    out->taskId = q.value(QStringLiteral("task_id")).toLongLong();
    out->nodeId = q.value(QStringLiteral("node_id")).toLongLong();
    out->queryId = q.value(QStringLiteral("query_id")).toLongLong();
    out->provider = q.value(QStringLiteral("provider")).toString();
    out->sourceName = q.value(QStringLiteral("source_name")).toString();
    out->sourceType = domain::sourceTypeFromString(
        q.value(QStringLiteral("source_type")).toString());
    out->credibility = q.value(QStringLiteral("credibility")).toDouble();
    out->title = q.value(QStringLiteral("title")).toString();
    out->normalizedTitle = q.value(QStringLiteral("normalized_title")).toString();
    out->url = q.value(QStringLiteral("url")).toString();
    out->normalizedUrl = q.value(QStringLiteral("normalized_url")).toString();
    out->snippet = q.value(QStringLiteral("snippet")).toString();
    out->language = q.value(QStringLiteral("language")).toString();
    out->publishedAt = q.value(QStringLiteral("published_at")).toString();
    out->contentHash = q.value(QStringLiteral("content_hash")).toString();
    out->collectionStatus = domain::discoveryResultStatusFromString(
        q.value(QStringLiteral("collection_status")).toString());
    out->errorMessage = q.value(QStringLiteral("error_message")).toString();
    out->dedupGroupKey = q.value(QStringLiteral("dedup_group_key")).toString();
    out->resourceId = q.value(QStringLiteral("resource_id")).toLongLong();
    out->fetchedAt = q.value(QStringLiteral("fetched_at")).toString();
    out->createdAt = q.value(QStringLiteral("created_at")).toString();
}

const char *const kRunColumns =
    "id, task_id, run_index, status, stop_reason, nodes_added, nodes_duplicate, "
    "pages_fetched, pages_failed, queries_executed, error_message, started_at, finished_at";

void fillRun(const QSqlQuery &q, domain::DiscoveryRunRecord *out)
{
    out->id = q.value(QStringLiteral("id")).toLongLong();
    out->taskId = q.value(QStringLiteral("task_id")).toLongLong();
    out->runIndex = q.value(QStringLiteral("run_index")).toInt();
    out->status = domain::discoveryRunStatusFromString(
        q.value(QStringLiteral("status")).toString());
    out->stopReason = q.value(QStringLiteral("stop_reason")).toString();
    out->nodesAdded = q.value(QStringLiteral("nodes_added")).toInt();
    out->nodesDuplicate = q.value(QStringLiteral("nodes_duplicate")).toInt();
    out->pagesFetched = q.value(QStringLiteral("pages_fetched")).toInt();
    out->pagesFailed = q.value(QStringLiteral("pages_failed")).toInt();
    out->queriesExecuted = q.value(QStringLiteral("queries_executed")).toInt();
    out->errorMessage = q.value(QStringLiteral("error_message")).toString();
    out->startedAt = q.value(QStringLiteral("started_at")).toString();
    out->finishedAt = q.value(QStringLiteral("finished_at")).toString();
}

} // namespace

DiscoveryRepository::DiscoveryRepository(Database &db)
    : m_db(db)
{
}

// ---- Task ----

domain::AppError DiscoveryRepository::createTask(const domain::DiscoveryTaskRecord &task,
                                                 qint64 *outId)
{
    if (outId)
        *outId = 0;
    if (task.subjectId <= 0)
        return invalid(QStringLiteral("discovery task subjectId must be positive"));
    if (task.rootTopic.trimmed().isEmpty())
        return invalid(QStringLiteral("discovery task rootTopic must not be empty"));

    const QSqlDatabase db = openConnection(m_db, QStringLiteral("discovery task"));
    if (!db.isValid())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for discovery"));

    const QString now = Database::nowIsoUtc();
    const QString createdAt = task.createdAt.isEmpty() ? now : task.createdAt;
    const QString updatedAt = task.updatedAt.isEmpty() ? createdAt : task.updatedAt;
    const QString stage = task.stage.isEmpty() ? QStringLiteral("understanding") : task.stage;
    const QString profileJson =
        task.profileJson.isEmpty() ? QStringLiteral("{}") : task.profileJson;
    const QString configJson =
        task.configJson.isEmpty() ? QStringLiteral("{}") : task.configJson;

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "INSERT INTO discovery_tasks "
            "(subject_id, root_topic, language, profile_json, config_json, status, stage, "
            "stop_reason, total_nodes, expanded_nodes, discovered_nodes, duplicate_nodes, "
            "pages_fetched, pages_failed, error_message, started_at, finished_at, "
            "created_at, updated_at) "
            "VALUES (:s,:rt,:lang,:pj,:cj,:st,:stage,:sr,:tn,:en,:dn,:dup,:pf,:pfl,:err,"
            ":sa,:fa,:ca,:ua)")))
        return sqlError(QStringLiteral("prepare insert discovery task"), q.lastError());

    q.bindValue(QStringLiteral(":s"), task.subjectId);
    q.bindValue(QStringLiteral(":rt"), requiredText(task.rootTopic.trimmed()));
    q.bindValue(QStringLiteral(":lang"), requiredText(task.language));
    q.bindValue(QStringLiteral(":pj"), profileJson);
    q.bindValue(QStringLiteral(":cj"), configJson);
    q.bindValue(QStringLiteral(":st"), domain::discoveryTaskStatusToString(task.status));
    q.bindValue(QStringLiteral(":stage"), requiredText(stage));
    q.bindValue(QStringLiteral(":sr"), requiredText(task.stopReason));
    q.bindValue(QStringLiteral(":tn"), task.counters.totalNodes);
    q.bindValue(QStringLiteral(":en"), task.counters.expandedNodes);
    q.bindValue(QStringLiteral(":dn"), task.counters.discoveredNodes);
    q.bindValue(QStringLiteral(":dup"), task.counters.duplicateNodes);
    q.bindValue(QStringLiteral(":pf"), task.counters.pagesFetched);
    q.bindValue(QStringLiteral(":pfl"), task.counters.pagesFailed);
    q.bindValue(QStringLiteral(":err"), requiredText(task.errorMessage));
    q.bindValue(QStringLiteral(":sa"), nullableText(task.startedAt));
    q.bindValue(QStringLiteral(":fa"), nullableText(task.finishedAt));
    q.bindValue(QStringLiteral(":ca"), createdAt);
    q.bindValue(QStringLiteral(":ua"), updatedAt);
    if (!q.exec())
        return sqlError(QStringLiteral("insert discovery task"), q.lastError());

    if (outId)
        *outId = q.lastInsertId().toLongLong();
    return domain::AppError::ok();
}

domain::AppError DiscoveryRepository::findTask(qint64 id,
                                               domain::DiscoveryTaskRecord *out)
{
    if (!out)
        return invalid(QStringLiteral("discovery findTask output must not be null"));
    if (id <= 0)
        return invalid(QStringLiteral("discovery task id must be positive"));
    *out = domain::DiscoveryTaskRecord();

    const QSqlDatabase db = openConnection(m_db, QStringLiteral("discovery task"));
    if (!db.isValid())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for discovery"));

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral("SELECT %1 FROM discovery_tasks WHERE id=:id")
                       .arg(QString::fromLatin1(kTaskColumns))))
        return sqlError(QStringLiteral("prepare find discovery task"), q.lastError());
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("find discovery task"), q.lastError());
    if (!q.next())
        return notFound(QStringLiteral("discovery task not found: %1").arg(id));
    fillTask(q, out);
    return domain::AppError::ok();
}

domain::AppError DiscoveryRepository::listTasks(qint64 subjectId, int limit,
                                                QList<domain::DiscoveryTaskRecord> *out)
{
    if (!out)
        return invalid(QStringLiteral("discovery listTasks output must not be null"));
    out->clear();
    if (subjectId <= 0)
        return invalid(QStringLiteral("discovery listTasks subjectId must be positive"));

    const QSqlDatabase db = openConnection(m_db, QStringLiteral("discovery task"));
    if (!db.isValid())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for discovery"));

    const int bounded = limit <= 0 ? 20 : qMin(limit, 200);
    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral("SELECT %1 FROM discovery_tasks WHERE subject_id=:s "
                                  "ORDER BY created_at DESC, id DESC LIMIT :lim")
                       .arg(QString::fromLatin1(kTaskColumns))))
        return sqlError(QStringLiteral("prepare list discovery tasks"), q.lastError());
    q.bindValue(QStringLiteral(":s"), subjectId);
    q.bindValue(QStringLiteral(":lim"), bounded);
    if (!q.exec())
        return sqlError(QStringLiteral("list discovery tasks"), q.lastError());
    while (q.next())
    {
        domain::DiscoveryTaskRecord record;
        fillTask(q, &record);
        out->append(record);
    }
    return domain::AppError::ok();
}

domain::AppError DiscoveryRepository::updateTaskStatus(qint64 id,
                                                       domain::DiscoveryTaskStatus status,
                                                       const QString &stage,
                                                       const QString &stopReason,
                                                       const QString &errorMessage)
{
    if (id <= 0)
        return invalid(QStringLiteral("discovery task id must be positive"));
    const QSqlDatabase db = openConnection(m_db, QStringLiteral("discovery task"));
    if (!db.isValid())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for discovery"));

    const QString now = Database::nowIsoUtc();
    const QString statusText = domain::discoveryTaskStatusToString(status);
    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "UPDATE discovery_tasks SET status=:st, stage=:stage, stop_reason=:sr, "
            "error_message=:err, updated_at=:ts, "
            "started_at=CASE WHEN :st='running' AND (started_at IS NULL OR started_at='') "
            "THEN :ts ELSE started_at END, "
            "finished_at=CASE WHEN :st IN ('completed','failed','cancelled') THEN :ts "
            "WHEN :st IN ('running','paused') THEN NULL ELSE finished_at END "
            "WHERE id=:id")))
        return sqlError(QStringLiteral("prepare update discovery task status"), q.lastError());
    q.bindValue(QStringLiteral(":st"), statusText);
    q.bindValue(QStringLiteral(":stage"), requiredText(stage));
    q.bindValue(QStringLiteral(":sr"), requiredText(stopReason));
    q.bindValue(QStringLiteral(":err"), requiredText(errorMessage));
    q.bindValue(QStringLiteral(":ts"), now);
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("update discovery task status"), q.lastError());
    if (q.numRowsAffected() <= 0)
        return notFound(QStringLiteral("discovery task not found: %1").arg(id));
    return domain::AppError::ok();
}

domain::AppError DiscoveryRepository::updateTaskCounters(
    qint64 id, const domain::DiscoveryTaskCounters &counters)
{
    if (id <= 0)
        return invalid(QStringLiteral("discovery task id must be positive"));
    const QSqlDatabase db = openConnection(m_db, QStringLiteral("discovery task"));
    if (!db.isValid())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for discovery"));

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "UPDATE discovery_tasks SET total_nodes=:tn, expanded_nodes=:en, "
            "discovered_nodes=:dn, duplicate_nodes=:dup, pages_fetched=:pf, "
            "pages_failed=:pfl, updated_at=:ts WHERE id=:id")))
        return sqlError(QStringLiteral("prepare update discovery task counters"), q.lastError());
    q.bindValue(QStringLiteral(":tn"), counters.totalNodes);
    q.bindValue(QStringLiteral(":en"), counters.expandedNodes);
    q.bindValue(QStringLiteral(":dn"), counters.discoveredNodes);
    q.bindValue(QStringLiteral(":dup"), counters.duplicateNodes);
    q.bindValue(QStringLiteral(":pf"), counters.pagesFetched);
    q.bindValue(QStringLiteral(":pfl"), counters.pagesFailed);
    q.bindValue(QStringLiteral(":ts"), Database::nowIsoUtc());
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("update discovery task counters"), q.lastError());
    if (q.numRowsAffected() <= 0)
        return notFound(QStringLiteral("discovery task not found: %1").arg(id));
    return domain::AppError::ok();
}

domain::AppError DiscoveryRepository::deleteTask(qint64 id)
{
    if (id <= 0)
        return invalid(QStringLiteral("discovery task id must be positive"));
    const QSqlDatabase db = openConnection(m_db, QStringLiteral("discovery task"));
    if (!db.isValid())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for discovery"));

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral("DELETE FROM discovery_tasks WHERE id=:id")))
        return sqlError(QStringLiteral("prepare delete discovery task"), q.lastError());
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("delete discovery task"), q.lastError());
    if (q.numRowsAffected() <= 0)
        return notFound(QStringLiteral("discovery task not found: %1").arg(id));
    return domain::AppError::ok();
}

// ---- Node ----

domain::AppError DiscoveryRepository::addNode(const domain::DiscoveryNodeRecord &node,
                                              qint64 *outId, bool *inserted)
{
    if (outId)
        *outId = 0;
    if (inserted)
        *inserted = false;
    if (node.taskId <= 0)
        return invalid(QStringLiteral("discovery node taskId must be positive"));
    if (node.subjectId <= 0)
        return invalid(QStringLiteral("discovery node subjectId must be positive"));
    if (node.keyword.trimmed().isEmpty())
        return invalid(QStringLiteral("discovery node keyword must not be empty"));
    if (node.normalizedKeyword.trimmed().isEmpty())
        return invalid(QStringLiteral("discovery node normalizedKeyword must not be empty"));
    if (node.depth < 0)
        return invalid(QStringLiteral("discovery node depth must be >= 0"));

    const QSqlDatabase db = openConnection(m_db, QStringLiteral("discovery node"));
    if (!db.isValid())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for discovery"));

    const QString now = Database::nowIsoUtc();
    const QString createdAt = node.createdAt.isEmpty() ? now : node.createdAt;
    const QString updatedAt = node.updatedAt.isEmpty() ? createdAt : node.updatedAt;

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "INSERT INTO discovery_nodes "
            "(task_id, subject_id, parent_node_id, parent_knowledge_id, knowledge_id, keyword, "
            "normalized_keyword, depth, priority, status, expand_count, retry_count, "
            "source_origin, reason, last_error, created_at, updated_at) "
            "VALUES (:t,:s,:pn,:pk,:k,:kw,:nk,:d,:pr,:st,:ec,:rc,:so,:rs,:le,:ca,:ua) "
            "ON CONFLICT(task_id, normalized_keyword) DO NOTHING")))
        return sqlError(QStringLiteral("prepare insert discovery node"), q.lastError());

    q.bindValue(QStringLiteral(":t"), node.taskId);
    q.bindValue(QStringLiteral(":s"), node.subjectId);
    q.bindValue(QStringLiteral(":pn"), nullableId(node.parentNodeId));
    q.bindValue(QStringLiteral(":pk"), nullableId(node.parentKnowledgeId));
    q.bindValue(QStringLiteral(":k"), nullableId(node.knowledgeId));
    q.bindValue(QStringLiteral(":kw"), node.keyword.trimmed());
    q.bindValue(QStringLiteral(":nk"), node.normalizedKeyword.trimmed());
    q.bindValue(QStringLiteral(":d"), node.depth);
    q.bindValue(QStringLiteral(":pr"), node.priority);
    q.bindValue(QStringLiteral(":st"), domain::discoveryNodeStatusToString(node.status));
    q.bindValue(QStringLiteral(":ec"), node.expandCount);
    q.bindValue(QStringLiteral(":rc"), node.retryCount);
    q.bindValue(QStringLiteral(":so"), requiredText(node.sourceOrigin));
    q.bindValue(QStringLiteral(":rs"), requiredText(node.reason));
    q.bindValue(QStringLiteral(":le"), requiredText(node.lastError));
    q.bindValue(QStringLiteral(":ca"), createdAt);
    q.bindValue(QStringLiteral(":ua"), updatedAt);
    if (!q.exec())
        return sqlError(QStringLiteral("insert discovery node"), q.lastError());

    if (q.numRowsAffected() > 0)
    {
        if (outId)
            *outId = q.lastInsertId().toLongLong();
        if (inserted)
            *inserted = true;
        return domain::AppError::ok();
    }

    // 冲突：同任务同归一关键词已存在 → 回读已有 id，幂等返回成功。
    QSqlQuery existing(db);
    if (!existing.prepare(QStringLiteral(
            "SELECT id FROM discovery_nodes WHERE task_id=:t AND normalized_keyword=:nk")))
        return sqlError(QStringLiteral("prepare find existing discovery node"), existing.lastError());
    existing.bindValue(QStringLiteral(":t"), node.taskId);
    existing.bindValue(QStringLiteral(":nk"), node.normalizedKeyword.trimmed());
    if (!existing.exec())
        return sqlError(QStringLiteral("find existing discovery node"), existing.lastError());
    if (!existing.next())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("discovery node conflict but existing row not found"));
    if (outId)
        *outId = existing.value(0).toLongLong();
    if (inserted)
        *inserted = false;
    return domain::AppError::ok();
}

domain::AppError DiscoveryRepository::findNode(qint64 id, domain::DiscoveryNodeRecord *out)
{
    if (!out)
        return invalid(QStringLiteral("discovery findNode output must not be null"));
    if (id <= 0)
        return invalid(QStringLiteral("discovery node id must be positive"));
    *out = domain::DiscoveryNodeRecord();

    const QSqlDatabase db = openConnection(m_db, QStringLiteral("discovery node"));
    if (!db.isValid())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for discovery"));

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral("SELECT %1 FROM discovery_nodes WHERE id=:id")
                       .arg(QString::fromLatin1(kNodeColumns))))
        return sqlError(QStringLiteral("prepare find discovery node"), q.lastError());
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("find discovery node"), q.lastError());
    if (!q.next())
        return notFound(QStringLiteral("discovery node not found: %1").arg(id));
    fillNode(q, out);
    return domain::AppError::ok();
}

domain::AppError DiscoveryRepository::findNodeByKeyword(qint64 taskId,
                                                        const QString &normalizedKeyword,
                                                        domain::DiscoveryNodeRecord *out)
{
    if (!out)
        return invalid(QStringLiteral("discovery findNodeByKeyword output must not be null"));
    if (taskId <= 0)
        return invalid(QStringLiteral("discovery task id must be positive"));
    if (normalizedKeyword.trimmed().isEmpty())
        return invalid(QStringLiteral("normalizedKeyword must not be empty"));
    *out = domain::DiscoveryNodeRecord();

    const QSqlDatabase db = openConnection(m_db, QStringLiteral("discovery node"));
    if (!db.isValid())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for discovery"));

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral("SELECT %1 FROM discovery_nodes "
                                  "WHERE task_id=:t AND normalized_keyword=:nk")
                       .arg(QString::fromLatin1(kNodeColumns))))
        return sqlError(QStringLiteral("prepare find discovery node by keyword"), q.lastError());
    q.bindValue(QStringLiteral(":t"), taskId);
    q.bindValue(QStringLiteral(":nk"), normalizedKeyword.trimmed());
    if (!q.exec())
        return sqlError(QStringLiteral("find discovery node by keyword"), q.lastError());
    if (!q.next())
        return notFound(QStringLiteral("discovery node not found for keyword: %1")
                            .arg(normalizedKeyword));
    fillNode(q, out);
    return domain::AppError::ok();
}

domain::AppError DiscoveryRepository::listNodes(qint64 taskId, int statusFilter, int limit,
                                                QList<domain::DiscoveryNodeRecord> *out)
{
    if (!out)
        return invalid(QStringLiteral("discovery listNodes output must not be null"));
    out->clear();
    if (taskId <= 0)
        return invalid(QStringLiteral("discovery task id must be positive"));

    const QSqlDatabase db = openConnection(m_db, QStringLiteral("discovery node"));
    if (!db.isValid())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for discovery"));

    const int bounded = limit <= 0 ? 200 : qMin(limit, 1000);
    QString sql = QStringLiteral("SELECT %1 FROM discovery_nodes WHERE task_id=:t")
                      .arg(QString::fromLatin1(kNodeColumns));
    if (statusFilter >= 0)
        sql += QStringLiteral(" AND status=:st");
    sql += QStringLiteral(" ORDER BY depth ASC, priority DESC, id ASC LIMIT :lim");

    QSqlQuery q(db);
    if (!q.prepare(sql))
        return sqlError(QStringLiteral("prepare list discovery nodes"), q.lastError());
    q.bindValue(QStringLiteral(":t"), taskId);
    if (statusFilter >= 0)
        q.bindValue(QStringLiteral(":st"),
                    domain::discoveryNodeStatusToString(
                        static_cast<domain::DiscoveryNodeStatus>(statusFilter)));
    q.bindValue(QStringLiteral(":lim"), bounded);
    if (!q.exec())
        return sqlError(QStringLiteral("list discovery nodes"), q.lastError());
    while (q.next())
    {
        domain::DiscoveryNodeRecord record;
        fillNode(q, &record);
        out->append(record);
    }
    return domain::AppError::ok();
}

domain::AppError DiscoveryRepository::setNodeStatus(qint64 id,
                                                    domain::DiscoveryNodeStatus status,
                                                    const QString &lastError)
{
    if (id <= 0)
        return invalid(QStringLiteral("discovery node id must be positive"));
    const QSqlDatabase db = openConnection(m_db, QStringLiteral("discovery node"));
    if (!db.isValid())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for discovery"));

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral("UPDATE discovery_nodes SET status=:st, last_error=:le, "
                                  "updated_at=:ts WHERE id=:id")))
        return sqlError(QStringLiteral("prepare update discovery node status"), q.lastError());
    q.bindValue(QStringLiteral(":st"), domain::discoveryNodeStatusToString(status));
    q.bindValue(QStringLiteral(":le"), requiredText(lastError));
    q.bindValue(QStringLiteral(":ts"), Database::nowIsoUtc());
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("update discovery node status"), q.lastError());
    if (q.numRowsAffected() <= 0)
        return notFound(QStringLiteral("discovery node not found: %1").arg(id));
    return domain::AppError::ok();
}

domain::AppError DiscoveryRepository::markNodeExpanding(qint64 id)
{
    if (id <= 0)
        return invalid(QStringLiteral("discovery node id must be positive"));
    const QSqlDatabase db = openConnection(m_db, QStringLiteral("discovery node"));
    if (!db.isValid())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for discovery"));

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "UPDATE discovery_nodes SET status='expanding', expand_count=expand_count+1, "
            "updated_at=:ts WHERE id=:id")))
        return sqlError(QStringLiteral("prepare mark discovery node expanding"), q.lastError());
    q.bindValue(QStringLiteral(":ts"), Database::nowIsoUtc());
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("mark discovery node expanding"), q.lastError());
    if (q.numRowsAffected() <= 0)
        return notFound(QStringLiteral("discovery node not found: %1").arg(id));
    return domain::AppError::ok();
}

domain::AppError DiscoveryRepository::recordNodeRetry(qint64 id, const QString &lastError)
{
    if (id <= 0)
        return invalid(QStringLiteral("discovery node id must be positive"));
    const QSqlDatabase db = openConnection(m_db, QStringLiteral("discovery node"));
    if (!db.isValid())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for discovery"));

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "UPDATE discovery_nodes SET status='pending', retry_count=retry_count+1, "
            "last_error=:le, updated_at=:ts WHERE id=:id")))
        return sqlError(QStringLiteral("prepare record discovery node retry"), q.lastError());
    q.bindValue(QStringLiteral(":le"), requiredText(lastError));
    q.bindValue(QStringLiteral(":ts"), Database::nowIsoUtc());
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("record discovery node retry"), q.lastError());
    if (q.numRowsAffected() <= 0)
        return notFound(QStringLiteral("discovery node not found: %1").arg(id));
    return domain::AppError::ok();
}

domain::AppError DiscoveryRepository::countNodesByStatus(qint64 taskId,
                                                         domain::DiscoveryNodeStatus status,
                                                         int *out)
{
    if (!out)
        return invalid(QStringLiteral("discovery countNodesByStatus output must not be null"));
    *out = 0;
    if (taskId <= 0)
        return invalid(QStringLiteral("discovery task id must be positive"));
    const QSqlDatabase db = openConnection(m_db, QStringLiteral("discovery node"));
    if (!db.isValid())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for discovery"));

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "SELECT count(*) FROM discovery_nodes WHERE task_id=:t AND status=:st")))
        return sqlError(QStringLiteral("prepare count discovery nodes"), q.lastError());
    q.bindValue(QStringLiteral(":t"), taskId);
    q.bindValue(QStringLiteral(":st"), domain::discoveryNodeStatusToString(status));
    if (!q.exec())
        return sqlError(QStringLiteral("count discovery nodes"), q.lastError());
    if (q.next())
        *out = q.value(0).toInt();
    return domain::AppError::ok();
}

domain::AppError DiscoveryRepository::setNodeKnowledgeId(qint64 nodeId, qint64 knowledgeId)
{
    if (nodeId <= 0)
        return invalid(QStringLiteral("discovery node id must be positive"));
    const QSqlDatabase db = openConnection(m_db, QStringLiteral("discovery node"));
    if (!db.isValid())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for discovery"));
    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "UPDATE discovery_nodes SET knowledge_id=:k, updated_at=:ts WHERE id=:id")))
        return sqlError(QStringLiteral("prepare set discovery node knowledge"), q.lastError());
    q.bindValue(QStringLiteral(":k"),
                knowledgeId > 0 ? QVariant(knowledgeId) : QVariant(QString()));
    q.bindValue(QStringLiteral(":ts"), Database::nowIsoUtc());
    q.bindValue(QStringLiteral(":id"), nodeId);
    if (!q.exec())
        return sqlError(QStringLiteral("set discovery node knowledge"), q.lastError());
    if (q.numRowsAffected() <= 0)
        return notFound(QStringLiteral("discovery node not found: %1").arg(nodeId));
    return domain::AppError::ok();
}

// ---- Query ----

domain::AppError DiscoveryRepository::addQuery(const domain::DiscoveryQueryRecord &query,
                                               qint64 *outId)
{
    if (outId)
        *outId = 0;
    if (query.taskId <= 0)
        return invalid(QStringLiteral("discovery query taskId must be positive"));
    if (query.provider.trimmed().isEmpty())
        return invalid(QStringLiteral("discovery query provider must not be empty"));
    if (query.queryText.trimmed().isEmpty())
        return invalid(QStringLiteral("discovery query text must not be empty"));

    const QSqlDatabase db = openConnection(m_db, QStringLiteral("discovery query"));
    if (!db.isValid())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for discovery"));

    const QString now = Database::nowIsoUtc();
    const QString createdAt = query.createdAt.isEmpty() ? now : query.createdAt;

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "INSERT INTO discovery_queries "
            "(task_id, node_id, provider, query_text, language, dimension, intent, priority, "
            "status, result_count, fetched_count, error_message, executed_at, created_at, "
            "normalized_query, plan_reason, source_type, is_planned) "
            "VALUES (:t,:n,:p,:qt,:lang,:dim,:intent,:pr,:st,:rc,:fc,:err,:ea,:ca,:nq,:prs,:sty,:pl)")))
        return sqlError(QStringLiteral("prepare insert discovery query"), q.lastError());
    q.bindValue(QStringLiteral(":t"), query.taskId);
    q.bindValue(QStringLiteral(":n"), nullableId(query.nodeId));
    q.bindValue(QStringLiteral(":p"), requiredText(query.provider));
    q.bindValue(QStringLiteral(":qt"), requiredText(query.queryText));
    q.bindValue(QStringLiteral(":lang"), requiredText(query.language));
    q.bindValue(QStringLiteral(":dim"), requiredText(query.dimension));
    q.bindValue(QStringLiteral(":intent"), requiredText(query.intent));
    q.bindValue(QStringLiteral(":pr"), query.priority);
    q.bindValue(QStringLiteral(":st"), domain::discoveryQueryStatusToString(query.status));
    q.bindValue(QStringLiteral(":rc"), query.resultCount);
    q.bindValue(QStringLiteral(":fc"), query.fetchedCount);
    q.bindValue(QStringLiteral(":err"), requiredText(query.errorMessage));
    q.bindValue(QStringLiteral(":ea"), nullableText(query.executedAt));
    q.bindValue(QStringLiteral(":ca"), createdAt);
    q.bindValue(QStringLiteral(":nq"), requiredText(query.normalizedQuery));
    q.bindValue(QStringLiteral(":prs"), requiredText(query.planReason));
    q.bindValue(QStringLiteral(":sty"), requiredText(query.sourceType));
    q.bindValue(QStringLiteral(":pl"), query.planned ? 1 : 0);
    if (!q.exec())
        return sqlError(QStringLiteral("insert discovery query"), q.lastError());

    if (outId)
        *outId = q.lastInsertId().toLongLong();
    return domain::AppError::ok();
}

domain::AppError DiscoveryRepository::finishQuery(qint64 id, domain::DiscoveryQueryStatus status,
                                                  int resultCount, int fetchedCount,
                                                  const QString &errorMessage)
{
    if (id <= 0)
        return invalid(QStringLiteral("discovery query id must be positive"));
    const QSqlDatabase db = openConnection(m_db, QStringLiteral("discovery query"));
    if (!db.isValid())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for discovery"));

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "UPDATE discovery_queries SET status=:st, result_count=:rc, fetched_count=:fc, "
            "error_message=:err, executed_at=:ea WHERE id=:id")))
        return sqlError(QStringLiteral("prepare finish discovery query"), q.lastError());
    q.bindValue(QStringLiteral(":st"), domain::discoveryQueryStatusToString(status));
    q.bindValue(QStringLiteral(":rc"), resultCount);
    q.bindValue(QStringLiteral(":fc"), fetchedCount);
    q.bindValue(QStringLiteral(":err"), requiredText(errorMessage));
    q.bindValue(QStringLiteral(":ea"), Database::nowIsoUtc());
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("finish discovery query"), q.lastError());
    if (q.numRowsAffected() <= 0)
        return notFound(QStringLiteral("discovery query not found: %1").arg(id));
    return domain::AppError::ok();
}

domain::AppError DiscoveryRepository::listQueries(qint64 taskId,
                                                  QList<domain::DiscoveryQueryRecord> *out)
{
    if (!out)
        return invalid(QStringLiteral("discovery listQueries output must not be null"));
    out->clear();
    if (taskId <= 0)
        return invalid(QStringLiteral("discovery task id must be positive"));
    const QSqlDatabase db = openConnection(m_db, QStringLiteral("discovery query"));
    if (!db.isValid())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for discovery"));

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral("SELECT %1 FROM discovery_queries WHERE task_id=:t "
                                  "ORDER BY id ASC")
                       .arg(QString::fromLatin1(kQueryColumns))))
        return sqlError(QStringLiteral("prepare list discovery queries"), q.lastError());
    q.bindValue(QStringLiteral(":t"), taskId);
    if (!q.exec())
        return sqlError(QStringLiteral("list discovery queries"), q.lastError());
    while (q.next())
    {
        domain::DiscoveryQueryRecord record;
        fillQuery(q, &record);
        out->append(record);
    }
    return domain::AppError::ok();
}

// ---- Result ----

domain::AppError DiscoveryRepository::addResult(const domain::DiscoveryResultRecord &result,
                                                qint64 *outId)
{
    if (outId)
        *outId = 0;
    if (result.taskId <= 0)
        return invalid(QStringLiteral("discovery result taskId must be positive"));
    if (result.url.trimmed().isEmpty())
        return invalid(QStringLiteral("discovery result url must not be empty"));
    if (result.normalizedUrl.trimmed().isEmpty())
        return invalid(QStringLiteral("discovery result normalizedUrl must not be empty"));

    const QSqlDatabase db = openConnection(m_db, QStringLiteral("discovery result"));
    if (!db.isValid())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for discovery"));

    const QString now = Database::nowIsoUtc();
    const QString createdAt = result.createdAt.isEmpty() ? now : result.createdAt;

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "INSERT INTO discovery_results "
            "(task_id, node_id, query_id, provider, source_name, source_type, credibility, "
            "title, normalized_title, url, normalized_url, snippet, language, published_at, "
            "content_hash, collection_status, error_message, dedup_group_key, resource_id, "
            "fetched_at, created_at) "
            "VALUES (:t,:n,:q,:p,:sn,:st,:cred,:ti,:nt,:u,:nu,:snip,:lang,:pub,:ch,:cs,:err,"
            ":dg,:rid,:fa,:ca)")))
        return sqlError(QStringLiteral("prepare insert discovery result"), q.lastError());
    q.bindValue(QStringLiteral(":t"), result.taskId);
    q.bindValue(QStringLiteral(":n"), nullableId(result.nodeId));
    q.bindValue(QStringLiteral(":q"), nullableId(result.queryId));
    q.bindValue(QStringLiteral(":p"), requiredText(result.provider));
    q.bindValue(QStringLiteral(":sn"), requiredText(result.sourceName));
    q.bindValue(QStringLiteral(":st"), domain::sourceTypeToString(result.sourceType));
    q.bindValue(QStringLiteral(":cred"), result.credibility);
    q.bindValue(QStringLiteral(":ti"), requiredText(result.title));
    q.bindValue(QStringLiteral(":nt"), requiredText(result.normalizedTitle));
    q.bindValue(QStringLiteral(":u"), requiredText(result.url));
    q.bindValue(QStringLiteral(":nu"), requiredText(result.normalizedUrl));
    q.bindValue(QStringLiteral(":snip"), requiredText(result.snippet));
    q.bindValue(QStringLiteral(":lang"), requiredText(result.language));
    q.bindValue(QStringLiteral(":pub"), nullableText(result.publishedAt));
    q.bindValue(QStringLiteral(":ch"), requiredText(result.contentHash));
    q.bindValue(QStringLiteral(":cs"),
                domain::discoveryResultStatusToString(result.collectionStatus));
    q.bindValue(QStringLiteral(":err"), requiredText(result.errorMessage));
    q.bindValue(QStringLiteral(":dg"), requiredText(result.dedupGroupKey));
    q.bindValue(QStringLiteral(":rid"), nullableId(result.resourceId));
    q.bindValue(QStringLiteral(":fa"), nullableText(result.fetchedAt));
    q.bindValue(QStringLiteral(":ca"), createdAt);
    if (!q.exec())
        return sqlError(QStringLiteral("insert discovery result"), q.lastError());

    if (outId)
        *outId = q.lastInsertId().toLongLong();
    return domain::AppError::ok();
}

domain::AppError DiscoveryRepository::findResult(qint64 id,
                                                 domain::DiscoveryResultRecord *out)
{
    if (!out)
        return invalid(QStringLiteral("discovery findResult output must not be null"));
    if (id <= 0)
        return invalid(QStringLiteral("discovery result id must be positive"));
    *out = domain::DiscoveryResultRecord();

    const QSqlDatabase db = openConnection(m_db, QStringLiteral("discovery result"));
    if (!db.isValid())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for discovery"));

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral("SELECT %1 FROM discovery_results WHERE id=:id")
                       .arg(QString::fromLatin1(kResultColumns))))
        return sqlError(QStringLiteral("prepare find discovery result"), q.lastError());
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("find discovery result"), q.lastError());
    if (!q.next())
        return notFound(QStringLiteral("discovery result not found: %1").arg(id));
    fillResult(q, out);
    return domain::AppError::ok();
}

domain::AppError DiscoveryRepository::listResults(qint64 taskId,
                                                  QList<domain::DiscoveryResultRecord> *out)
{
    if (!out)
        return invalid(QStringLiteral("discovery listResults output must not be null"));
    out->clear();
    if (taskId <= 0)
        return invalid(QStringLiteral("discovery task id must be positive"));
    const QSqlDatabase db = openConnection(m_db, QStringLiteral("discovery result"));
    if (!db.isValid())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for discovery"));

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral("SELECT %1 FROM discovery_results WHERE task_id=:t "
                                  "ORDER BY id ASC")
                       .arg(QString::fromLatin1(kResultColumns))))
        return sqlError(QStringLiteral("prepare list discovery results"), q.lastError());
    q.bindValue(QStringLiteral(":t"), taskId);
    if (!q.exec())
        return sqlError(QStringLiteral("list discovery results"), q.lastError());
    while (q.next())
    {
        domain::DiscoveryResultRecord record;
        fillResult(q, &record);
        out->append(record);
    }
    return domain::AppError::ok();
}

domain::AppError DiscoveryRepository::listResultsByKnowledge(
    qint64 knowledgeId, QList<domain::DiscoveryResultRecord> *out)
{
    if (!out)
        return invalid(QStringLiteral("discovery listResultsByKnowledge output must not be null"));
    out->clear();
    if (knowledgeId <= 0)
        return invalid(QStringLiteral("knowledge id must be positive"));
    const QSqlDatabase db = openConnection(m_db, QStringLiteral("discovery result"));
    if (!db.isValid())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for discovery"));

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "SELECT r.* FROM discovery_results r "
            "JOIN discovery_nodes n ON n.id = r.node_id "
            "WHERE n.knowledge_id = :kid "
            "ORDER BY CASE r.collection_status WHEN 'fetched' THEN 0 "
            "WHEN 'new' THEN 1 ELSE 2 END, r.id ASC LIMIT 40")))
        return sqlError(QStringLiteral("prepare list discovery results by knowledge"), q.lastError());
    q.bindValue(QStringLiteral(":kid"), knowledgeId);
    if (!q.exec())
        return sqlError(QStringLiteral("list discovery results by knowledge"), q.lastError());
    while (q.next())
    {
        domain::DiscoveryResultRecord record;
        fillResult(q, &record);
        out->append(record);
    }
    return domain::AppError::ok();
}

domain::AppError DiscoveryRepository::markResultCollection(
    qint64 id, domain::DiscoveryResultStatus status, qint64 resourceId,
    const QString &contentHash, const QString &errorMessage)
{
    if (id <= 0)
        return invalid(QStringLiteral("discovery result id must be positive"));
    const QSqlDatabase db = openConnection(m_db, QStringLiteral("discovery result"));
    if (!db.isValid())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for discovery"));

    DbTransaction tx(db);
    if (!tx.isActive())
        return sqlError(QStringLiteral("BEGIN mark discovery result collection"), QSqlError(tx.errorText()));

    {
        QSqlQuery check(db);
        if (!check.prepare(QStringLiteral(
                "SELECT collection_status FROM discovery_results WHERE id=:id")))
            return sqlError(QStringLiteral("prepare find discovery result status"), check.lastError());
        check.bindValue(QStringLiteral(":id"), id);
        if (!check.exec())
            return sqlError(QStringLiteral("find discovery result status"), check.lastError());
        if (!check.next())
            return notFound(QStringLiteral("discovery result not found: %1").arg(id));
        const domain::DiscoveryResultStatus current =
            domain::discoveryResultStatusFromString(check.value(0).toString());
        if (!domain::canTransitionDiscoveryResultStatus(current, status))
        {
            return invalid(QStringLiteral("invalid discovery result status transition: %1 -> %2")
                               .arg(domain::discoveryResultStatusToString(current),
                                    domain::discoveryResultStatusToString(status)));
        }
    }

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "UPDATE discovery_results SET collection_status=:cs, content_hash=:ch, "
            "error_message=:err, resource_id=:rid, fetched_at=:fa WHERE id=:id")))
        return sqlError(QStringLiteral("prepare mark discovery result collection"), q.lastError());
    q.bindValue(QStringLiteral(":cs"), domain::discoveryResultStatusToString(status));
    q.bindValue(QStringLiteral(":ch"), requiredText(contentHash));
    q.bindValue(QStringLiteral(":err"), requiredText(errorMessage));
    q.bindValue(QStringLiteral(":rid"), nullableId(resourceId));
    q.bindValue(QStringLiteral(":fa"), Database::nowIsoUtc());
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("mark discovery result collection"), q.lastError());
    if (q.numRowsAffected() <= 0)
        return notFound(QStringLiteral("discovery result not found: %1").arg(id));
    if (!tx.commit())
        return sqlError(QStringLiteral("COMMIT mark discovery result collection"), QSqlError(tx.errorText()));
    return domain::AppError::ok();
}

domain::AppError DiscoveryRepository::findResultByNormalizedUrl(
    qint64 taskId, const QString &normalizedUrl, domain::DiscoveryResultRecord *out)
{
    if (!out)
        return invalid(QStringLiteral("discovery findResultByNormalizedUrl output must not be null"));
    if (taskId <= 0)
        return invalid(QStringLiteral("discovery task id must be positive"));
    const QString normalized = normalizedUrl.trimmed();
    if (normalized.isEmpty())
        return invalid(QStringLiteral("normalizedUrl must not be empty"));
    *out = domain::DiscoveryResultRecord();

    const QSqlDatabase db = openConnection(m_db, QStringLiteral("discovery result"));
    if (!db.isValid())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for discovery"));

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "SELECT %1 FROM discovery_results WHERE task_id=:t AND normalized_url=:nu "
            "ORDER BY CASE WHEN collection_status IN "
            "('duplicate_url','duplicate_hash','duplicate_similar') THEN 1 ELSE 0 END, id ASC "
            "LIMIT 1")
                       .arg(QString::fromLatin1(kResultColumns))))
        return sqlError(QStringLiteral("prepare find discovery result by url"), q.lastError());
    q.bindValue(QStringLiteral(":t"), taskId);
    q.bindValue(QStringLiteral(":nu"), normalized);
    if (!q.exec())
        return sqlError(QStringLiteral("find discovery result by url"), q.lastError());
    if (!q.next())
        return notFound(QStringLiteral("discovery result not found for url: %1").arg(normalized));
    fillResult(q, out);
    return domain::AppError::ok();
}

domain::AppError DiscoveryRepository::findResultByContentHash(
    qint64 taskId, const QString &contentHash, domain::DiscoveryResultRecord *out)
{
    if (!out)
        return invalid(QStringLiteral("discovery findResultByContentHash output must not be null"));
    if (taskId <= 0)
        return invalid(QStringLiteral("discovery task id must be positive"));
    const QString hash = contentHash.trimmed();
    if (hash.isEmpty())
        return invalid(QStringLiteral("contentHash must not be empty"));
    *out = domain::DiscoveryResultRecord();

    const QSqlDatabase db = openConnection(m_db, QStringLiteral("discovery result"));
    if (!db.isValid())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for discovery"));

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "SELECT %1 FROM discovery_results WHERE task_id=:t AND content_hash=:ch "
            "ORDER BY CASE WHEN collection_status IN "
            "('duplicate_url','duplicate_hash','duplicate_similar') THEN 1 ELSE 0 END, id ASC "
            "LIMIT 1")
                       .arg(QString::fromLatin1(kResultColumns))))
        return sqlError(QStringLiteral("prepare find discovery result by hash"), q.lastError());
    q.bindValue(QStringLiteral(":t"), taskId);
    q.bindValue(QStringLiteral(":ch"), hash);
    if (!q.exec())
        return sqlError(QStringLiteral("find discovery result by hash"), q.lastError());
    if (!q.next())
        return notFound(QStringLiteral("discovery result not found for content hash: %1").arg(hash));
    fillResult(q, out);
    return domain::AppError::ok();
}

domain::AppError DiscoveryRepository::addResultsBatch(
    const QList<domain::DiscoveryResultRecord> &results, QList<qint64> *outIds)
{
    if (outIds)
        outIds->clear();
    if (results.isEmpty())
        return domain::AppError::ok();

    const QSqlDatabase db = openConnection(m_db, QStringLiteral("discovery result"));
    if (!db.isValid())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for discovery"));

    DbTransaction tx(db);
    if (!tx.isActive())
        return sqlError(QStringLiteral("BEGIN add discovery results batch"), QSqlError(tx.errorText()));

    QList<qint64> ids;
    ids.reserve(results.size());
    for (const domain::DiscoveryResultRecord &result : results)
    {
        qint64 id = 0;
        const domain::AppError err = addResult(result, &id);
        if (!err.isOk())
            return err; // tx 析构自动回滚
        ids.append(id);
    }
    if (!tx.commit())
        return sqlError(QStringLiteral("COMMIT add discovery results batch"), QSqlError(tx.errorText()));
    if (outIds)
        *outIds = ids;
    return domain::AppError::ok();
}

domain::AppError DiscoveryRepository::updateResultStatus(qint64 id,
                                                         domain::DiscoveryResultStatus status,
                                                         const QString &errorMessage)
{
    if (id <= 0)
        return invalid(QStringLiteral("discovery result id must be positive"));
    const QSqlDatabase db = openConnection(m_db, QStringLiteral("discovery result"));
    if (!db.isValid())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for discovery"));

    DbTransaction tx(db);
    if (!tx.isActive())
        return sqlError(QStringLiteral("BEGIN update discovery result status"), QSqlError(tx.errorText()));

    {
        QSqlQuery check(db);
        if (!check.prepare(QStringLiteral(
                "SELECT collection_status FROM discovery_results WHERE id=:id")))
            return sqlError(QStringLiteral("prepare find discovery result status"), check.lastError());
        check.bindValue(QStringLiteral(":id"), id);
        if (!check.exec())
            return sqlError(QStringLiteral("find discovery result status"), check.lastError());
        if (!check.next())
            return notFound(QStringLiteral("discovery result not found: %1").arg(id));
        const domain::DiscoveryResultStatus current =
            domain::discoveryResultStatusFromString(check.value(0).toString());
        if (!domain::canTransitionDiscoveryResultStatus(current, status))
        {
            return invalid(QStringLiteral("invalid discovery result status transition: %1 -> %2")
                               .arg(domain::discoveryResultStatusToString(current),
                                    domain::discoveryResultStatusToString(status)));
        }
    }

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "UPDATE discovery_results SET collection_status=:cs, error_message=:err WHERE id=:id")))
        return sqlError(QStringLiteral("prepare update discovery result status"), q.lastError());
    q.bindValue(QStringLiteral(":cs"), domain::discoveryResultStatusToString(status));
    q.bindValue(QStringLiteral(":err"), requiredText(errorMessage));
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("update discovery result status"), q.lastError());
    if (q.numRowsAffected() <= 0)
        return notFound(QStringLiteral("discovery result not found: %1").arg(id));
    if (!tx.commit())
        return sqlError(QStringLiteral("COMMIT update discovery result status"), QSqlError(tx.errorText()));
    return domain::AppError::ok();
}

// ---- Run ----

domain::AppError DiscoveryRepository::startRun(qint64 taskId, domain::DiscoveryRunRecord *out)
{
    if (!out)
        return invalid(QStringLiteral("discovery startRun output must not be null"));
    if (taskId <= 0)
        return invalid(QStringLiteral("discovery task id must be positive"));
    *out = domain::DiscoveryRunRecord();

    const QSqlDatabase db = openConnection(m_db, QStringLiteral("discovery run"));
    if (!db.isValid())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for discovery"));

    DbTransaction tx(db);
    if (!tx.isActive())
        return sqlError(QStringLiteral("BEGIN discovery startRun"), QSqlError(tx.errorText()));

    int nextIndex = 1;
    {
        QSqlQuery q(db);
        if (!q.prepare(QStringLiteral(
                "SELECT COALESCE(MAX(run_index),0) FROM discovery_runs WHERE task_id=:t")))
            return sqlError(QStringLiteral("prepare next discovery run index"), q.lastError());
        q.bindValue(QStringLiteral(":t"), taskId);
        if (!q.exec())
            return sqlError(QStringLiteral("next discovery run index"), q.lastError());
        if (q.next())
            nextIndex = q.value(0).toInt() + 1;
    }

    const QString now = Database::nowIsoUtc();
    qint64 runId = 0;
    {
        QSqlQuery q(db);
        if (!q.prepare(QStringLiteral(
                "INSERT INTO discovery_runs (task_id, run_index, status, stop_reason, "
                "started_at) VALUES (:t,:ri,'running','',:sa)")))
            return sqlError(QStringLiteral("prepare insert discovery run"), q.lastError());
        q.bindValue(QStringLiteral(":t"), taskId);
        q.bindValue(QStringLiteral(":ri"), nextIndex);
        q.bindValue(QStringLiteral(":sa"), now);
        if (!q.exec())
            return sqlError(QStringLiteral("insert discovery run"), q.lastError());
        runId = q.lastInsertId().toLongLong();
    }
    if (!tx.commit())
        return sqlError(QStringLiteral("commit discovery startRun"), QSqlError(tx.errorText()));

    out->id = runId;
    out->taskId = taskId;
    out->runIndex = nextIndex;
    out->status = domain::DiscoveryRunStatus::Running;
    out->startedAt = now;
    return domain::AppError::ok();
}

domain::AppError DiscoveryRepository::finishRun(qint64 id, domain::DiscoveryRunStatus status,
                                                const QString &stopReason, int nodesAdded,
                                                int nodesDuplicate, int pagesFetched,
                                                int pagesFailed, int queriesExecuted,
                                                const QString &errorMessage)
{
    if (id <= 0)
        return invalid(QStringLiteral("discovery run id must be positive"));
    const QSqlDatabase db = openConnection(m_db, QStringLiteral("discovery run"));
    if (!db.isValid())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for discovery"));

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "UPDATE discovery_runs SET status=:st, stop_reason=:sr, nodes_added=:na, "
            "nodes_duplicate=:nd, pages_fetched=:pf, pages_failed=:pfl, "
            "queries_executed=:qe, error_message=:err, finished_at=:fa WHERE id=:id")))
        return sqlError(QStringLiteral("prepare finish discovery run"), q.lastError());
    q.bindValue(QStringLiteral(":st"), domain::discoveryRunStatusToString(status));
    q.bindValue(QStringLiteral(":sr"), requiredText(stopReason));
    q.bindValue(QStringLiteral(":na"), nodesAdded);
    q.bindValue(QStringLiteral(":nd"), nodesDuplicate);
    q.bindValue(QStringLiteral(":pf"), pagesFetched);
    q.bindValue(QStringLiteral(":pfl"), pagesFailed);
    q.bindValue(QStringLiteral(":qe"), queriesExecuted);
    q.bindValue(QStringLiteral(":err"), requiredText(errorMessage));
    q.bindValue(QStringLiteral(":fa"), Database::nowIsoUtc());
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("finish discovery run"), q.lastError());
    if (q.numRowsAffected() <= 0)
        return notFound(QStringLiteral("discovery run not found: %1").arg(id));
    return domain::AppError::ok();
}

domain::AppError DiscoveryRepository::listRuns(qint64 taskId,
                                               QList<domain::DiscoveryRunRecord> *out)
{
    if (!out)
        return invalid(QStringLiteral("discovery listRuns output must not be null"));
    out->clear();
    if (taskId <= 0)
        return invalid(QStringLiteral("discovery task id must be positive"));
    const QSqlDatabase db = openConnection(m_db, QStringLiteral("discovery run"));
    if (!db.isValid())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for discovery"));

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral("SELECT %1 FROM discovery_runs WHERE task_id=:t "
                                  "ORDER BY run_index ASC")
                       .arg(QString::fromLatin1(kRunColumns))))
        return sqlError(QStringLiteral("prepare list discovery runs"), q.lastError());
    q.bindValue(QStringLiteral(":t"), taskId);
    if (!q.exec())
        return sqlError(QStringLiteral("list discovery runs"), q.lastError());
    while (q.next())
    {
        domain::DiscoveryRunRecord record;
        fillRun(q, &record);
        out->append(record);
    }
    return domain::AppError::ok();
}

} // namespace infra
} // namespace kf
