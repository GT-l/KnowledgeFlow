#include "Infrastructure/DependencyGraphBuilder.h"

#include <QHash>
#include <QSet>
#include <QStringList>

#include <algorithm>
#include <functional>
#include <queue>
#include <vector>

namespace kf
{
namespace infra
{

namespace
{

/// 环的规范形式：以最小 id 为起点旋转，便于去重（同一环的不同遍历起点只报一次）。
QString canonicalCycleKey(const QList<qint64> &ids)
{
    if (ids.isEmpty())
        return QString();
    int minPos = 0;
    for (int i = 1; i < ids.size(); ++i)
    {
        if (ids.at(i) < ids.at(minPos))
            minPos = i;
    }
    QStringList parts;
    parts.reserve(ids.size());
    for (int i = 0; i < ids.size(); ++i)
        parts.append(QString::number(ids.at((minPos + i) % ids.size())));
    return parts.join(QLatin1Char(','));
}

QList<qint64> rotateToMin(const QList<qint64> &ids)
{
    if (ids.isEmpty())
        return ids;
    int minPos = 0;
    for (int i = 1; i < ids.size(); ++i)
    {
        if (ids.at(i) < ids.at(minPos))
            minPos = i;
    }
    QList<qint64> out;
    out.reserve(ids.size());
    for (int i = 0; i < ids.size(); ++i)
        out.append(ids.at((minPos + i) % ids.size()));
    return out;
}

} // namespace

DependencyGraphBuilder::DependencyGraphBuilder(const domain::DependencyOptions &options)
    : m_options(options)
{
}

domain::DependencyGraph DependencyGraphBuilder::build(
    qint64 subjectId, const QList<domain::KnowledgeNode> &nodes,
    const QList<domain::KnowledgeRelation> &relations) const
{
    using domain::DependencyEdge;
    using domain::DependencyEdgeKind;
    using domain::DependencyNode;
    using domain::KnowledgeRelation;
    using domain::RelationReviewStatus;
    using domain::RelationType;

    domain::DependencyGraph graph;
    graph.subjectId = subjectId;
    graph.algorithm = m_options.algorithm;
    graph.algorithmVersion = m_options.algorithmVersion;

    // ---- 1. 节点表（归档/合并节点不入图；跨主题节点防御性跳过） ----
    QHash<qint64, QString> nameById;
    QList<qint64> nodeIds;
    nodeIds.reserve(nodes.size());
    for (const domain::KnowledgeNode &node : nodes)
    {
        if (node.subjectId != 0 && node.subjectId != subjectId)
            continue;
        if (node.reviewStatus == domain::KnowledgeReviewStatus::Merged)
            continue;
        if (node.reviewStatus == domain::KnowledgeReviewStatus::Archived)
        {
            ++graph.archivedNodeCount;
            continue;
        }
        if (m_options.confirmedOnly && node.reviewStatus != domain::KnowledgeReviewStatus::Confirmed)
            continue;
        // 旧首页曾把纯目录自动签成用户确认；保留原记录，但不作为教材。
        if (m_options.confirmedOnly && node.content.trimmed().isEmpty()
            && (node.description.startsWith(QStringLiteral("知识发现候选"))
                || node.description.startsWith(QStringLiteral("来自知识发现任务"))))
            continue;
        if (nameById.contains(node.id))
            continue;
        nameById.insert(node.id, node.name);
        nodeIds.append(node.id);
    }
    std::sort(nodeIds.begin(), nodeIds.end());

    // ---- 2. 关系准入与方向归一 ----
    QList<DependencyEdge> edges;
    QHash<QString, int> edgeIndexByDirection; // "from|to" → edges 下标
    const double floor = m_options.ruleConfidenceFloor;

    for (const KnowledgeRelation &relation : relations)
    {
        if (relation.subjectId != 0 && relation.subjectId != subjectId)
            continue;
        // 用户已明确排除的关系永不进入学习顺序（无需再解释）。
        if (relation.reviewStatus == RelationReviewStatus::Rejected)
            continue;

        DependencyEdge edge;
        edge.relationId = relation.id;
        edge.rawType = relation.type;
        edge.confidence = relation.confidence;
        edge.reason = relation.reason;
        edge.sourceType = relation.sourceType;

        switch (relation.type)
        {
        case RelationType::Similar:
            ++graph.ignoredSimilar;
            continue;
        case RelationType::Contrast:
            ++graph.ignoredContrast;
            continue;
        case RelationType::AppliesTo:
            ++graph.ignoredAppliesTo;
            continue;
        case RelationType::IsA:
        case RelationType::Implements:
        case RelationType::Uses:
        case RelationType::Extends:
            // E11-F 新关系类型：分类/实现/使用/扩展不直接表达学习先后顺序（留待用户确认）。
            continue;
        case RelationType::Contains:
            if (!m_options.includeContains)
            {
                ++graph.ignoredContains;
                continue;
            }
            edge.kind = DependencyEdgeKind::Contains;
            edge.fromId = relation.sourceId; // 整体 → 细分：先框架后细节
            edge.toId = relation.targetId;
            break;
        case RelationType::Prerequisite:
            edge.kind = DependencyEdgeKind::Prerequisite;
            edge.fromId = relation.sourceId;
            edge.toId = relation.targetId;
            break;
        case RelationType::FollowUp:
            // B03 语义：source 是 target 的后续 → 学习顺序反过来。
            edge.kind = DependencyEdgeKind::FollowUp;
            edge.fromId = relation.targetId;
            edge.toId = relation.sourceId;
            break;
        }

        const bool confirmed = relation.reviewStatus == RelationReviewStatus::Confirmed;
        const bool highConfidenceRule = relation.sourceType == QStringLiteral("rule")
                                        && relation.confidence + 1e-9 >= floor;
        if (!confirmed && !highConfidenceRule)
        {
            if (relation.sourceType == QStringLiteral("auto"))
                ++graph.skippedPending; // 自动抽取仍待确认：不得进入学习顺序
            else
                ++graph.skippedLowConfidence;
            continue;
        }
        edge.admission = confirmed ? domain::DependencyAdmission::Confirmed
                                   : domain::DependencyAdmission::Rule;

        if (!nameById.contains(edge.fromId) || !nameById.contains(edge.toId))
        {
            ++graph.skippedUnknownNode;
            continue;
        }
        edge.fromName = nameById.value(edge.fromId);
        edge.toName = nameById.value(edge.toId);

        // 同向重复边（例如 contains 与 prerequisite 方向相同）合并，保留置信度最高者。
        const QString key = QStringLiteral("%1|%2").arg(edge.fromId).arg(edge.toId);
        const auto found = edgeIndexByDirection.constFind(key);
        if (found != edgeIndexByDirection.constEnd())
        {
            ++graph.mergedDuplicateEdges;
            DependencyEdge &existing = edges[found.value()];
            if (edge.confidence > existing.confidence)
                existing = edge;
            continue;
        }
        edgeIndexByDirection.insert(key, edges.size());
        edges.append(edge);
    }

    std::sort(edges.begin(), edges.end(), [](const DependencyEdge &a, const DependencyEdge &b) {
        if (a.fromId != b.fromId)
            return a.fromId < b.fromId;
        if (a.toId != b.toId)
            return a.toId < b.toId;
        return a.relationId < b.relationId;
    });
    graph.edges = edges;
    graph.edgeCount = edges.size();

    // ---- 3. 节点度数 ----
    QHash<qint64, int> indexById;
    QHash<qint64, int> inDegree;
    QHash<qint64, int> outDegree;
    graph.nodes.reserve(nodeIds.size());
    for (int i = 0; i < nodeIds.size(); ++i)
    {
        DependencyNode node;
        node.id = nodeIds.at(i);
        node.name = nameById.value(node.id);
        graph.nodes.append(node);
        indexById.insert(node.id, i);
        inDegree.insert(node.id, 0);
        outDegree.insert(node.id, 0);
    }
    for (const DependencyEdge &edge : edges)
    {
        outDegree[edge.fromId] += 1;
        inDegree[edge.toId] += 1;
    }
    for (DependencyNode &node : graph.nodes)
    {
        node.inDegree = inDegree.value(node.id);
        node.outDegree = outDegree.value(node.id);
        node.isolated = node.inDegree == 0 && node.outDegree == 0;
        if (node.isolated)
            ++graph.isolatedCount;
    }
    graph.nodeCount = graph.nodes.size();

    // ---- 4. 拓扑排序（同层按 id 升序推进，保证确定性） ----
    QHash<qint64, QList<qint64>> adjacency;
    for (const DependencyEdge &edge : edges)
        adjacency[edge.fromId].append(edge.toId);
    for (auto it = adjacency.begin(); it != adjacency.end(); ++it)
        std::sort(it.value().begin(), it.value().end());

    QHash<qint64, int> remainingIn = inDegree;
    std::priority_queue<qint64, std::vector<qint64>, std::greater<qint64>> ready;
    for (qint64 id : nodeIds)
    {
        if (remainingIn.value(id) == 0)
            ready.push(id);
    }
    QHash<qint64, int> levels;
    while (!ready.empty())
    {
        const qint64 from = ready.top();
        ready.pop();
        graph.topologicalOrder.append(from);
        for (qint64 to : adjacency.value(from))
        {
            const int candidate = levels.value(from) + 1;
            if (candidate > levels.value(to))
                levels.insert(to, candidate);
            const int left = remainingIn.value(to) - 1;
            remainingIn.insert(to, left);
            if (left == 0)
                ready.push(to);
        }
    }
    graph.isAcyclic = graph.topologicalOrder.size() == graph.nodes.size();

    // ---- 5. 环检测与冲突解释（只在不含环时跳过） ----
    if (!graph.isAcyclic)
    {
        QSet<qint64> remaining;
        for (qint64 id : nodeIds)
        {
            if (remainingIn.value(id) > 0)
                remaining.insert(id);
        }

        QSet<qint64> onCycle;
        QSet<QString> seenCycles;
        QHash<qint64, int> color; // 0 未访问 / 1 在栈上 / 2 已完成
        QList<qint64> stack;

        std::function<void(qint64)> dfs = [&](qint64 current) {
            color.insert(current, 1);
            stack.append(current);
            for (qint64 next : adjacency.value(current))
            {
                if (!remaining.contains(next))
                    continue;
                const int state = color.value(next, 0);
                if (state == 0)
                {
                    dfs(next);
                }
                else if (state == 1)
                {
                    const int pos = stack.indexOf(next);
                    if (pos < 0)
                        continue;
                    const QList<qint64> raw = stack.mid(pos);
                    const QString key = canonicalCycleKey(raw);
                    if (seenCycles.contains(key))
                        continue;
                    seenCycles.insert(key);
                    if (graph.cycles.size() >= std::max(1, m_options.maxCycles))
                    {
                        ++graph.truncatedCycleCount;
                        continue;
                    }
                    domain::DependencyCycle cycle;
                    cycle.nodeIds = rotateToMin(raw);
                    cycle.edgeRelationIds.reserve(cycle.nodeIds.size());
                    // 修复建议：优先排除「未确认的规则边」，再取置信度最低者——
                    // 用户确认过的关系受保护，不能靠算法一句话否定。
                    bool bestRule = false;
                    double bestConfidence = 2.0;
                    qint64 bestId = 0;
                    QString bestStep;
                    for (int i = 0; i < cycle.nodeIds.size(); ++i)
                    {
                        const qint64 fromId = cycle.nodeIds.at(i);
                        const qint64 toId = cycle.nodeIds.at((i + 1) % cycle.nodeIds.size());
                        cycle.nodeNames.append(nameById.value(fromId));
                        onCycle.insert(fromId);
                        qint64 relationId = 0;
                        double confidence = 1.0;
                        bool isRule = false;
                        for (const DependencyEdge &edge : edges)
                        {
                            if (edge.fromId == fromId && edge.toId == toId)
                            {
                                relationId = edge.relationId;
                                confidence = edge.confidence;
                                isRule = edge.admission == domain::DependencyAdmission::Rule;
                                break;
                            }
                        }
                        cycle.edgeRelationIds.append(relationId);
                        const bool better = (bestId == 0)
                                            || (isRule && !bestRule)
                                            || (isRule == bestRule && confidence < bestConfidence);
                        if (better)
                        {
                            bestRule = isRule;
                            bestConfidence = confidence;
                            bestId = relationId;
                            bestStep = QStringLiteral("%1 → %2")
                                           .arg(nameById.value(fromId),
                                                nameById.value(toId));
                        }
                    }
                    QStringList steps;
                    for (const QString &name : cycle.nodeNames)
                        steps.append(name);
                    steps.append(cycle.nodeNames.value(0));
                    cycle.suggestedRelationId = bestId;
                    cycle.explanation =
                        QStringLiteral("循环依赖：%1（%2 条边成环，无法排出学习顺序）；"
                                       "建议排除 %3（置信度 %4，%5）")
                            .arg(steps.join(QStringLiteral(" → ")))
                            .arg(cycle.nodeIds.size())
                            .arg(bestStep)
                            .arg(bestConfidence, 0, 'f', 2)
                            .arg(bestRule ? QStringLiteral("确定性规则，未确认")
                                          : QStringLiteral("已由用户确认，修复时先取消确认"));
                    if (cycle.nodeIds.size() == 1)
                    {
                        cycle.explanation =
                            QStringLiteral("自环：%1 依赖自己（关系 #%2），必须排除")
                                .arg(cycle.nodeNames.value(0))
                                .arg(cycle.edgeRelationIds.value(0));
                    }
                    graph.cycles.append(cycle);
                }
            }
            stack.removeLast();
            color.insert(current, 2);
        };

        for (qint64 id : nodeIds)
        {
            if (remaining.contains(id) && color.value(id, 0) == 0)
                dfs(id);
        }

        for (DependencyNode &node : graph.nodes)
        {
            if (!remaining.contains(node.id))
                continue;
            node.onCycle = onCycle.contains(node.id);
            // 自身不在环上却排不出来，说明它依赖了环里的节点（下游被阻塞）。
            node.blockedByCycle = !node.onCycle;
        }
        graph.cycleNodeCount = onCycle.size();
    }
    for (DependencyNode &node : graph.nodes)
        node.level = levels.value(node.id, 0);

    // ---- 6. 孤立节点 / 多前置节点 ----
    for (qint64 id : nodeIds)
    {
        if (inDegree.value(id) == 0 && outDegree.value(id) == 0)
        {
            if (graph.isolatedIds.size() < std::max(0, m_options.maxIsolatedIds))
                graph.isolatedIds.append(id);
        }
    }
    for (const DependencyNode &node : graph.nodes)
    {
        if (node.inDegree < 2)
            continue;
        domain::MultiPrerequisiteNode item;
        item.id = node.id;
        item.name = node.name;
        item.inDegree = node.inDegree;
        for (const DependencyEdge &edge : edges)
        {
            if (edge.toId == node.id)
                item.prerequisiteNames.append(edge.fromName);
        }
        graph.multiPrerequisiteNodes.append(item);
    }
    std::sort(graph.multiPrerequisiteNodes.begin(), graph.multiPrerequisiteNodes.end(),
              [](const domain::MultiPrerequisiteNode &a, const domain::MultiPrerequisiteNode &b) {
                  if (a.inDegree != b.inDegree)
                      return a.inDegree > b.inDegree;
                  return a.id < b.id;
              });

    // ---- 7. 解释性 notes（不静默丢弃任何东西） ----
    if (graph.edges.isEmpty())
    {
        graph.notes.append(QStringLiteral(
            "该主题还没有可用于学习顺序的依赖关系：需要先在关系审核中确认前置/后续关系"));
    }
    if (graph.skippedPending > 0)
    {
        graph.notes.append(QStringLiteral(
            "%1 条自动抽取关系仍待确认，未进入学习顺序（确认后才算依赖）")
                               .arg(graph.skippedPending));
    }
    if (graph.skippedLowConfidence > 0)
    {
        graph.notes.append(QStringLiteral("%1 条规则关系置信度低于 %2，未进入学习顺序")
                               .arg(graph.skippedLowConfidence)
                               .arg(floor, 0, 'f', 2));
    }
    if (graph.ignoredSimilar + graph.ignoredContrast + graph.ignoredAppliesTo > 0)
    {
        graph.notes.append(QStringLiteral(
            "相似 %1 / 对比 %2 / 应用 %3 条关系不表达学习先后，已忽略")
                               .arg(graph.ignoredSimilar)
                               .arg(graph.ignoredContrast)
                               .arg(graph.ignoredAppliesTo));
    }
    if (graph.ignoredContains > 0)
    {
        graph.notes.append(QStringLiteral("%1 条包含关系按设置未计入学习顺序")
                               .arg(graph.ignoredContains));
    }
    if (graph.mergedDuplicateEdges > 0)
    {
        graph.notes.append(QStringLiteral("%1 条同向重复边已合并（保留置信度最高者）")
                               .arg(graph.mergedDuplicateEdges));
    }
    if (graph.skippedUnknownNode > 0)
    {
        graph.notes.append(QStringLiteral("%1 条关系的端点不在本主题节点集内，已跳过")
                               .arg(graph.skippedUnknownNode));
    }
    if (graph.archivedNodeCount > 0)
    {
        graph.notes.append(QStringLiteral("%1 个已归档知识点不参与学习顺序")
                               .arg(graph.archivedNodeCount));
    }
    if (graph.isolatedCount > 0)
    {
        graph.notes.append(QStringLiteral(
            "%1 个知识点没有任何已确认依赖，未纳入学习顺序（不等于不需要学）")
                               .arg(graph.isolatedCount));
    }
    if (!graph.cycles.isEmpty())
    {
        graph.notes.append(QStringLiteral(
            "检测到 %1 个循环依赖，环上 %2 个知识点无法排序；建议按提示排除置信度最低的那条关系")
                               .arg(graph.cycles.size())
                               .arg(graph.cycleNodeCount));
    }
    const int blocked = static_cast<int>(graph.nodes.size()
                                         - graph.topologicalOrder.size()
                                         - graph.cycleNodeCount);
    if (blocked > 0)
    {
        graph.notes.append(QStringLiteral(
            "%1 个知识点位于环的下游，需先解开循环依赖才能确定顺序")
                               .arg(blocked));
    }
    if (!graph.multiPrerequisiteNodes.isEmpty())
    {
        graph.notes.append(QStringLiteral("%1 个知识点有多个前置，顺序敏感，建议人工复核")
                               .arg(graph.multiPrerequisiteNodes.size()));
    }
    return graph;
}

} // namespace infra
} // namespace kf
