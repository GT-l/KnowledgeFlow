#include <QtTest/QtTest>

#include <QHash>
#include <QSet>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <memory>

#include "Application/DependencyService.h"
#include "Application/RelationService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Domain/DependencyGraph.h"
#include "Domain/Knowledge.h"
#include "Domain/Relation.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/RelationRepository.h"
#include "Presentation/pages/DependencyGraphView.h"
#include "Presentation/pages/DependencyPage.h"

#include <QLabel>
#include <QListWidget>
#include <QPushButton>

using namespace kf;

/**
 * @brief B04：知识依赖图与 DAG。
 *
 * 验收重点不是「能画图」，而是**准入与解释**：
 *  - 只有用户确认或确定性规则关系才进学习顺序，pending 的自动关系一律不算依赖；
 *  - 相似/对比/应用不表达先后，必须被忽略并计数；
 *  - 有环必须报出环、指出建议排除的边，并且不假装能排序；
 *  - 孤立、多前置、归档、被排除的关系都要有可见口径。
 */
class TestDependency : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    // ---- 准入 ----
    void confirmedPrerequisiteBecomesEdge();
    void pendingAutoRelationIsNotDependency();
    void ruleContainsEntersWithoutReview();
    void lowConfidenceRuleIsSkipped();
    void similarContrastAppliesAreIgnored();
    void rejectedRelationIsNotDependency();
    void archivedNodeIsExcluded();

    // ---- 方向与排序 ----
    void followUpDirectionIsNormalized();
    void topologicalOrderAndLevelsAreDeterministic();

    // ---- 冲突解释与修复 ----
    void cycleIsReportedWithRepairSuggestion();
    void blockedNodesAreDistinguishedFromCycleNodes();
    void excludeRelationWithdrawsConfirmationFirst();

    // ---- 结构统计 ----
    void isolatedAndMultiPrerequisiteAreReported();
    void emptySubjectHasHonestNote();

    // ---- 布局与参数 ----
    void layoutPutsLevelsInColumnsWithoutOverlap();
    void pageListsTopologicalOrder();
    void pageShowsCycleAndRepairsIt();
    void missingSubjectReturnsNotFound();
    void nullOutputIsRejected();

private:
    qint64 newSubject(const QString &name);
    qint64 addNode(qint64 subjectId, const QString &name);
    qint64 addRelation(qint64 subjectId, qint64 sourceId, qint64 targetId,
                       domain::RelationType type, double confidence,
                       const QString &sourceType, bool confirmed);
    void archiveNode(qint64 nodeId);
    domain::DependencyGraph build(qint64 subjectId,
                                  const domain::DependencyOptions &options = {});

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::SubjectService> m_subjects;
    std::unique_ptr<application::DependencyService> m_dependency;
    std::unique_ptr<application::RelationService> m_relationService;
    std::unique_ptr<infra::KnowledgeRepository> m_knowledge;
    std::unique_ptr<infra::RelationRepository> m_relations;
    int m_seq = 0;
};

void TestDependency::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>();
    QVERIFY2(m_db->open(m_dir.path() + QStringLiteral("/dependency-test.db")).isOk(),
             "test database must open");
    QCOMPARE(m_db->schemaVersion(), 10);
    m_subjects = std::make_unique<application::SubjectService>(*m_db);
    m_dependency = std::make_unique<application::DependencyService>(*m_db);
    m_relationService = std::make_unique<application::RelationService>(*m_db);
    m_knowledge = std::make_unique<infra::KnowledgeRepository>(*m_db);
    m_relations = std::make_unique<infra::RelationRepository>(*m_db);
}

qint64 TestDependency::newSubject(const QString &name)
{
    qint64 id = 0;
    if (!m_subjects->create(name, QString(), QString(), &id).isOk())
        return 0;
    return id;
}

qint64 TestDependency::addNode(qint64 subjectId, const QString &name)
{
    domain::KnowledgeCandidate candidate;
    candidate.name = name;
    candidate.summary = QStringLiteral("fixture: %1").arg(name);
    candidate.score = 0.5;
    candidate.confidence = 0.5;
    candidate.algorithm = QStringLiteral("fixture");
    candidate.algorithmVersion = QStringLiteral("v1");
    qint64 id = 0;
    if (!m_knowledge->upsertCandidate(subjectId, candidate, nullptr, &id).isOk())
        return 0;
    return id;
}

qint64 TestDependency::addRelation(qint64 subjectId, qint64 sourceId, qint64 targetId,
                                   domain::RelationType type, double confidence,
                                   const QString &sourceType, bool confirmed)
{
    domain::KnowledgeRelation relation;
    relation.subjectId = subjectId;
    relation.sourceId = sourceId;
    relation.targetId = targetId;
    relation.type = type;
    relation.confidence = confidence;
    relation.sourceType = sourceType;
    relation.reason = QStringLiteral("fixture reason");
    relation.algorithm = QStringLiteral("fixture");
    relation.algorithmVersion = QStringLiteral("v1");

    infra::RelationRepository::UpsertStat stat;
    if (!m_relations->upsert(subjectId, {relation}, &stat).isOk())
        return 0;

    QList<domain::KnowledgeRelation> all;
    if (!m_relations->list(subjectId, -1, &all).isOk())
        return 0;
    qint64 id = 0;
    for (const domain::KnowledgeRelation &item : all)
    {
        if (item.sourceId == sourceId && item.targetId == targetId && item.type == type)
        {
            id = item.id;
            break;
        }
    }
    if (id > 0 && confirmed && !m_relationService->accept(id).isOk())
        return 0;
    return id;
}

void TestDependency::archiveNode(qint64 nodeId)
{
    QSqlQuery q(m_db->acquireForCurrentThread());
    q.prepare(QStringLiteral("UPDATE knowledge_points SET review_status='archived' WHERE id=?"));
    q.addBindValue(nodeId);
    QVERIFY(q.exec());
}

domain::DependencyGraph TestDependency::build(qint64 subjectId,
                                              const domain::DependencyOptions &options)
{
    domain::DependencyGraph graph;
    const domain::AppError err = m_dependency->build(subjectId, options, &graph);
    if (!err.isOk())
        qWarning("build failed: %s", qPrintable(err.message()));
    return graph;
}

void TestDependency::confirmedPrerequisiteBecomesEdge()
{
    const qint64 subjectId = newSubject(QStringLiteral("依赖-确认前置"));
    QVERIFY(subjectId > 0);
    const qint64 base = addNode(subjectId, QStringLiteral("索引"));
    const qint64 next = addNode(subjectId, QStringLiteral("查询优化"));
    QVERIFY(base > 0 && next > 0);

    const qint64 relationId = addRelation(subjectId, base, next,
                                          domain::RelationType::Prerequisite, 0.62,
                                          QStringLiteral("auto"), true);
    QVERIFY(relationId > 0);

    const domain::DependencyGraph graph = build(subjectId);
    QCOMPARE(graph.edgeCount, 1);
    QCOMPARE(graph.edges.first().fromId, base);
    QCOMPARE(graph.edges.first().toId, next);
    QCOMPARE(graph.edges.first().kind, domain::DependencyEdgeKind::Prerequisite);
    QCOMPARE(graph.edges.first().admission, domain::DependencyAdmission::Confirmed);
    QVERIFY(graph.isAcyclic);
    QCOMPARE(graph.topologicalOrder.size(), 2);
    QCOMPARE(graph.topologicalOrder.first(), base);
    QCOMPARE(graph.nodes.size(), 2);
    for (const domain::DependencyNode &node : graph.nodes)
    {
        if (node.id == next)
            QCOMPARE(node.level, 1);
        if (node.id == base)
            QCOMPARE(node.level, 0);
    }
}

void TestDependency::pendingAutoRelationIsNotDependency()
{
    // B03 产出的关系默认 pending：必须用户确认才能影响学习顺序。
    const qint64 subjectId = newSubject(QStringLiteral("依赖-待确认"));
    QVERIFY(subjectId > 0);
    const qint64 a = addNode(subjectId, QStringLiteral("梯度"));
    const qint64 b = addNode(subjectId, QStringLiteral("反向传播"));
    QVERIFY(a > 0 && b > 0);
    QVERIFY(addRelation(subjectId, a, b, domain::RelationType::Prerequisite, 0.62,
                        QStringLiteral("auto"), false) > 0);

    const domain::DependencyGraph graph = build(subjectId);
    QCOMPARE(graph.edgeCount, 0);
    QCOMPARE(graph.skippedPending, 1);
    QCOMPARE(graph.isolatedCount, 2);
    const QString notes = graph.notes.join(QLatin1Char('\n'));
    QVERIFY2(notes.contains(QStringLiteral("待确认")), qPrintable(notes));
}

void TestDependency::ruleContainsEntersWithoutReview()
{
    // contains 是确定性规则（名称包含），置信度 0.60 达标即可免审核入图；
    // 方向必须是「整体 → 细分」。
    const qint64 subjectId = newSubject(QStringLiteral("依赖-包含"));
    QVERIFY(subjectId > 0);
    const qint64 outer = addNode(subjectId, QStringLiteral("数据库索引原理"));
    const qint64 inner = addNode(subjectId, QStringLiteral("数据库索引"));
    QVERIFY(outer > 0 && inner > 0);
    QVERIFY(addRelation(subjectId, outer, inner, domain::RelationType::Contains, 0.60,
                        QStringLiteral("rule"), false) > 0);

    const domain::DependencyGraph graph = build(subjectId);
    QCOMPARE(graph.edgeCount, 1);
    QCOMPARE(graph.edges.first().fromId, outer);
    QCOMPARE(graph.edges.first().toId, inner);
    QCOMPARE(graph.edges.first().kind, domain::DependencyEdgeKind::Contains);
    QCOMPARE(graph.edges.first().admission, domain::DependencyAdmission::Rule);
}

void TestDependency::lowConfidenceRuleIsSkipped()
{
    const qint64 subjectId = newSubject(QStringLiteral("依赖-低置信"));
    QVERIFY(subjectId > 0);
    const qint64 a = addNode(subjectId, QStringLiteral("甲知识点"));
    const qint64 b = addNode(subjectId, QStringLiteral("乙知识点"));
    QVERIFY(a > 0 && b > 0);
    QVERIFY(addRelation(subjectId, a, b, domain::RelationType::Contains, 0.40,
                        QStringLiteral("rule"), false) > 0);

    domain::DependencyOptions options;
    options.ruleConfidenceFloor = 0.6;
    const domain::DependencyGraph graph = build(subjectId, options);
    QCOMPARE(graph.edgeCount, 0);
    QCOMPARE(graph.skippedLowConfidence, 1);
}

void TestDependency::similarContrastAppliesAreIgnored()
{
    // 相似/对比/应用即使被用户确认，也不表达学习顺序——确认「A 相似 B」
    // 不等于「A 是 B 的前置」，把它当依赖会凭空造出顺序。
    const qint64 subjectId = newSubject(QStringLiteral("依赖-非顺序关系"));
    QVERIFY(subjectId > 0);
    const qint64 a = addNode(subjectId, QStringLiteral("索引"));
    const qint64 b = addNode(subjectId, QStringLiteral("索引结构"));
    const qint64 c = addNode(subjectId, QStringLiteral("查询优化"));
    QVERIFY(a > 0 && b > 0 && c > 0);
    QVERIFY(addRelation(subjectId, a, b, domain::RelationType::Similar, 0.70,
                        QStringLiteral("auto"), true) > 0);
    QVERIFY(addRelation(subjectId, a, c, domain::RelationType::Contrast, 0.50,
                        QStringLiteral("auto"), true) > 0);
    QVERIFY(addRelation(subjectId, a, c, domain::RelationType::AppliesTo, 0.48,
                        QStringLiteral("auto"), true) > 0);

    const domain::DependencyGraph graph = build(subjectId);
    QCOMPARE(graph.edgeCount, 0);
    QCOMPARE(graph.ignoredSimilar, 1);
    QCOMPARE(graph.ignoredContrast, 1);
    QCOMPARE(graph.ignoredAppliesTo, 1);
    const QString notes = graph.notes.join(QLatin1Char('\n'));
    QVERIFY2(notes.contains(QStringLiteral("不表达学习先后")), qPrintable(notes));
}

void TestDependency::rejectedRelationIsNotDependency()
{
    const qint64 subjectId = newSubject(QStringLiteral("依赖-已排除"));
    QVERIFY(subjectId > 0);
    const qint64 a = addNode(subjectId, QStringLiteral("甲"));
    const qint64 b = addNode(subjectId, QStringLiteral("乙"));
    QVERIFY(a > 0 && b > 0);
    const qint64 relationId = addRelation(subjectId, a, b,
                                          domain::RelationType::Prerequisite, 0.62,
                                          QStringLiteral("auto"), true);
    QVERIFY(relationId > 0);
    QVERIFY(m_relationService->withdraw(relationId).isOk());
    QVERIFY(m_relationService->reject(relationId).isOk());

    const domain::DependencyGraph graph = build(subjectId);
    QCOMPARE(graph.edgeCount, 0);
    QCOMPARE(graph.skippedPending, 0); // 已排除不重复计入「待确认」
}

void TestDependency::archivedNodeIsExcluded()
{
    const qint64 subjectId = newSubject(QStringLiteral("依赖-归档节点"));
    QVERIFY(subjectId > 0);
    const qint64 a = addNode(subjectId, QStringLiteral("在用知识点"));
    const qint64 b = addNode(subjectId, QStringLiteral("已归档知识点"));
    QVERIFY(a > 0 && b > 0);
    QVERIFY(addRelation(subjectId, a, b, domain::RelationType::Prerequisite, 0.62,
                        QStringLiteral("auto"), true) > 0);
    archiveNode(b);

    const domain::DependencyGraph graph = build(subjectId);
    QCOMPARE(graph.archivedNodeCount, 1);
    QCOMPARE(graph.edgeCount, 0);
    QCOMPARE(graph.skippedUnknownNode, 1);
    QCOMPARE(graph.nodeCount, 1);
}

void TestDependency::followUpDirectionIsNormalized()
{
    // B03 语义：follow_up(source→target) 表示 source 是 target 的后续，
    // 所以学习顺序是 target → source。
    const qint64 subjectId = newSubject(QStringLiteral("依赖-后续方向"));
    QVERIFY(subjectId > 0);
    const qint64 beginner = addNode(subjectId, QStringLiteral("入门知识"));
    const qint64 advanced = addNode(subjectId, QStringLiteral("进阶知识"));
    QVERIFY(beginner > 0 && advanced > 0);
    QVERIFY(addRelation(subjectId, advanced, beginner, domain::RelationType::FollowUp, 0.60,
                        QStringLiteral("auto"), true) > 0);

    const domain::DependencyGraph graph = build(subjectId);
    QCOMPARE(graph.edgeCount, 1);
    QCOMPARE(graph.edges.first().fromId, beginner);
    QCOMPARE(graph.edges.first().toId, advanced);
    QCOMPARE(graph.edges.first().kind, domain::DependencyEdgeKind::FollowUp);
    QCOMPARE(graph.topologicalOrder.first(), beginner);
}

void TestDependency::topologicalOrderAndLevelsAreDeterministic()
{
    const qint64 subjectId = newSubject(QStringLiteral("依赖-链式排序"));
    QVERIFY(subjectId > 0);
    const qint64 a = addNode(subjectId, QStringLiteral("第一层"));
    const qint64 b = addNode(subjectId, QStringLiteral("第二层"));
    const qint64 c = addNode(subjectId, QStringLiteral("第三层"));
    const qint64 d = addNode(subjectId, QStringLiteral("第四层"));
    QVERIFY(a > 0 && b > 0 && c > 0 && d > 0);
    QVERIFY(addRelation(subjectId, a, b, domain::RelationType::Prerequisite, 0.62,
                        QStringLiteral("auto"), true) > 0);
    QVERIFY(addRelation(subjectId, b, c, domain::RelationType::Prerequisite, 0.62,
                        QStringLiteral("auto"), true) > 0);
    QVERIFY(addRelation(subjectId, c, d, domain::RelationType::Prerequisite, 0.62,
                        QStringLiteral("auto"), true) > 0);

    const domain::DependencyGraph first = build(subjectId);
    const domain::DependencyGraph second = build(subjectId);
    QVERIFY(first.isAcyclic);
    QCOMPARE(first.topologicalOrder, QList<qint64>({a, b, c, d}));
    QCOMPARE(first.topologicalOrder, second.topologicalOrder);
    QCOMPARE(first.edgeCount, second.edgeCount);

    QHash<qint64, int> levels;
    for (const domain::DependencyNode &node : first.nodes)
        levels.insert(node.id, node.level);
    QCOMPARE(levels.value(a), 0);
    QCOMPARE(levels.value(b), 1);
    QCOMPARE(levels.value(c), 2);
    QCOMPARE(levels.value(d), 3);
}

void TestDependency::cycleIsReportedWithRepairSuggestion()
{
    const qint64 subjectId = newSubject(QStringLiteral("依赖-环"));
    QVERIFY(subjectId > 0);
    const qint64 a = addNode(subjectId, QStringLiteral("环甲"));
    const qint64 b = addNode(subjectId, QStringLiteral("环乙"));
    QVERIFY(a > 0 && b > 0);
    QVERIFY(addRelation(subjectId, a, b, domain::RelationType::Prerequisite, 0.90,
                        QStringLiteral("auto"), true) > 0);
    const qint64 ruleEdge = addRelation(subjectId, b, a, domain::RelationType::Contains, 0.60,
                                        QStringLiteral("rule"), false);
    QVERIFY(ruleEdge > 0);

    const domain::DependencyGraph graph = build(subjectId);
    QVERIFY(!graph.isAcyclic);
    QVERIFY(graph.hasCycle());
    QCOMPARE(graph.cycles.size(), 1);
    QCOMPARE(graph.cycleNodeCount, 2);
    QCOMPARE(graph.topologicalOrder.size(), 0);
    const domain::DependencyCycle &cycle = graph.cycles.first();
    QCOMPARE(cycle.nodeIds.size(), 2);
    QVERIFY2(cycle.explanation.contains(QStringLiteral("循环依赖")),
             qPrintable(cycle.explanation));
    // 建议排除「未确认的规则边」，而不是用户已确认的那条
    QCOMPARE(cycle.suggestedRelationId, ruleEdge);
    QCOMPARE(graph.edges.size(), 2);
    for (const domain::DependencyNode &node : graph.nodes)
        QVERIFY(node.onCycle);
}

void TestDependency::blockedNodesAreDistinguishedFromCycleNodes()
{
    const qint64 subjectId = newSubject(QStringLiteral("依赖-环下游"));
    QVERIFY(subjectId > 0);
    const qint64 a = addNode(subjectId, QStringLiteral("环内甲"));
    const qint64 b = addNode(subjectId, QStringLiteral("环内乙"));
    const qint64 downstream = addNode(subjectId, QStringLiteral("环下游"));
    QVERIFY(a > 0 && b > 0 && downstream > 0);
    QVERIFY(addRelation(subjectId, a, b, domain::RelationType::Prerequisite, 0.62,
                        QStringLiteral("auto"), true) > 0);
    QVERIFY(addRelation(subjectId, b, a, domain::RelationType::Prerequisite, 0.60,
                        QStringLiteral("auto"), true) > 0);
    QVERIFY(addRelation(subjectId, a, downstream, domain::RelationType::Prerequisite, 0.62,
                        QStringLiteral("auto"), true) > 0);

    const domain::DependencyGraph graph = build(subjectId);
    QVERIFY(!graph.isAcyclic);
    QCOMPARE(graph.cycleNodeCount, 2);
    bool sawBlocked = false;
    for (const domain::DependencyNode &node : graph.nodes)
    {
        if (node.id != downstream)
            continue;
        sawBlocked = true;
        QVERIFY(!node.onCycle);
        QVERIFY(node.blockedByCycle);
    }
    QVERIFY(sawBlocked);
    const QString notes = graph.notes.join(QLatin1Char('\n'));
    QVERIFY2(notes.contains(QStringLiteral("环的下游")), qPrintable(notes));
}

void TestDependency::excludeRelationWithdrawsConfirmationFirst()
{
    // 修复入口：用户确认过的边不能直接 reject（B03 保护语义），
    // 必须「先取消确认 → 再排除」，并如实回报做过取消确认。
    const qint64 subjectId = newSubject(QStringLiteral("依赖-修复"));
    QVERIFY(subjectId > 0);
    const qint64 a = addNode(subjectId, QStringLiteral("修甲"));
    const qint64 b = addNode(subjectId, QStringLiteral("修乙"));
    QVERIFY(a > 0 && b > 0);
    QVERIFY(addRelation(subjectId, a, b, domain::RelationType::Prerequisite, 0.62,
                        QStringLiteral("auto"), true) > 0);
    QVERIFY(addRelation(subjectId, b, a, domain::RelationType::Prerequisite, 0.61,
                        QStringLiteral("auto"), true) > 0);

    domain::DependencyGraph graph = build(subjectId);
    QVERIFY(!graph.isAcyclic);
    const qint64 suggested = graph.cycles.first().suggestedRelationId;
    QVERIFY(suggested > 0);

    bool withdrawn = false;
    QVERIFY(m_dependency->excludeRelation(suggested, &withdrawn).isOk());
    QVERIFY(withdrawn);

    domain::KnowledgeRelation relation;
    QVERIFY(m_relations->find(suggested, &relation).isOk());
    QCOMPARE(relation.reviewStatus, domain::RelationReviewStatus::Rejected);

    graph = build(subjectId);
    QVERIFY(graph.isAcyclic);
    QCOMPARE(graph.edgeCount, 1);
}

void TestDependency::isolatedAndMultiPrerequisiteAreReported()
{
    const qint64 subjectId = newSubject(QStringLiteral("依赖-孤立与多前置"));
    QVERIFY(subjectId > 0);
    const qint64 a = addNode(subjectId, QStringLiteral("前置甲"));
    const qint64 b = addNode(subjectId, QStringLiteral("前置乙"));
    const qint64 c = addNode(subjectId, QStringLiteral("共同后继"));
    const qint64 alone = addNode(subjectId, QStringLiteral("孤立知识点"));
    QVERIFY(a > 0 && b > 0 && c > 0 && alone > 0);
    QVERIFY(addRelation(subjectId, a, c, domain::RelationType::Prerequisite, 0.62,
                        QStringLiteral("auto"), true) > 0);
    QVERIFY(addRelation(subjectId, b, c, domain::RelationType::Prerequisite, 0.62,
                        QStringLiteral("auto"), true) > 0);

    const domain::DependencyGraph graph = build(subjectId);
    QCOMPARE(graph.isolatedCount, 1);
    QCOMPARE(graph.isolatedIds, QList<qint64>({alone}));
    QCOMPARE(graph.multiPrerequisiteNodes.size(), 1);
    QCOMPARE(graph.multiPrerequisiteNodes.first().id, c);
    QCOMPARE(graph.multiPrerequisiteNodes.first().inDegree, 2);
    QCOMPARE(graph.multiPrerequisiteNodes.first().prerequisiteNames.size(), 2);
    const QString notes = graph.notes.join(QLatin1Char('\n'));
    QVERIFY2(notes.contains(QStringLiteral("孤立")) || notes.contains(QStringLiteral("没有任何已确认依赖")),
             qPrintable(notes));
}

void TestDependency::emptySubjectHasHonestNote()
{
    const qint64 subjectId = newSubject(QStringLiteral("依赖-空主题"));
    QVERIFY(subjectId > 0);
    const domain::DependencyGraph graph = build(subjectId);
    QCOMPARE(graph.nodeCount, 0);
    QCOMPARE(graph.edgeCount, 0);
    QVERIFY(graph.isAcyclic);
    const QString notes = graph.notes.join(QLatin1Char('\n'));
    QVERIFY2(notes.contains(QStringLiteral("还没有知识点")), qPrintable(notes));
}

void TestDependency::layoutPutsLevelsInColumnsWithoutOverlap()
{
    domain::DependencyGraph graph;
    graph.nodeCount = 3;

    domain::DependencyNode first;
    first.id = 1;
    first.name = QStringLiteral("层零");
    first.level = 0;
    first.outDegree = 1;
    first.isolated = false;
    domain::DependencyNode second;
    second.id = 2;
    second.name = QStringLiteral("层一");
    second.level = 1;
    second.inDegree = 1;
    second.isolated = false;
    domain::DependencyNode third;
    third.id = 3;
    third.name = QStringLiteral("层一乙");
    third.level = 1;
    third.inDegree = 1;
    third.isolated = false;
    graph.nodes = {first, second, third};

    domain::DependencyEdge edge;
    edge.relationId = 10;
    edge.fromId = 1;
    edge.toId = 2;
    graph.edges = {edge};

    const QHash<qint64, QRectF> rects =
        presentation::DependencyGraphView::layoutNodes(graph, QSizeF(620, 320));
    QCOMPARE(rects.size(), 3);
    QVERIFY(rects.value(1).right() < rects.value(2).left());
    QVERIFY(rects.value(1).right() < rects.value(3).left());
    QVERIFY2(!rects.value(2).intersects(rects.value(3)),
             "同层节点不能重叠（否则连线与文字都看不清）");
    for (auto it = rects.constBegin(); it != rects.constEnd(); ++it)
        QVERIFY(it.value().width() >= 96.0);

    // 孤立节点不进入画布（没有边可画，列里只会增加噪声）。
    domain::DependencyNode isolated;
    isolated.id = 4;
    isolated.name = QStringLiteral("孤立");
    isolated.isolated = true;
    graph.nodes.append(isolated);
    const QHash<qint64, QRectF> withIsolated =
        presentation::DependencyGraphView::layoutNodes(graph, QSizeF(620, 320));
    QCOMPARE(withIsolated.size(), 3);
    QVERIFY(!withIsolated.contains(4));
}

void TestDependency::pageListsTopologicalOrder()
{
    const qint64 subjectId = newSubject(QStringLiteral("依赖-页面顺序"));
    QVERIFY(subjectId > 0);
    const qint64 first = addNode(subjectId, QStringLiteral("页面第一"));
    const qint64 second = addNode(subjectId, QStringLiteral("页面第二"));
    QVERIFY(first > 0 && second > 0);
    QVERIFY(addRelation(subjectId, first, second, domain::RelationType::Prerequisite, 0.62,
                        QStringLiteral("auto"), true) > 0);

    presentation::DependencyPage page(m_subjects.get(), m_dependency.get());
    page.refresh();
    QCOMPARE(page.selectedSubjectId(), subjectId);
    QVERIFY2(page.summaryText().contains(QStringLiteral("依赖边 1")),
             qPrintable(page.summaryText()));

    auto *list = page.findChild<QListWidget *>(QStringLiteral("dependencyOrderList"));
    QVERIFY(list != nullptr);
    QCOMPARE(list->count(), 2);
    QVERIFY2(list->item(0)->text().contains(QStringLiteral("页面第一")),
             qPrintable(list->item(0)->text()));
    QVERIFY2(list->item(1)->text().contains(QStringLiteral("第 1 层")),
             qPrintable(list->item(1)->text()));

    auto *exclude = page.findChild<QPushButton *>(QStringLiteral("dependencyExcludeButton"));
    QVERIFY(exclude != nullptr);
    QVERIFY2(!exclude->isEnabled(), "没有环时不能给出排除建议（避免误点删关系）");
}

void TestDependency::pageShowsCycleAndRepairsIt()
{
    const qint64 subjectId = newSubject(QStringLiteral("依赖-页面修复"));
    QVERIFY(subjectId > 0);
    const qint64 a = addNode(subjectId, QStringLiteral("页面环甲"));
    const qint64 b = addNode(subjectId, QStringLiteral("页面环乙"));
    QVERIFY(a > 0 && b > 0);
    QVERIFY(addRelation(subjectId, a, b, domain::RelationType::Prerequisite, 0.90,
                        QStringLiteral("auto"), true) > 0);
    QVERIFY(addRelation(subjectId, b, a, domain::RelationType::Contains, 0.60,
                        QStringLiteral("rule"), false) > 0);

    presentation::DependencyPage page(m_subjects.get(), m_dependency.get());
    page.refresh();
    QVERIFY2(page.conflictText().contains(QStringLiteral("循环依赖")),
             qPrintable(page.conflictText()));

    auto *exclude = page.findChild<QPushButton *>(QStringLiteral("dependencyExcludeButton"));
    QVERIFY(exclude != nullptr);
    QVERIFY2(exclude->isEnabled(), "有环时必须能一键排除建议关系");
    exclude->click();

    QVERIFY2(page.summaryText().contains(QStringLiteral("已排除关系")),
             qPrintable(page.summaryText()));
    // 注意：修好之后的文案是「没有循环依赖，学习顺序可排序。」——它本身含有
    // 「循环依赖」四个字，所以这里只能按「成环」这种只在故障文案里出现的词判定。
    QVERIFY2(!page.conflictText().contains(QStringLiteral("成环")),
             qPrintable(QStringLiteral("summary=%1 | conflict=%2")
                            .arg(page.summaryText(), page.conflictText())));
    QVERIFY(!exclude->isEnabled());
}

void TestDependency::missingSubjectReturnsNotFound()
{
    domain::DependencyGraph graph;
    QCOMPARE(m_dependency->build(999999, domain::DependencyOptions{}, &graph).code(),
             domain::ErrorCode::NotFound);
}

void TestDependency::nullOutputIsRejected()
{
    const qint64 subjectId = newSubject(QStringLiteral("依赖-空输出"));
    QVERIFY(subjectId > 0);
    QCOMPARE(m_dependency->build(subjectId, domain::DependencyOptions{}, nullptr).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(m_dependency->excludeRelation(0).code(), domain::ErrorCode::InvalidArgument);
    QCOMPARE(m_dependency->excludeRelation(999999).code(), domain::ErrorCode::NotFound);
}

QTEST_MAIN(TestDependency)
#include "test_dependency.moc"
