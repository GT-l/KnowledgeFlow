#include <QtTest/QtTest>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>

#include <cmath>
#include <memory>

#include "Application/CoverageService.h"
#include "Domain/Coverage.h"
#include "Domain/Discovery.h"
#include "Domain/Knowledge.h"
#include "Domain/Relation.h"
#include "Infrastructure/CoverageRepository.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/DiscoveryRepository.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/RelationRepository.h"
#include "Infrastructure/SubjectRepository.h"
#include "TestSupport.h"

using namespace kf;
using namespace kf::domain;
using namespace kf::infra;
using namespace kf::application;

namespace
{

bool approx(double a, double b, double eps = 0.002)
{
    return std::fabs(a - b) <= eps;
}

const CoverageDimensionScore *findDimension(const CoverageAssessment &a, CoverageDimension dim)
{
    for (const CoverageDimensionScore &s : a.dimensions)
    {
        if (s.dimension == dim)
            return &s;
    }
    return nullptr;
}

const CoverageGap *findGap(const QList<CoverageGap> &gaps, const QString &type,
                           const QString &dimension = QString(), qint64 nodeId = -1)
{
    for (const CoverageGap &g : gaps)
    {
        if (g.type != type)
            continue;
        if (!dimension.isEmpty() && g.dimension != dimension)
            continue;
        if (nodeId >= 0 && g.nodeId != nodeId)
            continue;
        return &g;
    }
    return nullptr;
}

} // namespace

class TestDiscoveryCoverage : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void schemaV22CreatesCoverageTableAndRepositoryRoundTrip();
    void emptySubjectScoresZeroAndDisclaimerAvoidsOverclaim();
    void assessComputesDimensionScoresAndHonorsWeights();
    void missingEvidenceDoesNotInflateOverallScore();
    void gapsDetectEmptyContentMissingPrerequisiteAndSingleSource();
    void lowThresholdProducesDimensionLowGaps();
    void expansionTaskCreatesPendingNodesAndProtectsArchivedSubject();
    void assessAndSavePersistsJsonLinkTaskAndValidatesArguments();

private:
    QString dbPath() const { return m_dir->path() + QStringLiteral("/coverage.db"); }
    qint64 seedSubject(const QString &name);
    qint64 seedNode(const QString &name, const QString &description, const QString &content,
                    int difficulty, int minutes, int importance, qint64 parentId = 0);
    qint64 seedResource(const QString &title, const QString &url);
    void addEvidence(qint64 knowledgeId, qint64 resourceId, const QString &text);
    void addPrerequisite(qint64 subjectId, qint64 sourceId, qint64 targetId);
    void archiveSubject(qint64 subjectId);

    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<Database> m_db;
    qint64 m_subjectId = 0;
};

void TestDiscoveryCoverage::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    QVERIFY(m_dir->isValid());
    m_db = std::make_unique<Database>(QStringLiteral("kf-coverage-test"));
    QVERIFY2(m_db->open(dbPath()).isOk(), "open coverage db");
    m_subjectId = seedSubject(QStringLiteral("C++ 学习"));
    QVERIFY(m_subjectId > 0);
}

void TestDiscoveryCoverage::cleanup()
{
    if (m_db)
        m_db->close();
    m_db.reset();
    m_dir.reset();
}

qint64 TestDiscoveryCoverage::seedSubject(const QString &name)
{
    return testsupport::insertSubjectRaw(m_db->connection(), name);
}

qint64 TestDiscoveryCoverage::seedNode(const QString &name, const QString &description,
                                       const QString &content, int difficulty, int minutes,
                                       int importance, qint64 parentId)
{
    KnowledgeDraft draft;
    draft.subjectId = m_subjectId;
    draft.name = name;
    draft.description = description;
    draft.content = content;
    draft.difficulty = difficulty;
    draft.estimatedMinutes = minutes;
    draft.importance = importance;
    draft.parentId = parentId;
    qint64 id = 0;
    const AppError err = KnowledgeRepository(*m_db).createManual(draft, &id);
    if (!err.isOk())
        return 0;
    return id;
}

qint64 TestDiscoveryCoverage::seedResource(const QString &title, const QString &url)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO resources(subject_id,title,url,source_name,author,fetched_at,content,"
        "content_hash,language,status,created_at,updated_at) "
        "VALUES (:s,:t,:u,'fixture','',:ts,'','','zh','raw',:ts,:ts)"));
    const QString ts = Database::nowIsoUtc();
    q.bindValue(QStringLiteral(":s"), m_subjectId);
    q.bindValue(QStringLiteral(":t"), title);
    q.bindValue(QStringLiteral(":u"), url);
    q.bindValue(QStringLiteral(":ts"), ts);
    if (!q.exec())
        return 0;
    return q.lastInsertId().toLongLong();
}

void TestDiscoveryCoverage::addEvidence(qint64 knowledgeId, qint64 resourceId,
                                        const QString &text)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO knowledge_sources(knowledge_id,resource_id,segment_id,evidence_text) "
        "VALUES (:k,:r,NULL,:t)"));
    q.bindValue(QStringLiteral(":k"), knowledgeId);
    q.bindValue(QStringLiteral(":r"), resourceId);
    q.bindValue(QStringLiteral(":t"), text);
    QVERIFY2(q.exec(), qPrintable(q.lastError().text()));
}

void TestDiscoveryCoverage::addPrerequisite(qint64 subjectId, qint64 sourceId, qint64 targetId)
{
    KnowledgeRelation rel;
    rel.subjectId = subjectId;
    rel.sourceId = sourceId;
    rel.targetId = targetId;
    rel.type = RelationType::Prerequisite;
    rel.confidence = 0.8;
    rel.reason = QStringLiteral("fixture prerequisite");
    rel.algorithm = QStringLiteral("fixture");
    rel.algorithmVersion = QStringLiteral("v1");
    rel.sourceType = QStringLiteral("rule");
    rel.reviewStatus = RelationReviewStatus::Pending;
    RelationRepository::UpsertStat stat;
    QVERIFY2(RelationRepository(*m_db)
                 .upsert(subjectId, QList<KnowledgeRelation>{rel}, &stat)
                 .isOk(),
             "upsert prerequisite");
    QCOMPARE(stat.inserted, 1);
}

void TestDiscoveryCoverage::archiveSubject(qint64 subjectId)
{
    QSqlQuery q(m_db->connection());
    QVERIFY2(q.exec(QStringLiteral("UPDATE subjects SET status='archived' WHERE id=%1")
                        .arg(subjectId)),
             qPrintable(q.lastError().text()));
}

void TestDiscoveryCoverage::schemaV22CreatesCoverageTableAndRepositoryRoundTrip()
{
    QCOMPARE(m_db->schemaVersion(), 26);
    QCOMPARE(Database::latestSchemaVersion(), 26);

    QSqlQuery q(m_db->connection());
    QVERIFY(q.exec(QStringLiteral(
        "SELECT name FROM sqlite_master WHERE type='table' AND name='coverage_assessments'")));
    QVERIFY(q.next());
    for (const char *index : {"idx_cov_subject", "idx_cov_task"})
    {
        QVERIFY(q.exec(QStringLiteral(
            "SELECT name FROM sqlite_master WHERE type='index' AND name='%1'")
                           .arg(QString::fromLatin1(index))));
        QVERIFY2(q.next(), index);
    }

    CoverageRepository repo(*m_db);
    CoverageAssessmentRecord rec;
    rec.subjectId = m_subjectId;
    rec.taskId = 0;
    rec.topic = QStringLiteral("C++");
    rec.overallScore = 42.5;
    rec.weightsJson = QStringLiteral("{}");
    rec.scoresJson = QStringLiteral("{}");
    rec.gapsJson = QStringLiteral("[]");
    rec.algorithm = QStringLiteral("e11-coverage");
    rec.algorithmVersion = QStringLiteral("e11-coverage-v1");
    qint64 id = 0;
    QVERIFY(repo.save(rec, &id).isOk());
    QVERIFY(id > 0);

    CoverageAssessmentRecord loaded;
    QVERIFY(repo.find(id, &loaded).isOk());
    QCOMPARE(loaded.id, id);
    QCOMPARE(loaded.subjectId, m_subjectId);
    QCOMPARE(loaded.taskId, 0);
    QCOMPARE(loaded.topic, QStringLiteral("C++"));
    QVERIFY(approx(loaded.overallScore, 42.5));
    QCOMPARE(loaded.algorithm, QStringLiteral("e11-coverage"));
    QVERIFY(!loaded.createdAt.isEmpty());

    QList<CoverageAssessmentRecord> rows;
    QVERIFY(repo.listBySubject(m_subjectId, 10, &rows).isOk());
    QCOMPARE(rows.size(), 1);
    QCOMPARE(rows.first().id, id);

    // 校验与 NotFound。
    QCOMPARE(repo.save(CoverageAssessmentRecord(), nullptr).code(), ErrorCode::InvalidArgument);
    CoverageAssessmentRecord bad;
    bad.subjectId = m_subjectId;
    bad.topic = QStringLiteral("  ");
    qint64 badId = 0;
    QCOMPARE(repo.save(bad, &badId).code(), ErrorCode::InvalidArgument);
    QCOMPARE(badId, 0);
    QCOMPARE(repo.find(999999, &loaded).code(), ErrorCode::NotFound);
    QCOMPARE(repo.find(0, &loaded).code(), ErrorCode::InvalidArgument);
    QCOMPARE(repo.listBySubject(0, 10, &rows).code(), ErrorCode::InvalidArgument);
    QCOMPARE(repo.remove(999999).code(), ErrorCode::NotFound);

    QVERIFY(repo.remove(id).isOk());
    QCOMPARE(repo.find(id, &loaded).code(), ErrorCode::NotFound);
}

void TestDiscoveryCoverage::emptySubjectScoresZeroAndDisclaimerAvoidsOverclaim()
{
    CoverageService service(*m_db);
    CoverageRequest req;
    req.subjectId = m_subjectId;
    CoverageAssessment assessment;
    QVERIFY(service.assess(req, &assessment).isOk());
    QCOMPARE(assessment.topic, QStringLiteral("C++ 学习"));
    QCOMPARE(assessment.dimensions.size(), 9);
    QVERIFY(approx(assessment.overallScore, 0.0));
    for (const CoverageDimensionScore &s : assessment.dimensions)
    {
        QVERIFY(approx(s.score, 0.0));
        QVERIFY(!s.detail.isEmpty());
        QVERIFY(approx(s.weight, 1.0));
    }
    // 有节点之前的空主题：9 个维度零覆盖缺口；无节点级/来源缺口。
    QCOMPARE(assessment.gaps.size(), 9);
    for (const CoverageGap &g : assessment.gaps)
        QCOMPARE(g.type, QStringLiteral("dimension_zero"));
    QCOMPARE(assessment.algorithm, QStringLiteral("e11-coverage"));
    QCOMPARE(assessment.algorithmVersion, QStringLiteral("e11-coverage-v1"));

    const QString disclaimer = CoverageService::disclaimer();
    QVERIFY(disclaimer.contains(QStringLiteral("估计覆盖度")));
    QVERIFY(!disclaimer.contains(QStringLiteral("完整覆盖")));
    QVERIFY(!disclaimer.contains(QStringLiteral("全网")));
    QVERIFY(!disclaimer.contains(QStringLiteral("穷尽")));
}

void TestDiscoveryCoverage::assessComputesDimensionScoresAndHonorsWeights()
{
    const QString longText = QStringLiteral("这是一段足够长的详细正文内容用于覆盖度评估测试。");
    QVERIFY(longText.size() >= 20);
    const qint64 n1 = seedNode(QStringLiteral("C++ 基础"), QStringLiteral("基础语法"),
                               longText, 1, 30, 3);
    const qint64 n2 = seedNode(QStringLiteral("内存管理"), QStringLiteral("内存模型"),
                               longText, 2, 60, 2, n1);
    const qint64 n3 = seedNode(QStringLiteral("智能指针"), QStringLiteral("RAII"),
                               longText, 4, 60, 2, n2);
    const qint64 n4 = seedNode(QStringLiteral("模板元编程"), QString(), QString(), 5, 90, 1, n3);
    const qint64 n5 = seedNode(QStringLiteral("并发编程"), QStringLiteral("线程"),
                               longText, 4, 60, 2, n3);
    QVERIFY(n1 > 0 && n2 > 0 && n3 > 0 && n4 > 0 && n5 > 0);

    const qint64 r1 = seedResource(QStringLiteral("来源一"), QStringLiteral("http://a.test/1"));
    const qint64 r2 = seedResource(QStringLiteral("来源二"), QStringLiteral("http://b.test/2"));
    QVERIFY(r1 > 0 && r2 > 0);
    addEvidence(n1, r1, QStringLiteral("证据一"));
    addEvidence(n2, r2, QStringLiteral("证据二"));
    addPrerequisite(m_subjectId, n1, n2);

    CoverageService service(*m_db);
    CoverageRequest req;
    req.subjectId = m_subjectId;
    CoverageAssessment a;
    QVERIFY(service.assess(req, &a).isOk());

    const CoverageDimensionScore *d = findDimension(a, CoverageDimension::Domain);
    QVERIFY(d && approx(d->score, 5.0 / 8.0));
    d = findDimension(a, CoverageDimension::Foundation);
    QVERIFY(d && approx(d->score, 2.0 / 3.0));
    d = findDimension(a, CoverageDimension::Advanced);
    QVERIFY(d && approx(d->score, 1.0));
    d = findDimension(a, CoverageDimension::Core);
    QVERIFY(d && approx(d->score, 1.0 / 2.0));
    d = findDimension(a, CoverageDimension::Practice);
    QVERIFY(d && approx(d->score, 4.0 / 5.0));
    d = findDimension(a, CoverageDimension::Source);
    QVERIFY(d && approx(d->score, 2.0 / 3.0));
    d = findDimension(a, CoverageDimension::Evidence);
    QVERIFY(d && approx(d->score, 2.0 / 5.0));
    d = findDimension(a, CoverageDimension::Hierarchy);
    QVERIFY(d && approx(d->score, 4.0 / 5.0));
    d = findDimension(a, CoverageDimension::Prerequisite);
    QVERIFY(d && approx(d->score, 2.0 / 5.0));
    double expected = 0.0;
    for (const CoverageDimensionScore &s : a.dimensions)
    {
        expected += s.weight * s.score;
        QVERIFY(!s.detail.isEmpty());
    }
    expected /= 9.0;
    QVERIFY(approx(a.overallScore, expected * 100.0, 0.05));

    // 权重可配：只保留证据维度权重 → 总分由该维度单独决定。
    CoverageWeights weights;
    weights.domain = 0.0;
    weights.foundation = 0.0;
    weights.advanced = 0.0;
    weights.core = 0.0;
    weights.practice = 0.0;
    weights.source = 0.0;
    weights.evidence = 1.0;
    weights.hierarchy = 0.0;
    weights.prerequisite = 0.0;
    req.options.weights = weights;
    CoverageAssessment weighted;
    QVERIFY(service.assess(req, &weighted).isOk());
    QVERIFY(approx(weighted.overallScore, 40.0, 0.05));
    const CoverageDimensionScore *wd = findDimension(weighted, CoverageDimension::Evidence);
    QVERIFY(wd && approx(wd->weight, 1.0));
    QVERIFY(approx(findDimension(weighted, CoverageDimension::Domain)->weight, 0.0));

    // 只保留领域维度 → 62.5。
    weights.evidence = 0.0;
    weights.domain = 1.0;
    req.options.weights = weights;
    QVERIFY(service.assess(req, &weighted).isOk());
    QVERIFY(approx(weighted.overallScore, 62.5, 0.05));
}

void TestDiscoveryCoverage::missingEvidenceDoesNotInflateOverallScore()
{
    const QString content = QStringLiteral("这是一段足够长的详细正文内容用于覆盖度评估测试。");
    const qint64 subjectWith = seedSubject(QStringLiteral("有证据主题"));
    const qint64 subjectWithout = seedSubject(QStringLiteral("无证据主题"));

    auto seedPair = [this](qint64 subjectId) {
        KnowledgeRepository repo(*m_db);
        qint64 a = 0, b = 0;
        KnowledgeDraft d;
        d.subjectId = subjectId;
        d.description = QStringLiteral("简介");
        d.content = QStringLiteral("这是一段足够长的详细正文内容用于覆盖度评估测试。");
        d.name = QStringLiteral("节点A");
        if (!repo.createManual(d, &a).isOk())
            return a;
        d.name = QStringLiteral("节点B");
        if (!repo.createManual(d, &b).isOk())
            return a;
        return a;
    };
    const qint64 nodeWith = seedPair(subjectWith);
    QVERIFY(nodeWith > 0);
    const qint64 nodeWithout = seedPair(subjectWithout);
    QVERIFY(nodeWithout > 0);

    // 有证据主题：给节点 A 挂上唯一来源的证据。
    QSqlQuery rq(m_db->connection());
    rq.prepare(QStringLiteral(
        "INSERT INTO resources(subject_id,title,url,source_name,author,fetched_at,content,"
        "content_hash,language,status,created_at,updated_at) "
        "VALUES (:s,'来源','http://only.test/1','fixture','',:ts,'','','zh','raw',:ts,:ts)"));
    rq.bindValue(QStringLiteral(":s"), subjectWith);
    rq.bindValue(QStringLiteral(":ts"), Database::nowIsoUtc());
    QVERIFY2(rq.exec(), qPrintable(rq.lastError().text()));
    const qint64 resourceId = rq.lastInsertId().toLongLong();
    QSqlQuery eq(m_db->connection());
    eq.prepare(QStringLiteral(
        "INSERT INTO knowledge_sources(knowledge_id,resource_id,segment_id,evidence_text) "
        "VALUES (:k,:r,NULL,'证据')"));
    eq.bindValue(QStringLiteral(":k"), nodeWith);
    eq.bindValue(QStringLiteral(":r"), resourceId);
    QVERIFY2(eq.exec(), qPrintable(eq.lastError().text()));

    CoverageService service(*m_db);
    CoverageOptions evidenceOnly;
    evidenceOnly.weights.domain = 0.0;
    evidenceOnly.weights.foundation = 0.0;
    evidenceOnly.weights.advanced = 0.0;
    evidenceOnly.weights.core = 0.0;
    evidenceOnly.weights.practice = 0.0;
    evidenceOnly.weights.source = 0.0;
    evidenceOnly.weights.evidence = 1.0;
    evidenceOnly.weights.hierarchy = 0.0;
    evidenceOnly.weights.prerequisite = 0.0;

    CoverageRequest req;
    req.subjectId = subjectWithout;
    req.options = evidenceOnly;
    CoverageAssessment without;
    QVERIFY(service.assess(req, &without).isOk());
    QVERIFY(approx(findDimension(without, CoverageDimension::Evidence)->score, 0.0));
    QVERIFY(approx(without.overallScore, 0.0));

    req.subjectId = subjectWith;
    CoverageAssessment with;
    QVERIFY(service.assess(req, &with).isOk());
    QVERIFY(approx(findDimension(with, CoverageDimension::Evidence)->score, 0.5));
    QVERIFY(approx(with.overallScore, 50.0, 0.05));
    QVERIFY(with.overallScore > without.overallScore);

    // 默认全权重下同样：缺证据主题总分更低，不会被抬高。
    req.options = CoverageOptions();
    CoverageAssessment withDefault, withoutDefault;
    QVERIFY(service.assess(req, &withDefault).isOk());
    req.subjectId = subjectWithout;
    QVERIFY(service.assess(req, &withoutDefault).isOk());
    QVERIFY(withoutDefault.overallScore < withDefault.overallScore);
    QVERIFY(approx(findDimension(withoutDefault, CoverageDimension::Evidence)->score, 0.0));
}

void TestDiscoveryCoverage::gapsDetectEmptyContentMissingPrerequisiteAndSingleSource()
{
    const qint64 lonely = seedNode(QStringLiteral("孤立知识点"), QString(), QString(), 4, 45, 2);
    QVERIFY(lonely > 0);
    const qint64 r = seedResource(QStringLiteral("唯一来源"), QStringLiteral("http://one.test/1"));
    QVERIFY(r > 0);
    addEvidence(lonely, r, QStringLiteral("唯一来源证据"));

    CoverageService service(*m_db);
    CoverageRequest req;
    req.subjectId = m_subjectId;
    CoverageAssessment a;
    QVERIFY(service.assess(req, &a).isOk());

    const CoverageGap *emptyGap = findGap(a.gaps, QStringLiteral("empty_content"), QString(), lonely);
    QVERIFY(emptyGap != nullptr);
    QVERIFY(emptyGap->description.contains(QStringLiteral("孤立知识点")));
    QVERIFY(emptyGap->keyword == QStringLiteral("孤立知识点"));
    QVERIFY(emptyGap->severity > 0.0);

    const CoverageGap *prereqGap =
        findGap(a.gaps, QStringLiteral("missing_prerequisite"), QStringLiteral("prerequisite"),
                lonely);
    QVERIFY(prereqGap != nullptr);
    QVERIFY(prereqGap->keyword.contains(QStringLiteral("前置知识")));

    const CoverageGap *singleSource =
        findGap(a.gaps, QStringLiteral("single_source"), QStringLiteral("source"));
    QVERIFY(singleSource != nullptr);
    QVERIFY(singleSource->description.contains(QStringLiteral("1")));

    // 单节点：父子完整度视为完整，不产生该维度零覆盖缺口；证据完整度=1。
    QVERIFY(approx(findDimension(a, CoverageDimension::Hierarchy)->score, 1.0));
    QVERIFY(approx(findDimension(a, CoverageDimension::Evidence)->score, 1.0));
    QVERIFY(approx(findDimension(a, CoverageDimension::Prerequisite)->score, 0.0));
    QVERIFY(findGap(a.gaps, QStringLiteral("dimension_zero"),
                    QStringLiteral("prerequisite"))
            != nullptr);
    QVERIFY(findGap(a.gaps, QStringLiteral("dimension_low"), QStringLiteral("domain"))
            != nullptr);
}

void TestDiscoveryCoverage::lowThresholdProducesDimensionLowGaps()
{
    const QString content = QStringLiteral("这是一段足够长的详细正文内容用于覆盖度评估测试。");
    QVERIFY(seedNode(QStringLiteral("A"), QStringLiteral("a"), content, 1, 20, 2) > 0);
    QVERIFY(seedNode(QStringLiteral("B"), QStringLiteral("b"), content, 2, 20, 2) > 0);
    QVERIFY(seedNode(QStringLiteral("C"), QStringLiteral("c"), content, 3, 20, 2) > 0);
    QVERIFY(seedNode(QStringLiteral("D"), QStringLiteral("d"), content, 3, 20, 2) > 0);
    // 无前置关系/无证据，但领域得分 4/8=0.5 处于 (0, 阈值) 内。

    CoverageService service(*m_db);
    CoverageRequest req;
    req.subjectId = m_subjectId;
    req.options.lowThreshold = 0.8;
    CoverageAssessment a;
    QVERIFY(service.assess(req, &a).isOk());

    const CoverageDimensionScore *domain = findDimension(a, CoverageDimension::Domain);
    QVERIFY(domain && approx(domain->score, 0.5));
    const CoverageGap *low = findGap(a.gaps, QStringLiteral("dimension_low"),
                                     QStringLiteral("domain"));
    QVERIFY(low != nullptr);
    QVERIFY(low->description.contains(QStringLiteral("领域覆盖")));
    QVERIFY(approx(low->severity, 0.5));
    QVERIFY(low->keyword.contains(QStringLiteral("C++ 学习")));

    // 低阈值下 0.5 不再算低覆盖。
    req.options.lowThreshold = 0.3;
    CoverageAssessment relaxed;
    QVERIFY(service.assess(req, &relaxed).isOk());
    QVERIFY(findGap(relaxed.gaps, QStringLiteral("dimension_low"), QStringLiteral("domain"))
            == nullptr);

    // 非法阈值与目标值。
    req.options.lowThreshold = 0.0;
    QCOMPARE(service.assess(req, &relaxed).code(), ErrorCode::InvalidArgument);
    req.options.lowThreshold = 1.5;
    QCOMPARE(service.assess(req, &relaxed).code(), ErrorCode::InvalidArgument);
    req.options = CoverageOptions();
    req.options.targetNodes = 0;
    QCOMPARE(service.assess(req, &relaxed).code(), ErrorCode::InvalidArgument);
}

void TestDiscoveryCoverage::expansionTaskCreatesPendingNodesAndProtectsArchivedSubject()
{
    QVERIFY(seedNode(QStringLiteral("孤立知识点"), QString(), QString(), 4, 45, 2) > 0);
    const qint64 r = seedResource(QStringLiteral("唯一来源"), QStringLiteral("http://one.test/e"));
    QSqlQuery qq(m_db->connection());
    QVERIFY(qq.exec(QStringLiteral("SELECT id FROM knowledge_points LIMIT 1")));
    QVERIFY(qq.next());
    const qint64 nodeId = qq.value(0).toLongLong();
    qq.finish();
    addEvidence(nodeId, r, QStringLiteral("补齐证据"));

    CoverageService service(*m_db);
    CoverageRequest req;
    req.subjectId = m_subjectId;
    CoverageAssessment a;
    QVERIFY(service.assess(req, &a).isOk());
    QVERIFY(a.gaps.size() >= 4);

    qint64 taskId = 0;
    QVERIFY2(service.createExpansionTask(a, &taskId).isOk(), "create expansion task");
    QVERIFY(taskId > 0);

    DiscoveryRepository discovery(*m_db);
    DiscoveryTaskRecord task;
    QVERIFY(discovery.findTask(taskId, &task).isOk());
    QCOMPARE(task.subjectId, m_subjectId);
    QVERIFY(task.rootTopic.contains(QStringLiteral("覆盖度补全")));
    QVERIFY(task.rootTopic.contains(QStringLiteral("C++ 学习")));
    QCOMPARE(task.status, DiscoveryTaskStatus::Queued);

    QList<DiscoveryNodeRecord> nodes;
    QVERIFY(discovery.listNodes(taskId, -1, 200, &nodes).isOk());
    QCOMPARE(nodes.size(), a.gaps.size());
    for (const DiscoveryNodeRecord &n : nodes)
    {
        QCOMPARE(n.status, DiscoveryNodeStatus::Pending);
        QCOMPARE(n.sourceOrigin, QStringLiteral("coverage_gap"));
        QVERIFY(!n.keyword.isEmpty());
        QVERIFY(!n.normalizedKeyword.isEmpty());
        QVERIFY(!n.reason.isEmpty());
        QVERIFY(n.priority >= 0.5 && n.priority <= 1.0);
    }
    // 缺口关键词转成节点关键词（高难度节点缺前置 → 「<节点名> 前置知识」）。
    bool hasPrereqKeyword = false;
    for (const DiscoveryNodeRecord &n : nodes)
    {
        if (n.keyword.contains(QStringLiteral("前置知识")))
            hasPrereqKeyword = true;
    }
    QVERIFY(hasPrereqKeyword);

    // 空缺口 / 非法参数。
    CoverageAssessment noGaps = a;
    noGaps.gaps.clear();
    qint64 none = 0;
    QCOMPARE(service.createExpansionTask(noGaps, &none).code(), ErrorCode::InvalidArgument);
    QCOMPARE(none, 0);
    CoverageAssessment bad = a;
    bad.subjectId = 0;
    QCOMPARE(service.createExpansionTask(bad, &none).code(), ErrorCode::InvalidArgument);

    // 归档主题：评估仍可读，但保存与生成扩展任务被拒。
    archiveSubject(m_subjectId);
    CoverageAssessment archivedAssess;
    QVERIFY(service.assess(req, &archivedAssess).isOk());
    QCOMPARE(service.assessAndSave(req, &archivedAssess, &none).code(),
             ErrorCode::PermissionDenied);
    QCOMPARE(service.createExpansionTask(a, &none).code(), ErrorCode::PermissionDenied);
}

void TestDiscoveryCoverage::assessAndSavePersistsJsonLinkTaskAndValidatesArguments()
{
    const QString content = QStringLiteral("这是一段足够长的详细正文内容用于覆盖度评估测试。");
    QVERIFY(seedNode(QStringLiteral("内存管理"), QStringLiteral("内存模型"), content, 2, 40, 2)
            > 0);

    DiscoveryRepository discovery(*m_db);
    DiscoveryTaskRecord task;
    task.subjectId = m_subjectId;
    task.rootTopic = QStringLiteral("C++ 内存");
    qint64 taskId = 0;
    QVERIFY2(discovery.createTask(task, &taskId).isOk(), "seed discovery task");

    CoverageService service(*m_db);
    CoverageRequest req;
    req.subjectId = m_subjectId;
    req.taskId = taskId;
    CoverageAssessment a;
    qint64 id = 0;
    QVERIFY2(service.assessAndSave(req, &a, &id).isOk(), "assess and save");
    QCOMPARE(a.id, id);
    QCOMPARE(a.taskId, taskId);
    QCOMPARE(a.topic, QStringLiteral("C++ 内存")); // 未传 topic → 取任务 rootTopic
    QVERIFY(!a.createdAt.isEmpty());
    QVERIFY(id > 0);

    CoverageRepository repo(*m_db);
    CoverageAssessmentRecord rec;
    QVERIFY(repo.find(id, &rec).isOk());
    QCOMPARE(rec.subjectId, m_subjectId);
    QCOMPARE(rec.taskId, taskId);
    QCOMPARE(rec.topic, QStringLiteral("C++ 内存"));
    QVERIFY(approx(rec.overallScore, a.overallScore));
    QCOMPARE(rec.algorithm, QStringLiteral("e11-coverage"));
    QCOMPARE(rec.algorithmVersion, QStringLiteral("e11-coverage-v1"));
    QVERIFY(!rec.createdAt.isEmpty());

    const QJsonObject weights =
        QJsonDocument::fromJson(rec.weightsJson.toUtf8()).object();
    QCOMPARE(weights.size(), 9);
    QCOMPARE(weights.value(QStringLiteral("domain")).toDouble(), 1.0);
    const QJsonObject scores =
        QJsonDocument::fromJson(rec.scoresJson.toUtf8()).object();
    QCOMPARE(scores.size(), 9);
    for (auto it = scores.begin(); it != scores.end(); ++it)
    {
        const QJsonObject item = it.value().toObject();
        QVERIFY(item.contains(QStringLiteral("score")));
        QVERIFY(item.contains(QStringLiteral("weight")));
        QVERIFY(!item.value(QStringLiteral("detail")).toString().isEmpty());
    }
    const QJsonArray gaps = QJsonDocument::fromJson(rec.gapsJson.toUtf8()).array();
    QCOMPARE(gaps.size(), a.gaps.size());
    QVERIFY(gaps.size() > 0);
    const QJsonObject firstGap = gaps.first().toObject();
    QVERIFY(firstGap.contains(QStringLiteral("type")));
    QVERIFY(firstGap.contains(QStringLiteral("description")));
    QVERIFY(firstGap.contains(QStringLiteral("severity")));

    QList<CoverageAssessmentRecord> listed;
    QVERIFY(repo.listBySubject(m_subjectId, 10, &listed).isOk());
    QCOMPARE(listed.size(), 1);
    QCOMPARE(listed.first().id, id);

    // 参数与错误语义。
    CoverageRequest invalid;
    invalid.subjectId = 0;
    QCOMPARE(service.assess(invalid, &a).code(), ErrorCode::InvalidArgument);

    invalid.subjectId = 999999;
    QCOMPARE(service.assess(invalid, &a).code(), ErrorCode::NotFound);

    CoverageRequest zeroWeights;
    zeroWeights.subjectId = m_subjectId;
    zeroWeights.options.weights = CoverageWeights{0, 0, 0, 0, 0, 0, 0, 0, 0};
    QCOMPARE(service.assess(zeroWeights, &a).code(), ErrorCode::InvalidArgument);

    CoverageRequest negativeWeight;
    negativeWeight.subjectId = m_subjectId;
    negativeWeight.options.weights.evidence = -1.0;
    QCOMPARE(service.assess(negativeWeight, &a).code(), ErrorCode::InvalidArgument);

    // 任务不属于该主题 → NotFound。
    const qint64 otherSubject = seedSubject(QStringLiteral("另一主题"));
    DiscoveryTaskRecord otherTask;
    otherTask.subjectId = otherSubject;
    otherTask.rootTopic = QStringLiteral("Python");
    qint64 otherTaskId = 0;
    QVERIFY(discovery.createTask(otherTask, &otherTaskId).isOk());
    CoverageRequest crossTask;
    crossTask.subjectId = m_subjectId;
    crossTask.taskId = otherTaskId;
    QCOMPARE(service.assess(crossTask, &a).code(), ErrorCode::NotFound);

    // 不关联任务时主题取主题名。
    CoverageRequest noTask;
    noTask.subjectId = m_subjectId;
    noTask.topic = QStringLiteral("自定义主题");
    CoverageAssessment saved2;
    qint64 id2 = 0;
    QVERIFY(service.assessAndSave(noTask, &saved2, &id2).isOk());
    QCOMPARE(saved2.taskId, 0);
    QCOMPARE(saved2.topic, QStringLiteral("自定义主题"));
    CoverageAssessmentRecord rec2;
    QVERIFY(repo.find(id2, &rec2).isOk());
    QCOMPARE(rec2.taskId, 0);
    QVERIFY(!rec2.gapsJson.isEmpty());
}

QTEST_MAIN(TestDiscoveryCoverage)
#include "test_discovery_coverage.moc"
