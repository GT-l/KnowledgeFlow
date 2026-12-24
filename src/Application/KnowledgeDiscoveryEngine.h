#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <functional>
#include <memory>

#include "Application/DiscoveryControl.h"
#include "Application/KnowledgeCandidateExtractor.h"
#include "Domain/Acquisition.h"
#include "Domain/AppError.h"
#include "Domain/CancellationToken.h"
#include "Domain/Discovery.h"
#include "Domain/Llm.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace application
{

/// 引擎的网络/检索回调（真实装配由 AcquisitionService/HttpFetcher 提供；测试注入离线 fixture）。
struct DiscoverySourceCallbacks
{
    /// 关键词搜索：返回多来源结果（可空 = 离线不搜索）。
    using SearchFn = std::function<domain::AppError(
        const QString &keyword, const QString &language, int maxResults,
        const QStringList &providers, domain::CancellationToken token,
        QList<domain::SearchResultItem> *out)>;
    /// 抓取单个 URL 的正文（可空 = 离线不抓取）：content 为页面 HTML/纯文本。
    using FetchFn = std::function<domain::AppError(
        const QString &url, domain::CancellationToken token, QString *content,
        QString *title, QString *effectiveUrl)>;

    SearchFn search;
    FetchFn fetch;
    CandidateExtractionOptions extraction;
    /// 可选 LLM 增强器：配置 useLlmEnhancement=true 且 available() 时用于资料校对。
    std::shared_ptr<domain::ISemanticEnhancer> enhancer;
};

/**
 * @brief E11-E 递归式知识发现引擎（同步执行；后台线程由 E11-I Job 承载）。
 *
 * 流程（每个节点）：
 *  待扩展节点队列（depth ASC, priority DESC）→ 预算/停止条件检查 → 记录查询 →
 *  多来源搜索（回调）→ SearchFusion 融合与去重落库 → 按页预算抓取新唯一结果 →
 *  内容哈希/采集状态更新 → KnowledgeCandidateExtractor 提取候选 →
 *  discovery_nodes 幂等入队（UNIQUE(task_id, normalized_keyword)）→
 *  知识点候选 upsert（保护用户已确认/已调整层级；parent_id 仅来自发现树）→ 检查点。
 *
 * 停止条件：最大深度/节点数/页数/总查询数/运行时长/连续无新增/取消；节点/结果/运行
 * 逐条落库即检查点，中断后对同一任务再次 run 仅处理 pending 节点（已完成节点不重复扩展）。
 * 默认离线（未注入回调时不访问网络）；不写死任何具体来源；不自动确认任何候选。
 */
class KnowledgeDiscoveryEngine
{
public:
    using ProgressCallback = std::function<void(const domain::DiscoveryProgress &)>;

    explicit KnowledgeDiscoveryEngine(infra::Database &db,
                                      DiscoverySourceCallbacks source = DiscoverySourceCallbacks());

    static QString algorithmVersion();

    /// 任务正常完成/停止/取消均返回 ok + outSummary（stopReason 区分）；参数非法/任务不存在/
    /// 主题归档等返回错误。outSummary 可为空。
    domain::AppError run(qint64 taskId, const std::shared_ptr<DiscoveryControl> &control,
                         const ProgressCallback &progress,
                         domain::DiscoveryRunSummary *outSummary);

    /// 重新扩展单个节点（E11-J 界面「重新扩展」）：把节点重置为 pending 后只处理该节点。
    /// 仅处理指定节点，不触发其他 pending 节点；不改变任务终态为 completed（保持当前状态）。
    domain::AppError expandSingleNode(qint64 taskId, qint64 nodeId,
                                      const std::shared_ptr<DiscoveryControl> &control,
                                      const ProgressCallback &progress,
                                      domain::DiscoveryRunSummary *outSummary);

    /// 知识树构建完成后兜底补齐仍缺正文的自动候选（只用本次任务的真实检索证据/摘要）。
    static domain::AppError fillMissingCandidateBodies(infra::Database &db, qint64 subjectId,
                                                       qint64 taskId);

private:
    domain::AppError runInternal(qint64 taskId, qint64 onlyNodeId,
                                 const std::shared_ptr<DiscoveryControl> &control,
                                 const ProgressCallback &progress,
                                 domain::DiscoveryRunSummary *outSummary);

    infra::Database &m_db;
    DiscoverySourceCallbacks m_source;
};

} // namespace application
} // namespace kf
