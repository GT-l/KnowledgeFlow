#pragma once

#include <QList>

#include "Domain/AppError.h"
#include "Domain/Discovery.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace infra
{

/**
 * @brief E11-A 知识发现基础设施仓储（discovery_tasks / nodes / queries / results / runs，schema v20）。
 *
 * 约定：
 *  - 全部 SQL 使用命名参数绑定；连接一律通过 Database::acquireForCurrentThread() 取得，
 *    可由主线程或工作线程调用（各用各的线程私有连接）。
 *  - 错误统一返回 AppError：参数非法 → InvalidArgument；查/改不到 → NotFound；
 *    SQL 执行失败（含外键 / CHECK / UNIQUE 违规）→ DatabaseError。
 *  - 本层只负责可靠持久化与数据库约束，不做主题归一、URL 规范化、去重分组等业务判断
 *    （由 E11-B/D/E 上层完成）。
 */
class DiscoveryRepository
{
public:
    explicit DiscoveryRepository(Database &db);

    // ---- 任务（discovery_tasks）----

    /// outId 可为空（不需要回填 id 时）；subjectId<=0 或 rootTopic 为空 → InvalidArgument。
    AppError createTask(const domain::DiscoveryTaskRecord &task, qint64 *outId);
    /// out 为空 → InvalidArgument；任务不存在 → NotFound。
    AppError findTask(qint64 id, domain::DiscoveryTaskRecord *out);
    /// 按 created_at DESC, id DESC；limit<=0 取 20，上限 200。out 为空 → InvalidArgument。
    AppError listTasks(qint64 subjectId, int limit, QList<domain::DiscoveryTaskRecord> *out);
    /// 更新状态/阶段/停止原因/错误；running 首次写 started_at；终态写 finished_at；
    /// running/paused 清空 finished_at（恢复后重新计）。不存在 → NotFound。
    AppError updateTaskStatus(qint64 id, domain::DiscoveryTaskStatus status,
                              const QString &stage, const QString &stopReason,
                              const QString &errorMessage);
    AppError updateTaskCounters(qint64 id, const domain::DiscoveryTaskCounters &counters);
    /// 删除任务（外键级联清节点/查询/结果/运行）；不存在 → NotFound。
    AppError deleteTask(qint64 id);

    // ---- 节点（discovery_nodes）----

    /// 幂等入队：INSERT ... ON CONFLICT(task_id, normalized_keyword) DO NOTHING。
    /// 新建 → inserted=true；已存在 → 回读已有 id、inserted=false、返回 ok。
    AppError addNode(const domain::DiscoveryNodeRecord &node, qint64 *outId, bool *inserted);
    /// out 为空 → InvalidArgument；节点不存在 → NotFound。
    AppError findNode(qint64 id, domain::DiscoveryNodeRecord *out);
    AppError findNodeByKeyword(qint64 taskId, const QString &normalizedKeyword,
                               domain::DiscoveryNodeRecord *out);
    /// statusFilter<0 不过滤；排序 depth ASC, priority DESC, id ASC；limit<=0 取 200，上限 1000。
    AppError listNodes(qint64 taskId, int statusFilter, int limit,
                       QList<domain::DiscoveryNodeRecord> *out);
    AppError setNodeStatus(qint64 id, domain::DiscoveryNodeStatus status,
                           const QString &lastError = QString());
    /// status='expanding'、expand_count+1；不存在 → NotFound。
    AppError markNodeExpanding(qint64 id);
    /// status='pending'、retry_count+1、记录 last_error；不存在 → NotFound。
    AppError recordNodeRetry(qint64 id, const QString &lastError);
    AppError countNodesByStatus(qint64 taskId, domain::DiscoveryNodeStatus status, int *out);
    /// E11-E：回填节点对应的知识点 id（knowledgeId<=0 → NULL）；不存在 → NotFound。
    AppError setNodeKnowledgeId(qint64 nodeId, qint64 knowledgeId);

    // ---- 查询日志（discovery_queries）----

    AppError addQuery(const domain::DiscoveryQueryRecord &query, qint64 *outId);
    AppError finishQuery(qint64 id, domain::DiscoveryQueryStatus status, int resultCount,
                         int fetchedCount, const QString &errorMessage);
    AppError listQueries(qint64 taskId, QList<domain::DiscoveryQueryRecord> *out);

    // ---- 搜索结果日志（discovery_results）----

    AppError addResult(const domain::DiscoveryResultRecord &result, qint64 *outId);
    AppError findResult(qint64 id, domain::DiscoveryResultRecord *out);
    AppError listResults(qint64 taskId, QList<domain::DiscoveryResultRecord> *out);
    /// 按知识点反查关联的检索结果（经 discovery_nodes.knowledge_id 关联）；
    /// 已抓取的排前面，最多 40 条；用于学习内容页的资料摘要/来源展示。
    AppError listResultsByKnowledge(qint64 knowledgeId,
                                    QList<domain::DiscoveryResultRecord> *out);
    /// 更新采集状态/内容哈希/错误/resource_id（0→NULL）/fetched_at；不存在 → NotFound；
    /// 非法状态迁移（见 Domain/Discovery.h canTransitionDiscoveryResultStatus）→ InvalidArgument。
    AppError markResultCollection(qint64 id, domain::DiscoveryResultStatus status,
                                  qint64 resourceId, const QString &contentHash,
                                  const QString &errorMessage);

    // ---- E11-D 结果融合与采集状态 ----

    /// 按归一 URL 查任务内结果（代表记录优先：new/fetched/parse_failed/fetch_failed，
    /// 其次重复类；同类按 id 升序）；参数非法 → InvalidArgument；不存在 → NotFound。
    AppError findResultByNormalizedUrl(qint64 taskId, const QString &normalizedUrl,
                                       domain::DiscoveryResultRecord *out);
    /// 按内容哈希查任务内结果（代表记录优先）；contentHash 为空或参数非法 → InvalidArgument；
    /// 不存在 → NotFound。
    AppError findResultByContentHash(qint64 taskId, const QString &contentHash,
                                     domain::DiscoveryResultRecord *out);
    /// 事务内批量插入融合结果（任一条失败整体回滚）；空列表为成功 no-op；outIds 可为空。
    AppError addResultsBatch(const QList<domain::DiscoveryResultRecord> &results,
                             QList<qint64> *outIds = nullptr);
    /// 状态机校验后更新采集状态与错误信息（不触碰 resource/hash）；不存在 → NotFound；
    /// 非法迁移 → InvalidArgument。
    AppError updateResultStatus(qint64 id, domain::DiscoveryResultStatus status,
                                const QString &errorMessage = QString());

    // ---- 运行记录（discovery_runs）----

    /// run_index = COALESCE(MAX(run_index),0)+1（按任务）；out 为空 → InvalidArgument。
    AppError startRun(qint64 taskId, domain::DiscoveryRunRecord *out);
    AppError finishRun(qint64 id, domain::DiscoveryRunStatus status, const QString &stopReason,
                       int nodesAdded, int nodesDuplicate, int pagesFetched, int pagesFailed,
                       int queriesExecuted, const QString &errorMessage);
    AppError listRuns(qint64 taskId, QList<domain::DiscoveryRunRecord> *out);

private:
    Database &m_db;
};

} // namespace infra
} // namespace kf
