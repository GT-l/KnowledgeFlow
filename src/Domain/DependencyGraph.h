#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <algorithm>

#include "Domain/Relation.h"

namespace kf
{
namespace domain
{

/**
 * @brief B04 严格学习依赖的边类型。
 *
 * 只有「表达学习先后」的关系才允许进入 DAG：
 *  - `Prerequisite`（前置）与 `FollowUp`（后续）在入图时统一归一为「先学 → 后学」；
 *  - `Contains`（包含）按「先整体、后细分」入图，但单独标记，便于界面区分结构边与
 *    顺序边，也便于用户只信前者而忽略后者。
 *
 * 明确**不入图**：`Similar`（相似）、`Contrast`（对比）、`AppliesTo`（应用）——
 * 它们表达关联或场景，不表达学习顺序，把它们当依赖会凭空造出错误的先后。
 */
enum class DependencyEdgeKind
{
    Prerequisite,
    FollowUp,
    Contains
};

inline QString dependencyEdgeKindToString(DependencyEdgeKind kind)
{
    switch (kind)
    {
    case DependencyEdgeKind::Prerequisite:
        return QStringLiteral("prerequisite");
    case DependencyEdgeKind::FollowUp:
        return QStringLiteral("follow_up");
    case DependencyEdgeKind::Contains:
        return QStringLiteral("contains");
    }
    return QStringLiteral("prerequisite");
}

inline QString dependencyEdgeKindLabel(DependencyEdgeKind kind)
{
    switch (kind)
    {
    case DependencyEdgeKind::Prerequisite:
        return QStringLiteral("前置");
    case DependencyEdgeKind::FollowUp:
        return QStringLiteral("后续");
    case DependencyEdgeKind::Contains:
        return QStringLiteral("包含");
    }
    return QStringLiteral("前置");
}

/**
 * @brief 边凭什么被允许进入严格依赖（B04 的核心准入规则）。
 */
enum class DependencyAdmission
{
    Confirmed, ///< 用户显式确认过（review_status = confirmed）
    Rule       ///< 确定性规则且置信度达标（目前只有 contains）
};

inline QString dependencyAdmissionLabel(DependencyAdmission admission)
{
    return admission == DependencyAdmission::Confirmed ? QStringLiteral("用户确认")
                                                       : QStringLiteral("确定性规则");
}

/**
 * @brief 依赖边：`from` 必须先学，`to` 随后再学。
 *
 * `rawType` 保留原始关系类型（prerequisite / follow_up 的方向在入图时已被归一），
 * 界面据此解释「为什么这条边方向是这样」。
 */
struct DependencyEdge
{
    qint64 relationId = 0;
    qint64 fromId = 0;
    qint64 toId = 0;
    QString fromName;
    QString toName;
    DependencyEdgeKind kind = DependencyEdgeKind::Prerequisite;
    DependencyAdmission admission = DependencyAdmission::Confirmed;
    RelationType rawType = RelationType::Prerequisite;
    double confidence = 0.0;
    QString reason;
    QString sourceType;
};

/**
 * @brief 图节点：`level` 为最长路径层号（源点 = 0），用于分层布局与顺序解释。
 */
struct DependencyNode
{
    qint64 id = 0;
    QString name;
    int level = 0;
    int inDegree = 0;
    int outDegree = 0;
    bool isolated = true; ///< 既无前置也无后续 → 不参与依赖网络
    bool onCycle = false; ///< 位于某个环上（环内节点无法排序）
    bool blockedByCycle = false; ///< 自身不在环上，但上游有环 → 同样排不出顺序
};

/**
 * @brief 环的完整解释（B04「提供冲突解释和修复入口」）。
 *
 * `nodeIds` 按环上顺序排列，`nodeIds.first() == nodeIds.last()` 不重复存储；
 * `edgeRelationIds[i]` 是 `nodeIds[i] → nodeIds[(i+1) % n]` 的那条边。
 * `suggestedRelationId` 是建议排除的边（环内置信度最低者，最可能是误判），
 * 供界面一键「排除该关系」修复。
 */
struct DependencyCycle
{
    QList<qint64> nodeIds;
    QList<QString> nodeNames;
    QList<qint64> edgeRelationIds;
    qint64 suggestedRelationId = 0;
    QString explanation; ///< 人类可读：A → B → C → A + 建议动作
};

/**
 * @brief 需要用户关注的节点：入度 ≥ 2 的「多前置」节点。
 *
 * 多路径本身不是错误，但它是学习顺序最容易被排错的地方，值得显式列出。
 */
struct MultiPrerequisiteNode
{
    qint64 id = 0;
    QString name;
    int inDegree = 0;
    QStringList prerequisiteNames;
};

struct DependencyOptions
{
    /// 规则型边的置信度下限：只有确定性规则且置信度达标才免审核入图。
    double ruleConfidenceFloor = 0.6;
    /// 是否允许 `contains` 结构边入图（关闭后只看显式前置/后续）。
    bool includeContains = true;
    /// 环最多报告几个（超出只计数，避免异常数据把界面撑爆）。
    int maxCycles = 10;
    /// 孤立节点最多列几个 id。
    int maxIsolatedIds = 50;
    QString algorithm = QStringLiteral("b04-dependency-dag");
    QString algorithmVersion = QStringLiteral("b04-dependency-v1");
    bool confirmedOnly = false; ///< 课程仅使用已确认知识；探索视图仍可预览候选。
};

/**
 * @brief 一次依赖图构建的完整结果（含全部降级解释，不做静默裁剪）。
 */
struct DependencyGraph
{
    qint64 subjectId = 0;
    QList<DependencyNode> nodes;      ///< 按 id 升序，确定性输出
    QList<DependencyEdge> edges;      ///< 按 (from,to,relationId) 升序
    QList<qint64> topologicalOrder;   ///< 有环时只含可排序部分
    QList<DependencyCycle> cycles;
    QList<MultiPrerequisiteNode> multiPrerequisiteNodes;
    QList<qint64> isolatedIds;

    bool isAcyclic = true;
    int edgeCount = 0;
    int nodeCount = 0;
    int isolatedCount = 0;
    int cycleNodeCount = 0;
    int truncatedCycleCount = 0;
    int archivedNodeCount = 0; ///< 已归档知识点：不再参与学习顺序

    // 被拒绝入图的关系计数（全部有解释，不静默丢弃）
    int skippedPending = 0;        ///< 自动抽取但仍 pending：必须用户确认
    int skippedLowConfidence = 0;  ///< 规则型但置信度低于下限
    int ignoredContains = 0;       ///< 关闭 includeContains 后被跳过的包含边
    int ignoredSimilar = 0;        ///< 相似：不表达顺序
    int ignoredContrast = 0;       ///< 对比：不表达顺序
    int ignoredAppliesTo = 0;      ///< 应用：不表达顺序
    int skippedUnknownNode = 0;    ///< 关系端点不在本主题节点集内（防御性）
    int mergedDuplicateEdges = 0;  ///< 同向重复边（保留置信度最高者）

    QString algorithm;
    QString algorithmVersion;
    QStringList notes;

    bool hasCycle() const { return !cycles.isEmpty() || truncatedCycleCount > 0; }
};

} // namespace domain
} // namespace kf
