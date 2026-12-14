#include <QtTest/QtTest>

#include <QSet>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <memory>

#include "Application/DuplicateService.h"
#include "Application/KnowledgeService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Domain/Nlp.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/DuplicateDetector.h"
#include "Infrastructure/EvaluationMetrics.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/TermNormalizer.h"
#include "Infrastructure/TextSimilarity.h"
#include "tests/EvaluationSample.h"

using namespace kf;

/**
 * @brief B01：术语归一、相似度、重复候选检测、人工审核与合并历史。
 *
 * 算法只给「可能重复」；确认/排除由用户决定。B00 样本仅用于对照报告，
 * 不修改标注、不调 A07 算法。
 */
class TestDedup : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void normalizationFoldsCaseWidthAndAliases();
    void similarityIsSymmetricAndBounded();
    void detectorFindsExactAndNearDuplicates();
    void detectorRespectsThresholdAndCaps();
    // ---- FIX-04 F-20：限流按 source/target 双向计数 ----
    void perSourceCapCountsBothSides();
    void detectedCandidatesArePersisted();
    void rejectedPairIsNotSuggestedAgain();
    void acceptMergesAndKeepsHistory();
    void symbolBearingTermsAreNotCollapsed();
    void symbolAliasPairIsStillSimilar();
    void b00SampleReportsBaselineComparison();
    // ---- FIX-05 F-33：人工标注别名对正例/反例 + 具体数值断言 ----
    void annotatedAliasPairsAreDetected();

    // ---- FIX-03 F-18/F-13：UPDATE 行数检查 + 不存在候选返回 NotFound ----
    void reviewMissingCandidateReturnsNotFound();

private:
    qint64 newSubject(const QString &name);
    qint64 addKnowledge(qint64 subjectId, const QString &name, const QStringList &keywords);
    void addEvidence(qint64 knowledgeId, const QString &text);
    int evidenceCount(qint64 knowledgeId);

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::SubjectService> m_subjects;
    std::unique_ptr<application::DuplicateService> m_duplicates;
    std::unique_ptr<infra::KnowledgeRepository> m_repo;
    int m_seq = 0;
};

void TestDedup::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>();
    QVERIFY2(m_db->open(m_dir.path() + QStringLiteral("/dedup-test.db")).isOk(),
             "test database must open");
    QCOMPARE(m_db->schemaVersion(), 6);  // schema v6（FIX-03 F-19：resources 唯一索引；v5 为计划设置+审核标记）
    m_subjects = std::make_unique<application::SubjectService>(*m_db);
    m_duplicates = std::make_unique<application::DuplicateService>(*m_db);
    m_repo = std::make_unique<infra::KnowledgeRepository>(*m_db);
}

qint64 TestDedup::newSubject(const QString &name)
{
    qint64 id = 0;
    if (!m_subjects->create(name, QString(), QString(), &id).isOk())
        return 0;
    return id;
}

qint64 TestDedup::addKnowledge(qint64 subjectId, const QString &name,
                               const QStringList &keywords)
{
    domain::KnowledgeCandidate candidate;
    candidate.name = name;
    candidate.summary = QStringLiteral("fixture: %1").arg(name);
    candidate.score = 0.5;
    candidate.confidence = 0.5;
    candidate.algorithm = QStringLiteral("fixture");
    candidate.algorithmVersion = QStringLiteral("v1");
    candidate.keywords = keywords;
    qint64 id = 0;
    if (!m_repo->upsertCandidate(subjectId, candidate, nullptr, &id).isOk())
        return 0;
    return id;
}

void TestDedup::addEvidence(qint64 knowledgeId, const QString &text)
{
    QSqlQuery q(m_db->connection());
    QVERIFY(q.prepare(QStringLiteral(
        "INSERT INTO knowledge_sources (knowledge_id, evidence_text, evidence_start, evidence_end) "
        "VALUES (:id,:text,0,:len)")));
    q.bindValue(QStringLiteral(":id"), knowledgeId);
    q.bindValue(QStringLiteral(":text"), text);
    q.bindValue(QStringLiteral(":len"), text.size());
    QVERIFY(q.exec());
}

int TestDedup::evidenceCount(qint64 knowledgeId)
{
    QSqlQuery q(m_db->connection());
    if (!q.prepare(QStringLiteral(
            "SELECT count(*) FROM knowledge_sources WHERE knowledge_id=:id")))
        return -1;
    q.bindValue(QStringLiteral(":id"), knowledgeId);
    if (!q.exec())
        return -1;
    return q.next() ? q.value(0).toInt() : -1;
}

void TestDedup::normalizationFoldsCaseWidthAndAliases()
{
    const domain::NormalizedTerm upper =
        infra::TermNormalizer::normalize(QStringLiteral("  ＭＵＴＥＸ  "));
    QCOMPARE(upper.normalized, QStringLiteral("mutex"));
    QVERIFY(!upper.aliasApplied);
    QCOMPARE(upper.algorithmVersion, infra::TermNormalizer::version());

    const domain::NormalizedTerm alias =
        infra::TermNormalizer::normalize(QStringLiteral("互斥锁"));
    QCOMPARE(alias.normalized, QStringLiteral("mutex"));
    QVERIFY(alias.aliasApplied);

    const domain::NormalizedTerm raw =
        infra::TermNormalizer::normalize(QStringLiteral("互斥锁"), false);
    QCOMPARE(raw.normalized, QStringLiteral("互斥锁"));
    QVERIFY(!raw.aliasApplied);

    QVERIFY(infra::TermNormalizer::normalize(QStringLiteral(" ， 。 ")).normalized.isEmpty());
    QCOMPARE(infra::TermNormalizer::tokens(QStringLiteral("data race protection")),
             QStringList({QStringLiteral("data"), QStringLiteral("race"),
                          QStringLiteral("protection")}));
}

void TestDedup::similarityIsSymmetricAndBounded()
{
    const domain::SimilarityResult exact = infra::TextSimilarity::score(
        QStringLiteral("Mutex"), QStringLiteral("互斥锁"));
    QCOMPARE(exact.score, 1.0);
    QCOMPARE(exact.reason, QStringLiteral("alias-exact"));

    const double ab = infra::TextSimilarity::scoreValue(
        QStringLiteral("数据竞争与共享数据"), QStringLiteral("数据竞争问题"));
    const double ba = infra::TextSimilarity::scoreValue(
        QStringLiteral("数据竞争问题"), QStringLiteral("数据竞争与共享数据"));
    QVERIFY(qAbs(ab - ba) < 1e-9);
    QVERIFY(ab > 0.0 && ab < 1.0);

    QCOMPARE(infra::TextSimilarity::scoreValue(QStringLiteral("abc"), QStringLiteral("xyz")), 0.0);
    QCOMPARE(infra::TextSimilarity::scoreValue(QString(), QStringLiteral("mutex")), 0.0);
    QCOMPARE(infra::TextSimilarity::scoreValue(QStringLiteral("数据竞争"),
                                              QStringLiteral("data race")), 1.0);
}

void TestDedup::detectorFindsExactAndNearDuplicates()
{
    const qint64 subject = newSubject(QStringLiteral("dedup-detect-%1").arg(++m_seq));
    QVERIFY(subject > 0);
    const qint64 a = addKnowledge(subject, QStringLiteral("Mutex"), {});
    const qint64 b = addKnowledge(subject, QStringLiteral("互斥锁"), {});
    const qint64 c = addKnowledge(subject, QStringLiteral("数据竞争与共享数据"), {});
    const qint64 d = addKnowledge(subject, QStringLiteral("数据竞争问题"), {});
    QVERIFY(a > 0 && b > 0 && c > 0 && d > 0);

    QList<domain::KnowledgeNode> nodes;
    QVERIFY(m_repo->listNodes(subject, &nodes).isOk());
    QCOMPARE(nodes.size(), 4);

    domain::DedupOptions options;
    options.suggestThreshold = 0.4;
    const QList<domain::DuplicateCandidate> found = infra::DuplicateDetector::detect(nodes, options);
    QVERIFY(found.size() >= 2);
    bool sawAliasPair = false;
    bool sawNearPair = false;
    for (const domain::DuplicateCandidate &item : found)
    {
        QCOMPARE(item.status, domain::DuplicateStatus::Suggested);
        QCOMPARE(item.algorithm, infra::DuplicateDetector::algorithm());
        QCOMPARE(item.algorithmVersion, infra::DuplicateDetector::version());
        QVERIFY(item.score >= options.suggestThreshold);
        if ((item.sourceId == qMin(a, b) && item.targetId == qMax(a, b)))
            sawAliasPair = sawAliasPair || qAbs(item.score - 1.0) < 1e-9;
        if ((item.sourceId == qMin(c, d) && item.targetId == qMax(c, d)))
            sawNearPair = true;
    }
    QVERIFY(sawAliasPair);
    QVERIFY(sawNearPair);
}

void TestDedup::detectorRespectsThresholdAndCaps()
{
    const qint64 subject = newSubject(QStringLiteral("dedup-cap-%1").arg(++m_seq));
    QVERIFY(subject > 0);
    const qint64 a = addKnowledge(subject, QStringLiteral("互斥锁"), {});
    const qint64 b = addKnowledge(subject, QStringLiteral("Mutex"), {});
    QVERIFY(a > 0 && b > 0);

    QList<domain::KnowledgeNode> nodes;
    QVERIFY(m_repo->listNodes(subject, &nodes).isOk());
    domain::DedupOptions strict;
    strict.suggestThreshold = 1.1;
    QVERIFY(infra::DuplicateDetector::detect(nodes, strict).isEmpty());

    domain::DedupOptions capped;
    capped.suggestThreshold = 0.5;
    capped.maxCandidates = 1;
    capped.maxCandidatesPerSource = 1;
    QCOMPARE(infra::DuplicateDetector::detect(nodes, capped).size(), 1);
}

void TestDedup::perSourceCapCountsBothSides()
{
    // FIX-04 F-20：被 20 个知识点建议为重复的「中心节点」必须同样受限。
    // 中心节点最后创建 → id 最大 → 它永远出现在 target 侧（sourceId 固定取较小 id），
    // 旧实现只按 sourceId 计数，这个节点的建议数会完全没有上限。
    const qint64 subject = newSubject(QStringLiteral("dedup-cap2-%1").arg(++m_seq));
    QVERIFY(subject > 0);
    qint64 maxLeafId = 0;
    for (int i = 0; i < 20; ++i)
    {
        const QString name =
            QStringLiteral("未排序数组查找算法%1").arg(QString(QChar(0x4E00 + i)));
        const qint64 id = addKnowledge(subject, name, {});
        QVERIFY2(id > 0, qPrintable(QStringLiteral("leaf %1 must be created").arg(i)));
        maxLeafId = qMax(maxLeafId, id);
    }
    const qint64 hub = addKnowledge(subject, QStringLiteral("未排序数组查找算法"), {});
    QVERIFY(hub > maxLeafId); // 中心节点必须在 target 侧，否则测不到双向计数

    QList<domain::KnowledgeNode> nodes;
    QVERIFY(m_repo->listNodes(subject, &nodes).isOk());
    domain::DedupOptions options;
    options.suggestThreshold = 0.4;
    options.maxCandidatesPerSource = 3;
    options.maxCandidates = 1000;
    const QList<domain::DuplicateCandidate> found =
        infra::DuplicateDetector::detect(nodes, options);

    int hubPairs = 0;
    for (const domain::DuplicateCandidate &item : found)
    {
        if (item.sourceId == hub || item.targetId == hub)
            ++hubPairs;
    }
    QCOMPARE(hubPairs, 3);
}

void TestDedup::detectedCandidatesArePersisted()
{
    const qint64 subject = newSubject(QStringLiteral("dedup-store-%1").arg(++m_seq));
    QVERIFY(subject > 0);
    QVERIFY(addKnowledge(subject, QStringLiteral("复习间隔"), {QStringLiteral("间隔")}) > 0);
    QVERIFY(addKnowledge(subject, QStringLiteral("review interval"), {}) > 0);

    QList<domain::DuplicateCandidate> found;
    int inserted = 0;
    QVERIFY(m_duplicates->detect(subject, domain::DedupOptions(), &found, &inserted).isOk());
    QCOMPARE(inserted, 1);
    QCOMPARE(found.size(), 1);
    QCOMPARE(found.first().status, domain::DuplicateStatus::Suggested);
    QVERIFY(!found.first().createdAt.isEmpty());

    QList<domain::DuplicateCandidate> stored;
    QVERIFY(m_duplicates->list(subject, -1, &stored).isOk());
    QCOMPARE(stored.size(), 1);
    QCOMPARE(stored.first().id, found.first().id);

    // 重复检测幂等：已存在的 suggested 不会被再次插入。
    inserted = 0;
    QVERIFY(m_duplicates->detect(subject, domain::DedupOptions(), nullptr, &inserted).isOk());
    QCOMPARE(inserted, 0);
}

void TestDedup::rejectedPairIsNotSuggestedAgain()
{
    const qint64 subject = newSubject(QStringLiteral("dedup-reject-%1").arg(++m_seq));
    QVERIFY(subject > 0);
    QVERIFY(addKnowledge(subject, QStringLiteral("临界区"), {}) > 0);
    QVERIFY(addKnowledge(subject, QStringLiteral("critical section"), {}) > 0);

    QList<domain::DuplicateCandidate> found;
    QVERIFY(m_duplicates->detect(subject, domain::DedupOptions(), &found).isOk());
    QCOMPARE(found.size(), 1);
    QVERIFY(m_duplicates->reject(found.first().id).isOk());

    QList<domain::DuplicateCandidate> afterReject;
    QVERIFY(m_duplicates->detect(subject, domain::DedupOptions(), &afterReject).isOk());
    QVERIFY(afterReject.isEmpty());

    QList<domain::DuplicateCandidate> rejected;
    QVERIFY(m_duplicates->list(subject,
                               static_cast<int>(domain::DuplicateStatus::Rejected),
                               &rejected).isOk());
    QCOMPARE(rejected.size(), 1);
    QVERIFY(!rejected.first().reviewedAt.isEmpty());
}

void TestDedup::acceptMergesAndKeepsHistory()
{
    const qint64 subject = newSubject(QStringLiteral("dedup-merge-%1").arg(++m_seq));
    QVERIFY(subject > 0);
    const qint64 source = addKnowledge(subject, QStringLiteral("Mutex"), {});
    const qint64 target = addKnowledge(subject, QStringLiteral("互斥锁"), {});
    QVERIFY(source > 0 && target > 0);
    addEvidence(source, QStringLiteral("原文证据"));
    QCOMPARE(evidenceCount(source), 1);
    QCOMPARE(evidenceCount(target), 0);

    QList<domain::DuplicateCandidate> found;
    QVERIFY(m_duplicates->detect(subject, domain::DedupOptions(), &found).isOk());
    QCOMPARE(found.size(), 1);
    const domain::DuplicateCandidate pair = found.first();
    QCOMPARE(pair.sourceId, qMin(source, target));
    QCOMPARE(pair.targetId, qMax(source, target));

    qint64 mergedInto = 0;
    QVERIFY(m_duplicates->accept(pair.id, &mergedInto).isOk());
    QCOMPARE(mergedInto, pair.targetId);
    QCOMPARE(evidenceCount(pair.targetId), 1);

    domain::KnowledgeNode mergedSource;
    QVERIFY(m_repo->findNode(pair.sourceId, &mergedSource).isOk());
    QCOMPARE(mergedSource.reviewStatus, domain::KnowledgeReviewStatus::Merged);
    QCOMPARE(mergedSource.mergedIntoId, pair.targetId);

    QList<domain::DuplicateCandidate> history;
    QVERIFY(m_duplicates->list(subject, -1, &history).isOk());
    QCOMPARE(history.size(), 1);
    QCOMPARE(history.first().status, domain::DuplicateStatus::Merged);
    QCOMPARE(history.first().mergedIntoId, pair.targetId);

    QList<domain::DuplicateCandidate> afterMerge;
    QVERIFY(m_duplicates->detect(subject, domain::DedupOptions(), &afterMerge).isOk());
    QVERIFY(afterMerge.isEmpty());
}

void TestDedup::symbolBearingTermsAreNotCollapsed()
{
    // FIX-02 F-07：有语义的符号（+ # . /）必须保留在归一结果里。
    // 旧实现把所有非字母数字折叠为空格，「C++」与「C」归一化成同一个键，
    // 相似度直接给 1.00（normalized-exact），越过 suggestThreshold 生成满分「可能重复」。
    QCOMPARE(infra::TermNormalizer::normalize(QStringLiteral("C++")).normalized,
             QStringLiteral("c++"));
    QCOMPARE(infra::TermNormalizer::normalize(QStringLiteral("C#")).normalized,
             QStringLiteral("c#"));
    QCOMPARE(infra::TermNormalizer::normalize(QStringLiteral("F#")).normalized,
             QStringLiteral("f#"));
    QCOMPARE(infra::TermNormalizer::normalize(QStringLiteral(".NET")).normalized,
             QStringLiteral(".net"));
    QCOMPARE(infra::TermNormalizer::normalize(QStringLiteral("C")).normalized,
             QStringLiteral("c"));
    QCOMPARE(infra::TermNormalizer::normalize(QStringLiteral("C++ 多线程")).normalized,
             QStringLiteral("c++ 多线程"));
    // 句末句号是纯标点，仍必须折叠掉
    QCOMPARE(infra::TermNormalizer::normalize(QStringLiteral("线程同步."), false).normalized,
             QStringLiteral("线程同步"));
    QCOMPARE(infra::TermNormalizer::version(), QStringLiteral("b01-norm-v2"));

    const double threshold = domain::DedupOptions().suggestThreshold;
    const struct Pair { const char *left; const char *right; } negatives[] = {
        {"C++", "C"},
        {"C#", "C"},
        {"F#", "F"},
        {".NET", "NET"},
        {"互斥锁", "数据竞争"},
    };
    for (const Pair &item : negatives)
    {
        const QString left = QString::fromUtf8(item.left);
        const QString right = QString::fromUtf8(item.right);
        const domain::SimilarityResult sim = infra::TextSimilarity::score(left, right);
        QVERIFY2(sim.score < threshold,
                 qPrintable(QStringLiteral("%1 vs %2 scored %3 (threshold %4)")
                                .arg(left, right).arg(sim.score).arg(threshold)));
        QVERIFY(sim.reason != QStringLiteral("normalized-exact"));
        QVERIFY(sim.reason != QStringLiteral("alias-exact"));
    }

    // 检测器层面：同主题下的「C++」与「C」不得产生重复候选
    const qint64 subject = newSubject(QStringLiteral("dedup-symbol-%1").arg(++m_seq));
    QVERIFY(subject > 0);
    QVERIFY(addKnowledge(subject, QStringLiteral("C++"), {}) > 0);
    QVERIFY(addKnowledge(subject, QStringLiteral("C"), {}) > 0);

    QList<domain::KnowledgeNode> nodes;
    QVERIFY(m_repo->listNodes(subject, &nodes).isOk());
    QCOMPARE(nodes.size(), 2);
    QVERIFY(infra::DuplicateDetector::detect(nodes, domain::DedupOptions()).isEmpty());
}

void TestDedup::symbolAliasPairIsStillSimilar()
{
    // 正例：「C++ 多线程」与「C++ 并发」是同一术语对（别名）。
    // 修复符号折叠后仍必须被判为相似并进入人工审核队列，不得被误判成两个知识点。
    const domain::SimilarityResult sim = infra::TextSimilarity::score(
        QStringLiteral("C++ 多线程"), QStringLiteral("C++ 并发"));
    QCOMPARE(sim.score, 1.0);
    QCOMPARE(sim.reason, QStringLiteral("alias-exact"));
    QVERIFY(sim.score >= domain::DedupOptions().suggestThreshold);

    const qint64 subject = newSubject(QStringLiteral("dedup-symbol-alias-%1").arg(++m_seq));
    QVERIFY(subject > 0);
    QVERIFY(addKnowledge(subject, QStringLiteral("C++ 多线程"), {}) > 0);
    QVERIFY(addKnowledge(subject, QStringLiteral("C++ 并发"), {}) > 0);

    QList<domain::KnowledgeNode> nodes;
    QVERIFY(m_repo->listNodes(subject, &nodes).isOk());
    QCOMPARE(nodes.size(), 2);
    const QList<domain::DuplicateCandidate> found =
        infra::DuplicateDetector::detect(nodes, domain::DedupOptions());
    QCOMPARE(found.size(), 1);
    QCOMPARE(found.first().score, 1.0);
    QCOMPARE(found.first().status, domain::DuplicateStatus::Suggested);
    QCOMPARE(found.first().algorithmVersion, infra::DuplicateDetector::version());
}

void TestDedup::b00SampleReportsBaselineComparison()
{
    const domain::EvaluationConfusion baseline = kftest::b00BaselineMetrics();
    const QList<domain::TermScore> predicted = kftest::b00Predictions();
    QVERIFY(predicted.size() > 0);

    QList<domain::KnowledgeNode> nodes;
    for (int i = 0; i < predicted.size(); ++i)
    {
        domain::KnowledgeNode node;
        node.id = i + 1;
        node.subjectId = 1;
        node.name = predicted.at(i).term;
        node.reviewStatus = domain::KnowledgeReviewStatus::Candidate;
        nodes.append(node);
    }

    domain::DedupOptions options;
    options.suggestThreshold = 0.95; // 只归一同名/别名候选，不把近义误当重复
    const QList<domain::DuplicateCandidate> pairs = infra::DuplicateDetector::detect(nodes, options);
    QVERIFY(pairs.size() >= 1); // B00 样本含 Mutex / mutex 别名对

    QSet<qint64> suppressed;
    for (const domain::DuplicateCandidate &pair : pairs)
        suppressed.insert(pair.sourceId);

    QList<domain::TermScore> deduped;
    for (int i = 0; i < predicted.size(); ++i)
        if (!suppressed.contains(i + 1))
            deduped.append(predicted.at(i));

    const QList<domain::TermDocument> documents = kftest::b00TermDocuments();
    domain::TermExtractionOptions extraction;
    extraction.minTermFrequency = 2;
    extraction.minCompoundDocs = 2;
    infra::StopWordList stopWords;
    const domain::TermStatistics statistics =
        infra::TermCorpusBuilder::build(documents, extraction, &stopWords);
    const domain::EvaluationConfusion after = infra::EvaluationMetrics::evaluateTerms(
        documents, statistics, deduped, kftest::b00Labels());

    // FIX-05 F-33：这里原本是两条恒真断言
    //   QCOMPARE(deduped.size(), predicted.size() - suppressed.size());
    //   QVERIFY(after.f1() >= 0.0 && after.f1() <= 1.0);
    // 两侧都来自同一构造过程，去重整体失效时仍然通过。改为具体数值：
    // 固定样本 b00-terms-v1 内**只有** Mutex / mutex 一对别名变体。
    qInfo("B01 b00-terms-v1: baseline tp=%d fp=%d fn=%d f1=%.4f | dedup tp=%d fp=%d fn=%d f1=%.4f | pairs=%d",
          baseline.truePositive, baseline.falsePositive, baseline.falseNegative, baseline.f1(),
          after.truePositive, after.falsePositive, after.falseNegative, after.f1(),
          static_cast<int>(pairs.size()));

    QCOMPARE(baseline.truePositive, 5);
    QCOMPARE(baseline.falsePositive, 19);
    QCOMPARE(baseline.falseNegative, 8);

    QCOMPARE(pairs.size(), 1);                       // 恰好一对别名变体
    QCOMPARE(deduped.size(), predicted.size() - 1);   // 恰好移除一个术语
    // 去重压掉一条重复候选：fp 必须减少 1；同时该变体原本是一个正确命中，
    // 因此 tp 也减少 1（术语级 F1 会略降，这是 B00 口径的记录事实，不是回归失败）。
    QCOMPARE(after.falsePositive, baseline.falsePositive - 1);
    QCOMPARE(after.truePositive, baseline.truePositive - 1);
}

void TestDedup::annotatedAliasPairsAreDetected()
{
    // FIX-05 F-33：人工标注的别名对（正例）与反例。
    // 每个正例单独建主题，避免不同标注对之间互相产生额外候选，
    // 断言才能写成确定数字，而不是「>= 0」这类恒真式。
    struct AliasCase
    {
        const char *left;
        const char *right;
    };
    const AliasCase positives[] = {
        {"Mutex", "mutex"},              // 大小写差异
        {"Ｍｕｔｅｘ", "Mutex"},           // 全角折叠
        {"互斥锁", "mutex"},              // 中英别名
        {"C++ 多线程", "C++ 并发"},       // 项目内显式登记的别名对（FIX-02 F-07）
        {"复习间隔", "review interval"},  // 复合词别名
    };

    int detected = 0;
    for (const AliasCase &item : positives)
    {
        const QString left = QString::fromUtf8(item.left);
        const QString right = QString::fromUtf8(item.right);
        const domain::SimilarityResult sim = infra::TextSimilarity::score(left, right);
        QVERIFY2(sim.score >= domain::DedupOptions().suggestThreshold,
                 qPrintable(QStringLiteral("%1 vs %2 scored %3, threshold %4")
                                .arg(left, right)
                                .arg(sim.score)
                                .arg(domain::DedupOptions().suggestThreshold)));

        const qint64 subject = newSubject(QStringLiteral("alias-%1").arg(++m_seq));
        QVERIFY(subject > 0);
        QVERIFY(addKnowledge(subject, left, {}) > 0);
        QVERIFY(addKnowledge(subject, right, {}) > 0);

        QList<domain::KnowledgeNode> nodes;
        QVERIFY(m_repo->listNodes(subject, &nodes).isOk());
        QCOMPARE(nodes.size(), 2);

        const QList<domain::DuplicateCandidate> found =
            infra::DuplicateDetector::detect(nodes, domain::DedupOptions());
        QVERIFY2(found.size() == 1,
                 qPrintable(QStringLiteral("%1 vs %2 produced %3 candidates")
                                .arg(left, right)
                                .arg(found.size())));
        ++detected;
    }
    QCOMPARE(detected, 5); // 5 个标注正例必须全部被识别

    // 反例：语义相关但**不是**同一知识点，不得进入人工审核队列
    const AliasCase negatives[] = {
        {"C++", "C"},                  // 符号折叠会把两者混为一谈（FIX-02 F-07）
        {"互斥锁", "数据竞争"},          // 同一段落里的两个不同概念
        {"复习间隔", "复习引擎"},        // 同一领域的两个不同概念
    };
    for (const AliasCase &item : negatives)
    {
        const QString left = QString::fromUtf8(item.left);
        const QString right = QString::fromUtf8(item.right);
        const qint64 subject = newSubject(QStringLiteral("alias-neg-%1").arg(++m_seq));
        QVERIFY(subject > 0);
        QVERIFY(addKnowledge(subject, left, {}) > 0);
        QVERIFY(addKnowledge(subject, right, {}) > 0);

        QList<domain::KnowledgeNode> nodes;
        QVERIFY(m_repo->listNodes(subject, &nodes).isOk());
        QCOMPARE(nodes.size(), 2);
        QVERIFY2(infra::DuplicateDetector::detect(nodes, domain::DedupOptions()).isEmpty(),
                 qPrintable(QStringLiteral("%1 vs %2 must not be suggested as duplicate")
                                .arg(left, right)));
    }
}

void TestDedup::reviewMissingCandidateReturnsNotFound()
{
    // FIX-03 F-18：对不存在的候选做审核，UPDATE 命中 0 行必须返回 NotFound，
    // 旧实现只判 exec() 会当作成功（错误码被吞）。
    const domain::AppError err = m_duplicates->reject(999999999);
    QCOMPARE(err.code(), domain::ErrorCode::NotFound);
}

QTEST_MAIN(TestDedup)
#include "test_dedup.moc"
