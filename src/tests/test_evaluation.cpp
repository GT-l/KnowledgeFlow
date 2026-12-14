#include <QtTest/QtTest>

#include <QSqlQuery>
#include <QTemporaryDir>
#include <memory>

#include "Domain/AppPaths.h"
#include "Domain/Evaluation.h"
#include "tests/EvaluationSample.h"
#include "Infrastructure/DataQualityAudit.h"
#include "Infrastructure/Database.h"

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
    // ---- FIX-05 F-42：重复审核表的状态分布与孤儿检查 ----
    void auditCoversDuplicateReviewTable();

private:
    QList<domain::EvaluationDocument> sampleDocuments() const;
    QList<domain::EvaluationLabel> allLabels() const;
    domain::EvaluationConfusion baselineMetrics() const;

    QTemporaryDir m_dir;
};

void TestEvaluation::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
}

QList<domain::EvaluationDocument> TestEvaluation::sampleDocuments() const
{
    return kftest::b00Documents();
}

QList<domain::EvaluationLabel> TestEvaluation::allLabels() const
{
    return kftest::b00Labels();
}

domain::EvaluationConfusion TestEvaluation::baselineMetrics() const
{
    return kftest::b00BaselineMetrics();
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

void TestEvaluation::auditCoversDuplicateReviewTable()
{
    // FIX-05 F-42：knowledge_duplicates 必须进审计清单，
    // 且 status 分布与 source/target 孤儿都要有结论。
    infra::Database db;
    QVERIFY(db.open(m_dir.path() + QStringLiteral("/b00-dup-audit.db")).isOk());

    // 空表时四个合法状态仍要出现在报告里（值为 0），
    // 否则「没有记录」与「根本没查」无法区分。
    {
        infra::DataQualityReport empty;
        QVERIFY(infra::DataQualityAudit::run(db, &empty).isOk());
        QVERIFY(empty.rowCounts.contains(QStringLiteral("knowledge_duplicates")));
        QVERIFY2(empty.rowCounts.contains(QStringLiteral("knowledge_classifications")),
                 "B02 分类建议表必须进审计清单");
        QVERIFY2(empty.rowCounts.contains(QStringLiteral("relation_evidence")),
                 "B03 关系证据表必须进审计清单");
        QVERIFY2(empty.rowCounts.contains(QStringLiteral("quiz_papers")),
                 "B09 试卷留痕表必须进审计清单");
        QCOMPARE(empty.rowCounts.value(QStringLiteral("knowledge_duplicates")), 0);
        QCOMPARE(empty.duplicateStatusCounts.size(), 4);
        for (const QString &status : {QStringLiteral("suggested"), QStringLiteral("confirmed"),
                                      QStringLiteral("rejected"), QStringLiteral("merged")})
        {
            QVERIFY2(empty.duplicateStatusCounts.contains(status), qPrintable(status));
            QCOMPARE(empty.duplicateStatusCounts.value(status), 0);
        }
    }

    // 注入一行孤儿建议（source_id 指向不存在的知识点）：外键先关掉，
    // 模拟外键失效后遗留的脏数据（F-23 场景）。
    {
        QSqlQuery q(db.connection());
        QVERIFY(q.exec(QStringLiteral("PRAGMA foreign_keys = OFF")));
        QVERIFY(q.exec(QStringLiteral(
            "INSERT INTO knowledge_duplicates "
            "(subject_id, source_id, target_id, score, created_at) "
            "VALUES (999, 888, 777, 0.9, 't')")));
        QVERIFY(q.exec(QStringLiteral("PRAGMA foreign_keys = ON")));
    }

    infra::DataQualityReport report;
    QVERIFY(infra::DataQualityAudit::run(db, &report).isOk());
    QCOMPARE(report.rowCounts.value(QStringLiteral("knowledge_duplicates")), 1);
    QCOMPARE(report.duplicateStatusCounts.value(QStringLiteral("suggested")), 1);
    QCOMPARE(report.duplicateStatusCounts.value(QStringLiteral("confirmed")), 0);
    QCOMPARE(report.orphanCounts.value(QStringLiteral("duplicates.subject")), 1);
    QCOMPARE(report.orphanCounts.value(QStringLiteral("duplicates.source")), 1);
    QCOMPARE(report.orphanCounts.value(QStringLiteral("duplicates.target")), 1);
    QVERIFY2(!report.ok(), "orphan duplicate rows must fail the audit");
    const QString issues = report.issues.join(QLatin1Char(';'));
    QVERIFY2(issues.contains(QStringLiteral("duplicates.source")), qPrintable(issues));
    QVERIFY2(issues.contains(QStringLiteral("duplicates.target")), qPrintable(issues));
}

QTEST_MAIN(TestEvaluation)
#include "test_evaluation.moc"
