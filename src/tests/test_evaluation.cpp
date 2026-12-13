#include <QtTest/QtTest>

#include <QSqlQuery>
#include <QTemporaryDir>
#include <memory>

#include "Domain/AppPaths.h"
#include "Domain/Evaluation.h"
#include "Infrastructure/DataQualityAudit.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/EvaluationMetrics.h"
#include "Infrastructure/HybridTermExtractor.h"
#include "Infrastructure/RuleTokenizer.h"
#include "Infrastructure/StopWordList.h"
#include "Infrastructure/TermCorpusBuilder.h"

using namespace kf;

/**
 * @brief B00 数据与算法评估：固定样本、确定性指标、阶段一数据质量只读审计。
 *
 * 不修改任何 A07 算法：本套件只测量现有算法的基线，供 B01/B02 对照。
 */
class TestEvaluation : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void confusionMetricsHandleEmptyAndPartialCases();
    void baselineSampleIsReproducible();
    void baselineMetricsStayInValidRange();
    void cleanDatabasePassesQualityAudit();
    void auditDetectsOrphanRows();

private:
    QList<domain::EvaluationDocument> sampleDocuments() const;
    QList<domain::EvaluationLabel> allLabels() const;
    domain::EvaluationConfusion baselineMetrics() const;

    QTemporaryDir m_dir;
    std::unique_ptr<infra::StopWordList> m_stopWords;
    std::unique_ptr<infra::RuleTokenizer> m_tokenizer;
    std::unique_ptr<infra::HybridTermExtractor> m_extractor;
};

void TestEvaluation::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_stopWords = std::make_unique<infra::StopWordList>();
    m_tokenizer = std::make_unique<infra::RuleTokenizer>(*m_stopWords);
    m_extractor = std::make_unique<infra::HybridTermExtractor>();
    QVERIFY(m_stopWords->size() > 100);
}

namespace
{

domain::EvaluationLabel labelIn(const QString &docId, const QString &text, const QString &term,
                                bool isKnowledgePoint = true)
{
    domain::EvaluationLabel label;
    label.docId = docId;
    label.term = term;
    label.start = text.indexOf(term, Qt::CaseInsensitive);
    label.length = term.size();
    label.isKnowledgePoint = isKnowledgePoint;
    return label;
}

} // namespace

QList<domain::EvaluationDocument> TestEvaluation::sampleDocuments() const
{
    const struct Raw
    {
        const char *id;
        const char *text;
        QStringList labels;
    } raw[] = {
        {"d1", "线程同步依赖互斥锁保护共享数据，避免数据竞争。",
         {QStringLiteral("互斥锁"), QStringLiteral("数据竞争"), QStringLiteral("共享数据")}},
        {"d2", "互斥锁通过锁定机制保护共享数据，避免数据竞争。",
         {QStringLiteral("互斥锁"), QStringLiteral("数据竞争"), QStringLiteral("锁定机制")}},
        {"d3", "Mutex protects shared data by locking the critical section.",
         {QStringLiteral("Mutex"), QStringLiteral("critical section")}},
        {"d4", "The mutex protects the shared data inside the critical section.",
         {QStringLiteral("mutex"), QStringLiteral("critical section")}},
        {"d5", "复习引擎根据评分更新复习间隔与难度因子。",
         {QStringLiteral("复习引擎"), QStringLiteral("复习间隔"), QStringLiteral("难度因子")}},
        {"d6", "这是一个噪声页面，包含广告和导航，没有知识点。", {}},
    };

    QList<domain::EvaluationDocument> documents;
    for (const Raw &item : raw)
    {
        const QString text = QString::fromUtf8(item.text);
        domain::EvaluationDocument document;
        document.id = QString::fromUtf8(item.id);
        document.text = text;
        for (const QString &term : item.labels)
            document.labels.append(labelIn(document.id, text, term));
        documents.append(document);
    }
    return documents;
}

QList<domain::EvaluationLabel> TestEvaluation::allLabels() const
{
    QList<domain::EvaluationLabel> labels;
    for (const domain::EvaluationDocument &document : sampleDocuments())
        labels.append(document.labels);
    return labels;
}

domain::EvaluationConfusion TestEvaluation::baselineMetrics() const
{
    const QList<domain::EvaluationDocument> documents = sampleDocuments();
    QList<domain::TermDocument> termDocuments;
    for (const domain::EvaluationDocument &document : documents)
    {
        domain::TermDocument termDocument;
        termDocument.id = document.id;
        termDocument.text = document.text;
        termDocument.tokens = m_tokenizer->tokenize(document.text);
        termDocuments.append(termDocument);
    }

    domain::TermExtractionOptions options;
    options.minTermFrequency = 2;
    options.minCompoundDocs = 2;
    const domain::TermStatistics statistics =
        infra::TermCorpusBuilder::build(termDocuments, options, m_stopWords.get());
    const QList<domain::TermScore> predicted = m_extractor->extract(statistics, options);
    return infra::EvaluationMetrics::evaluateTerms(termDocuments, statistics, predicted,
                                                   allLabels());
}

void TestEvaluation::confusionMetricsHandleEmptyAndPartialCases()
{
    const domain::EvaluationConfusion empty = domain::EvaluationConfusion::fromCounts(0, 0, 0);
    QCOMPARE(empty.precision(), 0.0);
    QCOMPARE(empty.recall(), 0.0);
    QCOMPARE(empty.f1(), 0.0);

    const domain::EvaluationConfusion partial = domain::EvaluationConfusion::fromCounts(8, 2, 0);
    QCOMPARE(partial.precision(), 0.8);
    QCOMPARE(partial.recall(), 1.0);
    QVERIFY(qAbs(partial.f1() - 0.8888888889) < 1e-9); // 2*0.8*1/(0.8+1)

    const domain::EvaluationConfusion none = domain::EvaluationConfusion::fromCounts(0, 3, 4);
    QCOMPARE(none.precision(), 0.0);
    QCOMPARE(none.recall(), 0.0);
    QCOMPARE(none.f1(), 0.0);
}

void TestEvaluation::baselineSampleIsReproducible()
{
    const domain::EvaluationConfusion first = baselineMetrics();
    const domain::EvaluationConfusion second = baselineMetrics();
    QCOMPARE(first.truePositive, second.truePositive);
    QCOMPARE(first.falsePositive, second.falsePositive);
    QCOMPARE(first.falseNegative, second.falseNegative);
    QCOMPARE(first.f1(), second.f1());

    // 样本自身也必须自洽：标注能回切原文，且至少有可评估的正样本。
    int verified = 0;
    for (const domain::EvaluationLabel &label : allLabels())
    {
        for (const domain::EvaluationDocument &document : sampleDocuments())
        {
            if (document.id != label.docId)
                continue;
            QVERIFY(label.start >= 0);
            QCOMPARE(document.text.mid(label.start, label.length), label.term);
            ++verified;
        }
    }
    QCOMPARE(verified, allLabels().size());
}

void TestEvaluation::baselineMetricsStayInValidRange()
{
    const domain::EvaluationConfusion metrics = baselineMetrics();
    QVERIFY(metrics.truePositive >= 0);
    QVERIFY(metrics.falsePositive >= 0);
    QVERIFY(metrics.falseNegative >= 0);
    QVERIFY(metrics.precision() >= 0.0 && metrics.precision() <= 1.0);
    QVERIFY(metrics.recall() >= 0.0 && metrics.recall() <= 1.0);
    QVERIFY(metrics.f1() >= 0.0 && metrics.f1() <= 1.0);
    // B00 只建立基线，不为尚未优化的 A07 算法设虚构阈值。
    qInfo("B00 baseline: tp=%d fp=%d fn=%d precision=%.4f recall=%.4f f1=%.4f",
          metrics.truePositive, metrics.falsePositive, metrics.falseNegative,
          metrics.precision(), metrics.recall(), metrics.f1());
}

void TestEvaluation::cleanDatabasePassesQualityAudit()
{
    infra::Database db;
    QVERIFY(db.open(m_dir.path() + QStringLiteral("/b00-clean.db")).isOk());
    infra::DataQualityReport report;
    QVERIFY(infra::DataQualityAudit::run(db, &report).isOk());
    QCOMPARE(report.schemaVersion, infra::Database::latestSchemaVersion());
    QVERIFY2(report.ok(), qPrintable(report.issues.join(QLatin1Char(';'))));
    QCOMPARE(report.rowCounts.value(QStringLiteral("subjects")), 0);
    QCOMPARE(report.pointsWithoutEvidence, 0);
}

void TestEvaluation::auditDetectsOrphanRows()
{
    infra::Database db;
    QVERIFY(db.open(m_dir.path() + QStringLiteral("/b00-orphan.db")).isOk());
    {
        QSqlQuery q(db.connection());
        QVERIFY(q.exec(QStringLiteral("PRAGMA foreign_keys = OFF")));
        QVERIFY(q.exec(QStringLiteral(
            "INSERT INTO resources (subject_id,title,url,fetched_at,created_at,updated_at) "
            "VALUES (999,'orphan','https://example.invalid/x','t','t','t')")));
        QVERIFY(q.exec(QStringLiteral("PRAGMA foreign_keys = ON")));
    }

    infra::DataQualityReport report;
    QVERIFY(infra::DataQualityAudit::run(db, &report).isOk());
    QVERIFY(report.orphanCounts.value(QStringLiteral("resources.subject")) > 0);
    QVERIFY(!report.ok());
    QVERIFY(report.issues.join(QLatin1Char(';')).contains(QStringLiteral("resources.subject")));
}

QTEST_MAIN(TestEvaluation)
#include "test_evaluation.moc"
