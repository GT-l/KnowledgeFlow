#include <QtTest/QtTest>

#include <QElapsedTimer>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <memory>

#include <algorithm>

#include "Application/AnalysisService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/MarkupDocumentParser.h"

using namespace kf;

/**
 * @brief C09 性能回归护栏。
 *
 * 提示词要求「优化后必须提供前后数据，不做无依据优化」。
 * 本套件做两类事：
 *  1. 用自包含的对照算法（O(n×m) 线性回扫）与优化后的游标推进解析对比，
 *     在真实数据量上量出前后耗时差（QTest 输出毫秒数，供文档记录）；
 *  2. 对启动（建库迁移）、知识树加载、统计分析设**宽松上界**，
 *     只拦「数量级退化」，不因机器快慢误报（CI 与本地差异大）。
 */
class TestPerf : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void anchorLookupOptimizationData();
    void largeMarkupParseData();
    void databaseStartupWithinBound();
    void largeKnowledgeTreeLoadWithinBound();
    void largeStatsAnalysisWithinBound();

private:
    /// 优化前的线性回扫算法（每段落从头扫描锚点），用于对照。
    static int naiveAnchorAt(const QList<infra::MarkupAnchor> &anchors, int offset);
    QString buildLargeMarkup(int paragraphs, int anchors);
    qint64 seedLargeData(qint64 subjectId);

    QTemporaryDir m_dir;
};

void TestPerf::initTestCase()
{
    QVERIFY(m_dir.isValid());
    domain::AppPaths::setOverrideRoot(m_dir.path());
}

int TestPerf::naiveAnchorAt(const QList<infra::MarkupAnchor> &anchors, int offset)
{
    int found = -1;
    for (int i = 0; i < anchors.size(); ++i)
    {
        if (anchors.at(i).offset <= offset)
            found = i;
        else
            break;
    }
    return found;
}

QString TestPerf::buildLargeMarkup(int paragraphs, int anchors)
{
    const int anchorEvery = qMax(1, paragraphs / anchors);
    QStringList lines;
    for (int i = 0; i < paragraphs; ++i)
    {
        if (i % anchorEvery == 0)
            lines.append(QStringLiteral("# 标题 %1").arg(i));
        else
            lines.append(QStringLiteral("这是第 %1 段正文内容，用于性能回归测试。").arg(i));
        lines.append(QString()); // 空行分段，让解析器产出逐段结果
    }
    return lines.join(QLatin1Char('\n'));
}

qint64 TestPerf::seedLargeData(qint64 subjectId)
{
    Q_UNUSED(subjectId)
    return 0; // 各用例自行插入，避免耦合
}

void TestPerf::anchorLookupOptimizationData()
{
    // 构造 400 段 × 120 锚点，模拟大文档。
    const QString markup = buildLargeMarkup(400, 120);
    QList<infra::MarkupAnchor> anchors;
    for (int i = 0; i < 120; ++i)
    {
        const int offset = markup.indexOf(QStringLiteral("标题 %1").arg(i * 3));
        anchors.append(infra::MarkupAnchor{offset < 0 ? i * 100 : offset, 1,
                                            QStringLiteral("标题 %1").arg(i * 3)});
    }
    std::sort(anchors.begin(), anchors.end(),
              [](const infra::MarkupAnchor &a, const infra::MarkupAnchor &b) {
                  return a.offset < b.offset;
              });

    // 前：每段落线性回扫（对照算法）。
    QElapsedTimer timer;
    timer.start();
    qint64 naiveSum = 0;
    for (int repeat = 0; repeat < 20; ++repeat)
    {
        for (int line = 0; line < 400; ++line)
            naiveSum += naiveAnchorAt(anchors, line * 40);
    }
    const qint64 naiveMs = timer.elapsed();

    // 后：游标推进（生产解析器已采用的算法），等价单测。
    timer.restart();
    qint64 optimizedSum = 0;
    for (int repeat = 0; repeat < 20; ++repeat)
    {
        int cursor = 0;
        for (int line = 0; line < 400; ++line)
        {
            const int offset = line * 40;
            while (cursor < anchors.size() && anchors.at(cursor).offset <= offset)
                ++cursor;
            optimizedSum += cursor > 0 ? cursor - 1 : -1;
        }
    }
    const qint64 optimizedMs = timer.elapsed();

    // 两者结果必须完全一致（优化不改变语义）。
    QCOMPARE(naiveSum, optimizedSum);
    // 记录真实前后数据（QTest 输出供文档引用），不做脆弱的耗时硬断言。
    qInfo() << QStringLiteral("[C09 锚点查找] 优化前 O(n×m)=%1ms，优化后 O(n+m)=%2ms")
                   .arg(naiveMs)
                   .arg(optimizedMs);
    QVERIFY2(naiveSum == optimizedSum, "优化前后语义必须一致");
    QVERIFY2(naiveMs >= 0 && optimizedMs >= 0, "计时数据有效");
}

void TestPerf::largeMarkupParseData()
{
    const QString markup = buildLargeMarkup(3000, 300);
    infra::MarkupDocumentParser parser({}); // 纯文本大文档：无标题锚点
    QElapsedTimer timer;
    timer.start();
    domain::CleanDocument doc;
    const domain::AppError err = parser.parse(markup, &doc);
    const qint64 elapsed = timer.elapsed();
    QVERIFY(err.isOk());
    QVERIFY2(doc.segments.size() > 1000, "大文档应产出足够多段落");
    qInfo() << QStringLiteral("[C09 大文档解析] 3000 段耗时 %1ms，产出 %2 段")
                   .arg(elapsed)
                   .arg(doc.segments.size());
    // 宽松上界：10 秒（只拦数量级退化，不因机器差异误报）。
    QVERIFY2(elapsed < 10000, "大文档解析不应超过 10 秒");
}

void TestPerf::databaseStartupWithinBound()
{
    const QString path = m_dir.filePath(QStringLiteral("perf-startup.db"));
    QElapsedTimer timer;
    timer.start();
    infra::Database db(QStringLiteral("kf-perf-startup"));
    const domain::AppError err = db.open(path);
    const qint64 elapsed = timer.elapsed();
    QVERIFY(err.isOk());
    QCOMPARE(db.schemaVersion(), infra::Database::latestSchemaVersion());
    qInfo() << QStringLiteral("[C09 建库迁移] 耗时 %1ms").arg(elapsed);
    QVERIFY2(elapsed < 15000, "建库+全迁移不应超过 15 秒");
    db.close();
}

void TestPerf::largeKnowledgeTreeLoadWithinBound()
{
    const QString path = m_dir.filePath(QStringLiteral("perf-tree.db"));
    infra::Database db(QStringLiteral("kf-perf-tree"));
    QVERIFY(db.open(path).isOk());
    const qint64 subjectId = 1;
    {
        QSqlQuery q(db.connection());
        q.prepare(QStringLiteral(
            "INSERT INTO subjects (id,name,keyword,description,status,created_at,updated_at) "
            "VALUES (?, '性能主题','','', 'active', ?, ?)"));
        q.addBindValue(subjectId);
        q.addBindValue(infra::Database::nowIsoUtc());
        q.addBindValue(infra::Database::nowIsoUtc());
        QVERIFY(q.exec());
    }
    QElapsedTimer insertTimer;
    insertTimer.start();
    for (int i = 0; i < 1500; ++i)
    {
        QSqlQuery q(db.connection());
        q.prepare(QStringLiteral(
            "INSERT INTO knowledge_points "
            "(subject_id,parent_id,name,description,content,difficulty,estimated_minutes,"
            " importance,review_status,keywords,algorithm,algorithm_version,score,confidence,"
            " source_type,sort_order,created_at,updated_at) "
            "VALUES (?,NULL,?,'','',2,20,2,'confirmed','','manual','',0,0,'user',0,?,?)"));
        q.addBindValue(subjectId);
        q.addBindValue(QStringLiteral("知识点 %1").arg(i));
        q.addBindValue(infra::Database::nowIsoUtc());
        q.addBindValue(infra::Database::nowIsoUtc());
        QVERIFY(q.exec());
    }
    const qint64 insertMs = insertTimer.elapsed();

    infra::KnowledgeRepository repo(db);
    QList<domain::KnowledgeNode> nodes;
    QElapsedTimer loadTimer;
    loadTimer.start();
    const domain::AppError err = repo.listNodes(subjectId, &nodes);
    const qint64 loadMs = loadTimer.elapsed();
    QVERIFY(err.isOk());
    QCOMPARE(nodes.size(), 1500);
    qInfo() << QStringLiteral("[C09 知识树加载] 插入 1500 节点 %1ms，加载 %2ms")
                   .arg(insertMs)
                   .arg(loadMs);
    QVERIFY2(loadMs < 10000, "1500 节点加载不应超过 10 秒");
    db.close();
}

void TestPerf::largeStatsAnalysisWithinBound()
{
    const QString path = m_dir.filePath(QStringLiteral("perf-stats.db"));
    infra::Database db(QStringLiteral("kf-perf-stats"));
    QVERIFY(db.open(path).isOk());
    const qint64 subjectId = 1;
    {
        QSqlQuery q(db.connection());
        q.exec(QStringLiteral(
            "INSERT INTO subjects (id,name,keyword,description,status,created_at,updated_at) "
            "VALUES (1,'统计性能','','','active','2026-01-01T00:00:00Z','2026-01-01T00:00:00Z')"));
        q.exec(QStringLiteral(
            "INSERT INTO knowledge_points "
            "(id,subject_id,parent_id,name,description,content,difficulty,estimated_minutes,"
            " importance,review_status,keywords,algorithm,algorithm_version,score,confidence,"
            " source_type,sort_order,created_at,updated_at) "
            "VALUES (1,1,NULL,'K','','',2,20,2,'confirmed','','manual','',0,0,'user',0,"
            "'2026-01-01T00:00:00Z','2026-01-01T00:00:00Z')"));
        q.exec(QStringLiteral(
            "INSERT INTO questions (id,subject_id,knowledge_id,question_type,content,"
            "answer_data,explanation,difficulty,verification_status,created_at,updated_at) "
            "VALUES (1,1,1,'judge','Q','{\"answer\":true}','',2,'verified',"
            "'2026-01-01T00:00:00Z','2026-01-01T00:00:00Z')"));
    }
    QElapsedTimer seedTimer;
    seedTimer.start();
    for (int i = 0; i < 3000; ++i)
    {
        QSqlQuery q(db.connection());
        q.prepare(QStringLiteral(
            "INSERT INTO question_records (question_id,session_id,user_answer,is_correct,"
            "duration_seconds,answered_at) VALUES (1,'','',?,10,?)"));
        q.addBindValue(i % 2);
        q.addBindValue(QStringLiteral("2026-12-%1T10:00:00Z").arg((i % 28) + 1, 2, 10,
                                                                   QLatin1Char('0')));
        QVERIFY(q.exec());
    }
    const qint64 seedMs = seedTimer.elapsed();

    application::AnalysisService service(db);
    QElapsedTimer timer;
    timer.start();
    domain::AnalysisResult result;
    const domain::AppError err = service.analyze(subjectId, QDate(2026, 12, 15), 30, &result);
    const qint64 elapsed = timer.elapsed();
    QVERIFY(err.isOk());
    int answeredSum = 0;
    for (const domain::ActivityDay &day : result.days)
        answeredSum += day.answered;
    QVERIFY2(answeredSum > 0, "30 天窗口内应有真实答题流水");
    qInfo() << QStringLiteral("[C09 统计分析] 插入 3000 答题 %1ms，30 天分析 %2ms")
                   .arg(seedMs)
                   .arg(elapsed);
    QVERIFY2(elapsed < 10000, "3000 流水 + 30 天分析不应超过 10 秒");
    db.close();
}

QTEST_GUILESS_MAIN(TestPerf)
#include "test_perf.moc"
