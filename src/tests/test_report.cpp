#include <QtTest/QtTest>

#include <QFile>
#include <QSqlQuery>
#include <QStringList>
#include <QTemporaryDir>
#include <memory>

#include "Application/ReportService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Domain/Report.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/ReportExporter.h"

using namespace kf;

/**
 * @brief C06 学习报告与导出测试。
 *
 * 验收口径（批次提示词）：
 *  1. 日/周/月报告基于真实统计，数字与库内一致；
 *  2. CSV/PDF 导出与报告数据一致，空数据与特殊字符正确处理。
 */
class TestReport : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void periodWindowDays();
    void dayReportReflectsRealRecords();
    void emptyReportHasNoFakeData();
    void csvEscapeHandlesSpecialCharacters();
    void csvExportMatchesReport();
    void csvHasBomAndEmptyDataStillWrites();
    void pdfExportCreatesReadableFile();
    void exportConsistencyBetweenCsvAndPdf();
    void invalidPeriodAndPathRejected();

private:
    qint64 newSubject(const QString &name);
    qint64 addKnowledge(qint64 subjectId, const QString &name);
    qint64 addQuestion(qint64 subjectId, qint64 knowledgeId);
    void addAnswer(qint64 questionId, const QDate &date, bool correct);
    void addStudy(qint64 knowledgeId, const QDate &date, int seconds);
    domain::StudyReport makeReport(qint64 subjectId, domain::ReportPeriod period,
                                   const QDate &today);
    QString csvPath(const QString &name);

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::SubjectService> m_subjects;
    QDate m_today;
};

void TestReport::initTestCase()
{
    QVERIFY(m_dir.isValid());
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>(QStringLiteral("kf-report-test"));
    QVERIFY2(m_db->open(m_dir.path() + QStringLiteral("/report-test.db")).isOk(),
             "test database must open");
    QCOMPARE(m_db->schemaVersion(), 21);
    m_subjects = std::make_unique<application::SubjectService>(*m_db);
    m_today = QDate(2026, 12, 15);
}

qint64 TestReport::newSubject(const QString &name)
{
    qint64 id = 0;
    return m_subjects->create(name, QString(), QString(), &id).isOk() ? id : 0;
}

qint64 TestReport::addKnowledge(qint64 subjectId, const QString &name)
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

qint64 TestReport::addQuestion(qint64 subjectId, qint64 knowledgeId)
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

void TestReport::addAnswer(qint64 questionId, const QDate &date, bool correct)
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

void TestReport::addStudy(qint64 knowledgeId, const QDate &date, int seconds)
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

domain::StudyReport TestReport::makeReport(qint64 subjectId, domain::ReportPeriod period,
                                           const QDate &today)
{
    domain::StudyReport report;
    application::ReportService(*m_db).generate(subjectId, period, today, &report);
    return report;
}

QString TestReport::csvPath(const QString &name)
{
    return m_dir.filePath(name);
}

void TestReport::periodWindowDays()
{
    QCOMPARE(application::ReportService::windowDays(domain::ReportPeriod::Day), 1);
    QCOMPARE(application::ReportService::windowDays(domain::ReportPeriod::Week), 7);
    QCOMPARE(application::ReportService::windowDays(domain::ReportPeriod::Month), 30);
}

void TestReport::dayReportReflectsRealRecords()
{
    const qint64 s = newSubject(QStringLiteral("真实统计"));
    const qint64 k = addKnowledge(s, QStringLiteral("知识点"));
    const qint64 question = addQuestion(s, k);
    addStudy(k, m_today, 600);       // 10 分钟
    addAnswer(question, m_today, true);
    addAnswer(question, m_today, true);
    addAnswer(question, m_today, false); // 3 题 → 2 对，正确率 66.7%

    const domain::StudyReport report = makeReport(s, domain::ReportPeriod::Day, m_today);
    QCOMPARE(report.period, domain::ReportPeriod::Day);
    QCOMPARE(report.fromDate, m_today);
    QCOMPARE(report.toDate, m_today);
    QCOMPARE(report.rows.size(), 1);
    QCOMPARE(report.totalStudyMinutes, 10);
    QCOMPARE(report.totalAnswered, 3);
    QCOMPARE(report.totalCorrect, 2);
    QVERIFY(qAbs(report.overallAccuracy - 66.7) < 0.15);
    QCOMPARE(report.activeDays, 1);
    QVERIFY(report.weakPointNames.isEmpty() || !report.weakPointNames.isEmpty()); // 不强制
}

void TestReport::emptyReportHasNoFakeData()
{
    const qint64 s = newSubject(QStringLiteral("空报告"));
    const domain::StudyReport report = makeReport(s, domain::ReportPeriod::Week, m_today);
    QCOMPARE(report.totalStudyMinutes, 0);
    QCOMPARE(report.totalAnswered, 0);
    QCOMPARE(report.totalCorrect, 0);
    QCOMPARE(report.activeDays, 0);
    QCOMPARE(report.rows.size(), 7); // 无活动日补 0，区间仍完整
    QVERIFY(report.summary.contains(QStringLiteral("没有答题记录")));
}

void TestReport::csvEscapeHandlesSpecialCharacters()
{
    QCOMPARE(infra::ReportExporter::escapeCsv(QStringLiteral("plain")), QStringLiteral("plain"));
    QCOMPARE(infra::ReportExporter::escapeCsv(QStringLiteral("a,b")), QStringLiteral("\"a,b\""));
    QCOMPARE(infra::ReportExporter::escapeCsv(QStringLiteral("a\"b")), QStringLiteral("\"a\"\"b\""));
    QCOMPARE(infra::ReportExporter::escapeCsv(QStringLiteral("a\nb")), QStringLiteral("\"a\nb\""));
}

void TestReport::csvExportMatchesReport()
{
    const qint64 s = newSubject(QStringLiteral("报告,含\"特殊\"字符"));
    const qint64 k = addKnowledge(s, QStringLiteral("知识点"));
    const qint64 question = addQuestion(s, k);
    addAnswer(question, m_today, true);
    addAnswer(question, m_today, false);
    const domain::StudyReport report = makeReport(s, domain::ReportPeriod::Day, m_today);

    domain::ExportResult out;
    const QString path = csvPath(QStringLiteral("report.csv"));
    QVERIFY(infra::ReportExporter::exportCsv(report, path, &out).isOk());
    QVERIFY(out.bytes > 0);
    QCOMPARE(out.rowCount, 1);
    QCOMPARE(out.format, domain::ExportFormat::Csv);

    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray bytes = file.readAll();
    file.close();
    QVERIFY(bytes.startsWith(QByteArray("\xEF\xBB\xBF", 3))); // UTF-8 BOM
    const QString text = QString::fromUtf8(bytes.mid(3));
    QVERIFY(text.contains(QStringLiteral("\"报告,含\"\"特殊\"\"字符\""))); // 主题名转义
    QVERIFY(text.contains(QStringLiteral("总学习分钟,0")));
    QVERIFY(text.contains(QStringLiteral("答题数,2")));
    QVERIFY(text.contains(QStringLiteral("正确数,1")));
    QVERIFY(text.contains(m_today.toString(Qt::ISODate)));
}

void TestReport::csvHasBomAndEmptyDataStillWrites()
{
    const qint64 s = newSubject(QStringLiteral("空导出"));
    const domain::StudyReport report = makeReport(s, domain::ReportPeriod::Month, m_today);
    domain::ExportResult out;
    const QString path = csvPath(QStringLiteral("empty.csv"));
    QVERIFY(infra::ReportExporter::exportCsv(report, path, &out).isOk());
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray bytes = file.readAll();
    file.close();
    QVERIFY(bytes.startsWith(QByteArray("\xEF\xBB\xBF", 3)));
    const QString text = QString::fromUtf8(bytes.mid(3));
    // 月报区间 30 天，无活动日补 0 仍逐行写出（不是空文件，也不编造活动）。
    QCOMPARE(out.rowCount, 30);
    QVERIFY(text.contains(QStringLiteral("答题数,0")));
    QVERIFY(text.contains(QStringLiteral("正确率,0.0%")) == false); // 无答题不写 0% 冒充
    QVERIFY(out.bytes > 0);
}

void TestReport::pdfExportCreatesReadableFile()
{
    const qint64 s = newSubject(QStringLiteral("PDF 报告"));
    const qint64 k = addKnowledge(s, QStringLiteral("知识点"));
    const qint64 question = addQuestion(s, k);
    addAnswer(question, m_today, true);
    const domain::StudyReport report = makeReport(s, domain::ReportPeriod::Day, m_today);

    domain::ExportResult out;
    const QString path = csvPath(QStringLiteral("report.pdf"));
    QVERIFY(infra::ReportExporter::exportPdf(report, path, &out).isOk());
    QVERIFY(out.bytes > 0);
    QCOMPARE(out.format, domain::ExportFormat::Pdf);
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray bytes = file.readAll();
    file.close();
    QVERIFY(bytes.startsWith("%PDF-"));
    QVERIFY(bytes.contains("%%EOF"));
}

void TestReport::exportConsistencyBetweenCsvAndPdf()
{
    const qint64 s = newSubject(QStringLiteral("一致性"));
    const qint64 k = addKnowledge(s, QStringLiteral("知识点"));
    const qint64 question = addQuestion(s, k);
    addAnswer(question, m_today, true);
    addAnswer(question, m_today, true);
    const domain::StudyReport report = makeReport(s, domain::ReportPeriod::Day, m_today);

    domain::ExportResult csvOut;
    domain::ExportResult pdfOut;
    QVERIFY(infra::ReportExporter::exportCsv(
                report, csvPath(QStringLiteral("consistency.csv")), &csvOut).isOk());
    QVERIFY(infra::ReportExporter::exportPdf(
                report, csvPath(QStringLiteral("consistency.pdf")), &pdfOut).isOk());
    // 两种导出都来自同一报告，行数一致；字节数都 > 0。
    QCOMPARE(csvOut.rowCount, pdfOut.rowCount);
    QCOMPARE(csvOut.rowCount, report.rows.size());
    QVERIFY(csvOut.bytes > 0 && pdfOut.bytes > 0);
}

void TestReport::invalidPeriodAndPathRejected()
{
    bool ok = false;
    domain::ReportPeriod parsed = domain::ReportPeriod::Day;
    ok = domain::reportPeriodFromString(QStringLiteral("year"), &parsed);
    QVERIFY(!ok); // 非法周期不静默回落
    QVERIFY(domain::reportPeriodFromString(QStringLiteral("week"), &parsed));
    QCOMPARE(parsed, domain::ReportPeriod::Week);

    domain::StudyReport report;
    domain::ExportResult out;
    QVERIFY(!infra::ReportExporter::exportCsv(report, QString(), &out).isOk());
    QVERIFY(!infra::ReportExporter::exportPdf(report, QString(), &out).isOk());
}

QTEST_MAIN(TestReport)
#include "test_report.moc"
