#include <QtTest/QtTest>

#include "TestUiUtils.h"

#include <QComboBox>
#include <QDate>
#include <QFile>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <memory>

#include "Application/ReportService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Domain/Report.h"
#include "Infrastructure/Database.h"
#include "Presentation/MainWindow.h"
#include "Presentation/pages/ReportPage.h"

using namespace kf;

/**
 * @brief D05 学习报告与导出界面测试（L3）。
 *
 * 验收口径：
 *  1. 「学习报告」页接入 C06 ReportService，预览数字来自真实统计；
 *  2. 无答题时正确率显示「样本不足」而非 0%；固定窗口 1/7/30 天；
 *  3. 必须先预览再导出；导出与预览同一份报告，CSV 带 BOM、PDF 为真实 PDF 文件；
 *  4. 导出失败如实提示；归档主题只读但仍可生成报告；服务缺失时诚实提示不可用。
 */
class TestReportUi : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void reportPageIsWiredAndNavigable();
    void reportPageStatesUnavailable();
    void previewShowsRealStatsAndInsufficientAccuracy();
    void archivedSubjectIsLabelledAndReportStillWorks();
    void exportRequiresPreviewAndWritesConsistentFiles();

private:
    qint64 newSubject(const QString &name);
    qint64 addKnowledge(qint64 subjectId, const QString &name);
    qint64 addQuestion(qint64 subjectId, qint64 knowledgeId);
    void addStudy(qint64 knowledgeId, const QDate &date, int seconds);
    void addAnswer(qint64 questionId, const QDate &date, bool correct);
    presentation::AppServices services();

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::SubjectService> m_subjects;
    std::unique_ptr<application::ReportService> m_reports;

    qint64 m_subjectId = 0;
    qint64 m_emptySubjectId = 0;
    qint64 m_archivedSubjectId = 0;
    QDate m_today;
};

void TestReportUi::initTestCase()
{
    QVERIFY(m_dir.isValid());
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>(QStringLiteral("kf-report-ui-test"));
    QVERIFY2(m_db->open(m_dir.path() + QStringLiteral("/report-ui-test.db")).isOk(),
             "test database must open");
    m_subjects = std::make_unique<application::SubjectService>(*m_db);
    m_reports = std::make_unique<application::ReportService>(*m_db);
    m_today = QDate::currentDate();

    m_subjectId = newSubject(QStringLiteral("报告界面主题"));
    QVERIFY(m_subjectId > 0);
    const qint64 knowledgeId = addKnowledge(m_subjectId, QStringLiteral("报告知识点"));
    const qint64 questionId = addQuestion(m_subjectId, knowledgeId);
    QVERIFY(knowledgeId > 0 && questionId > 0);
    addStudy(knowledgeId, m_today, 600); // 10 分钟
    addAnswer(questionId, m_today, true);
    addAnswer(questionId, m_today, true);
    addAnswer(questionId, m_today, false); // 3 题 2 对 → 66.7%

    m_emptySubjectId = newSubject(QStringLiteral("空报告主题"));
    QVERIFY(m_emptySubjectId > 0);

    m_archivedSubjectId = newSubject(QStringLiteral("归档报告主题"));
    QVERIFY(m_archivedSubjectId > 0);
    QVERIFY(m_subjects->archive(m_archivedSubjectId).isOk());
}

qint64 TestReportUi::newSubject(const QString &name)
{
    qint64 id = 0;
    return m_subjects->create(name, QString(), QString(), &id).isOk() ? id : 0;
}

qint64 TestReportUi::addKnowledge(qint64 subjectId, const QString &name)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO knowledge_points "
        "(subject_id,parent_id,name,description,content,difficulty,estimated_minutes,"
        " importance,review_status,keywords,algorithm,algorithm_version,score,confidence,"
        " source_type,sort_order,created_at,updated_at) "
        "VALUES (?,NULL,?,'','',2,20,2,'confirmed','','manual','',0,0,'user',0,?,?)"));
    q.addBindValue(subjectId);
    q.addBindValue(name);
    q.addBindValue(infra::Database::nowIsoUtc());
    q.addBindValue(infra::Database::nowIsoUtc());
    return q.exec() ? q.lastInsertId().toLongLong() : 0;
}

qint64 TestReportUi::addQuestion(qint64 subjectId, qint64 knowledgeId)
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
    return q.exec() ? q.lastInsertId().toLongLong() : 0;
}

void TestReportUi::addStudy(qint64 knowledgeId, const QDate &date, int seconds)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO study_records (knowledge_id,task_id,started_at,completed_at,"
        "duration_seconds,result) VALUES (?,NULL,?,?,?,'')"));
    q.addBindValue(knowledgeId);
    q.addBindValue(date.toString(Qt::ISODate) + QStringLiteral("T09:00:00Z"));
    q.addBindValue(date.toString(Qt::ISODate) + QStringLiteral("T09:30:00Z"));
    q.addBindValue(seconds);
    QVERIFY(q.exec());
}

void TestReportUi::addAnswer(qint64 questionId, const QDate &date, bool correct)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO question_records (question_id,session_id,user_answer,is_correct,"
        "duration_seconds,answered_at) VALUES (?,'','',?,10,?)"));
    q.addBindValue(questionId);
    q.addBindValue(correct ? 1 : 0);
    q.addBindValue(date.toString(Qt::ISODate) + QStringLiteral("T10:00:00Z"));
    QVERIFY(q.exec());
}

presentation::AppServices TestReportUi::services()
{
    presentation::AppServices svc;
    svc.subjects = m_subjects.get();
    svc.report = m_reports.get();
    return svc;
}

void TestReportUi::reportPageIsWiredAndNavigable()
{
    presentation::MainWindow win(services());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));

    const QList<QPushButton *> navButtons =
        win.findChildren<QPushButton *>(QStringLiteral("navItem"));
    QCOMPARE(navButtons.size(), 16);
    bool foundNav = false;
    for (QPushButton *btn : navButtons)
        if (btn->text() == QStringLiteral("学习报告"))
            foundNav = true;
    QVERIFY2(foundNav, "sidebar must offer 学习报告");

    win.navigateTo(presentation::MainWindow::PageReport);
    auto *page = win.findChild<presentation::ReportPage *>();
    QVERIFY2(page != nullptr, "report page must be a real ReportPage");
    QVERIFY(win.findChild<QWidget *>(QStringLiteral("reportPage")) != nullptr);
    QVERIFY(win.findChild<QLabel *>(QStringLiteral("reportUnavailable")) == nullptr);

    auto *combo = win.findChild<QComboBox *>(QStringLiteral("reportSubjectCombo"));
    QVERIFY(combo != nullptr);
    QVERIFY2(combo->findData(m_subjectId) >= 0, "report page must list real subjects");
    auto *period = win.findChild<QComboBox *>(QStringLiteral("reportPeriodCombo"));
    QVERIFY(period != nullptr);
    QCOMPARE(period->count(), 3);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("reportGenerateButton")) != nullptr);
    auto *csv = win.findChild<QPushButton *>(QStringLiteral("reportExportCsvButton"));
    auto *pdf = win.findChild<QPushButton *>(QStringLiteral("reportExportPdfButton"));
    QVERIFY(csv != nullptr && pdf != nullptr);
    QVERIFY2(!csv->isEnabled() && !pdf->isEnabled(),
             "export buttons must stay disabled before preview");
    QVERIFY(win.findChild<QListWidget *>(QStringLiteral("reportRowList")) != nullptr);
    QLabel *summary = win.findChild<QLabel *>(QStringLiteral("reportSummary"));
    QVERIFY(summary != nullptr);
    QVERIFY2(summary->text().contains(QStringLiteral("尚未生成预览")),
             qPrintable(summary->text()));
}

void TestReportUi::reportPageStatesUnavailable()
{
    presentation::MainWindow win(m_subjects.get());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageReport);

    QLabel *unavailable = win.findChild<QLabel *>(QStringLiteral("reportUnavailable"));
    QVERIFY2(unavailable != nullptr, "missing report service must be stated honestly");
    QVERIFY(unavailable->text().contains(QStringLiteral("不可用")));
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("reportGenerateButton")) == nullptr);
}

void TestReportUi::previewShowsRealStatsAndInsufficientAccuracy()
{
    presentation::MainWindow win(services());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageReport);
    auto *page = win.findChild<presentation::ReportPage *>();
    auto *combo = win.findChild<QComboBox *>(QStringLiteral("reportSubjectCombo"));
    auto *period = win.findChild<QComboBox *>(QStringLiteral("reportPeriodCombo"));
    auto *summary = win.findChild<QLabel *>(QStringLiteral("reportSummary"));
    auto *meta = win.findChild<QLabel *>(QStringLiteral("reportMeta"));
    auto *rows = win.findChild<QListWidget *>(QStringLiteral("reportRowList"));
    auto *csv = win.findChild<QPushButton *>(QStringLiteral("reportExportCsvButton"));
    auto *pdf = win.findChild<QPushButton *>(QStringLiteral("reportExportPdfButton"));
    auto *status = win.findChild<QLabel *>(QStringLiteral("reportStatus"));
    QVERIFY(page && combo && period && summary && meta && rows && csv && pdf && status);

    combo->setCurrentIndex(combo->findData(m_subjectId));
    period->setCurrentIndex(period->findData(static_cast<int>(domain::ReportPeriod::Day)));
    QVERIFY2(page->generatePreview(), qPrintable(status->text()));

    QVERIFY2(summary->text().contains(QStringLiteral("日报：1 天")), qPrintable(summary->text()));
    QVERIFY2(summary->text().contains(QStringLiteral("学习 10 分钟")), qPrintable(summary->text()));
    QVERIFY2(summary->text().contains(QStringLiteral("答题 3 题")), qPrintable(summary->text()));
    QVERIFY2(summary->text().contains(QStringLiteral("正确率 66.7%")), qPrintable(summary->text()));
    QVERIFY2(meta->text().contains(QStringLiteral("主题：报告界面主题")), qPrintable(meta->text()));
    QVERIFY2(meta->text().contains(QStringLiteral("薄弱知识点")), qPrintable(meta->text()));
    QVERIFY2(meta->text().contains(QStringLiteral("数据缺口")), qPrintable(meta->text()));
    QCOMPARE(rows->count(), 1);
    QVERIFY2(rows->item(0)->text().contains(QStringLiteral("答题 3（正确 2，正确率 66.7%）")),
             qPrintable(rows->item(0)->text()));
    QVERIFY(csv->isEnabled() && pdf->isEnabled());

    // 切换周期 → 旧预览失效，必须重新生成（导出按钮随之禁用）。
    period->setCurrentIndex(period->findData(static_cast<int>(domain::ReportPeriod::Week)));
    QVERIFY(!csv->isEnabled() && !pdf->isEnabled());
    QVERIFY(summary->text().contains(QStringLiteral("尚未生成预览")));
    QVERIFY(page->generatePreview());
    QVERIFY2(summary->text().contains(QStringLiteral("周报：7 天")), qPrintable(summary->text()));
    QCOMPARE(rows->count(), 7);

    // 空数据主题：正确率必须是「样本不足」，不是 0%。
    combo->setCurrentIndex(combo->findData(m_emptySubjectId));
    period->setCurrentIndex(period->findData(static_cast<int>(domain::ReportPeriod::Day)));
    QVERIFY2(page->generatePreview(), qPrintable(status->text()));
    QVERIFY2(summary->text().contains(QStringLiteral("样本不足")), qPrintable(summary->text()));
    QVERIFY2(summary->text().contains(QStringLiteral("没有答题记录")), qPrintable(summary->text()));
    QVERIFY2(meta->text().contains(QStringLiteral("正确率 样本不足")), qPrintable(meta->text()));
    QVERIFY2(!summary->text().contains(QStringLiteral("0.0%")),
             "empty data must not claim 0% accuracy");
    QCOMPARE(rows->count(), 1);
    QVERIFY2(rows->item(0)->text().contains(QStringLiteral("样本不足")),
             qPrintable(rows->item(0)->text()));
}

void TestReportUi::archivedSubjectIsLabelledAndReportStillWorks()
{
    presentation::MainWindow win(services());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageReport);
    auto *page = win.findChild<presentation::ReportPage *>();
    auto *combo = win.findChild<QComboBox *>(QStringLiteral("reportSubjectCombo"));
    auto *period = win.findChild<QComboBox *>(QStringLiteral("reportPeriodCombo"));
    auto *summary = win.findChild<QLabel *>(QStringLiteral("reportSummary"));
    auto *status = win.findChild<QLabel *>(QStringLiteral("reportStatus"));
    QVERIFY(page && combo && period && summary && status);

    const int archivedIndex = combo->findData(m_archivedSubjectId);
    QVERIFY(archivedIndex >= 0);
    QVERIFY2(combo->itemText(archivedIndex).contains(QStringLiteral("已归档")),
             qPrintable(combo->itemText(archivedIndex)));
    combo->setCurrentIndex(archivedIndex);
    period->setCurrentIndex(period->findData(static_cast<int>(domain::ReportPeriod::Day)));
    // 归档主题只读：读报告允许生成（只读操作）。
    QVERIFY2(page->generatePreview(), qPrintable(status->text()));
    QVERIFY2(summary->text().contains(QStringLiteral("日报：1 天")), qPrintable(summary->text()));
}

void TestReportUi::exportRequiresPreviewAndWritesConsistentFiles()
{
    presentation::MainWindow win(services());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageReport);
    auto *page = win.findChild<presentation::ReportPage *>();
    auto *combo = win.findChild<QComboBox *>(QStringLiteral("reportSubjectCombo"));
    auto *period = win.findChild<QComboBox *>(QStringLiteral("reportPeriodCombo"));
    auto *status = win.findChild<QLabel *>(QStringLiteral("reportStatus"));
    QVERIFY(page && combo && period && status);

    combo->setCurrentIndex(combo->findData(m_subjectId));
    period->setCurrentIndex(period->findData(static_cast<int>(domain::ReportPeriod::Day)));

    // 未生成预览时导出必须被拒。
    const QString csvPath = m_dir.filePath(QStringLiteral("ui-report.csv"));
    QVERIFY(!page->exportCurrent(domain::ExportFormat::Csv, csvPath));
    QVERIFY2(status->text().contains(QStringLiteral("请先生成预览")), qPrintable(status->text()));
    QVERIFY2(!QFile::exists(csvPath), "refused export must not create a file");

    QVERIFY2(page->generatePreview(), qPrintable(status->text()));

    // 导出 CSV：带 UTF-8 BOM，含真实统计与主题名。
    QVERIFY2(page->exportCurrent(domain::ExportFormat::Csv, csvPath), qPrintable(status->text()));
    QVERIFY2(status->text().contains(QStringLiteral("已导出 CSV")), qPrintable(status->text()));
    QVERIFY(status->text().contains(csvPath));
    QCOMPARE(page->lastExportPath(), csvPath);
    QFile csv(csvPath);
    QVERIFY(csv.open(QIODevice::ReadOnly));
    const QByteArray csvBytes = csv.readAll();
    csv.close();
    QVERIFY2(csvBytes.startsWith("\xEF\xBB\xBF"), "CSV must carry UTF-8 BOM");
    const QString csvText = QString::fromUtf8(csvBytes.mid(3));
    QVERIFY2(csvText.contains(QStringLiteral("主题,报告界面主题")), qPrintable(csvText.left(160)));
    QVERIFY(csvText.contains(QStringLiteral("总学习分钟,10")));
    QVERIFY(csvText.contains(QStringLiteral("答题数,3")));
    QVERIFY(csvText.contains(QStringLiteral("正确率,66.7%")));
    QVERIFY(csvText.contains(QStringLiteral("日期,学习分钟")));

    // 导出 PDF：真实 PDF 文件（%PDF- 头 + %%EOF）。
    const QString pdfPath = m_dir.filePath(QStringLiteral("ui-report.pdf"));
    QVERIFY2(page->exportCurrent(domain::ExportFormat::Pdf, pdfPath), qPrintable(status->text()));
    QVERIFY2(status->text().contains(QStringLiteral("已导出 PDF")), qPrintable(status->text()));
    QFile pdf(pdfPath);
    QVERIFY(pdf.open(QIODevice::ReadOnly));
    const QByteArray pdfBytes = pdf.readAll();
    pdf.close();
    QVERIFY(pdfBytes.size() > 0);
    QVERIFY2(pdfBytes.startsWith("%PDF-"), "exported file must be a real PDF");
    QVERIFY2(pdfBytes.contains("%%EOF"), "PDF must be terminated properly");

    // 写不进去的路径必须如实失败，不得伪装成功。
    const QString badPath = m_dir.filePath(QStringLiteral("no-such-dir/ui-report.csv"));
    QVERIFY(!page->exportCurrent(domain::ExportFormat::Csv, badPath));
    QVERIFY2(status->text().contains(QStringLiteral("导出失败")), qPrintable(status->text()));
    QCOMPARE(page->lastExportPath(), pdfPath); // 失败不覆盖上一次成功路径
    QVERIFY(!page->exportCurrent(domain::ExportFormat::Csv, QString()));
    QVERIFY2(status->text().contains(QStringLiteral("未指定导出文件路径")),
             qPrintable(status->text()));
}

QTEST_MAIN(TestReportUi)
#include "test_report_ui.moc"
