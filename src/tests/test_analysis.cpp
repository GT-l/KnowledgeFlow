#include <QtTest/QtTest>

#include "TestUiUtils.h"

#include <QComboBox>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QSqlQuery>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <memory>

#include "Application/AnalysisService.h"
#include "Application/KnowledgeService.h"
#include "Application/LearningService.h"
#include "Application/MasteryService.h"
#include "Application/ReviewService.h"
#include "Application/StatsService.h"
#include "Application/StudyPlanService.h"
#include "Application/SubjectService.h"
#include "Domain/Analysis.h"
#include "Domain/AppPaths.h"
#include "Domain/Mastery.h"
#include "Infrastructure/Database.h"
#include "Presentation/MainWindow.h"
#include "Presentation/pages/ActivityHeatmap.h"

using namespace kf;

/**
 * @brief B10 学习分析可视化测试。
 *
 * 验收口径：
 *  1. 热力图 = 真实记录聚合（学习时长 / 完成任务 / 答题），无活动日补 0 属事实；
 *  2. 趋势只画答题正确率，样本不足的日期不出点，缺口写进说法里；
 *  3. 薄弱项复用 B07 判定，分析层不另立「薄弱」标准；
 *  4. 没有数据时如实说「没有」，不显示 0% 或空曲线冒充统计；
 *  5. 五个原占位页（我的学习/计划/今日/错题本/统计）接入真实服务后，
 *     页面上不得再出现「尚未实现」，服务缺失时必须说「不可用」。
 */
class TestAnalysis : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    // ---- 服务层 ----
    void emptyRangeReportsNoActivityHonestly();
    void heatmapAggregatesStudyTasksAndAnswers();
    void accuracyTrendSkipsLowSampleDays();
    void weakPointsUseMasteryDefinition();
    void reviewGapIsReportedUntilEnrolled();
    void invalidArgumentsAreRejected();
    void analysisIsStableAcrossServiceInstances();

    // ---- 界面层 ----
    void learningPagesAreWiredAndNotPlaceholders();
    void planPageGeneratesPlanWithMetrics();
    void todayPageStartsAndCompletesTask();
    void planPageDeleteButtonsExistAndClearPlans();
    void planPageGoStudyNavigatesToTodayWithPlanPreset();
    void statsPageShowsHeatmapAndGaps();
    void statsPageStatesServiceUnavailable();

private:
    qint64 newSubject(const QString &name);
    qint64 addKnowledge(qint64 subjectId, const QString &name, int minutes = 15,
                        int importance = 2);
    qint64 addJudgeQuestion(qint64 subjectId, qint64 knowledgeId);
    void addAnswer(qint64 questionId, const QDate &date, bool correct);
    void addStudyRecord(qint64 subjectId, qint64 knowledgeId, const QDate &date, int seconds);
    presentation::AppServices allServices();

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::SubjectService> m_subjects;
    std::unique_ptr<application::KnowledgeService> m_knowledge;
    std::unique_ptr<application::StudyPlanService> m_plans;
    std::unique_ptr<application::LearningService> m_learning;
    std::unique_ptr<application::StatsService> m_stats;
    std::unique_ptr<application::ReviewService> m_review;
    std::unique_ptr<application::MasteryService> m_mastery;
    std::unique_ptr<application::AnalysisService> m_analysis;
};

void TestAnalysis::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>(QStringLiteral("kf-analysis-test"));
    QVERIFY2(m_db->open(m_dir.path() + QStringLiteral("/analysis-test.db")).isOk(),
             "test database must open");
    m_subjects = std::make_unique<application::SubjectService>(*m_db);
    m_knowledge = std::make_unique<application::KnowledgeService>(*m_db);
    m_plans = std::make_unique<application::StudyPlanService>(*m_db);
    m_learning = std::make_unique<application::LearningService>(*m_db);
    m_stats = std::make_unique<application::StatsService>(*m_db);
    m_review = std::make_unique<application::ReviewService>(*m_db);
    m_mastery = std::make_unique<application::MasteryService>(*m_db);
    m_analysis = std::make_unique<application::AnalysisService>(*m_db);
}

qint64 TestAnalysis::newSubject(const QString &name)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO subjects (name,keyword,description,status,created_at,updated_at) "
        "VALUES (?, '', '', 'active', ?, ?)"));
    q.addBindValue(name);
    q.addBindValue(infra::Database::nowIsoUtc());
    q.addBindValue(infra::Database::nowIsoUtc());
    return q.exec() ? q.lastInsertId().toLongLong() : 0;
}

qint64 TestAnalysis::addKnowledge(qint64 subjectId, const QString &name, int minutes,
                                  int importance)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO knowledge_points "
        "(subject_id,parent_id,name,description,content,difficulty,estimated_minutes,"
        " importance,review_status,keywords,algorithm,algorithm_version,score,confidence,"
        " source_type,sort_order,created_at,updated_at) "
        "VALUES (?,NULL,?,'','',2,?,?,'confirmed','','manual','',0,0,'user',0,?,?)"));
    q.addBindValue(subjectId);
    q.addBindValue(name);
    q.addBindValue(minutes);
    q.addBindValue(importance);
    q.addBindValue(infra::Database::nowIsoUtc());
    q.addBindValue(infra::Database::nowIsoUtc());
    return q.exec() ? q.lastInsertId().toLongLong() : 0;
}

qint64 TestAnalysis::addJudgeQuestion(qint64 subjectId, qint64 knowledgeId)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO questions (subject_id,knowledge_id,question_type,content,answer_data,"
        "explanation,difficulty,verification_status,created_at,updated_at) "
        "VALUES (?,?,'judge','分析测试题目','{\"answer\":true}','',2,'verified',?,?)"));
    q.addBindValue(subjectId);
    q.addBindValue(knowledgeId);
    q.addBindValue(infra::Database::nowIsoUtc());
    q.addBindValue(infra::Database::nowIsoUtc());
    return q.exec() ? q.lastInsertId().toLongLong() : 0;
}

void TestAnalysis::addAnswer(qint64 questionId, const QDate &date, bool correct)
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

void TestAnalysis::addStudyRecord(qint64 subjectId, qint64 knowledgeId, const QDate &date,
                                  int seconds)
{
    Q_UNUSED(subjectId);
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

presentation::AppServices TestAnalysis::allServices()
{
    presentation::AppServices services;
    services.subjects = m_subjects.get();
    services.knowledge = m_knowledge.get();
    services.plans = m_plans.get();
    services.learning = m_learning.get();
    services.stats = m_stats.get();
    services.review = m_review.get();
    services.mastery = m_mastery.get();
    services.analysis = m_analysis.get();
    return services;
}

void TestAnalysis::emptyRangeReportsNoActivityHonestly()
{
    const qint64 subjectId = newSubject(QStringLiteral("空数据分析主题"));
    QVERIFY(subjectId > 0);
    QVERIFY(addKnowledge(subjectId, QStringLiteral("唯一知识点")) > 0);

    domain::AnalysisResult result;
    const QDate today(2026, 12, 14);
    const domain::AppError err = m_analysis->analyze(subjectId, today, 30, &result);
    QVERIFY2(err.isOk(), qPrintable(err.message()));

    QCOMPARE(result.days.size(), 30);
    QCOMPARE(result.fromDate, QDate(2026, 11, 15));
    QCOMPARE(result.toDate, today);
    QCOMPARE(result.activeDays, 0);
    QCOMPARE(result.totalStudyMinutes, 0);
    QCOMPARE(result.maxStudyMinutes, 0);
    QVERIFY(result.accuracyTrend.isEmpty());
    QVERIFY(result.weakPoints.isEmpty());

    // 没有数据必须明说「没有」，不能让用户以为是加载失败或统计为 0。
    bool saysNoActivity = false;
    for (const QString &gap : result.gaps)
    {
        if (gap.contains(QStringLiteral("没有已完成的学习记录")))
            saysNoActivity = true;
    }
    QVERIFY2(saysNoActivity, "空数据必须如实说明没有任何记录");

    // 所有日期都是 0，且是「确定没有活动」而不是缺失日期。
    for (const domain::ActivityDay &day : result.days)
    {
        QCOMPARE(day.studyMinutes, 0);
        QCOMPARE(day.answered, 0);
        QVERIFY(day.date.isValid());
    }
    QCOMPARE(result.algorithmVersion, QStringLiteral("b10-analysis-v1"));
}

void TestAnalysis::heatmapAggregatesStudyTasksAndAnswers()
{
    const qint64 subjectId = newSubject(QStringLiteral("热力图聚合主题"));
    const qint64 knowledgeId = addKnowledge(subjectId, QStringLiteral("聚合知识点"));
    QVERIFY(knowledgeId > 0);

    const QDate today(2026, 12, 14);
    addStudyRecord(subjectId, knowledgeId, today, 600);            // 10 分钟
    addStudyRecord(subjectId, knowledgeId, today.addDays(-2), 120); // 2 分钟
    addStudyRecord(subjectId, knowledgeId, today.addDays(-40), 300); // 区间外

    const qint64 questionId = addJudgeQuestion(subjectId, knowledgeId);
    QVERIFY(questionId > 0);
    addAnswer(questionId, today, true);
    addAnswer(questionId, today, true);
    addAnswer(questionId, today, false);

    domain::AnalysisResult result;
    const domain::AppError err = m_analysis->analyze(subjectId, today, 30, &result);
    QVERIFY2(err.isOk(), qPrintable(err.message()));

    QCOMPARE(result.days.size(), 30);
    QCOMPARE(result.totalStudyMinutes, 12);       // 10 + 2
    QCOMPARE(result.maxStudyMinutes, 10);
    QCOMPARE(result.activeDays, 2);               // 今天与两天前（各含记录）
    QCOMPARE(result.totalCompletedTasks, 0);

    const domain::ActivityDay todayRow = result.days.last();
    QCOMPARE(todayRow.date, today);
    QCOMPARE(todayRow.studySeconds, 600);
    QCOMPARE(todayRow.studyMinutes, 10);
    QCOMPARE(todayRow.answered, 3);
    QCOMPARE(todayRow.correct, 2);

    // 区间外的 5 分钟不得计入（否则热力图与统计会互相矛盾）。
    QCOMPARE(result.totalStudyMinutes, 12);
}

void TestAnalysis::accuracyTrendSkipsLowSampleDays()
{
    const qint64 subjectId = newSubject(QStringLiteral("趋势样本主题"));
    const qint64 knowledgeId = addKnowledge(subjectId, QStringLiteral("趋势知识点"));
    const qint64 questionId = addJudgeQuestion(subjectId, knowledgeId);
    QVERIFY(questionId > 0);

    const QDate today(2026, 12, 14);
    // 3 次样本（2 对 1 错）→ 出点
    addAnswer(questionId, today.addDays(-1), true);
    addAnswer(questionId, today.addDays(-1), true);
    addAnswer(questionId, today.addDays(-1), false);
    // 2 次样本 → 不出点，且必须登记缺口
    addAnswer(questionId, today.addDays(-3), true);
    addAnswer(questionId, today.addDays(-3), false);

    domain::AnalysisResult result;
    QVERIFY(m_analysis->analyze(subjectId, today, 30, &result).isOk());

    QCOMPARE(result.accuracyTrend.size(), 1);
    const domain::AccuracyPoint point = result.accuracyTrend.first();
    QCOMPARE(point.date, today.addDays(-1));
    QCOMPARE(point.answered, 3);
    QCOMPARE(point.correct, 2);
    QVERIFY(qAbs(point.accuracyPercent - 66.6667) < 0.01);

    bool saysSkipped = false;
    for (const QString &gap : result.gaps)
    {
        if (gap.contains(QStringLiteral("不足 3 次")))
            saysSkipped = true;
    }
    QVERIFY2(saysSkipped, "样本不足的日期必须如实说明被跳过");
}

void TestAnalysis::weakPointsUseMasteryDefinition()
{
    const qint64 subjectId = newSubject(QStringLiteral("薄弱项判定主题"));
    const qint64 weakId = addKnowledge(subjectId, QStringLiteral("薄弱知识点"));
    const qint64 strongId = addKnowledge(subjectId, QStringLiteral("牢固知识点"));
    const qint64 weakQuestion = addJudgeQuestion(subjectId, weakId);
    const qint64 strongQuestion = addJudgeQuestion(subjectId, strongId);

    const QDate today(2026, 12, 14);
    for (int i = 0; i < 5; ++i)
        addAnswer(weakQuestion, today.addDays(-1), false);
    for (int i = 0; i < 6; ++i)
        addAnswer(strongQuestion, today.addDays(-1), true);

    domain::MasteryResult computed;
    QVERIFY2(m_mastery->compute(subjectId, today, domain::MasteryOptions(), &computed).isOk(),
             "掌握度必须先算出来，分析层只读取结论");

    domain::AnalysisResult result;
    QVERIFY(m_analysis->analyze(subjectId, today, 30, &result).isOk());

    QCOMPARE(result.weakPoints.size(), 1);
    QCOMPARE(result.weakPoints.first().knowledgeId, weakId);
    QVERIFY(result.weakPoints.first().score < 0.55);
    QVERIFY2(!result.weakPoints.first().uncertain,
             "证据不足的知识点不该出现在薄弱项里");
}

void TestAnalysis::reviewGapIsReportedUntilEnrolled()
{
    const qint64 subjectId = newSubject(QStringLiteral("复习统计主题"));
    const qint64 knowledgeId = addKnowledge(subjectId, QStringLiteral("复习知识点"));
    QVERIFY(knowledgeId > 0);

    const QDate today(2026, 12, 14);
    domain::AnalysisResult before;
    QVERIFY(m_analysis->analyze(subjectId, today, 30, &before).isOk());
    QCOMPARE(before.review.stateCount, 0);

    bool saysUnregistered = false;
    for (const QString &gap : before.gaps)
    {
        if (gap.contains(QStringLiteral("复习状态尚未登记")))
            saysUnregistered = true;
    }
    QVERIFY2(saysUnregistered, "未登记复习状态时不得把空队列说成「已复习完」");

    int created = 0;
    QVERIFY(m_review->enroll(subjectId, today.addDays(-1), &created).isOk());
    QCOMPARE(created, 1);

    domain::AnalysisResult after;
    QVERIFY(m_analysis->analyze(subjectId, today, 30, &after).isOk());
    QCOMPARE(after.review.stateCount, 1);
    QCOMPARE(after.review.dueCount, 1); // 昨天到期，今天到期队列里应可见

    for (const QString &gap : after.gaps)
        QVERIFY2(!gap.contains(QStringLiteral("复习状态尚未登记")),
                 "登记之后不该再报同一条缺口");
}

void TestAnalysis::invalidArgumentsAreRejected()
{
    const qint64 subjectId = newSubject(QStringLiteral("参数校验主题"));
    domain::AnalysisResult result;

    QCOMPARE(m_analysis->analyze(subjectId, QDate(2026, 12, 14), 0, &result).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(m_analysis->analyze(subjectId, QDate(2026, 12, 14), 366, &result).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(m_analysis->analyze(subjectId, QDate(), 30, &result).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(m_analysis->analyze(subjectId, QDate(2026, 12, 14), 30, nullptr).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(m_analysis->analyze(999999, QDate(2026, 12, 14), 30, &result).code(),
             domain::ErrorCode::NotFound);
}

void TestAnalysis::analysisIsStableAcrossServiceInstances()
{
    const qint64 subjectId = newSubject(QStringLiteral("可复现主题"));
    const qint64 knowledgeId = addKnowledge(subjectId, QStringLiteral("复现知识点"));
    const QDate today(2026, 12, 14);
    addStudyRecord(subjectId, knowledgeId, today, 300);

    domain::AnalysisResult first;
    QVERIFY(m_analysis->analyze(subjectId, today, 30, &first).isOk());

    application::AnalysisService second(*m_db);
    domain::AnalysisResult again;
    QVERIFY(second.analyze(subjectId, today, 30, &again).isOk());

    QCOMPARE(again.days.size(), first.days.size());
    QCOMPARE(again.totalStudyMinutes, first.totalStudyMinutes);
    QCOMPARE(again.activeDays, first.activeDays);
    QCOMPARE(again.accuracyTrend.size(), first.accuracyTrend.size());
    QCOMPARE(again.algorithmVersion, first.algorithmVersion);
}

void TestAnalysis::learningPagesAreWiredAndNotPlaceholders()
{
    presentation::MainWindow win(allServices());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));

    const int wiredPages[] = {
        presentation::MainWindow::PageMyLearning,
        presentation::MainWindow::PagePlan,
        presentation::MainWindow::PageToday,
        presentation::MainWindow::PageWrong,
        presentation::MainWindow::PageStats,
    };

    for (int page : wiredPages)
    {
        win.navigateTo(page);
        QCOMPARE(win.currentPageIndex(), page);
        QStackedWidget *stack = win.findChild<QStackedWidget *>();
        QVERIFY(stack != nullptr);
        QWidget *current = stack->currentWidget();
        QVERIFY(current != nullptr);
        QString text;
        for (const QLabel *label : current->findChildren<QLabel *>())
            text += label->text() + QLatin1Char('\n');
        QVERIFY2(!text.contains(QStringLiteral("尚未实现")),
                 qPrintable(QStringLiteral("page %1 已接入真实服务，不应再显示占位文案")
                                .arg(page)));
    }

    // 五个页面各自的根控件存在（顺序与 PageId 一致）。
    QVERIFY(win.findChild<QWidget *>(QStringLiteral("myLearningPage")) != nullptr);
    QVERIFY(win.findChild<QWidget *>(QStringLiteral("planPage")) != nullptr);
    QVERIFY(win.findChild<QWidget *>(QStringLiteral("todayPage")) != nullptr);
    QVERIFY(win.findChild<QWidget *>(QStringLiteral("wrongPage")) != nullptr);
    QVERIFY(win.findChild<QWidget *>(QStringLiteral("statsPage")) != nullptr);

    // D01：设置页已接入真实 SettingsPage（备份/恢复），不再是占位页；
    // 本测试未注入备份服务，必须如实显示「不可用」而不是伪造成功状态。
    win.navigateTo(presentation::MainWindow::PageSettings);
    QStackedWidget *stack = win.findChild<QStackedWidget *>();
    QVERIFY(stack != nullptr);
    QString settingsText;
    for (const QLabel *label : stack->currentWidget()->findChildren<QLabel *>())
        settingsText += label->text() + QLatin1Char('\n');
    QVERIFY2(!settingsText.contains(QStringLiteral("尚未实现")), "settings page must be wired");
    QVERIFY(settingsText.contains(QStringLiteral("备份与恢复服务不可用")));
}

void TestAnalysis::planPageGeneratesPlanWithMetrics()
{
    const qint64 subjectId = newSubject(QStringLiteral("计划页主题"));
    for (int i = 0; i < 3; ++i)
    {
        QVERIFY(addKnowledge(subjectId, QStringLiteral("计划知识点 %1").arg(i + 1), 20, 3 - i)
                > 0);
    }

    presentation::MainWindow win(allServices());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PagePlan);

    QComboBox *subjectCombo = win.findChild<QComboBox *>(QStringLiteral("planSubjectCombo"));
    QVERIFY(subjectCombo != nullptr);
    const int index = subjectCombo->findData(subjectId);
    QVERIFY2(index >= 0, "计划页必须列出真实学习主题");
    subjectCombo->setCurrentIndex(index);

    QSpinBox *daysSpin = win.findChild<QSpinBox *>(QStringLiteral("planDaysSpin"));
    QSpinBox *minutesSpin = win.findChild<QSpinBox *>(QStringLiteral("planMinutesSpin"));
    QVERIFY(daysSpin != nullptr && minutesSpin != nullptr);
    daysSpin->setValue(30);
    minutesSpin->setValue(45);

    QPushButton *generate = win.findChild<QPushButton *>(QStringLiteral("planGenerateButton"));
    QVERIFY(generate != nullptr);
    QTest::mouseClick(generate, Qt::LeftButton);

    QListWidget *planList = win.findChild<QListWidget *>(QStringLiteral("planList"));
    QLabel *metrics = win.findChild<QLabel *>(QStringLiteral("planMetrics"));
    QListWidget *taskList = win.findChild<QListWidget *>(QStringLiteral("planTaskList"));
    QVERIFY(planList != nullptr && metrics != nullptr && taskList != nullptr);

    QCOMPARE(planList->count(), 1);
    QVERIFY2(metrics->text().contains(QStringLiteral("已排 3 项")), qPrintable(metrics->text()));
    QCOMPARE(taskList->count(), 3);
}

void TestAnalysis::todayPageStartsAndCompletesTask()
{
    const qint64 subjectId = newSubject(QStringLiteral("今日任务页主题"));
    QVERIFY(addKnowledge(subjectId, QStringLiteral("今日知识点"), 15, 3) > 0);

    domain::PlanConfig config;
    config.subjectId = subjectId;
    config.startDate = QDate::currentDate();
    config.days = 30;
    config.dailyMinutes = 45;
    domain::PlanGenerationResult generated;
    QVERIFY2(m_plans->generate(config, &generated).isOk(), "计划必须先生成成功");
    QVERIFY(generated.planId > 0);

    presentation::MainWindow win(allServices());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageToday);

    QComboBox *subjectCombo = win.findChild<QComboBox *>(QStringLiteral("todaySubjectCombo"));
    QVERIFY(subjectCombo != nullptr);
    const int index = subjectCombo->findData(subjectId);
    QVERIFY(index >= 0);
    subjectCombo->setCurrentIndex(index);

    QListWidget *taskList = win.findChild<QListWidget *>(QStringLiteral("todayTaskList"));
    QVERIFY(taskList != nullptr);
    if (taskList->count() == 0)
    {
        // 不用 QSKIP：它是变参宏（QSKIP(statement, ...)），C++17 下省略变参
        // 会被 Apple clang 判为 C++20 扩展告警，0-warning 门禁在 macOS 车道会直接失败。
        // 这里直接调用 qSkip + return，语义与 QSKIP 完全一致。
        QTest::qSkip("今天是周末/计划区间外，今日无任务（计划按学习日生成）",
                     __FILE__, __LINE__);
        return;
    }
    taskList->setCurrentRow(0);

    QPushButton *start = win.findChild<QPushButton *>(QStringLiteral("todayStartButton"));
    QPushButton *complete = win.findChild<QPushButton *>(QStringLiteral("todayCompleteButton"));
    QVERIFY(start != nullptr && complete != nullptr);

    QTest::mouseClick(start, Qt::LeftButton);
    QLabel *note = win.findChild<QLabel *>(QStringLiteral("todayNote"));
    QVERIFY(note != nullptr);
    QVERIFY2(note->text().contains(QStringLiteral("已开始")), qPrintable(note->text()));

    QSpinBox *minutes = win.findChild<QSpinBox *>(QStringLiteral("todayMinutesSpin"));
    QVERIFY(minutes != nullptr);
    minutes->setValue(25);
    QTest::mouseClick(complete, Qt::LeftButton);

    QLabel *summary = win.findChild<QLabel *>(QStringLiteral("todaySummary"));
    QVERIFY(summary != nullptr);
    QVERIFY2(summary->text().contains(QStringLiteral("已完成 1")), qPrintable(summary->text()));

    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "SELECT duration_seconds FROM study_records WHERE completed_at IS NOT NULL "
        "AND duration_seconds = ?"));
    q.addBindValue(25 * 60);
    QVERIFY(q.exec());
    QVERIFY2(q.next(), "完成学习必须写入真实耗时（秒）");
}

void TestAnalysis::planPageDeleteButtonsExistAndClearPlans()
{
    const qint64 subjectId = newSubject(QStringLiteral("删除计划页主题"));
    QVERIFY(addKnowledge(subjectId, QStringLiteral("删除计划知识点"), 15, 3) > 0);

    domain::PlanConfig cfg;
    cfg.subjectId = subjectId;
    cfg.startDate = QDate(2026, 12, 15);
    cfg.endDate = QDate(2026, 12, 22);
    cfg.dailyMinutes = 45;
    domain::PlanGenerationResult generated;
    QVERIFY(m_plans->generate(cfg, &generated).isOk());

    presentation::MainWindow win(allServices());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PagePlan);

    // 删除所选 / 清空全部 / 开始学习 三个入口都必须存在且可见（不能再「没有删除的位置」）。
    QPushButton *del = win.findChild<QPushButton *>(QStringLiteral("planDeleteButton"));
    QPushButton *delAll = win.findChild<QPushButton *>(QStringLiteral("planDeleteAllButton"));
    QPushButton *goStudy = win.findChild<QPushButton *>(QStringLiteral("planGoStudyButton"));
    QVERIFY(del != nullptr && delAll != nullptr && goStudy != nullptr);
    QVERIFY(del->isVisible() && delAll->isVisible());

    // 存在 active 计划时「开始学习」入口应可用。
    QVERIFY(goStudy->isEnabled());
}

void TestAnalysis::planPageGoStudyNavigatesToTodayWithPlanPreset()
{
    const qint64 subjectId = newSubject(QStringLiteral("开始学习闭环主题"));
    QVERIFY(addKnowledge(subjectId, QStringLiteral("闭环知识点"), 15, 3) > 0);

    domain::PlanConfig cfg;
    cfg.subjectId = subjectId;
    cfg.startDate = QDate::currentDate();
    cfg.days = 30;
    cfg.dailyMinutes = 45;
    domain::PlanGenerationResult generated;
    QVERIFY(m_plans->generate(cfg, &generated).isOk());

    presentation::MainWindow win(allServices());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PagePlan);

    QComboBox *subjectCombo = win.findChild<QComboBox *>(QStringLiteral("planSubjectCombo"));
    QVERIFY(subjectCombo != nullptr);
    const int sIdx = subjectCombo->findData(subjectId);
    QVERIFY(sIdx >= 0);
    subjectCombo->setCurrentIndex(sIdx);

    QListWidget *planList = win.findChild<QListWidget *>(QStringLiteral("planList"));
    QVERIFY(planList != nullptr);
    int pRow = -1;
    for (int i = 0; i < planList->count(); ++i)
    {
        if (planList->item(i)->data(Qt::UserRole).toLongLong() == generated.planId)
        {
            pRow = i;
            break;
        }
    }
    QVERIFY(pRow >= 0);
    planList->setCurrentRow(pRow);

    QPushButton *goStudy = win.findChild<QPushButton *>(QStringLiteral("planGoStudyButton"));
    QVERIFY(goStudy != nullptr && goStudy->isEnabled());
    QTest::mouseClick(goStudy, Qt::LeftButton);

    // 点击后应跳转到「今日任务」页。
    QCOMPARE(win.currentPageIndex(), presentation::MainWindow::PageToday);

    // 今日任务页应预选到对应主题与计划。
    QComboBox *todaySubject = win.findChild<QComboBox *>(QStringLiteral("todaySubjectCombo"));
    QComboBox *todayPlan = win.findChild<QComboBox *>(QStringLiteral("todayPlanCombo"));
    QVERIFY(todaySubject != nullptr && todayPlan != nullptr);
    QCOMPARE(todaySubject->currentData().toLongLong(), subjectId);
    QCOMPARE(todayPlan->currentData().toLongLong(), generated.planId);
}

void TestAnalysis::statsPageShowsHeatmapAndGaps()
{
    const qint64 subjectId = newSubject(QStringLiteral("统计页主题"));
    QVERIFY(addKnowledge(subjectId, QStringLiteral("统计知识点")) > 0);

    presentation::MainWindow win(allServices());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageStats);

    QComboBox *subjectCombo = win.findChild<QComboBox *>(QStringLiteral("statsSubjectCombo"));
    QVERIFY(subjectCombo != nullptr);
    const int index = subjectCombo->findData(subjectId);
    QVERIFY(index >= 0);
    subjectCombo->setCurrentIndex(index);

    presentation::ActivityHeatmap *heatmap =
        win.findChild<presentation::ActivityHeatmap *>(QStringLiteral("statsHeatmap"));
    QVERIFY(heatmap != nullptr);
    QCOMPARE(heatmap->dayCount(), 30);
    QCOMPARE(heatmap->activeDayCount(), 0);
    QCOMPARE(heatmap->maxStudyMinutes(), 0);

    QLabel *summary = win.findChild<QLabel *>(QStringLiteral("statsSummary"));
    QLabel *gaps = win.findChild<QLabel *>(QStringLiteral("statsGaps"));
    QLabel *review = win.findChild<QLabel *>(QStringLiteral("statsReview"));
    QVERIFY(summary != nullptr && gaps != nullptr && review != nullptr);
    QVERIFY2(summary->text().contains(QStringLiteral("近 30 天")), qPrintable(summary->text()));
    QVERIFY2(gaps->text().contains(QStringLiteral("没有已完成的学习记录")),
             qPrintable(gaps->text()));
    QVERIFY2(review->text().contains(QStringLiteral("已登记 0")), qPrintable(review->text()));

    QListWidget *trend = win.findChild<QListWidget *>(QStringLiteral("statsTrendList"));
    QListWidget *weak = win.findChild<QListWidget *>(QStringLiteral("statsWeakList"));
    QVERIFY(trend != nullptr && weak != nullptr);
    QCOMPARE(trend->count(), 1);
    QVERIFY(trend->item(0)->text().contains(QStringLiteral("样本不足")));
    QCOMPARE(weak->count(), 1);
}

void TestAnalysis::statsPageStatesServiceUnavailable()
{
    presentation::MainWindow win(m_subjects.get());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageStats);

    QLabel *unavailable = win.findChild<QLabel *>(QStringLiteral("statsUnavailable"));
    QVERIFY2(unavailable != nullptr, "分析服务缺失时必须明确说明不可用");
    QVERIFY(unavailable->text().contains(QStringLiteral("分析服务不可用")));
    QCOMPARE(unavailable->property("state").toString(), QStringLiteral("error"));
}

QTEST_MAIN(TestAnalysis)
#include "test_analysis.moc"
