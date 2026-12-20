#include <QtTest/QtTest>

#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <memory>

#include "Application/KnowledgeService.h"
#include "Application/LearningService.h"
#include "Application/StudyPlanService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Domain/Knowledge.h"
#include "Domain/StudyPlan.h"
#include "Domain/StudySession.h"
#include "Infrastructure/Database.h"

using namespace kf;

/**
 * @brief A10 每日学习与学习记录测试。
 *
 * 覆盖 ACCEPTANCE_TESTS.md §2 A10：
 *  - 开始/完成/放弃状态正确
 *  - 重启后恢复
 *  - 耗时不出现负值或重复累加
 *  - 重复点击 start 不会重复创建 record
 */
class TestLearning : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void startCreatesRecordAndSetsInProgress();
    void completeSetsCompletedAndDuration();
    void completeWithoutStartCreatesPendingRecord();
    void abandonDeletesPendingRecord();
    void abandonCompletedTaskRejectedKeepsRecord();
    void abandonPendingTaskIsIdempotentNoOp();
    void doubleStartRejected();
    void completedTaskCannotStart();
    void negativeDurationRejected();      // complete 时自动 max(0, d)
    void recordsPersistAcrossRestart();
    void summaryAggregatesCorrectly();
    void planTodayTasksFilteredByDate();

private:
    /// 完整 setup：主题 → 知识点 → 计划 → 取第一个任务
    struct LearningFixture
    {
        qint64 subjectId = 0;
        qint64 planId = 0;
        qint64 taskId = 0;   ///< 计划的第一个任务
        qint64 knowledgeId = 0;
    };
    LearningFixture setup();

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::SubjectService> m_subjects;
    std::unique_ptr<application::KnowledgeService> m_knowledge;
    std::unique_ptr<application::StudyPlanService> m_planner;
    std::unique_ptr<application::LearningService> m_service;
};

void TestLearning::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>();
    QVERIFY2(m_db->open(m_dir.path() + QStringLiteral("/learn-test.db")).isOk(),
             "test database must open");
    QCOMPARE(m_db->schemaVersion(), 29);
    m_subjects = std::make_unique<application::SubjectService>(*m_db);
    m_knowledge = std::make_unique<application::KnowledgeService>(*m_db);
    m_planner = std::make_unique<application::StudyPlanService>(*m_db);
    m_service = std::make_unique<application::LearningService>(*m_db);
}

TestLearning::LearningFixture TestLearning::setup()
{
    LearningFixture f;
    qint64 sid = 0;
    static int counter = 0;
    if (!m_subjects->create(QStringLiteral("LearnTest-%1").arg(++counter), QString(), QString(), &sid).isOk())
        return f;
    f.subjectId = sid;

    qint64 kid = 0;
    if (!m_knowledge->create(sid, QStringLiteral("K1"), QString(), QString(), &kid).isOk())
        return f;
    QSqlQuery q(m_db->connection());
    q.prepare("UPDATE knowledge_points SET estimated_minutes = 10 WHERE id = ?");
    q.addBindValue(kid);
    if (!q.exec()) return f;
    f.knowledgeId = kid;

    domain::PlanConfig cfg;
    cfg.subjectId = sid;
    cfg.startDate = QDate::currentDate();
    cfg.days = 3;
    cfg.dailyMinutes = 10;
    cfg.reviewRatio = 0.0;
    cfg.allowWeekend = true;
    domain::PlanGenerationResult result;
    if (!m_planner->generate(cfg, &result).isOk() || result.tasks.isEmpty()) return f;
    f.planId = result.planId;
    f.taskId = result.tasks.first().id;
    return f;
}

// -------- 测试用例 --------

void TestLearning::startCreatesRecordAndSetsInProgress()
{
    LearningFixture f = setup();
    QVERIFY(f.taskId > 0);

    qint64 recordId = 0;
    QVERIFY(m_service->startTask(f.taskId, &recordId).isOk());
    QVERIFY(recordId > 0);

    // 任务状态应该是 in_progress
    QList<domain::DailyTask> tasks;
    QVERIFY(m_planner->listTasks(f.planId, &tasks).isOk());
    for (const domain::DailyTask &t : tasks)
        if (t.id == f.taskId)
        {
            QCOMPARE(t.status, domain::TaskStatus::InProgress);
            break;
        }

    // 应该有一条未完成 record
    QList<domain::StudyRecord> records;
    QVERIFY(m_service->recordsByTask(f.taskId, &records).isOk());
    QCOMPARE(records.size(), 1);
    QVERIFY(records.first().completedAt.isEmpty());
}

void TestLearning::completeSetsCompletedAndDuration()
{
    LearningFixture f = setup();
    qint64 recordId = 0;
    QVERIFY(m_service->startTask(f.taskId, &recordId).isOk());
    QVERIFY(m_service->completeTask(f.taskId, 120, QStringLiteral("笔记")).isOk());

    // 任务状态 → completed
    domain::DailyTask task;
    QList<domain::DailyTask> tasks;
    m_planner->listTasks(f.planId, &tasks);
    for (const domain::DailyTask &t : tasks)
        if (t.id == f.taskId) { task = t; break; }
    QCOMPARE(task.status, domain::TaskStatus::Completed);

    // record 已完成，有耗时
    QList<domain::StudyRecord> records;
    m_service->recordsByTask(f.taskId, &records);
    QCOMPARE(records.size(), 1);
    QVERIFY(!records.first().completedAt.isEmpty());
    QCOMPARE(records.first().durationSeconds, 120);
    QCOMPARE(records.first().result, QStringLiteral("笔记"));
}

void TestLearning::completeWithoutStartCreatesPendingRecord()
{
    // 没有 start 就直接 complete（补录场景）
    LearningFixture f = setup();
    QVERIFY(m_service->completeTask(f.taskId, 300, QString()).isOk());

    QList<domain::StudyRecord> records;
    m_service->recordsByTask(f.taskId, &records);
    QCOMPARE(records.size(), 1);
    QVERIFY(!records.first().completedAt.isEmpty());
    QCOMPARE(records.first().durationSeconds, 300);
}

void TestLearning::abandonDeletesPendingRecord()
{
    LearningFixture f = setup();
    qint64 recordId = 0;
    QVERIFY(m_service->startTask(f.taskId, &recordId).isOk());
    QVERIFY(m_service->abandonTask(f.taskId).isOk());

    // 未完成的 record 应该被删除
    QList<domain::StudyRecord> records;
    m_service->recordsByTask(f.taskId, &records);
    QCOMPARE(records.size(), 0);

    // 任务状态回退
    QList<domain::DailyTask> tasks;
    m_planner->listTasks(f.planId, &tasks);
    for (const domain::DailyTask &t : tasks)
        if (t.id == f.taskId)
        {
            QCOMPARE(t.status, domain::TaskStatus::Pending);
            break;
        }
}

void TestLearning::abandonCompletedTaskRejectedKeepsRecord()
{
    LearningFixture f = setup();
    QVERIFY(f.taskId > 0);
    QVERIFY(m_service->startTask(f.taskId, nullptr).isOk());
    QVERIFY(m_service->completeTask(f.taskId, 90, QStringLiteral("已完成")).isOk());

    // 已完成任务不得被 abandon 回退：必须报错，且不删记录、不改状态。
    const domain::AppError err = m_service->abandonTask(f.taskId);
    QCOMPARE(err.code(), domain::ErrorCode::InvalidArgument);

    QList<domain::DailyTask> tasks;
    QVERIFY(m_planner->listTasks(f.planId, &tasks).isOk());
    for (const domain::DailyTask &t : tasks)
        if (t.id == f.taskId)
        {
            QCOMPARE(t.status, domain::TaskStatus::Completed);
            break;
        }

    // 学习记录必须仍在
    QList<domain::StudyRecord> records;
    QVERIFY(m_service->recordsByTask(f.taskId, &records).isOk());
    QCOMPARE(records.size(), 1);
    QVERIFY(!records.first().completedAt.isEmpty());
}

void TestLearning::abandonPendingTaskIsIdempotentNoOp()
{
    LearningFixture f = setup();
    QVERIFY(f.taskId > 0);

    // pending 任务没有进行中的学习：放弃是幂等无操作，不得报错、不得改状态。
    QVERIFY(m_service->abandonTask(f.taskId).isOk());

    QList<domain::DailyTask> tasks;
    QVERIFY(m_planner->listTasks(f.planId, &tasks).isOk());
    for (const domain::DailyTask &t : tasks)
        if (t.id == f.taskId)
        {
            QCOMPARE(t.status, domain::TaskStatus::Pending);
            break;
        }
}

void TestLearning::doubleStartRejected()
{
    LearningFixture f = setup();
    qint64 rid = 0;
    QVERIFY(m_service->startTask(f.taskId, &rid).isOk());

    // 第二次 start 应该被拒绝
    qint64 rid2 = 0;
    QVERIFY(!m_service->startTask(f.taskId, &rid2).isOk());
}

void TestLearning::completedTaskCannotStart()
{
    LearningFixture f = setup();
    m_service->startTask(f.taskId, nullptr);
    m_service->completeTask(f.taskId, 60, QString());

    // 已完成任务不能再 start
    QVERIFY(!m_service->startTask(f.taskId, nullptr).isOk());
}

void TestLearning::negativeDurationRejected()
{
    LearningFixture f = setup();
    m_service->startTask(f.taskId, nullptr);
    // duration 负值会被 clamp 到 0（complete 中用 qMax(0, durationSeconds)）
    // 验证不会崩溃，任务状态变为 completed
    QVERIFY(m_service->completeTask(f.taskId, -10, QString()).isOk());

    QList<domain::StudyRecord> records;
    m_service->recordsByTask(f.taskId, &records);
    QCOMPARE(records.size(), 1);
    QCOMPARE(records.first().durationSeconds, 0);  // 被 clamp 到 0
}

void TestLearning::recordsPersistAcrossRestart()
{
    // 用独立连接名避免影响成员 m_db（infra::Database 默认 "kf-main"）
    QTemporaryDir tmp;
    domain::AppPaths::setOverrideRoot(tmp.path());
    auto db1 = std::make_unique<infra::Database>(QStringLiteral("kf-restart"));
    db1->open(tmp.path() + QStringLiteral("/restart.db"));
    auto subjects = std::make_unique<application::SubjectService>(*db1);
    auto knowledge = std::make_unique<application::KnowledgeService>(*db1);
    auto planner = std::make_unique<application::StudyPlanService>(*db1);
    auto service = std::make_unique<application::LearningService>(*db1);

    qint64 sid = 0;
    subjects->create(QStringLiteral("Restart"), QString(), QString(), &sid);
    qint64 kid = 0;
    knowledge->create(sid, QStringLiteral("RK1"), QString(), QString(), &kid);
    QSqlQuery q1(db1->connection());
    q1.prepare("UPDATE knowledge_points SET estimated_minutes = 10 WHERE id = ?");
    q1.addBindValue(kid);
    q1.exec();

    domain::PlanConfig cfg;
    cfg.subjectId = sid;
    cfg.startDate = QDate::currentDate();
    cfg.days = 3;
    cfg.dailyMinutes = 10;
    cfg.reviewRatio = 0.0;
    cfg.allowWeekend = true;
    domain::PlanGenerationResult result;
    planner->generate(cfg, &result);
    QVERIFY(!result.tasks.isEmpty());
    qint64 taskId = result.tasks.first().id;
    qint64 planId = result.planId;

    service->startTask(taskId, nullptr);
    service->completeTask(taskId, 200, QStringLiteral("重启前笔记"));

    // "重启" — 关闭独立连接，重新打开同一个文件
    db1.reset();
    auto db2 = std::make_unique<infra::Database>(QStringLiteral("kf-restart2"));
    db2->open(tmp.path() + QStringLiteral("/restart.db"));
    auto planner2 = std::make_unique<application::StudyPlanService>(*db2);
    auto service2 = std::make_unique<application::LearningService>(*db2);

    QList<domain::StudyRecord> records;
    QVERIFY(service2->recordsByTask(taskId, &records).isOk());
    QCOMPARE(records.size(), 1);
    QCOMPARE(records.first().durationSeconds, 200);
    QCOMPARE(records.first().result, QStringLiteral("重启前笔记"));

    QList<domain::DailyTask> tasks;
    planner2->listTasks(planId, &tasks);
    for (const domain::DailyTask &t : tasks)
        if (t.id == taskId)
        {
            QCOMPARE(t.status, domain::TaskStatus::Completed);
            break;
        }
}

void TestLearning::summaryAggregatesCorrectly()
{
    LearningFixture f = setup();

    // 完成两个任务（如果计划里只有 1 个知识点，则只完成 1 个）
    m_service->startTask(f.taskId, nullptr);
    m_service->completeTask(f.taskId, 300, QString());

    domain::LearningSummary summary;
    QVERIFY(m_service->summary(f.subjectId, &summary).isOk());
    QCOMPARE(summary.totalRecords, 1);
    QCOMPARE(summary.completedRecords, 1);
    QCOMPARE(summary.totalDurationSeconds, 300);
    QCOMPARE(summary.avgDurationSeconds, 300.0);
}

void TestLearning::planTodayTasksFilteredByDate()
{
    LearningFixture f = setup();

    QList<domain::DailyTask> today;
    QVERIFY(m_service->todayTasks(f.planId, &today).isOk());

    // 所有返回的任务日期都应该是今天
    for (const domain::DailyTask &t : today)
    {
        QCOMPARE(t.date, QDate::currentDate());
    }
}

QTEST_MAIN(TestLearning)
#include "test_learning.moc"
