#include "Infrastructure/LearningPathBuilder.h"

#include <QHash>
#include <QQueue>
#include <QSet>

#include <algorithm>

namespace kf
{
namespace infra
{

namespace
{

bool isMastered(const domain::PathStep &step, const domain::PathOptions &options)
{
    return !step.masteryUncertain && step.mastery >= options.masteredThreshold;
}

} // namespace

domain::PathResult LearningPathBuilder::build(const domain::PathInput &input,
                                              const domain::PathOptions &options)
{
    domain::PathResult result;
    QHash<qint64, domain::PathStep> stepsById;
    QSet<qint64> knownIds;
    for (const domain::PathStep &step : input.knowledge)
    {
        stepsById.insert(step.knowledgeId, step);
        knownIds.insert(step.knowledgeId);
    }

    // 前置表：node → 它的前置集合；后继表：node → 依赖它的节点集合。
    QHash<qint64, QSet<qint64>> prerequisites;
    QHash<qint64, QSet<qint64>> successors;
    for (const QPair<qint64, qint64> &edge : input.edges)
    {
        prerequisites[edge.second].insert(edge.first);
        successors[edge.first].insert(edge.second);
    }

    // 1) 目标校验：不在主题内的一律计数并说明，不静默丢。
    QSet<qint64> validTargets;
    for (qint64 id : input.targetIds)
    {
        if (knownIds.contains(id))
            validTargets.insert(id);
        else
            ++result.missingTargets;
    }
    result.targetCount = validTargets.size();

    // 2) 前置闭包：从目标反向 BFS 收集全部前置。
    QSet<qint64> needed = validTargets;
    if (options.includePrerequisites)
    {
        QQueue<qint64> queue;
        for (qint64 id : validTargets)
            queue.enqueue(id);
        while (!queue.isEmpty())
        {
            const qint64 current = queue.dequeue();
            const QSet<qint64> pres = prerequisites.value(current);
            for (qint64 pre : pres)
            {
                if (!knownIds.contains(pre) || needed.contains(pre))
                    continue;
                needed.insert(pre);
                queue.enqueue(pre);
            }
        }
    }

    // 3) 已掌握剪枝：非 uncertain 且 ≥ 阈值的节点，连同整条上游一并跳过。
    QSet<qint64> skipSet;
    for (qint64 id : needed)
    {
        const auto found = stepsById.constFind(id);
        if (found == stepsById.constEnd() || !isMastered(*found, options))
            continue;
        skipSet.insert(id);
        QQueue<qint64> queue;
        queue.enqueue(id);
        while (!queue.isEmpty())
        {
            const qint64 current = queue.dequeue();
            for (qint64 pre : prerequisites.value(current))
            {
                if (!needed.contains(pre) || skipSet.contains(pre))
                    continue;
                skipSet.insert(pre);
                queue.enqueue(pre);
            }
        }
    }

    // 4) 拓扑排序：在「待学 = needed - skipSet」上 Kahn，同层按 id 升序。
    QSet<qint64> toLearn = needed;
    for (qint64 id : skipSet)
        toLearn.remove(id);

    QSet<qint64> cycleIds;
    for (qint64 id : input.cycleNodeIds)
    {
        if (toLearn.contains(id))
            cycleIds.insert(id);
    }

    QHash<qint64, int> inDegree;
    for (qint64 id : toLearn)
    {
        int degree = 0;
        for (qint64 pre : prerequisites.value(id))
        {
            if (toLearn.contains(pre))
                ++degree;
        }
        inDegree.insert(id, degree);
    }

    // 可用节点：入度为 0 且不在环上，按 id 升序取最小。
    QList<qint64> ready;
    for (qint64 id : toLearn)
    {
        if (inDegree.value(id) == 0 && !cycleIds.contains(id))
            ready.append(id);
    }
    std::sort(ready.begin(), ready.end());

    QList<qint64> ordered;
    while (!ready.isEmpty())
    {
        const qint64 current = ready.takeFirst();
        ordered.append(current);
        for (qint64 next : successors.value(current))
        {
            if (!toLearn.contains(next))
                continue;
            const int left = inDegree.value(next) - 1;
            inDegree.insert(next, left);
            if (left == 0 && !cycleIds.contains(next))
            {
                ready.append(next);
                std::sort(ready.begin(), ready.end());
            }
        }
    }

    // 环阻塞：排不出来的待学节点（在环上或被环卡住）。
    for (qint64 id : toLearn)
    {
        if (!ordered.contains(id))
            cycleIds.insert(id);
    }
    result.cycleBlocked = cycleIds.size();
    result.hasCycle = !cycleIds.isEmpty();

    // 5) 组装步骤：先排待学（拓扑序），再列跳过（按 id），最后列环阻塞（按 id）。
    int order = 0;
    const auto appendStep = [&](qint64 id, domain::PathStepReason reason, bool skip,
                                const QString &explain) {
        if (order >= options.maxSteps)
        {
            ++result.truncated;
            return;
        }
        domain::PathStep step = stepsById.value(id);
        step.reason = reason;
        step.skip = skip;
        step.order = ++order;
        step.explain = explain;
        result.steps.append(step);
        if (skip && reason == domain::PathStepReason::SkippedMastered)
            ++result.skippedMastered;
        if (reason == domain::PathStepReason::Prerequisite)
            ++result.addedPrerequisites;
    };

    for (qint64 id : ordered)
    {
        const bool target = validTargets.contains(id);
        appendStep(id,
                   target ? domain::PathStepReason::Target : domain::PathStepReason::Prerequisite,
                   false,
                   target ? QStringLiteral("用户选定的学习目标")
                          : QStringLiteral("为达到目标必须先掌握的前置知识"));
    }

    QList<qint64> skippedIds;
    for (qint64 id : skipSet)
        skippedIds.append(id);
    std::sort(skippedIds.begin(), skippedIds.end());
    for (qint64 id : skippedIds)
    {
        const domain::PathStep &step = stepsById.value(id);
        appendStep(id, domain::PathStepReason::SkippedMastered, true,
                   QStringLiteral("掌握度 %1（%2），视为已具备，连同上前置一并跳过")
                       .arg(step.mastery, 0, 'f', 2)
                       .arg(step.masteryUncertain ? QStringLiteral("证据不足")
                                                  : QStringLiteral("已确认")));
    }

    QList<qint64> cycleIdsSorted;
    for (qint64 id : cycleIds)
        cycleIdsSorted.append(id);
    std::sort(cycleIdsSorted.begin(), cycleIdsSorted.end());
    for (qint64 id : cycleIdsSorted)
        appendStep(id, domain::PathStepReason::OnCycle, true,
                   QStringLiteral("位于循环依赖或被其阻塞，无法给出可靠顺序，需先修复依赖图"));

    result.summary = QStringLiteral("目标 %1 项，需学 %2 步，补齐前置 %3 项，跳过已掌握 %4 项")
                         .arg(result.targetCount)
                         .arg(ordered.size())
                         .arg(result.addedPrerequisites)
                         .arg(result.skippedMastered);
    if (result.hasCycle)
        result.notes.append(QStringLiteral("检测到 %1 个节点受循环依赖影响，路径已阻断，请先到依赖图修复")
                                .arg(result.cycleBlocked));
    if (result.missingTargets > 0)
        result.notes.append(QStringLiteral("%1 个目标不在主题知识点内，已忽略").arg(result.missingTargets));
    if (result.truncated > 0)
        result.notes.append(QStringLiteral("步骤超过上限，%1 项未列出").arg(result.truncated));

    return result;
}

} // namespace infra
} // namespace kf
