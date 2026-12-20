#include "Application/CurriculumService.h"

#include <QHash>
#include <QSet>

#include <algorithm>

#include "Application/CurriculumValidator.h"
#include "Infrastructure/KnowledgeRepository.h"

namespace kf
{
namespace application
{

using namespace domain;

namespace
{

/// 取描述的第一句/前 maxChars 字符，作为真实学习目标的来源。
QString firstSentence(const QString &text, int maxChars)
{
    const QString flat = text.simplified();
    if (flat.isEmpty())
        return QString();
    int cut = flat.size();
    for (const QChar &stop : QStringLiteral("。！？；\n"))
    {
        const int idx = flat.indexOf(stop);
        if (idx >= 0 && idx < cut)
            cut = idx;
    }
    return flat.left(qMin(cut, maxChars)).trimmed();
}

/// 知识点在知识树中的祖先链（根 → 自身，含自身）；防御 parent 缺失/成环。
QList<qint64> ancestorChain(qint64 id, const QHash<qint64, KnowledgeNode> &nodes)
{
    QList<qint64> chain;
    QSet<qint64> visited;
    qint64 cur = id;
    while (cur > 0 && nodes.contains(cur) && !visited.contains(cur))
    {
        visited.insert(cur);
        chain.prepend(cur);
        cur = nodes.value(cur).parentId;
    }
    return chain;
}

QString joinTitles(const QHash<qint64, QString> &names, const QList<qint64> &ids, int maxCount)
{
    QStringList out;
    for (qint64 id : ids)
    {
        if (out.size() >= maxCount)
            break;
        const QString n = names.value(id).trimmed();
        if (!n.isEmpty())
            out << n;
    }
    return out.join(QStringLiteral("、"));
}

} // namespace

CurriculumService::CurriculumService(infra::Database &db)
    : m_dependency(db)
    , m_db(db)
{
}

QString CurriculumService::algorithmVersion()
{
    return QStringLiteral("e12c-curriculum-v2");
}

AppError CurriculumService::preview(qint64 subjectId,
                                    const CurriculumBuildOptions &options,
                                    QList<ModuleDraft> *out,
                                    CurriculumBuildReport *reportOut)
{
    if (!out || subjectId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("CurriculumService 参数非法"));
    out->clear();
    CurriculumBuildReport report;

    // 1. 依赖图：准入门槛（confirmed / 规则 contains）在 DependencyService 内，
    //    这里只消费结果，不自行判定，避免两套顺序来源。
    DependencyGraph graph;
    AppError err = m_dependency.build(subjectId, options.dependency, &graph);
    if (!err.isOk())
        return err;

    // 2. 知识点名与真实属性（难度/估时/简介/父节点）：顺序只来自 DAG，属性用于课程组织。
    QHash<qint64, QString> nameById;
    QSet<qint64> nodeIds;
    for (const DependencyNode &n : graph.nodes)
    {
        nameById.insert(n.id, n.name);
        nodeIds.insert(n.id);
    }
    QHash<qint64, KnowledgeNode> nodeById;
    {
        QList<KnowledgeNode> nodes;
        if (infra::KnowledgeRepository(m_db).listNodes(subjectId, &nodes).isOk())
            for (const KnowledgeNode &n : nodes)
                if (nodeIds.contains(n.id))
                    nodeById.insert(n.id, n);
    }
    report.knowledgeNodeCount = graph.nodeCount;
    report.cycleCount = graph.cycles.size() + graph.truncatedCycleCount;
    report.blockedByCycleCount = graph.nodes.size() - graph.topologicalOrder.size();
    report.isolatedCount = graph.isolatedCount;
    report.skippedPendingCount = graph.skippedPending;
    report.missingPrerequisiteCount = graph.skippedUnknownNode;
    for (const DependencyCycle &cycle : graph.cycles)
        report.cycleExplanations.append(cycle.explanation);
    if (graph.hasCycle())
        report.notes.append(QStringLiteral("存在依赖环，环内及下游节点排在可排序部分之后，未静默裁剪"));
    if (graph.isolatedCount > 0)
        report.notes.append(QStringLiteral("有 %1 个孤立知识点（无依赖边），按 id 升序排在其后")
                                .arg(graph.isolatedCount));

    // 3. 顺序：严格拓扑序 → 其余（环/阻塞/孤立）按 id 升序追加。
    //    绝不按 importance/score/sort_order 排序（E12-B §1.3 硬约束）。
    QList<qint64> ordered;
    QSet<qint64> seen;
    for (qint64 id : graph.topologicalOrder)
    {
        if (nodeIds.contains(id) && !seen.contains(id))
        {
            ordered.append(id);
            seen.insert(id);
        }
    }
    QList<qint64> remaining;
    for (const DependencyNode &n : graph.nodes) // nodes 已按 id 升序
        if (!seen.contains(n.id))
            remaining.append(n.id);
    ordered.append(remaining);

    // 4. 先修关系（from 必须先学 → to）：只来自依赖图，不自行推断。
    QHash<qint64, QList<qint64>> prereqOf;
    for (const DependencyEdge &e : graph.edges)
        if (!prereqOf[e.toId].contains(e.fromId))
            prereqOf[e.toId].append(e.fromId);

    // 5. 组装课时：每知识点一个，knowledgeKeys 指向自身形成 primary 归属。
    //    目标 / 难度 / 估时 / 先修全部取自真实知识点与依赖边，不再使用统一占位值。
    QHash<qint64, LessonDraft> lessonById;
    for (qint64 id : ordered)
    {
        const KnowledgeNode node = nodeById.value(id);
        const QString title = nameById.value(id, QStringLiteral("知识点%1").arg(id)).trimmed();
        LessonDraft lesson;
        lesson.title = title;
        lesson.knowledgeKeys = QStringList{ QString::number(id) };

        const QString desc = node.description.trimmed();
        const QString goalSource = !desc.isEmpty() ? firstSentence(desc, 60) : QString();
        if (!goalSource.isEmpty())
            lesson.goals << QStringLiteral("理解并能够说明：%1").arg(goalSource);
        else
            lesson.goals << QStringLiteral("理解并能够说明「%1」的核心概念与适用条件").arg(title);
        lesson.goals << QStringLiteral("能独立完成与「%1」相关的实际任务").arg(title);

        lesson.estimatedMinutes = qBound(5, node.estimatedMinutes > 0 ? node.estimatedMinutes : 15, 90);
        lesson.difficulty = qBound(1, node.difficulty > 0 ? node.difficulty : 1, 5);
        for (qint64 preId : prereqOf.value(id))
        {
            lesson.prerequisiteKeys << QString::number(preId);
            lesson.prerequisiteTitles << nameById.value(preId, QString::number(preId));
        }
        lesson.origin = ContentOrigin::SystemSummary;
        lessonById.insert(id, lesson);
    }
    report.scheduledCount = ordered.size();

    // 6. 模块分组：体现真实知识结构，同时保持全局顺序为拓扑序（模块必须是连续切片）。
    //    - 显式 lessonsPerModule>0：沿用按数量切片（兼容旧行为/测试）；
    //    - 否则按知识树层级聚类：多根 → 按根分组；单根 → 按根下第一章分组；
    //      层级不可用/只有一组时回落 DAG 层（level）分组；标题/说明/目标均取自真实知识点。
    auto addModule = [out](const QString &title, const QString &description,
                           const QString &goal, const QList<qint64> &ids,
                           const QHash<qint64, LessonDraft> &lessons) {
        ModuleDraft module;
        module.title = title;
        module.description = description;
        module.learningGoal = goal;
        module.origin = ContentOrigin::SystemSummary;
        for (qint64 id : ids)
        {
            LessonDraft lesson = lessons.value(id);
            lesson.moduleTitle = module.title;
            module.lessons.append(lesson);
        }
        out->append(module);
    };

    if (options.lessonsPerModule > 0)
    {
        const int perModule = options.lessonsPerModule;
        for (int start = 0; start < ordered.size(); start += perModule)
        {
            QList<qint64> slice;
            for (int i = start; i < std::min(start + perModule, static_cast<int>(ordered.size())); ++i)
                slice.append(ordered.at(i));
            const QString title = ordered.size() <= perModule
                                      ? QStringLiteral("课程体系")
                                      : QStringLiteral("第%1阶段").arg(start / perModule + 1);
            addModule(title, QStringLiteral("由知识依赖 DAG 拓扑序派生（E12-C）"),
                      QStringLiteral("按依赖顺序掌握本阶段知识点"), slice, lessonById);
        }
    }
    else
    {
        // 6.1 知识树聚类键：先求各节点根祖先，决定按根还是按根下第一章分组。
        QHash<qint64, QList<qint64>> chains;
        QSet<qint64> roots;
        for (qint64 id : ordered)
        {
            const QList<qint64> chain = ancestorChain(id, nodeById);
            chains.insert(id, chain);
            roots.insert(chain.isEmpty() ? id : chain.first());
        }
        const int targetDepth = roots.size() == 1 ? 1 : 0;
        auto treeKey = [&chains, targetDepth](qint64 id) -> qint64 {
            const QList<qint64> chain = chains.value(id);
            if (chain.isEmpty())
                return id;
            return chain.value(qMin(targetDepth, chain.size() - 1), id);
        };

        QList<QPair<qint64, QList<qint64>>> groups;
        QSet<qint64> closedKeys;
        bool treeKeysContiguous = true;
        for (qint64 id : ordered)
        {
            const qint64 key = treeKey(id);
            if (groups.isEmpty() || groups.last().first != key)
            {
                // 一个分组键只允许出现一次连续段；否则跨分支交织会让同名模块重复，回落到 DAG 层分组。
                if (closedKeys.contains(key))
                    treeKeysContiguous = false;
                if (!groups.isEmpty())
                    closedKeys.insert(groups.last().first);
                groups.append({ key, QList<qint64>{ id } });
            }
            else
            {
                groups.last().second.append(id);
            }
        }

        if (treeKeysContiguous && groups.size() >= 2)
        {
            for (const auto &g : groups)
            {
                const qint64 key = g.first;
                const KnowledgeNode head = nodeById.value(key);
                QString title = head.name.trimmed();
                if (title.isEmpty())
                    title = nameById.value(key, QStringLiteral("课程模块"));
                QString description = head.description.trimmed();
                if (description.isEmpty())
                    description = QStringLiteral("包含 %1 个知识点：%2")
                                      .arg(g.second.size())
                                      .arg(joinTitles(nameById, g.second, 4));
                else
                    description = description.left(200);
                const QString goal = QStringLiteral("掌握「%1」相关知识：%2")
                                         .arg(title, joinTitles(nameById, g.second, 4));
                addModule(title.left(60), description, goal, g.second, lessonById);
            }
        }
        else
        {
            // 6.2 回落：按 DAG 层（level）连续分组；同层不连续出现时各自成组，标题按内容派生。
            QHash<qint64, int> levelById;
            for (const DependencyNode &n : graph.nodes)
                levelById.insert(n.id, n.level);
            QList<QPair<int, QList<qint64>>> levelGroups;
            for (qint64 id : ordered)
            {
                const int lv = levelById.value(id, 0);
                if (levelGroups.isEmpty() || levelGroups.last().first != lv)
                    levelGroups.append({ lv, QList<qint64>{ id } });
                else
                    levelGroups.last().second.append(id);
            }
            int stage = 0;
            for (const auto &g : levelGroups)
            {
                ++stage;
                const QString headName = joinTitles(nameById, g.second, 1);
                const QString title = QStringLiteral("阶段%1 · %2%3")
                                          .arg(stage)
                                          .arg(headName)
                                          .arg(g.second.size() > 1
                                                   ? QStringLiteral(" 等 %1 个知识点").arg(g.second.size())
                                                   : QString());
                const QString description =
                    QStringLiteral("由依赖 DAG 第 %1 层派生（%2 个知识点）：%3")
                        .arg(g.first + 1)
                        .arg(g.second.size())
                        .arg(joinTitles(nameById, g.second, 4));
                const QString goal = QStringLiteral("按依赖顺序掌握：%1")
                                         .arg(joinTitles(nameById, g.second, 4));
                addModule(title, description, goal, g.second, lessonById);
            }
        }
    }
    report.moduleCount = out->size();
    report.orderFromDag = true;

    // 7. 先修顺序校验：环路等导致的违约如实计数，不静默。
    const GateResult orderCheck = CurriculumValidator::checkDependencyOrder(*out);
    report.orderViolationCount = orderCheck.reasons.size();
    if (!orderCheck.passed)
        report.notes.append(QStringLiteral("存在 %1 处先修顺序未满足（依赖环/阻塞），已如实报告")
                                .arg(orderCheck.reasons.size()));

    if (reportOut)
        *reportOut = report;
    return AppError::ok();
}

} // namespace application
} // namespace kf
