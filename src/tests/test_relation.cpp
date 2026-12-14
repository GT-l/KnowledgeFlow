#include <QtTest/QtTest>

#include <QHash>
#include <QSet>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <algorithm>
#include <memory>

#include "Application/KnowledgeService.h"
#include "Application/RelationService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Domain/Knowledge.h"
#include "Domain/Relation.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/RelationRepository.h"

using namespace kf;

/**
 * @brief B03：知识关系抽取（前置/后续/包含/相似/对比/应用）与人工审核。
 *
 * 最关键的纪律：**仅共现不构成依赖**。本套件用「共现无线索」的反例，
 * 断言不产生任何前置/后续关系。
 */
class TestRelation : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void containsComesFromNameSubset();
    // ---- 反例：共现不等于依赖 ----
    void cooccurrenceAloneIsNotDependency();
    // ---- 六类关系的正例 ----
    void prerequisiteNeedsExplicitCue();
    void followUpNeedsExplicitCue();
    void contrastFromCue();
    void appliesToFromCue();
    void similarNeedsThresholdAndSharedSegment();
    // ---- 证据完整性 ----
    void everyAutomaticRelationCarriesEvidence();
    // ---- 人工审核保护 ----
    void confirmedRelationIsProtected();
    void rejectedRelationIsNotSuggestedAgain();
    // ---- 隔离与限额 ----
    void crossSubjectNodesProduceNoRelations();
    void maxPerSourceIsRespected();
    void missingRelationReturnsNotFound();

private:
    qint64 newSubject(const QString &name);
    qint64 addNode(qint64 subjectId, const QString &name);
    qint64 addResource(qint64 subjectId, const QString &title);
    qint64 addSegment(qint64 resourceId, int index, const QString &text);
    QList<domain::KnowledgeRelation> relationsOfType(
        const QList<domain::KnowledgeRelation> &items, domain::RelationType type);

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::SubjectService> m_subjects;
    std::unique_ptr<application::RelationService> m_service;
    std::unique_ptr<infra::KnowledgeRepository> m_knowledge;
    std::unique_ptr<infra::RelationRepository> m_relations;
    int m_seq = 0;
};

void TestRelation::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>();
    QVERIFY2(m_db->open(m_dir.path() + QStringLiteral("/relation-test.db")).isOk(),
             "test database must open");
    QCOMPARE(m_db->schemaVersion(), 10); // v7 分类建议 + v8 关系证据
    m_subjects = std::make_unique<application::SubjectService>(*m_db);
    m_service = std::make_unique<application::RelationService>(*m_db);
    m_knowledge = std::make_unique<infra::KnowledgeRepository>(*m_db);
    m_relations = std::make_unique<infra::RelationRepository>(*m_db);
}

qint64 TestRelation::newSubject(const QString &name)
{
    qint64 id = 0;
    if (!m_subjects->create(name, QString(), QString(), &id).isOk())
        return 0;
    return id;
}

qint64 TestRelation::addNode(qint64 subjectId, const QString &name)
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

qint64 TestRelation::addResource(qint64 subjectId, const QString &title)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO resources (subject_id,title,url,fetched_at,status,created_at,updated_at) "
        "VALUES (?,?,?,?,'cleaned',?,?)"));
    q.addBindValue(subjectId);
    q.addBindValue(title);
    q.addBindValue(QStringLiteral("https://example.test/rel/%1").arg(++m_seq));
    const QString now = QStringLiteral("2026-12-14T00:00:00.000Z");
    q.addBindValue(now);
    q.addBindValue(now);
    q.addBindValue(now);
    if (!q.exec())
        return 0;
    return q.lastInsertId().toLongLong();
}

qint64 TestRelation::addSegment(qint64 resourceId, int index, const QString &text)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO resource_segments (resource_id,segment_index,heading,content,"
        "start_offset,end_offset) VALUES (?,?,?,?,0,?)"));
    q.addBindValue(resourceId);
    q.addBindValue(index);
    q.addBindValue(QStringLiteral("段落 %1").arg(index));
    q.addBindValue(text);
    q.addBindValue(text.size());
    if (!q.exec())
        return 0;
    return q.lastInsertId().toLongLong();
}

QList<domain::KnowledgeRelation> TestRelation::relationsOfType(
    const QList<domain::KnowledgeRelation> &items, domain::RelationType type)
{
    QList<domain::KnowledgeRelation> out;
    for (const domain::KnowledgeRelation &item : items)
    {
        if (item.type == type)
            out.append(item);
    }
    return out;
}

void TestRelation::containsComesFromNameSubset()
{
    const qint64 subjectId = newSubject(QStringLiteral("关系-包含"));
    QVERIFY(subjectId > 0);
    const qint64 outer = addNode(subjectId, QStringLiteral("数据库索引原理"));
    const qint64 inner = addNode(subjectId, QStringLiteral("数据库索引"));
    QVERIFY(outer > 0 && inner > 0);

    domain::RelationResult result;
    QVERIFY(m_service->detect(subjectId, domain::RelationOptions(), &result).isOk());

    const auto contains = relationsOfType(result.relations, domain::RelationType::Contains);
    QCOMPARE(contains.size(), 1);
    QCOMPARE(contains.first().sourceId, outer);
    QCOMPARE(contains.first().targetId, inner);
    QCOMPARE(contains.first().sourceType, QStringLiteral("rule"));
    QVERIFY2(contains.first().reason.contains(QStringLiteral("名称包含")),
             qPrintable(contains.first().reason));
}

void TestRelation::cooccurrenceAloneIsNotDependency()
{
    // B03 核心反例：同一句话里出现两个知识点，但没有任何「基础/前提/后续」线索。
    // 旧式实现会按共现强度生成依赖——本批明确禁止。
    const qint64 subjectId = newSubject(QStringLiteral("关系-仅共现"));
    QVERIFY(subjectId > 0);
    QVERIFY(addNode(subjectId, QStringLiteral("索引")) > 0);
    QVERIFY(addNode(subjectId, QStringLiteral("查询优化")) > 0);

    const qint64 resourceId = addResource(subjectId, QStringLiteral("共现样本"));
    QVERIFY(resourceId > 0);
    QVERIFY(addSegment(resourceId, 0,
                       QStringLiteral("索引 和 查询优化 都是数据库性能的重要话题。")) > 0);

    domain::RelationResult result;
    QVERIFY(m_service->detect(subjectId, domain::RelationOptions(), &result).isOk());

    QCOMPARE(relationsOfType(result.relations, domain::RelationType::Prerequisite).size(), 0);
    QCOMPARE(relationsOfType(result.relations, domain::RelationType::FollowUp).size(), 0);
    QVERIFY2(result.droppedNoDependencyCue >= 1,
             "只有共现时必须计入 droppedNoDependencyCue，不能静默丢弃");
    QVERIFY2(result.notes.join(QLatin1Char(';')).contains(QStringLiteral("仅共现不构成依赖")),
             qPrintable(result.notes.join(QLatin1Char(';'))));
}

void TestRelation::prerequisiteNeedsExplicitCue()
{
    const qint64 subjectId = newSubject(QStringLiteral("关系-前置"));
    QVERIFY(subjectId > 0);
    const qint64 index = addNode(subjectId, QStringLiteral("索引"));
    const qint64 optimizer = addNode(subjectId, QStringLiteral("查询优化"));
    QVERIFY(index > 0 && optimizer > 0);

    const qint64 resourceId = addResource(subjectId, QStringLiteral("前置线索样本"));
    QVERIFY(resourceId > 0);
    QVERIFY(addSegment(resourceId, 0,
                       QStringLiteral("索引 是 查询优化 的基础，必须先掌握索引结构。")) > 0);

    domain::RelationResult result;
    QVERIFY(m_service->detect(subjectId, domain::RelationOptions(), &result).isOk());

    const auto prerequisites =
        relationsOfType(result.relations, domain::RelationType::Prerequisite);
    QCOMPARE(prerequisites.size(), 1);
    QCOMPARE(prerequisites.first().sourceId, index);
    QCOMPARE(prerequisites.first().targetId, optimizer);
    QVERIFY(prerequisites.first().confidence >= 0.45);
    QVERIFY2(prerequisites.first().reason.contains(QStringLiteral("基础")),
             qPrintable(prerequisites.first().reason));

    QList<domain::RelationEvidence> evidence;
    QVERIFY(m_service->listEvidence(prerequisites.first().id, &evidence).isOk());
    QVERIFY(!evidence.isEmpty());
    QCOMPARE(evidence.first().cue, QStringLiteral("基础"));
    QVERIFY(evidence.first().resourceId > 0);
    QVERIFY(evidence.first().segmentId > 0);
    QVERIFY(evidence.first().start >= 0);
    QVERIFY(!evidence.first().text.isEmpty());
}

void TestRelation::followUpNeedsExplicitCue()
{
    const qint64 subjectId = newSubject(QStringLiteral("关系-后续"));
    QVERIFY(subjectId > 0);
    const qint64 index = addNode(subjectId, QStringLiteral("索引"));
    const qint64 optimizer = addNode(subjectId, QStringLiteral("查询优化"));
    QVERIFY(index > 0 && optimizer > 0);

    const qint64 resourceId = addResource(subjectId, QStringLiteral("后续线索样本"));
    QVERIFY(resourceId > 0);
    QVERIFY(addSegment(resourceId, 0,
                       QStringLiteral("索引 之后 的 后续 是 查询优化。")) > 0);

    domain::RelationResult result;
    QVERIFY(m_service->detect(subjectId, domain::RelationOptions(), &result).isOk());

    const auto followUps = relationsOfType(result.relations, domain::RelationType::FollowUp);
    QCOMPARE(followUps.size(), 1);
    // 「查询优化是索引的后续」：source = 后续者（查询优化），target = 前者（索引）。
    QCOMPARE(followUps.first().sourceId, optimizer);
    QCOMPARE(followUps.first().targetId, index);
    QVERIFY2(followUps.first().reason.contains(QStringLiteral("后续")),
             qPrintable(followUps.first().reason));
    // 同一对不得并存两个方向的依赖边。
    QCOMPARE(relationsOfType(result.relations, domain::RelationType::Prerequisite).size(), 0);
}

void TestRelation::contrastFromCue()
{
    const qint64 subjectId = newSubject(QStringLiteral("关系-对比"));
    QVERIFY(subjectId > 0);
    const qint64 index = addNode(subjectId, QStringLiteral("索引"));
    const qint64 scan = addNode(subjectId, QStringLiteral("全表扫描"));
    QVERIFY(index > 0 && scan > 0);

    const qint64 resourceId = addResource(subjectId, QStringLiteral("对比样本"));
    QVERIFY(resourceId > 0);
    QVERIFY(addSegment(resourceId, 0,
                       QStringLiteral("索引 相比 全表扫描 更快，但占用更多空间。")) > 0);

    domain::RelationResult result;
    QVERIFY(m_service->detect(subjectId, domain::RelationOptions(), &result).isOk());

    const auto contrast = relationsOfType(result.relations, domain::RelationType::Contrast);
    QCOMPARE(contrast.size(), 1);
    // 对称关系定向到 (min,max)，不因提及顺序变化。
    QCOMPARE(contrast.first().sourceId, std::min(index, scan));
    QCOMPARE(contrast.first().targetId, std::max(index, scan));
    QVERIFY2(contrast.first().reason.contains(QStringLiteral("相比")),
             qPrintable(contrast.first().reason));
}

void TestRelation::appliesToFromCue()
{
    const qint64 subjectId = newSubject(QStringLiteral("关系-应用"));
    QVERIFY(subjectId > 0);
    const qint64 tree = addNode(subjectId, QStringLiteral("B+树"));
    const qint64 index = addNode(subjectId, QStringLiteral("数据库索引"));
    QVERIFY(tree > 0 && index > 0);

    const qint64 resourceId = addResource(subjectId, QStringLiteral("应用样本"));
    QVERIFY(resourceId > 0);
    QVERIFY(addSegment(resourceId, 0,
                       QStringLiteral("B+树 应用于 数据库索引，可以加速等值查询。")) > 0);

    domain::RelationResult result;
    QVERIFY(m_service->detect(subjectId, domain::RelationOptions(), &result).isOk());

    const auto applies = relationsOfType(result.relations, domain::RelationType::AppliesTo);
    QCOMPARE(applies.size(), 1);
    QCOMPARE(applies.first().sourceId, tree);
    QCOMPARE(applies.first().targetId, index);
    QVERIFY(applies.first().confidence >= 0.45);
}

void TestRelation::similarNeedsThresholdAndSharedSegment()
{
    const qint64 subjectId = newSubject(QStringLiteral("关系-相似"));
    QVERIFY(subjectId > 0);
    const qint64 left = addNode(subjectId, QStringLiteral("关系型数据库"));
    const qint64 right = addNode(subjectId, QStringLiteral("关系数据库"));
    QVERIFY(left > 0 && right > 0);

    // 无片段 → 不产生 similar（本批要求「有证据」；名称相似但从未共同出现不建关系）。
    domain::RelationResult withoutSegment;
    QVERIFY(m_service->detect(subjectId, domain::RelationOptions(), &withoutSegment).isOk());
    QCOMPARE(relationsOfType(withoutSegment.relations, domain::RelationType::Similar).size(), 0);

    const qint64 resourceId = addResource(subjectId, QStringLiteral("相似样本"));
    QVERIFY(resourceId > 0);
    QVERIFY(addSegment(resourceId, 0,
                       QStringLiteral("关系型数据库 与 关系数据库 都属于数据库范畴。")) > 0);

    domain::RelationResult result;
    QVERIFY(m_service->detect(subjectId, domain::RelationOptions(), &result).isOk());
    const auto similar = relationsOfType(result.relations, domain::RelationType::Similar);
    QCOMPARE(similar.size(), 1);
    QCOMPARE(similar.first().sourceId, std::min(left, right));
    QCOMPARE(similar.first().targetId, std::max(left, right));
    QVERIFY2(similar.first().reason.contains(QStringLiteral("名称相似度")),
             qPrintable(similar.first().reason));
}

void TestRelation::everyAutomaticRelationCarriesEvidence()
{
    const qint64 subjectId = newSubject(QStringLiteral("关系-证据完整"));
    QVERIFY(subjectId > 0);
    const qint64 index = addNode(subjectId, QStringLiteral("索引"));
    const qint64 optimizer = addNode(subjectId, QStringLiteral("查询优化"));
    const qint64 scan = addNode(subjectId, QStringLiteral("全表扫描"));
    QVERIFY(index > 0 && optimizer > 0 && scan > 0);

    const qint64 resourceId = addResource(subjectId, QStringLiteral("综合样本"));
    QVERIFY(resourceId > 0);
    QVERIFY(addSegment(resourceId, 0,
                       QStringLiteral("索引 是 查询优化 的基础。")) > 0);
    QVERIFY(addSegment(resourceId, 1,
                       QStringLiteral("索引 相比 全表扫描 更快。")) > 0);

    domain::RelationResult result;
    QVERIFY(m_service->detect(subjectId, domain::RelationOptions(), &result).isOk());
    QVERIFY(result.relations.size() >= 2);

    for (const domain::KnowledgeRelation &relation : result.relations)
    {
        QVERIFY2(relation.confidence >= 0.0 && relation.confidence <= 1.0,
                 qPrintable(QStringLiteral("confidence=%1").arg(relation.confidence)));
        QCOMPARE(relation.algorithm, QStringLiteral("b03-relation"));
        QCOMPARE(relation.algorithmVersion, QStringLiteral("b03-relation-v1"));
        QVERIFY(!relation.reason.isEmpty());
        QCOMPARE(relation.reviewStatus, domain::RelationReviewStatus::Pending);

        QList<domain::RelationEvidence> evidence;
        QVERIFY(m_service->listEvidence(relation.id, &evidence).isOk());
        QVERIFY2(!evidence.isEmpty(),
                 qPrintable(QStringLiteral("relation %1 has no evidence").arg(relation.id)));
        for (const domain::RelationEvidence &item : evidence)
        {
            QVERIFY(!item.cue.isEmpty());
            if (relation.type != domain::RelationType::Contains)
            {
                QVERIFY2(item.resourceId > 0, "除名称包含外，证据必须指向真实资料");
                QVERIFY2(item.segmentId > 0, "除名称包含外，证据必须指向真实片段");
                QVERIFY(item.start >= 0);
                QVERIFY(item.end >= item.start);
            }
        }
    }
}

void TestRelation::confirmedRelationIsProtected()
{
    const qint64 subjectId = newSubject(QStringLiteral("关系-确认保护"));
    QVERIFY(subjectId > 0);
    QVERIFY(addNode(subjectId, QStringLiteral("索引")) > 0);
    QVERIFY(addNode(subjectId, QStringLiteral("查询优化")) > 0);
    const qint64 resourceId = addResource(subjectId, QStringLiteral("确认样本"));
    QVERIFY(resourceId > 0);
    QVERIFY(addSegment(resourceId, 0,
                       QStringLiteral("索引 是 查询优化 的基础。")) > 0);

    domain::RelationResult result;
    QVERIFY(m_service->detect(subjectId, domain::RelationOptions(), &result).isOk());
    QVERIFY(!result.relations.isEmpty());

    const qint64 relationId = result.relations.first().id;
    const double originalConfidence = result.relations.first().confidence;
    QVERIFY(m_service->accept(relationId).isOk());

    domain::KnowledgeRelation stored;
    QVERIFY(m_relations->find(relationId, &stored).isOk());
    QCOMPARE(stored.reviewStatus, domain::RelationReviewStatus::Confirmed);

    domain::RelationResult again;
    QVERIFY(m_service->detect(subjectId, domain::RelationOptions(), &again).isOk());
    QVERIFY(m_relations->find(relationId, &stored).isOk());
    QCOMPARE(stored.reviewStatus, domain::RelationReviewStatus::Confirmed);
    QCOMPARE(stored.confidence, originalConfidence);
    // pending 列表不再包含已确认的关系
    for (const domain::KnowledgeRelation &item : again.relations)
        QVERIFY(item.id != relationId);
    QVERIFY2(again.notes.join(QLatin1Char(';')).contains(QStringLiteral("未改写")),
             qPrintable(again.notes.join(QLatin1Char(';'))));
}

void TestRelation::rejectedRelationIsNotSuggestedAgain()
{
    const qint64 subjectId = newSubject(QStringLiteral("关系-排除保护"));
    QVERIFY(subjectId > 0);
    QVERIFY(addNode(subjectId, QStringLiteral("索引")) > 0);
    QVERIFY(addNode(subjectId, QStringLiteral("查询优化")) > 0);
    const qint64 resourceId = addResource(subjectId, QStringLiteral("排除样本"));
    QVERIFY(resourceId > 0);
    QVERIFY(addSegment(resourceId, 0,
                       QStringLiteral("索引 是 查询优化 的基础。")) > 0);

    domain::RelationResult result;
    QVERIFY(m_service->detect(subjectId, domain::RelationOptions(), &result).isOk());
    QVERIFY(!result.relations.isEmpty());
    const qint64 relationId = result.relations.first().id;
    QVERIFY(m_service->reject(relationId).isOk());

    domain::RelationResult again;
    QVERIFY(m_service->detect(subjectId, domain::RelationOptions(), &again).isOk());
    for (const domain::KnowledgeRelation &item : again.relations)
        QVERIFY(item.id != relationId);

    domain::KnowledgeRelation stored;
    QVERIFY(m_relations->find(relationId, &stored).isOk());
    QCOMPARE(stored.reviewStatus, domain::RelationReviewStatus::Rejected);

    // 已排除不能再确认
    QCOMPARE(m_service->accept(relationId).code(), domain::ErrorCode::InvalidArgument);
}

void TestRelation::crossSubjectNodesProduceNoRelations()
{
    const qint64 subjectA = newSubject(QStringLiteral("关系-主题A"));
    const qint64 subjectB = newSubject(QStringLiteral("关系-主题B"));
    QVERIFY(subjectA > 0 && subjectB > 0);
    QVERIFY(addNode(subjectA, QStringLiteral("索引")) > 0);
    QVERIFY(addNode(subjectB, QStringLiteral("查询优化")) > 0);

    const qint64 resourceId = addResource(subjectA, QStringLiteral("跨主题样本"));
    QVERIFY(resourceId > 0);
    QVERIFY(addSegment(resourceId, 0,
                       QStringLiteral("索引 是 查询优化 的基础。")) > 0);

    domain::RelationResult resultA;
    QVERIFY(m_service->detect(subjectA, domain::RelationOptions(), &resultA).isOk());
    QVERIFY2(resultA.relations.isEmpty(),
             "另一主题的知识点不参与本主题的关系抽取");

    domain::RelationResult resultB;
    QVERIFY(m_service->detect(subjectB, domain::RelationOptions(), &resultB).isOk());
    QVERIFY2(resultB.relations.isEmpty(), "主题 B 没有片段证据，不应产生关系");
}

void TestRelation::maxPerSourceIsRespected()
{
    const qint64 subjectId = newSubject(QStringLiteral("关系-限额"));
    QVERIFY(subjectId > 0);
    QVERIFY(addNode(subjectId, QStringLiteral("索引")) > 0);
    QString text = QStringLiteral("索引 是 ");
    for (int i = 0; i < 10; ++i)
    {
        const QString name = QStringLiteral("主题%1").arg(i + 1);
        QVERIFY(addNode(subjectId, name) > 0);
        if (i > 0)
            text += QStringLiteral("，索引 是 ");
        text += name + QStringLiteral(" 的基础");
    }
    text += QStringLiteral("。");

    const qint64 resourceId = addResource(subjectId, QStringLiteral("限额样本"));
    QVERIFY(resourceId > 0);
    QVERIFY(addSegment(resourceId, 0, text) > 0);

    domain::RelationOptions options;
    options.maxPerSource = 3;
    domain::RelationResult result;
    QVERIFY(m_service->detect(subjectId, options, &result).isOk());

    QHash<qint64, int> perSource;
    for (const domain::KnowledgeRelation &item : result.relations)
        perSource[item.sourceId] += 1;
    for (auto it = perSource.cbegin(); it != perSource.cend(); ++it)
    {
        QVERIFY2(it.value() <= options.maxPerSource,
                 qPrintable(QStringLiteral("source %1 has %2 relations")
                                .arg(it.key())
                                .arg(it.value())));
    }
}

void TestRelation::missingRelationReturnsNotFound()
{
    QCOMPARE(m_service->accept(999999).code(), domain::ErrorCode::NotFound);
    QCOMPARE(m_service->reject(999999).code(), domain::ErrorCode::NotFound);
}

QTEST_MAIN(TestRelation)
#include "test_relation.moc"
