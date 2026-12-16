#include <QtTest/QtTest>

#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <memory>

#include "Application/EffortService.h"
#include "Domain/AppPaths.h"
#include "Domain/Effort.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/EffortEstimator.h"
#include "Infrastructure/PlanRepository.h"

using namespace kf;

/**
 * @brief B05 难度与工作量评估测试。
 *
 * 验收口径（PRD §8 + B05 批次提示词）：
 *  1. 特征来自真实数据，评分组成可逐项解释；
 *  2. 分数单调：特征变大 → 难度不降、估时不减；
 *  3. 数据不足必须标记不确定并列出缺口，不得假装高置信；
 *  4. 人工覆盖与算法值同时保存，重跑评估不吞人工值；
 *  5. 权重可配置且归一化，非法配置退回默认；
 *  6. 学习计划消费「有效估时」（人工 > 算法 > 原值）。
 */
class TestEffort : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void factsAreCountedFromDatabase();
    void longerTextScoresHigher();
    void difficultyAndMinutesAreMonotonic();
    void missingDataMarksUncertainAndListsGaps();
    void customWeightsAreNormalized();
    void zeroWeightsFallBackToDefaults();
    void userOverrideKeepsAlgorithmValues();
    void recomputePreservesUserOverride();
    void clearOverrideRestoresAlgorithm();
    void overrideValidationAndNotFound();
    void planUsesEffectiveMinutes();
    void archivedAndCandidateAreExcluded();
    void emptySubjectReportsExplicitly();
    void persistedEstimateSurvivesReload();

private:
    qint64 newSubject(const QString &name);
    qint64 addKnowledge(qint64 subjectId, const QString &name, const QString &content,
                        const QString &keywords, int importance = 2,
                        const QString &status = QStringLiteral("confirmed"),
                        qint64 parentId = 0);
    qint64 addEvidence(qint64 knowledgeId, const QString &text);
    qint64 addPrerequisite(qint64 subjectId, qint64 fromId, qint64 toId);
    qint64 addQuestion(qint64 subjectId, qint64 knowledgeId);

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::EffortService> m_service;
    int m_seq = 0;
};

void TestEffort::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>(QStringLiteral("kf-effort-test"));
    QVERIFY2(m_db->open(m_dir.path() + QStringLiteral("/effort-test.db")).isOk(),
             "test database must open");
    QCOMPARE(m_db->schemaVersion(), 22);
    m_service = std::make_unique<application::EffortService>(*m_db);
}

qint64 TestEffort::newSubject(const QString &name)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO subjects (name,keyword,description,status,created_at,updated_at) "
        "VALUES (?, '', '', 'active', ?, ?)"));
    q.addBindValue(name);
    q.addBindValue(infra::Database::nowIsoUtc());
    q.addBindValue(infra::Database::nowIsoUtc());
    if (!q.exec())
        return 0;
    return q.lastInsertId().toLongLong();
}

qint64 TestEffort::addKnowledge(qint64 subjectId, const QString &name, const QString &content,
                               const QString &keywords, int importance, const QString &status,
                               qint64 parentId)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO knowledge_points "
        "(subject_id,parent_id,name,description,content,difficulty,estimated_minutes,"
        " importance,review_status,keywords,algorithm,algorithm_version,score,confidence,"
        " source_type,sort_order,created_at,updated_at) "
        "VALUES (?,?,?,?,?,2,20,?,?,?,'manual','',0,0,'user',0,?,?)"));
    q.addBindValue(subjectId);
    if (parentId > 0)
        q.addBindValue(parentId);
    else
        q.addBindValue(QVariant()); // 0 不是合法外键，根节点必须写 NULL
    q.addBindValue(name);
    q.addBindValue(QStringLiteral("简介"));
    q.addBindValue(content.isNull() ? QString::fromUtf8("") : content);
    q.addBindValue(importance);
    q.addBindValue(status);
    q.addBindValue(keywords.isNull() ? QString::fromUtf8("") : keywords);
    q.addBindValue(infra::Database::nowIsoUtc());
    q.addBindValue(infra::Database::nowIsoUtc());
    if (!q.exec())
        return 0;
    return q.lastInsertId().toLongLong();
}

qint64 TestEffort::addEvidence(qint64 knowledgeId, const QString &text)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO knowledge_sources (knowledge_id,resource_id,segment_id,evidence_text,"
        "evidence_start,evidence_end,relation_type) VALUES (?,NULL,NULL,?,0,10,'evidence')"));
    q.addBindValue(knowledgeId);
    q.addBindValue(text);
    if (!q.exec())
        return 0;
    return q.lastInsertId().toLongLong();
}

qint64 TestEffort::addPrerequisite(qint64 subjectId, qint64 fromId, qint64 toId)
{
    Q_UNUSED(subjectId);
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO knowledge_relations (source_knowledge_id,target_knowledge_id,relation_type,"
        "confidence,source_type,review_status) VALUES (?,?,'prerequisite',0.9,'user','confirmed')"));
    q.addBindValue(fromId);
    q.addBindValue(toId);
    if (!q.exec())
        return 0;
    return q.lastInsertId().toLongLong();
}

qint64 TestEffort::addQuestion(qint64 subjectId, qint64 knowledgeId)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO questions (subject_id,knowledge_id,question_type,content,answer_data,"
        "explanation,difficulty,verification_status,created_at,updated_at) "
        "VALUES (?,?,'judge','题干','{\"answer\":true}','',2,'verified',?,?)"));
    q.addBindValue(subjectId);
    q.addBindValue(knowledgeId);
    q.addBindValue(infra::Database::nowIsoUtc());
    q.addBindValue(infra::Database::nowIsoUtc());
    if (!q.exec())
        return 0;
    return q.lastInsertId().toLongLong();
}

void TestEffort::factsAreCountedFromDatabase()
{
    const qint64 subjectId = newSubject(QStringLiteral("估时-计数"));
    QVERIFY(subjectId > 0);
    const QString content(900, QLatin1Char('x'));
    const qint64 target = addKnowledge(subjectId, QStringLiteral("目标知识点"), content,
                                       QStringLiteral("索引,查询,优化"));
    QVERIFY(target > 0);
    const qint64 prereq = addKnowledge(subjectId, QStringLiteral("前置知识点"),
                                       QString(200, QLatin1Char('x')), QStringLiteral("基础"));
    QVERIFY(prereq > 0);

    QVERIFY(addEvidence(target, QStringLiteral("证据一")) > 0);
    QVERIFY(addEvidence(target, QStringLiteral("证据二")) > 0);
    QVERIFY(addPrerequisite(subjectId, prereq, target) > 0);
    // 两个未合并子节点（其中一个候选，也计入广度）
    QVERIFY(addKnowledge(subjectId, QStringLiteral("子节点甲"), QString(120, QLatin1Char('x')),
                         QStringLiteral("子"), 2, QStringLiteral("candidate"), target) > 0);
    QVERIFY(addKnowledge(subjectId, QStringLiteral("子节点乙"), QString(120, QLatin1Char('x')),
                         QStringLiteral("子"), 2, QStringLiteral("confirmed"), target) > 0);
    QVERIFY(addQuestion(subjectId, target) > 0);

    QList<domain::EffortEstimate> list;
    QVERIFY(m_service->list(subjectId, &list).isOk());
    QVERIFY(list.isEmpty()); // 还没评估，不凭空返回

    domain::EffortResult result;
    const domain::AppError recomputeErr =
        m_service->recompute(subjectId, domain::EffortOptions(), &result);
    QVERIFY2(recomputeErr.isOk(), qPrintable(recomputeErr.message()));
    QVERIFY2(result.estimates.size() >= 3, qPrintable(result.summary));

    domain::EffortEstimate estimate;
    bool found = false;
    QVERIFY(m_service->find(target, &estimate, &found).isOk());
    QVERIFY(found);
    QCOMPARE(estimate.textLength, QStringLiteral("目标知识点").size() + QStringLiteral("简介").size()
                                      + content.size());
    QCOMPARE(estimate.keywordCount, 3);
    QCOMPARE(estimate.evidenceCount, 2);
    QCOMPARE(estimate.prerequisiteCount, 1);
    QCOMPARE(estimate.childCount, 2);
    QCOMPARE(estimate.questionCount, 1);
    QCOMPARE(estimate.features.size(), 6);
    // 每个特征的 contribution = normalized * weight，可逐项核对
    double sum = 0.0;
    for (const domain::EffortFeature &feature : estimate.features)
    {
        QVERIFY(qAbs(feature.contribution - feature.normalized * feature.weight) < 1e-9);
        sum += feature.contribution;
    }
    QVERIFY(qAbs(sum - estimate.score) < 1e-9);
    QVERIFY(estimate.explanation.contains(QStringLiteral("特征分")));
}

void TestEffort::longerTextScoresHigher()
{
    const qint64 subjectId = newSubject(QStringLiteral("估时-文本量"));
    const qint64 shortId = addKnowledge(subjectId, QStringLiteral("短文"), QString(60, QLatin1Char('x')),
                                        QString(), 2);
    const qint64 longId = addKnowledge(subjectId, QStringLiteral("长文"), QString(3000, QLatin1Char('x')),
                                       QString(), 2);
    QVERIFY(shortId > 0 && longId > 0);
    domain::EffortResult result;
    QVERIFY(m_service->recompute(subjectId, domain::EffortOptions(), &result).isOk());

    domain::EffortEstimate a;
    domain::EffortEstimate b;
    bool foundA = false;
    bool foundB = false;
    QVERIFY(m_service->find(shortId, &a, &foundA).isOk());
    QVERIFY(m_service->find(longId, &b, &foundB).isOk());
    QVERIFY(foundA && foundB);
    QVERIFY2(b.score > a.score, qPrintable(QStringLiteral("%1 vs %2").arg(a.score).arg(b.score)));
    QVERIFY(b.algorithmMinutes >= a.algorithmMinutes);
}

void TestEffort::difficultyAndMinutesAreMonotonic()
{
    domain::EffortFacts facts;
    facts.knowledgeId = 1;
    facts.subjectId = 1;
    facts.name = QStringLiteral("单调性");
    domain::EffortOptions options;

    double lastScore = -1.0;
    int lastDifficulty = 0;
    int lastMinutes = 0;
    // 逐步增加特征：每一步都必须「分数不减、难度不降、分钟不减」
    for (int step = 0; step <= 5; ++step)
    {
        facts.content = QString(50 + step * 700, QLatin1Char('x'));
        facts.keywords = step >= 2 ? QStringLiteral("甲,乙,丙") : QString();
        facts.keywordCount = step >= 5 ? 12 : (step >= 2 ? 3 : 0);
        facts.evidenceCount = step >= 3 ? 5 : 0;
        facts.prerequisiteCount = step >= 4 ? 3 : 0;
        facts.childCount = step >= 5 ? 6 : 0;
        facts.questionCount = step >= 5 ? 5 : 0;

        const domain::EffortEstimate estimate = infra::EffortEstimator::estimate(facts, options);
        QVERIFY2(estimate.score >= lastScore - 1e-9, qPrintable(QString::number(step)));
        QVERIFY2(estimate.algorithmDifficulty >= lastDifficulty, qPrintable(QString::number(step)));
        QVERIFY2(estimate.algorithmMinutes >= lastMinutes, qPrintable(QString::number(step)));
        lastScore = estimate.score;
        lastDifficulty = estimate.algorithmDifficulty;
        lastMinutes = estimate.algorithmMinutes;
    }
    QCOMPARE(lastDifficulty, 5);
    QVERIFY(lastMinutes > 60);
}

void TestEffort::missingDataMarksUncertainAndListsGaps()
{
    const qint64 subjectId = newSubject(QStringLiteral("估时-缺口"));
    const qint64 id = addKnowledge(subjectId, QStringLiteral("只有名字"), QString(), QString());
    QVERIFY(id > 0);

    domain::EffortResult result;
    QVERIFY(m_service->recompute(subjectId, domain::EffortOptions(), &result).isOk());
    domain::EffortEstimate estimate;
    bool found = false;
    QVERIFY(m_service->find(id, &estimate, &found).isOk());
    QVERIFY(found);
    QVERIFY2(qAbs(estimate.uncertainty - 0.75) < 1e-9,
             qPrintable(QString::number(estimate.uncertainty)));
    QVERIFY(estimate.isUncertain());
    QCOMPARE(estimate.dataGaps.size(), 3);
    QVERIFY(estimate.explanation.contains(QStringLiteral("缺口")));
    QCOMPARE(result.uncertainCount, 1);
}

void TestEffort::customWeightsAreNormalized()
{
    domain::EffortFacts facts;
    facts.name = QStringLiteral("权重");
    facts.content = QString(4000, QLatin1Char('x'));
    facts.keywordCount = 12;
    facts.evidenceCount = 5;
    facts.prerequisiteCount = 3;
    facts.childCount = 6;
    facts.questionCount = 5;

    domain::EffortOptions options;
    options.weights = domain::EffortWeights(); // 全 1.0 → 归一后每项 1/6
    options.weights.length = 1.0;
    options.weights.terms = 1.0;
    options.weights.evidence = 1.0;
    options.weights.prereq = 1.0;
    options.weights.breadth = 1.0;
    options.weights.quiz = 1.0;
    const domain::EffortEstimate estimate = infra::EffortEstimator::estimate(facts, options);
    QVERIFY(estimate.score <= 1.0 + 1e-9);
    QVERIFY(estimate.score > 0.9); // 所有特征都接近上限
    for (const domain::EffortFeature &feature : estimate.features)
        QVERIFY(qAbs(feature.weight - 1.0 / 6.0) < 1e-9);

    // 只保留文本量：总分应恰好等于文本归一化值
    options.weights = domain::EffortWeights();
    options.weights.length = 1.0;
    options.weights.terms = 0.0;
    options.weights.evidence = 0.0;
    options.weights.prereq = 0.0;
    options.weights.breadth = 0.0;
    options.weights.quiz = 0.0;
    const domain::EffortEstimate textOnly = infra::EffortEstimator::estimate(facts, options);
    QVERIFY(qAbs(textOnly.score - 1.0) < 1e-9); // log1p(4000)/log1p(4000)
}

void TestEffort::zeroWeightsFallBackToDefaults()
{
    domain::EffortFacts facts;
    facts.name = QStringLiteral("零权重");
    facts.content = QString(500, QLatin1Char('x'));
    domain::EffortOptions options;
    options.weights.length = 0.0;
    options.weights.terms = 0.0;
    options.weights.evidence = 0.0;
    options.weights.prereq = 0.0;
    options.weights.breadth = 0.0;
    options.weights.quiz = 0.0;
    const domain::EffortEstimate estimate = infra::EffortEstimator::estimate(facts, options);
    QVERIFY(estimate.score > 0.0);
    QVERIFY2(estimate.explanation.contains(QStringLiteral("退回默认权重")),
             qPrintable(estimate.explanation));
}

void TestEffort::userOverrideKeepsAlgorithmValues()
{
    const qint64 subjectId = newSubject(QStringLiteral("估时-覆盖"));
    const qint64 id = addKnowledge(subjectId, QStringLiteral("被覆盖"), QString(600, QLatin1Char('x')),
                                   QStringLiteral("甲,乙"));
    QVERIFY(id > 0);
    QVERIFY(m_service->recompute(subjectId, domain::EffortOptions(), nullptr).isOk());

    domain::EffortEstimate before;
    bool found = false;
    QVERIFY(m_service->find(id, &before, &found).isOk());
    QVERIFY(found);
    const int algorithmDifficulty = before.algorithmDifficulty;
    const int algorithmMinutes = before.algorithmMinutes;
    const double algorithmConfidence = before.confidence;

    domain::EffortEstimate after;
    QVERIFY(m_service->override(id, 5, 120, &after).isOk());
    QCOMPARE(after.userDifficulty, 5);
    QCOMPARE(after.userMinutes, 120);
    QCOMPARE(after.effectiveDifficulty(), 5);
    QCOMPARE(after.effectiveMinutes(), 120);
    // 算法值不得被人工动作改写（ARCHITECTURE §9）
    QCOMPARE(after.algorithmDifficulty, algorithmDifficulty);
    QCOMPARE(after.algorithmMinutes, algorithmMinutes);
    QCOMPARE(after.confidence, algorithmConfidence);
    QVERIFY(after.hasUserOverride());
}

void TestEffort::recomputePreservesUserOverride()
{
    const qint64 subjectId = newSubject(QStringLiteral("估时-重跑"));
    const qint64 id = addKnowledge(subjectId, QStringLiteral("重跑保留"), QString(300, QLatin1Char('x')),
                                   QStringLiteral("甲"));
    QVERIFY(id > 0);
    QVERIFY(m_service->recompute(subjectId, domain::EffortOptions(), nullptr).isOk());
    QVERIFY(m_service->override(id, 4, 45, nullptr).isOk());

    domain::EffortResult result;
    QVERIFY(m_service->recompute(subjectId, domain::EffortOptions(), &result).isOk());
    QCOMPARE(result.userOverriddenCount, 1);
    QVERIFY(result.summary.contains(QStringLiteral("人工覆盖")));

    domain::EffortEstimate estimate;
    bool found = false;
    QVERIFY(m_service->find(id, &estimate, &found).isOk());
    QVERIFY(found);
    QCOMPARE(estimate.userDifficulty, 4);
    QCOMPARE(estimate.userMinutes, 45);
}

void TestEffort::clearOverrideRestoresAlgorithm()
{
    const qint64 subjectId = newSubject(QStringLiteral("估时-清除"));
    const qint64 id = addKnowledge(subjectId, QStringLiteral("清除覆盖"), QString(800, QLatin1Char('x')),
                                   QStringLiteral("甲,乙,丙"));
    QVERIFY(id > 0);
    QVERIFY(m_service->recompute(subjectId, domain::EffortOptions(), nullptr).isOk());
    QVERIFY(m_service->override(id, 1, 5, nullptr).isOk());

    domain::EffortEstimate restored;
    QVERIFY(m_service->clearOverride(id, &restored).isOk());
    QCOMPARE(restored.userDifficulty, 0);
    QCOMPARE(restored.userMinutes, 0);
    QCOMPARE(restored.effectiveDifficulty(), restored.algorithmDifficulty);
    QCOMPARE(restored.effectiveMinutes(), restored.algorithmMinutes);
    QVERIFY(!restored.hasUserOverride());
}

void TestEffort::overrideValidationAndNotFound()
{
    const qint64 subjectId = newSubject(QStringLiteral("估时-校验"));
    const qint64 id = addKnowledge(subjectId, QStringLiteral("校验"), QString(200, QLatin1Char('x')),
                                   QStringLiteral("甲"));
    QVERIFY(id > 0);

    // 还没评估 → NotFound（不允许凭空写覆盖）
    const domain::AppError missing = m_service->override(id, 3, 30);
    QCOMPARE(missing.code(), domain::ErrorCode::NotFound);

    QVERIFY(m_service->recompute(subjectId, domain::EffortOptions(), nullptr).isOk());
    QCOMPARE(m_service->override(id, 0, 30).code(), domain::ErrorCode::InvalidArgument);
    QCOMPARE(m_service->override(id, 6, 30).code(), domain::ErrorCode::InvalidArgument);
    QCOMPARE(m_service->override(id, 3, 0).code(), domain::ErrorCode::InvalidArgument);
    QCOMPARE(m_service->override(id, 3, 1441).code(), domain::ErrorCode::InvalidArgument);
    QCOMPARE(m_service->override(0, 3, 30).code(), domain::ErrorCode::NotFound);
    QCOMPARE(m_service->recompute(0, domain::EffortOptions(), nullptr).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(m_service->recompute(999999, domain::EffortOptions(), nullptr).code(),
             domain::ErrorCode::NotFound);
}

void TestEffort::planUsesEffectiveMinutes()
{
    const qint64 subjectId = newSubject(QStringLiteral("估时-排课"));
    const qint64 id = addKnowledge(subjectId, QStringLiteral("排课用估时"),
                                   QString(200, QLatin1Char('x')), QStringLiteral("甲"));
    QVERIFY(id > 0);
    QVERIFY(m_service->recompute(subjectId, domain::EffortOptions(), nullptr).isOk());
    QVERIFY(m_service->override(id, 3, 55, nullptr).isOk());

    infra::PlanRepository plans(*m_db);
    QList<domain::KnowledgeNode> nodes;
    QVERIFY(plans.listConfirmedKnowledge(subjectId, &nodes).isOk());
    QCOMPARE(nodes.size(), 1);
    QCOMPARE(nodes.first().estimatedMinutes, 55);
    QCOMPARE(nodes.first().difficulty, 3);
}

void TestEffort::archivedAndCandidateAreExcluded()
{
    const qint64 subjectId = newSubject(QStringLiteral("估时-范围"));
    const qint64 otherSubject = newSubject(QStringLiteral("估时-别的主题"));
    QVERIFY(subjectId > 0 && otherSubject > 0);
    QVERIFY(addKnowledge(subjectId, QStringLiteral("已确认"), QString(300, QLatin1Char('x')),
                         QStringLiteral("甲")) > 0);
    QVERIFY(addKnowledge(subjectId, QStringLiteral("候选"), QString(300, QLatin1Char('x')),
                         QStringLiteral("甲"), 2, QStringLiteral("candidate")) > 0);
    QVERIFY(addKnowledge(subjectId, QStringLiteral("归档"), QString(300, QLatin1Char('x')),
                         QStringLiteral("甲"), 2, QStringLiteral("archived")) > 0);
    QVERIFY(addKnowledge(otherSubject, QStringLiteral("别主题"), QString(300, QLatin1Char('x')),
                         QStringLiteral("甲")) > 0);

    domain::EffortResult result;
    QVERIFY(m_service->recompute(subjectId, domain::EffortOptions(), &result).isOk());
    QCOMPARE(result.estimates.size(), 1);
    QCOMPARE(result.estimates.first().knowledgeName, QStringLiteral("已确认"));
}

void TestEffort::emptySubjectReportsExplicitly()
{
    const qint64 subjectId = newSubject(QStringLiteral("估时-空主题"));
    domain::EffortResult result;
    QVERIFY(m_service->recompute(subjectId, domain::EffortOptions(), &result).isOk());
    QVERIFY(result.estimates.isEmpty());
    QVERIFY2(result.summary.contains(QStringLiteral("没有已确认知识点")),
             qPrintable(result.summary));
}

void TestEffort::persistedEstimateSurvivesReload()
{
    const qint64 subjectId = newSubject(QStringLiteral("估时-持久化"));
    const qint64 id = addKnowledge(subjectId, QStringLiteral("持久化"), QString(400, QLatin1Char('x')),
                                   QStringLiteral("甲,乙"));
    QVERIFY(id > 0);
    QVERIFY(m_service->recompute(subjectId, domain::EffortOptions(), nullptr).isOk());
    QVERIFY(m_service->override(id, 2, 33, nullptr).isOk());

    // 重新构造服务（模拟重启后重新读取）
    application::EffortService reopened(*m_db);
    domain::EffortEstimate estimate;
    bool found = false;
    QVERIFY(reopened.find(id, &estimate, &found).isOk());
    QVERIFY(found);
    QCOMPARE(estimate.userMinutes, 33);
    QCOMPARE(estimate.effectiveMinutes(), 33);
    QVERIFY(estimate.features.size() == 6);
    QVERIFY(estimate.algorithmVersion.startsWith(QStringLiteral("b05-effort")));
}

QTEST_MAIN(TestEffort)
#include "test_effort.moc"
