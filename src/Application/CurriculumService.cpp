#include "Application/CurriculumService.h"

#include <QHash>
#include <QSet>

#include <algorithm>

#include "Infrastructure/KnowledgeRepository.h"

namespace kf
{
namespace application
{

using namespace domain;

CurriculumService::CurriculumService(infra::Database &db)
    : m_dependency(db)
{
}

QString CurriculumService::algorithmVersion()
{
    return QStringLiteral("e12c-curriculum-v1");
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

    // 2. 知识点名映射（DAG nodes 已含 name，无需二次读库）。
    QHash<qint64, QString> nameById;
    QSet<qint64> nodeIds;
    for (const DependencyNode &n : graph.nodes)
    {
        nameById.insert(n.id, n.name);
        nodeIds.insert(n.id);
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

    // 4. 组装课时：每知识点一个，knowledgeKeys 指向自身形成 primary 归属。
    QList<LessonDraft> lessons;
    lessons.reserve(ordered.size());
    for (qint64 id : ordered)
    {
        LessonDraft lesson;
        lesson.title = nameById.value(id, QStringLiteral("知识点%1").arg(id));
        lesson.knowledgeKeys = QStringList{ QString::number(id) };
        lesson.goals << QStringLiteral("掌握「%1」的核心概念与实践方法").arg(lesson.title);
        lesson.estimatedMinutes = 15;
        lesson.difficulty = 1;
        lesson.origin = ContentOrigin::SystemSummary;
        lessons.append(lesson);
    }
    report.scheduledCount = lessons.size();

    // 5. 模块分组：按每模块课时数切片；切片只影响展示分组，不改变全局顺序。
    const int perModule = options.lessonsPerModule > 0 ? options.lessonsPerModule : lessons.size();
    for (int start = 0; start < lessons.size(); start += perModule)
    {
        ModuleDraft module;
        if (lessons.size() <= perModule)
            module.title = QStringLiteral("课程体系");
        else
            module.title = QStringLiteral("第%1阶段").arg(start / perModule + 1);
        module.description = QStringLiteral("由知识依赖 DAG 拓扑序派生（E12-C）");
        module.learningGoal = QStringLiteral("按依赖顺序掌握本阶段知识点");
        module.origin = ContentOrigin::SystemSummary;
        for (int i = start; i < std::min(start + perModule, static_cast<int>(lessons.size())); ++i)
            module.lessons.append(lessons.at(i));
        out->append(module);
    }
    report.moduleCount = out->size();
    report.orderFromDag = true;

    if (reportOut)
        *reportOut = report;
    return AppError::ok();
}

} // namespace application
} // namespace kf
