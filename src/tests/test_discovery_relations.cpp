#include <QtTest/QtTest>

#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlQuery>
#include <QTemporaryDir>

#include <memory>

#include "Application/DiscoveryRelationInferrer.h"
#include "Application/KnowledgeTreeBuilder.h"
#include "Domain/Discovery.h"
#include "Domain/Knowledge.h"
#include "Domain/Nlp.h"
#include "Domain/Relation.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/DiscoveryRepository.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/RelationRepository.h"
#include "TestSupport.h"

using namespace kf;
using namespace kf::domain;
using namespace kf::infra;
using namespace kf::application;

namespace
{

bool tableHasColumn(const QSqlDatabase &db, const QString &table, const QString &column)
{
    QSqlQuery q(db);
    if (!q.exec(QStringLiteral("PRAGMA table_info(%1)").arg(table)))
        return false;
    while (q.next())
    {
        if (q.value(1).toString() == column)
            return true;
    }
    return false;
}

DiscoveryNodeRecord makeNode(qint64 taskId, qint64 subjectId, const QString &keyword, int depth,
                             qint64 parentNodeId, double priority = 0.7)
{
    DiscoveryNodeRecord node;
    node.taskId = taskId;
    node.subjectId = subjectId;
    node.keyword = keyword;
    node.normalizedKeyword = keyword.toLower();
    node.depth = depth;
    node.parentNodeId = parentNodeId;
    node.priority = priority;
    node.status = DiscoveryNodeStatus::Pending;
    node.sourceOrigin = QStringLiteral("fixture");
    node.reason = QStringLiteral("fixture node");
    return node;
}

const KnowledgeNode *findByName(const QList<KnowledgeNode> &nodes, const QString &name)
{
    for (const KnowledgeNode &n : nodes)
    {
        if (n.name == name)
            return &n;
    }
    return nullptr;
}

const KnowledgeRelation *findRelation(const QList<KnowledgeRelation> &relations, RelationType type,
                                      const QString &sourceName, const QString &targetName)
{
    for (const KnowledgeRelation &r : relations)
    {
        if (r.type == type && r.sourceName == sourceName && r.targetName == targetName)
            return &r;
    }
    // 对称关系（source/target 已按 id 定向）：按无序匹配。
    if (relationTypeIsSymmetric(type))
    {
        for (const KnowledgeRelation &r : relations)
        {
            if (r.type == type
                && ((r.sourceName == sourceName && r.targetName == targetName)
                    || (r.sourceName == targetName && r.targetName == sourceName)))
                return &r;
        }
    }
    return nullptr;
}

} // namespace

class TestDiscoveryRelations : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void schemaV21AddsOriginColumnsAndRepositoryWritesThem();
    void treeBuilderBuildsCandidateTreeWithRuleMetrics();
    void treeBuilderMergesNormalizedNamesAndProtectsUserNodes();
    void relationTypesRoundTripWithLegacyAliases();
    void relationInferrerEmitsCueBasedRelationsWithEvidence();
    void relationInferrerRequiresCueAndHonorsMinConfidence();
    void relationPersistIsIdempotentAndProtectsConfirmedRelations();
    void invalidArgumentsAreRejected();

private:
    QString dbPath() const { return m_dir->path() + QStringLiteral("/relations.db"); }
    qint64 seedSubject(const QString &name);
    qint64 seedTask(qint64 subjectId, const QString &topic);

    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<Database> m_db;
    qint64 m_subjectId = 0;
};

void TestDiscoveryRelations::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    QVERIFY(m_dir->isValid());
    m_db = std::make_unique<Database>(QStringLiteral("kf-relations-test"));
    QVERIFY2(m_db->open(dbPath()).isOk(), "open relations db");
    m_subjectId = seedSubject(QStringLiteral("C++ 学习"));
    QVERIFY(m_subjectId > 0);
}

void TestDiscoveryRelations::cleanup()
{
    if (m_db)
        m_db->close();
    m_db.reset();
    m_dir.reset();
}

qint64 TestDiscoveryRelations::seedSubject(const QString &name)
{
    return testsupport::insertSubjectRaw(m_db->connection(), name);
}

qint64 TestDiscoveryRelations::seedTask(qint64 subjectId, const QString &topic)
{
    DiscoveryRepository repo(*m_db);
    DiscoveryTaskRecord task;
    task.subjectId = subjectId;
    task.rootTopic = topic;
    task.language = QStringLiteral("zh");
    QJsonObject obj;
    obj.insert(QStringLiteral("maxDepth"), 3);
    obj.insert(QStringLiteral("maxNodes"), 40);
    task.configJson = QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
    qint64 id = 0;
    const AppError err = repo.createTask(task, &id);
    Q_ASSERT(err.isOk());
    return id;
}

void TestDiscoveryRelations::schemaV21AddsOriginColumnsAndRepositoryWritesThem()
{
    QCOMPARE(m_db->schemaVersion(), 29);
    QCOMPARE(Database::latestSchemaVersion(), 29);
    QVERIFY(tableHasColumn(m_db->connection(), QStringLiteral("knowledge_points"),
                           QStringLiteral("content_origin")));
    QVERIFY(tableHasColumn(m_db->connection(), QStringLiteral("knowledge_sources"),
                           QStringLiteral("origin_type")));

    KnowledgeRepository repo(*m_db);
    KnowledgeCandidate candidate;
    candidate.name = QStringLiteral("智能指针");
    candidate.summary = QStringLiteral("系统整理摘要");
    candidate.algorithm = QStringLiteral("e11-test");
    candidate.algorithmVersion = QStringLiteral("v1");
    candidate.contentOrigin = QStringLiteral("system_summary");
    candidate.difficulty = 4;
    candidate.importance = 3;
    candidate.estimatedMinutes = 45;
    CandidateEvidence ev;
    ev.evidenceText = QStringLiteral("智能指针是一种管理对象生命周期的类型");
    ev.originType = QStringLiteral("model_generated");
    candidate.evidence.append(ev);
    qint64 id = 0;
    KnowledgeRepository::UpsertOutcome outcome = KnowledgeRepository::UpsertOutcome::Created;
    QVERIFY(repo.upsertCandidate(m_subjectId, candidate, &outcome, &id).isOk());
    QCOMPARE(outcome, KnowledgeRepository::UpsertOutcome::Created);
    KnowledgeNode node;
    QVERIFY(repo.findNode(id, &node).isOk());
    QCOMPARE(node.contentOrigin, QStringLiteral("system_summary"));
    QCOMPARE(node.difficulty, 4);
    QCOMPARE(node.importance, 3);
    QCOMPARE(node.estimatedMinutes, 45);

    QSqlQuery q(m_db->connection());
    QVERIFY(q.exec(QStringLiteral("SELECT origin_type FROM knowledge_sources "
                                  "WHERE knowledge_id=%1").arg(id)));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toString(), QStringLiteral("model_generated"));

    // 旧数据默认值：直接插入不带 origin_type / content_origin 的行仍可读（默认 source_quote / ''）。
    QSqlQuery raw(m_db->connection());
    QVERIFY(raw.exec(QStringLiteral("INSERT INTO knowledge_sources (knowledge_id, evidence_text) "
                                    "VALUES (%1, 'legacy')").arg(id)));
    QVERIFY(raw.exec(QStringLiteral("SELECT origin_type FROM knowledge_sources "
                                    "WHERE evidence_text='legacy'")));
    QVERIFY(raw.next());
    QCOMPARE(raw.value(0).toString(), QStringLiteral("source_quote"));
}

void TestDiscoveryRelations::treeBuilderBuildsCandidateTreeWithRuleMetrics()
{
    const qint64 taskId = seedTask(m_subjectId, QStringLiteral("C++"));
    DiscoveryRepository disc(*m_db);
    qint64 rootId = 0, memoryId = 0, smartId = 0, sharedId = 0;
    bool inserted = false;
    QVERIFY(disc.addNode(makeNode(taskId, m_subjectId, QStringLiteral("C++"), 0, 0, 1.0), &rootId,
                         &inserted)
                .isOk());
    QVERIFY(disc.addNode(makeNode(taskId, m_subjectId, QStringLiteral("内存管理"), 1, rootId, 0.7),
                         &memoryId, &inserted)
                .isOk());
    QVERIFY(disc.addNode(makeNode(taskId, m_subjectId, QStringLiteral("智能指针"), 2, memoryId, 0.7),
                         &smartId, &inserted)
                .isOk());
    QVERIFY(disc.addNode(makeNode(taskId, m_subjectId, QStringLiteral("shared_ptr"), 3, smartId, 0.5),
                         &sharedId, &inserted)
                .isOk());

    KnowledgeTreeBuilder builder(*m_db);
    TreeBuildOptions options;
    TreeBuildStats stats;
    QVERIFY(builder.build(m_subjectId, taskId, options, &stats).isOk());
    QCOMPARE(stats.examinedNodes, 4);
    QCOMPARE(stats.created, 4);
    QCOMPARE(stats.updated, 0);
    QCOMPARE(stats.protectedCount, 0);
    QCOMPARE(stats.mergedDuplicates, 0);

    KnowledgeRepository knowledge(*m_db);
    QList<KnowledgeNode> nodes;
    QVERIFY(knowledge.listNodes(m_subjectId, &nodes).isOk());
    QCOMPARE(nodes.size(), 4);
    const KnowledgeNode *root = findByName(nodes, QStringLiteral("C++"));
    const KnowledgeNode *memory = findByName(nodes, QStringLiteral("内存管理"));
    const KnowledgeNode *smart = findByName(nodes, QStringLiteral("智能指针"));
    const KnowledgeNode *shared = findByName(nodes, QStringLiteral("shared_ptr"));
    QVERIFY(root && memory && smart && shared);
    // 父子链只来自发现树层级。
    QCOMPARE(root->parentId, 0);
    QCOMPARE(memory->parentId, root->id);
    QCOMPARE(smart->parentId, memory->id);
    QCOMPARE(shared->parentId, smart->id);
    // 全部为候选（不自动确认），算法可识别，内容来源标记系统整理。
    for (const KnowledgeNode *n : {root, memory, smart, shared})
    {
        QCOMPARE(n->reviewStatus, KnowledgeReviewStatus::Candidate);
        QCOMPARE(n->sourceType, QStringLiteral("auto"));
        QCOMPARE(n->algorithm, QStringLiteral("e11-tree-builder"));
        QCOMPARE(n->algorithmVersion, KnowledgeTreeBuilder::algorithmVersion());
        QCOMPARE(n->contentOrigin, QStringLiteral("system_summary"));
    }
    // 规则估计：difficulty=1+min(depth,4)，importance 按 priority，时长=15+5*depth。
    QCOMPARE(root->difficulty, 1);
    QCOMPARE(memory->difficulty, 2);
    QCOMPARE(smart->difficulty, 3);
    QCOMPARE(shared->difficulty, 4);
    QCOMPARE(root->importance, 3);
    QCOMPARE(memory->importance, 2);
    QCOMPARE(shared->importance, 1);
    QCOMPARE(root->estimatedMinutes, 15);
    QCOMPARE(memory->estimatedMinutes, 20);
    QCOMPARE(shared->estimatedMinutes, 30);

    // 发现节点回填 knowledge_id，与知识点树一致。
    QList<DiscoveryNodeRecord> dnodes;
    QVERIFY(disc.listNodes(taskId, -1, 50, &dnodes).isOk());
    for (const DiscoveryNodeRecord &dn : dnodes)
        QVERIFY(dn.knowledgeId > 0);
    QCOMPARE(dnodes.at(0).knowledgeId, root->id);

    // 重跑：不新建、不重复、层级不变。
    TreeBuildStats second;
    QVERIFY(builder.build(m_subjectId, taskId, options, &second).isOk());
    QCOMPARE(second.created, 0);
    QCOMPARE(second.updated, 4);
    QCOMPARE(second.parentAssigned, 0);
    QList<KnowledgeNode> after;
    QVERIFY(knowledge.listNodes(m_subjectId, &after).isOk());
    QCOMPARE(after.size(), 4);
}

void TestDiscoveryRelations::treeBuilderMergesNormalizedNamesAndProtectsUserNodes()
{
    // 预置用户手动确认节点「智能指针」（根、用户内容）。
    KnowledgeRepository knowledge(*m_db);
    qint64 manualId = 0;
    QVERIFY(knowledge
                .createManual(m_subjectId, QStringLiteral("智能指针"), QStringLiteral("用户整理"),
                              QStringLiteral("用户内容"), &manualId)
                .isOk());
    KnowledgeNode manualBefore;
    QVERIFY(knowledge.findNode(manualId, &manualBefore).isOk());

    const qint64 taskId = seedTask(m_subjectId, QStringLiteral("C++"));
    DiscoveryRepository disc(*m_db);
    qint64 rootId = 0;
    bool inserted = false;
    QVERIFY(disc.addNode(makeNode(taskId, m_subjectId, QStringLiteral("C++"), 0, 0, 1.0), &rootId,
                         &inserted)
                .isOk());
    // 归一后同名（大小写）的两个节点 → 合并到同一知识点。
    qint64 mutexA = 0, mutexB = 0, smartId = 0;
    QVERIFY(disc.addNode(makeNode(taskId, m_subjectId, QStringLiteral("Mutex"), 1, rootId),
                         &mutexA, &inserted)
                .isOk());
    DiscoveryNodeRecord dupNode = makeNode(taskId, m_subjectId, QStringLiteral("mutex"), 1, rootId);
    dupNode.normalizedKeyword = QStringLiteral("mutex-lowercase-variant");
    QVERIFY(disc.addNode(dupNode, &mutexB, &inserted).isOk());
    QVERIFY(disc.addNode(makeNode(taskId, m_subjectId, QStringLiteral("智能指针"), 1, rootId),
                         &smartId, &inserted)
                .isOk());

    KnowledgeTreeBuilder builder(*m_db);
    TreeBuildStats stats;
    QVERIFY(builder.build(m_subjectId, taskId, TreeBuildOptions(), &stats).isOk());
    QCOMPARE(stats.examinedNodes, 4);
    // 根 + Mutex = 2 个新建；mutex 归一合并；智能指针命中用户节点受保护。
    QCOMPARE(stats.created, 2);
    QCOMPARE(stats.mergedDuplicates, 1);
    QCOMPARE(stats.protectedCount, 1);

    DiscoveryNodeRecord a, b, smart;
    QVERIFY(disc.findNode(mutexA, &a).isOk());
    QVERIFY(disc.findNode(mutexB, &b).isOk());
    QVERIFY(disc.findNode(smartId, &smart).isOk());
    QVERIFY(a.knowledgeId > 0);
    QCOMPARE(a.knowledgeId, b.knowledgeId); // 合并到同一知识点
    QCOMPARE(smart.knowledgeId, manualId);

    QList<KnowledgeNode> nodes;
    QVERIFY(knowledge.listNodes(m_subjectId, &nodes).isOk());
    QCOMPARE(nodes.size(), 3); // C++、Mutex、智能指针（用户）
    int mutexCount = 0;
    for (const KnowledgeNode &n : nodes)
    {
        if (n.name.compare(QStringLiteral("mutex"), Qt::CaseInsensitive) == 0)
            ++mutexCount;
    }
    QCOMPARE(mutexCount, 1);

    KnowledgeNode manualAfter;
    QVERIFY(knowledge.findNode(manualId, &manualAfter).isOk());
    QCOMPARE(manualAfter.description, manualBefore.description);
    QCOMPARE(manualAfter.content, manualBefore.content);
    QCOMPARE(manualAfter.reviewStatus, KnowledgeReviewStatus::Confirmed);
    QCOMPARE(manualAfter.sourceType, QStringLiteral("user"));
    QCOMPARE(manualAfter.parentId, 0); // 用户手工置根不被发现树覆盖
}

void TestDiscoveryRelations::relationTypesRoundTripWithLegacyAliases()
{
    const QList<RelationType> all = {
        RelationType::Prerequisite, RelationType::FollowUp, RelationType::Contains,
        RelationType::Similar,      RelationType::Contrast, RelationType::AppliesTo,
        RelationType::IsA,          RelationType::Implements, RelationType::Uses,
        RelationType::Extends};
    for (RelationType type : all)
    {
        const QString text = relationTypeToString(type);
        QVERIFY(!text.isEmpty());
        QCOMPARE(relationTypeFromString(text), type);
        QVERIFY(!relationTypeLabel(type).isEmpty());
    }
    QCOMPARE(relationTypeToString(RelationType::IsA), QStringLiteral("is_a"));
    QCOMPARE(relationTypeToString(RelationType::Implements), QStringLiteral("implements"));
    QCOMPARE(relationTypeToString(RelationType::Uses), QStringLiteral("uses"));
    QCOMPARE(relationTypeToString(RelationType::Extends), QStringLiteral("extends"));
    // 旧别名映射到既有类型（不迁移旧行）。
    QCOMPARE(relationTypeFromString(QStringLiteral("related_to")), RelationType::Similar);
    QCOMPARE(relationTypeFromString(QStringLiteral("contrasts_with")), RelationType::Contrast);
    QCOMPARE(relationTypeFromString(QStringLiteral("application_of")), RelationType::AppliesTo);
    QVERIFY(relationTypeIsSymmetric(RelationType::Similar));
    QVERIFY(relationTypeIsSymmetric(RelationType::Contrast));
    QVERIFY(!relationTypeIsSymmetric(RelationType::IsA));
    QVERIFY(!relationTypeIsSymmetric(RelationType::Prerequisite));
}

void TestDiscoveryRelations::relationInferrerEmitsCueBasedRelationsWithEvidence()
{
    KnowledgeRepository knowledge(*m_db);
    qint64 memoryId = 0, smartId = 0, sharedId = 0, refId = 0;
    QVERIFY(knowledge.createManual(m_subjectId, QStringLiteral("内存管理"), QString(), QString(),
                                   &memoryId)
                .isOk());
    QVERIFY(knowledge.createManual(m_subjectId, QStringLiteral("智能指针"), QString(), QString(),
                                   &smartId)
                .isOk());
    QVERIFY(knowledge.createManual(m_subjectId, QStringLiteral("shared_ptr"), QString(), QString(),
                                   &sharedId)
                .isOk());
    QVERIFY(knowledge.createManual(m_subjectId, QStringLiteral("引用计数"), QString(), QString(),
                                   &refId)
                .isOk());
    QList<KnowledgeNode> nodes;
    QVERIFY(knowledge.listNodes(m_subjectId, &nodes).isOk());

    QList<RelationDocument> docs;
    RelationDocument doc1;
    doc1.resourceId = 11;
    doc1.segmentId = 3;
    doc1.text = QStringLiteral("智能指针是一种内存管理工具。shared_ptr 实现了引用计数。"
                               "智能指针使用引用计数管理内存。引用计数是智能指针的前置知识。");
    RelationDocument doc2;
    doc2.resourceId = 12;
    doc2.segmentId = 4;
    doc2.text = QStringLiteral("内存管理与智能指针的区别值得注意。shared_ptr 扩展自引用计数。"
                               "智能指针应用于内存管理。内存管理和引用计数相关。");
    docs.append(doc1);
    docs.append(doc2);

    DiscoveryRelationInferrer inferrer(*m_db);
    RelationInferOptions options;
    QList<KnowledgeRelation> relations;
    RelationInferStats stats;
    QVERIFY(inferrer.infer(m_subjectId, nodes, docs, options, &relations, &stats).isOk());
    QVERIFY(stats.emitted >= 8);
    QCOMPARE(stats.emitted, relations.size());

    const KnowledgeRelation *isA =
        findRelation(relations, RelationType::IsA, QStringLiteral("智能指针"), QStringLiteral("内存管理"));
    const KnowledgeRelation *impl = findRelation(relations, RelationType::Implements,
                                                 QStringLiteral("shared_ptr"),
                                                 QStringLiteral("引用计数"));
    const KnowledgeRelation *uses =
        findRelation(relations, RelationType::Uses, QStringLiteral("智能指针"), QStringLiteral("引用计数"));
    const KnowledgeRelation *prereq = findRelation(relations, RelationType::Prerequisite,
                                                   QStringLiteral("引用计数"),
                                                   QStringLiteral("智能指针"));
    const KnowledgeRelation *contrast = findRelation(relations, RelationType::Contrast,
                                                     QStringLiteral("内存管理"),
                                                     QStringLiteral("智能指针"));
    const KnowledgeRelation *extends = findRelation(relations, RelationType::Extends,
                                                    QStringLiteral("shared_ptr"),
                                                    QStringLiteral("引用计数"));
    const KnowledgeRelation *applies = findRelation(relations, RelationType::AppliesTo,
                                                    QStringLiteral("智能指针"),
                                                    QStringLiteral("内存管理"));
    const KnowledgeRelation *similar = findRelation(relations, RelationType::Similar,
                                                    QStringLiteral("内存管理"),
                                                    QStringLiteral("引用计数"));
    QVERIFY2(isA, "is_a");
    QVERIFY2(impl, "implements");
    QVERIFY2(uses, "uses");
    QVERIFY2(prereq, "prerequisite");
    QVERIFY2(contrast, "contrast");
    QVERIFY2(extends, "extends");
    QVERIFY2(applies, "applies_to");
    QVERIFY2(similar, "related_to/similar");

    for (const KnowledgeRelation &r : relations)
    {
        QCOMPARE(r.subjectId, m_subjectId);
        QCOMPARE(r.sourceType, QStringLiteral("auto"));
        QCOMPARE(r.reviewStatus, RelationReviewStatus::Pending);
        QCOMPARE(r.algorithm, QStringLiteral("e11-relations"));
        QCOMPARE(r.algorithmVersion, DiscoveryRelationInferrer::algorithmVersion());
        QVERIFY(r.confidence >= options.minConfidence);
        QVERIFY(!r.reason.isEmpty());
        QVERIFY(!r.evidence.isEmpty());
        for (const RelationEvidence &ev : r.evidence)
        {
            QVERIFY(!ev.text.isEmpty());
            QVERIFY(!ev.cue.isEmpty());
            QVERIFY(ev.weight > 0.0);
        }
    }
    QVERIFY(isA->evidence.first().text.contains(QStringLiteral("一种")));
    QCOMPARE(isA->evidence.first().resourceId, 11);
    QCOMPARE(isA->evidence.first().segmentId, 3);
    QVERIFY(isA->evidence.first().start >= 0);
    QVERIFY(isA->evidence.first().end > isA->evidence.first().start);
    QVERIFY(prereq->reason.contains(QStringLiteral("前置")));
}

void TestDiscoveryRelations::relationInferrerRequiresCueAndHonorsMinConfidence()
{
    KnowledgeRepository knowledge(*m_db);
    qint64 aId = 0, bId = 0;
    QVERIFY(knowledge.createManual(m_subjectId, QStringLiteral("内存管理"), QString(), QString(),
                                   &aId)
                .isOk());
    QVERIFY(knowledge.createManual(m_subjectId, QStringLiteral("智能指针"), QString(), QString(),
                                   &bId)
                .isOk());
    QList<KnowledgeNode> nodes;
    QVERIFY(knowledge.listNodes(m_subjectId, &nodes).isOk());

    // 仅共现、没有线索词：不生成任何关系（前置关系禁止共现推断）。
    QList<RelationDocument> cooccur;
    RelationDocument doc;
    doc.text = QStringLiteral("内存管理与智能指针经常一起出现。");
    cooccur.append(doc);
    DiscoveryRelationInferrer inferrer(*m_db);
    RelationInferOptions options;
    QList<KnowledgeRelation> relations;
    RelationInferStats stats;
    QVERIFY(inferrer.infer(m_subjectId, nodes, cooccur, options, &relations, &stats).isOk());
    QVERIFY(relations.isEmpty());
    QVERIFY(stats.droppedNoCue >= 1);
    QCOMPARE(stats.examinedPairs, 1);

    // 提高置信度门槛：显式线索关系被过滤并如实计数，不静默。
    QList<RelationDocument> cued;
    RelationDocument doc2;
    doc2.text = QStringLiteral("智能指针是一种内存管理工具。");
    cued.append(doc2);
    RelationInferOptions strict;
    strict.minConfidence = 0.9;
    QList<KnowledgeRelation> strictRelations;
    RelationInferStats strictStats;
    QVERIFY(inferrer.infer(m_subjectId, nodes, cued, strict, &strictRelations, &strictStats).isOk());
    QVERIFY(strictRelations.isEmpty());
    QVERIFY(strictStats.droppedLowConfidence >= 1);

    // 名称包含生成 Contains（容器为 source），带名称包含证据。
    KnowledgeRepository knowledge2(*m_db);
    qint64 containerId = 0, containedId = 0;
    QVERIFY(knowledge2
                .createManual(m_subjectId, QStringLiteral("C++ 内存管理"), QString(), QString(),
                              &containerId)
                .isOk());
    QVERIFY(knowledge2
                .createManual(m_subjectId, QStringLiteral("内存管理"), QString(), QString(),
                              &containedId)
                .isOk());
    QList<KnowledgeNode> nodes2;
    QVERIFY(knowledge2.listNodes(m_subjectId, &nodes2).isOk());
    QList<RelationDocument> emptyDocs;
    QList<KnowledgeRelation> containRelations;
    RelationInferStats containStats;
    QVERIFY(inferrer
                .infer(m_subjectId, nodes2, emptyDocs, options, &containRelations, &containStats)
                .isOk());
    // 无文档时直接返回 empty（不产出名称包含）；补充一条无关文档触发名称包含扫描。
    QList<RelationDocument> unrelated;
    RelationDocument doc3;
    doc3.text = QStringLiteral("无关内容。");
    unrelated.append(doc3);
    QVERIFY(inferrer
                .infer(m_subjectId, nodes2, unrelated, options, &containRelations, &containStats)
                .isOk());
    const KnowledgeRelation *contained = nullptr;
    for (const KnowledgeRelation &r : containRelations)
    {
        if (r.type == RelationType::Contains && r.sourceName == QStringLiteral("C++ 内存管理")
            && r.targetName == QStringLiteral("内存管理"))
            contained = &r;
    }
    QVERIFY(contained);
    QCOMPARE(contained->sourceId, containerId);
    QVariantList unused;
    Q_UNUSED(unused);
}

void TestDiscoveryRelations::relationPersistIsIdempotentAndProtectsConfirmedRelations()
{
    KnowledgeRepository knowledge(*m_db);
    qint64 aId = 0, bId = 0;
    QVERIFY(knowledge.createManual(m_subjectId, QStringLiteral("智能指针"), QString(), QString(),
                                   &aId)
                .isOk());
    QVERIFY(knowledge.createManual(m_subjectId, QStringLiteral("内存管理"), QString(), QString(),
                                   &bId)
                .isOk());
    QList<KnowledgeNode> nodes;
    QVERIFY(knowledge.listNodes(m_subjectId, &nodes).isOk());
    QList<RelationDocument> docs;
    RelationDocument doc;
    doc.resourceId = 0;
    doc.text = QStringLiteral("智能指针是一种内存管理工具。");
    docs.append(doc);

    DiscoveryRelationInferrer inferrer(*m_db);
    QList<KnowledgeRelation> relations;
    RelationInferStats stats;
    RelationRepository::UpsertStat upsert;
    const AppError persistErr =
        inferrer.inferAndPersist(m_subjectId, nodes, docs, RelationInferOptions(), &relations,
                                 &stats, &upsert);
    QVERIFY2(persistErr.isOk(), qPrintable(persistErr.message()));
    QCOMPARE(upsert.inserted, relations.size());
    RelationRepository repo(*m_db);
    QList<KnowledgeRelation> listed;
    QVERIFY(repo.list(m_subjectId, -1, &listed).isOk());
    QCOMPARE(listed.size(), relations.size());
    QCOMPARE(listed.first().reviewStatus, RelationReviewStatus::Pending);
    QCOMPARE(listed.first().sourceType, QStringLiteral("auto"));
    QList<RelationEvidence> evidence;
    QVERIFY(repo.listEvidence(listed.first().id, &evidence).isOk());
    QVERIFY(!evidence.isEmpty());
    QCOMPARE(evidence.first().resourceId, 0);

    // 重跑幂等：pending 自动关系更新而非重复插入。
    RelationRepository::UpsertStat secondUpsert;
    QVERIFY(inferrer
                .inferAndPersist(m_subjectId, nodes, docs, RelationInferOptions(), &relations,
                                 &stats, &secondUpsert)
                .isOk());
    QCOMPARE(secondUpsert.inserted, 0);
    QCOMPARE(secondUpsert.updated, relations.size());
    QList<KnowledgeRelation> afterSecond;
    QVERIFY(repo.list(m_subjectId, -1, &afterSecond).isOk());
    QCOMPARE(afterSecond.size(), listed.size());

    // 用户已确认的关系受保护：重跑不改状态（只计数 protected）。
    const qint64 confirmedId = listed.first().id;
    QVERIFY(repo.setReview(confirmedId, RelationReviewStatus::Confirmed,
                           Database::nowIsoUtc())
                .isOk());
    RelationRepository::UpsertStat thirdUpsert;
    QVERIFY(inferrer
                .inferAndPersist(m_subjectId, nodes, docs, RelationInferOptions(), &relations,
                                 &stats, &thirdUpsert)
                .isOk());
    QVERIFY(thirdUpsert.protectedCount >= 1);
    KnowledgeRelation confirmed;
    QVERIFY(repo.find(confirmedId, &confirmed).isOk());
    QCOMPARE(confirmed.reviewStatus, RelationReviewStatus::Confirmed);

    // 归档主题只读：拒绝落库。
    QSqlQuery raw(m_db->connection());
    QVERIFY(raw.exec(QStringLiteral("UPDATE subjects SET status='archived' WHERE id=%1")
                         .arg(m_subjectId)));
    QList<KnowledgeRelation> denied;
    QCOMPARE(inferrer
                 .inferAndPersist(m_subjectId, nodes, docs, RelationInferOptions(), &denied,
                                  &stats, &upsert)
                 .code(),
             domain::ErrorCode::PermissionDenied);
}

void TestDiscoveryRelations::invalidArgumentsAreRejected()
{
    DiscoveryRelationInferrer inferrer(*m_db);
    RelationInferOptions options;
    QList<KnowledgeRelation> relations;
    RelationInferStats stats;
    QCOMPARE(inferrer.infer(0, {}, {}, options, &relations, &stats).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(inferrer.infer(m_subjectId, {}, {}, options, nullptr, &stats).code(),
             domain::ErrorCode::InvalidArgument);
    RelationInferOptions bad;
    bad.minConfidence = 0.0;
    QCOMPARE(inferrer.infer(m_subjectId, {}, {}, bad, &relations, &stats).code(),
             domain::ErrorCode::InvalidArgument);

    // 空文档/空节点为 ok 空结果。
    RelationInferStats emptyStats;
    QVERIFY(inferrer.infer(m_subjectId, {}, {}, options, &relations, &emptyStats).isOk());
    QVERIFY(relations.isEmpty());

    KnowledgeTreeBuilder builder(*m_db);
    TreeBuildStats treeStats;
    QCOMPARE(builder.build(0, 1, TreeBuildOptions(), &treeStats).code(),
             domain::ErrorCode::InvalidArgument);
    const qint64 taskId = seedTask(m_subjectId, QStringLiteral("C++"));
    QCOMPARE(builder.build(m_subjectId, 999999, TreeBuildOptions(), &treeStats).code(),
             domain::ErrorCode::NotFound);
    QCOMPARE(builder.build(m_subjectId + 999, taskId, TreeBuildOptions(), &treeStats).code(),
             domain::ErrorCode::NotFound);
}

QTEST_GUILESS_MAIN(TestDiscoveryRelations)
#include "test_discovery_relations.moc"
