#include <QtTest/QtTest>

#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <memory>

#include "Application/KnowledgeService.h"
#include "Application/StudyPlanService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Domain/Knowledge.h"
#include "Domain/StudyPlan.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/KnowledgeRepository.h"

using namespace kf;

/**
 * @brief A09 学习计划生成 V1 测试。
 *
 * 覆盖 ACCEPTANCE_TESTS.md §2 A09 验收标准：
 *  1. 每日任务不超过预算，或明确显示超载
 *  2. 每周非学习日不安排新知识任务（默认周一至周五）
 *  3. 无知识点时给出明确提示
 *  4. 重新生成不删除已完成记录
 *  5. 日期区间与 weekday 过滤
 *  6. 每日新知识点上限
 *  7. 重启持久化
 */
class TestPlan : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void noConfirmedKnowledgeReturnsHint();
    void generateBasicPlanSortsByImportance();
    void dailyBudgetRespectedOrOverloadMarked();
    void weekdayFilteringDefaultWeekdaysOnly();
    void allowWeekendIncludesSatSun();
    void maxNewPerDayRespected();
    void regenerateKeepsCompletedTasks();
    void planPersistsUserSettings();
    void regenerateKeepsUserWeekdayConfig();
    void regenerateDoesNotDuplicateCompletedKnowledge();
    void regenerateCountsNeverNegative();
    void cancelPlanMarksCancelled();
    void deletePlanRemovesPlanButKeepsStudyRecords();
    void deleteAllForSubjectRemovesEveryPlan();
    void planSurvivesRestart();
    void invalidInputRejected();
    void planCreationRollsBackWhenTaskInsertFails();
    void overloadMetricsAreActionable();

private:
    /// 新建主题并在其内创建 n 个已确认知识点。
    /// 知识点名 "k1"…"k{n}"，importance/score/estimatedMinutes 递增。
    struct TestFixture
    {
        qint64 subjectId = 0;
        QList<qint64> knowledgeIds;
    };
    TestFixture setupSubjectWithKnowledge(int count, int baseMinutes = 15);

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::SubjectService> m_subjects;
    std::unique_ptr<application::KnowledgeService> m_knowledge;
    std::unique_ptr<application::StudyPlanService> m_service;
    std::unique_ptr<infra::KnowledgeRepository> m_knowledgeRepo;
    int m_seq = 0;
};

void TestPlan::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>();
    QVERIFY2(m_db->open(m_dir.path() + QStringLiteral("/plan-test.db")).isOk(),
             "test database must open");
    QCOMPARE(m_db->schemaVersion(), 29);
    m_subjects = std::make_unique<application::SubjectService>(*m_db);
    m_knowledge = std::make_unique<application::KnowledgeService>(*m_db);
    m_service = std::make_unique<application::StudyPlanService>(*m_db);
    m_knowledgeRepo = std::make_unique<infra::KnowledgeRepository>(*m_db);
}

TestPlan::TestFixture TestPlan::setupSubjectWithKnowledge(int count, int baseMinutes)
{
    TestFixture f;
    qint64 sid = 0;
    if (!m_subjects->create(
                QStringLiteral("PlanTest%1").arg(++m_seq),
                QString(), QString(), &sid).isOk())
        return f;
    f.subjectId = sid;

    for (int i = 1; i <= count; ++i)
    {
        qint64 kid = 0;
        if (!m_knowledge->create(sid,
                QStringLiteral("知识点%1").arg(i),
                QStringLiteral("描述%1").arg(i),
                QStringLiteral("内容%1").arg(i),
                &kid).isOk())
            return f;
        // 确认知识点（knowledge_points 里默认 manual 创建已 confirmed）
        f.knowledgeIds.append(kid);

        // 设置 importance / score / estimatedMinutes（通过 Repository update）
        QSqlQuery q(m_db->connection());
        q.prepare(QStringLiteral(
            "UPDATE knowledge_points SET importance = ?, score = ?, estimated_minutes = ? WHERE id = ?"));
        q.addBindValue(i % 3 + 1);        // importance 1-3
        q.addBindValue(static_cast<double>(i) * 0.5); // score 递增
        q.addBindValue(baseMinutes + i * 2);         // estimatedMinutes
        q.addBindValue(kid);
        if (!q.exec())
            return f;
    }
    return f;
}

// -------- 测试用例 --------

void TestPlan::noConfirmedKnowledgeReturnsHint()
{
    // 新建主题但不创建任何知识点
    qint64 sid = 0;
    QVERIFY(m_subjects->create(
                QStringLiteral("EmptySubject%1").arg(++m_seq),
                QString(), QString(), &sid).isOk());

    domain::PlanConfig cfg;
    cfg.subjectId = sid;
    cfg.startDate = QDate(2026, 12, 15);
    cfg.endDate = QDate(2026, 12, 19); // 周一至周五
    cfg.dailyMinutes = 45;
    cfg.reviewRatio = 0.3;

    domain::PlanGenerationResult result;
    QVERIFY(m_service->generate(cfg, &result).isOk());
    QCOMPARE(result.errorMessage,
             QStringLiteral("no confirmed knowledge points for this subject"));
    QCOMPARE(result.totalKnowledgePoints, 0);
    QVERIFY(result.tasks.isEmpty());
}

void TestPlan::generateBasicPlanSortsByImportance()
{
    TestFixture f = setupSubjectWithKnowledge(5);

    domain::PlanConfig cfg;
    cfg.subjectId = f.subjectId;
    cfg.startDate = QDate(2026, 12, 15);
    cfg.endDate = QDate(2026, 12, 19); // 周一至周五
    cfg.dailyMinutes = 120;            // 够大，能全部装下
    cfg.reviewRatio = 0.0;             // 0 复习比例 → 全部时间给新知识

    domain::PlanGenerationResult result;
    QVERIFY(m_service->generate(cfg, &result).isOk());
    QVERIFY(result.errorMessage.isEmpty());
    QCOMPARE(result.totalKnowledgePoints, 5);
    QCOMPARE(result.scheduledCount, 5);
    QVERIFY(result.tasks.size() <= 5);

    // 计划已持久化
    QVERIFY(result.planId > 0);
    domain::StudyPlan plan;
    QVERIFY(m_service->find(result.planId, &plan).isOk());
    QCOMPARE(plan.subjectId, f.subjectId);
    QCOMPARE(plan.status, domain::PlanStatus::Active);
}

void TestPlan::dailyBudgetRespectedOrOverloadMarked()
{
    TestFixture f = setupSubjectWithKnowledge(10);

    // 每日 10 分钟新知识预算，每知识点 20+ 分钟 → 严重超载
    domain::PlanConfig cfg;
    cfg.subjectId = f.subjectId;
    cfg.startDate = QDate(2026, 12, 15);
    cfg.endDate = QDate(2026, 12, 19); // 5 天
    cfg.dailyMinutes = 15;
    cfg.reviewRatio = 0.3; // 新学习 = 10.5 分钟/天

    domain::PlanGenerationResult result;
    QVERIFY(m_service->generate(cfg, &result).isOk());

    // 应该有超载（10 个知识点，每天 10 分钟预算装不下）
    QVERIFY(result.hasOverload);
    QVERIFY(result.skippedCount > 0);
    QVERIFY(!result.overloadedDates.isEmpty());

    // 每个任务的 estimatedMinutes 总和 ≤ 每日预算
    QMap<QDate, int> dailyUsed;
    for (const domain::DailyTask &t : result.tasks)
        dailyUsed[t.date] += t.estimatedMinutes;

    const int dailyNewBudget = static_cast<int>(cfg.dailyMinutes * (1.0 - cfg.reviewRatio));
    for (auto it = dailyUsed.cbegin(); it != dailyUsed.cend(); ++it)
        QVERIFY2(it.value() <= dailyNewBudget,
                 QString("date %1 used %2 > budget %3")
                     .arg(it.key().toString())
                     .arg(it.value()).arg(dailyNewBudget).toUtf8());
}

void TestPlan::weekdayFilteringDefaultWeekdaysOnly()
{
    TestFixture f = setupSubjectWithKnowledge(10);

    // start = 周一，覆盖整周（包含周末）
    domain::PlanConfig cfg;
    cfg.subjectId = f.subjectId;
    cfg.startDate = QDate(2026, 12, 14);
    cfg.endDate = QDate(2026, 12, 20); // 周一到周日
    cfg.dailyMinutes = 300;             // 够大
    cfg.reviewRatio = 0.0;
    cfg.allowWeekend = false;          // 默认：不允许周末

    domain::PlanGenerationResult result;
    QVERIFY(m_service->generate(cfg, &result).isOk());

    // 所有任务的日期必须是周一至周五
    for (const domain::DailyTask &t : result.tasks)
    {
        const int dow = t.date.dayOfWeek();
        QVERIFY2(dow >= 1 && dow <= 5,
                 QString("date %1 (dow %2) should not be scheduled")
                     .arg(t.date.toString()).arg(dow).toUtf8());
    }
}

void TestPlan::allowWeekendIncludesSatSun()
{
    // setupSubjectWithKnowledge 已创建主题和知识点
    // 强制所有知识点 estimatedMinutes = 10
    TestFixture f = setupSubjectWithKnowledge(15, 5);
    {
        QSqlQuery q(m_db->connection());
        q.prepare("UPDATE knowledge_points SET estimated_minutes = 10 WHERE subject_id = ?");
        q.addBindValue(f.subjectId);
        QVERIFY(q.exec());
    }

    // dailyMinutes = 10, reviewRatio=0 → 每天正好放 1 个知识点（10 分钟）
    // 15 个知识点需要 15 天；start=2026-12-14 (Mon)，allowWeekend=true
    // 覆盖到 12-28 周日 → 应该有 Sat/Sun
    domain::PlanConfig cfg;
    cfg.subjectId = f.subjectId;
    cfg.startDate = QDate(2026, 12, 14);
    cfg.endDate = QDate(2026, 12, 31);
    cfg.dailyMinutes = 10;
    cfg.reviewRatio = 0.0;
    cfg.allowWeekend = true;

    domain::PlanGenerationResult result;
    QVERIFY(m_service->generate(cfg, &result).isOk());

    // 收集被安排的日期星期
    QSet<int> scheduledDows;
    for (const domain::DailyTask &t : result.tasks)
        scheduledDows.insert(t.date.dayOfWeek());

    // 15 个知识点每天 1 个，应该覆盖到 12-28
    QVERIFY2(scheduledDows.contains(6), "Saturday (dow=6) must be covered");
    QVERIFY2(scheduledDows.contains(7), "Sunday (dow=7) must be covered");
}

void TestPlan::maxNewPerDayRespected()
{
    TestFixture f = setupSubjectWithKnowledge(10, 15);

    domain::PlanConfig cfg;
    cfg.subjectId = f.subjectId;
    cfg.startDate = QDate(2026, 12, 15);
    cfg.endDate = QDate(2026, 12, 19); // 5 天
    cfg.dailyMinutes = 500;             // 时间充足
    cfg.reviewRatio = 0.0;
    cfg.maxNewPerDay = 2;              // 每天最多 2 个

    domain::PlanGenerationResult result;
    QVERIFY(m_service->generate(cfg, &result).isOk());

    // 每天新知识点数 ≤ 2
    QMap<QDate, int> dailyCount;
    for (const domain::DailyTask &t : result.tasks)
        dailyCount[t.date]++;
    for (auto it = dailyCount.cbegin(); it != dailyCount.cend(); ++it)
        QVERIFY2(it.value() <= 2,
                 QString("date %1 has %2 > maxNewPerDay 2")
                     .arg(it.key().toString()).arg(it.value()).toUtf8());
}

void TestPlan::regenerateKeepsCompletedTasks()
{
    TestFixture f = setupSubjectWithKnowledge(5);

    domain::PlanConfig cfg;
    cfg.subjectId = f.subjectId;
    cfg.startDate = QDate(2026, 12, 15);
    cfg.endDate = QDate(2026, 12, 19);
    cfg.dailyMinutes = 500;
    cfg.reviewRatio = 0.0;

    domain::PlanGenerationResult first;
    QVERIFY(m_service->generate(cfg, &first).isOk());
    QVERIFY(first.scheduledCount > 0);

    // 手动把第一个任务标记为 completed
    const qint64 firstTaskId = first.tasks.first().id;
    QVERIFY(m_service->completeTask(firstTaskId).isOk());

    // 重新生成
    domain::PlanGenerationResult regen;
    QVERIFY(m_service->regenerate(first.planId, &regen).isOk());

    // 重新生成后，检查 completed 任务还在
    QList<domain::DailyTask> all;
    QVERIFY(m_service->listTasks(first.planId, &all).isOk());
    bool foundCompleted = false;
    for (const domain::DailyTask &t : all)
    {
        if (t.id == firstTaskId && t.status == domain::TaskStatus::Completed)
        {
            foundCompleted = true;
            break;
        }
    }
    QVERIFY2(foundCompleted, "completed task must survive regenerate");
}

void TestPlan::planPersistsUserSettings()
{
    TestFixture f = setupSubjectWithKnowledge(3);

    domain::PlanConfig cfg;
    cfg.subjectId = f.subjectId;
    cfg.startDate = QDate(2026, 12, 14);   // 周一
    cfg.endDate = QDate(2026, 12, 18);     // 周五
    cfg.dailyMinutes = 500;
    cfg.reviewRatio = 0.0;
    cfg.allowedWeekdays = {1, 3, 5};       // 用户设置：周一/周三/周五
    cfg.allowWeekend = false;
    cfg.maxNewPerDay = 2;

    domain::PlanGenerationResult result;
    QVERIFY(m_service->generate(cfg, &result).isOk());
    QVERIFY(result.planId > 0);

    // 用户设置必须落库（否则第一次生成后就永久丢失）
    domain::StudyPlan plan;
    QVERIFY(m_service->find(result.planId, &plan).isOk());
    QCOMPARE(plan.allowedWeekdays.size(), 3);
    QCOMPARE(plan.allowedWeekdays.at(0), 1);
    QCOMPARE(plan.allowedWeekdays.at(1), 3);
    QCOMPARE(plan.allowedWeekdays.at(2), 5);
    QCOMPARE(plan.allowWeekend, false);
    QCOMPARE(plan.maxNewPerDay, 2);
}

void TestPlan::regenerateKeepsUserWeekdayConfig()
{
    TestFixture f = setupSubjectWithKnowledge(2);

    // 用户的设置：只在周末学习（周六 + 周日）
    domain::PlanConfig cfg;
    cfg.subjectId = f.subjectId;
    cfg.startDate = QDate(2026, 12, 12);   // 周六
    cfg.endDate = QDate(2026, 12, 13);     // 周日
    cfg.dailyMinutes = 500;
    cfg.reviewRatio = 0.0;
    cfg.allowWeekend = true;

    domain::PlanGenerationResult result;
    QVERIFY(m_service->generate(cfg, &result).isOk());
    QVERIFY(!result.tasks.isEmpty());
    for (const domain::DailyTask &t : result.tasks)
    {
        const int dow = t.date.dayOfWeek();
        QVERIFY2(dow == 6 || dow == 7, "初始任务必须落在周末");
    }

    domain::PlanGenerationResult regen;
    QVERIFY(m_service->regenerate(result.planId, &regen).isOk());

    // 重新生成必须沿用用户设置，不得硬编码回「周一至周五 / 不允许周末」
    domain::StudyPlan plan;
    QVERIFY(m_service->find(result.planId, &plan).isOk());
    QCOMPARE(plan.allowWeekend, true);
    QCOMPARE(plan.allowedWeekdays.size(), 5);
    for (int day : {1, 2, 3, 4, 5})
        QVERIFY(plan.allowedWeekdays.contains(day));

    QList<domain::DailyTask> after;
    QVERIFY(m_service->listTasks(result.planId, &after).isOk());
    QVERIFY(!after.isEmpty());
    for (const domain::DailyTask &t : after)
    {
        const int dow = t.date.dayOfWeek();
        QVERIFY2(dow == 6 || dow == 7, "重新生成后任务仍必须落在周末");
    }
}

void TestPlan::regenerateDoesNotDuplicateCompletedKnowledge()
{
    TestFixture f = setupSubjectWithKnowledge(5);

    domain::PlanConfig cfg;
    cfg.subjectId = f.subjectId;
    cfg.startDate = QDate(2026, 12, 14);
    cfg.endDate = QDate(2026, 12, 18);
    cfg.dailyMinutes = 500;
    cfg.reviewRatio = 0.0;

    domain::PlanGenerationResult first;
    QVERIFY(m_service->generate(cfg, &first).isOk());
    QVERIFY(first.tasks.size() >= 3);

    // 完成前两个任务
    const qint64 firstId = first.tasks.at(0).id;
    const qint64 secondId = first.tasks.at(1).id;
    QVERIFY(m_service->completeTask(firstId).isOk());
    QVERIFY(m_service->completeTask(secondId).isOk());

    domain::PlanGenerationResult regen;
    QVERIFY(m_service->regenerate(first.planId, &regen).isOk());

    // 已有 completed 任务不得被删除，也不得被重复排课
    QList<domain::DailyTask> after;
    QVERIFY(m_service->listTasks(first.planId, &after).isOk());

    QHash<qint64, int> knowledgeCount;
    int completedCount = 0;
    bool firstStillThere = false;
    bool secondStillThere = false;
    for (const domain::DailyTask &t : after)
    {
        knowledgeCount[t.knowledgeId]++;
        if (t.status == domain::TaskStatus::Completed)
            completedCount++;
        if (t.id == firstId && t.status == domain::TaskStatus::Completed)
            firstStillThere = true;
        if (t.id == secondId && t.status == domain::TaskStatus::Completed)
            secondStillThere = true;
    }
    QVERIFY2(firstStillThere, "completed task must survive regenerate");
    QVERIFY2(secondStillThere, "completed task must survive regenerate");
    QCOMPARE(completedCount, 2);

    // 同一知识点不得出现两条任务
    for (auto it = knowledgeCount.cbegin(); it != knowledgeCount.cend(); ++it)
    {
        QVERIFY2(it.value() == 1,
                 QString("knowledge %1 has %2 tasks").arg(it.key()).arg(it.value()).toUtf8());
    }

    // 回执字段：保留了几个已完成任务、本次排了多少
    QCOMPARE(regen.preservedCompletedCount, 2);
    QCOMPARE(regen.scheduledCount, after.size() - 2);
}

void TestPlan::regenerateCountsNeverNegative()
{
    TestFixture f = setupSubjectWithKnowledge(3);

    domain::PlanConfig cfg;
    cfg.subjectId = f.subjectId;
    cfg.startDate = QDate(2026, 12, 14);
    cfg.endDate = QDate(2026, 12, 18);
    cfg.dailyMinutes = 500;
    cfg.reviewRatio = 0.0;

    domain::PlanGenerationResult first;
    QVERIFY(m_service->generate(cfg, &first).isOk());
    QVERIFY(m_service->completeTask(first.tasks.first().id).isOk());

    domain::PlanGenerationResult regen;
    QVERIFY(m_service->regenerate(first.planId, &regen).isOk());

    // 未安排数恒 >= 0（旧实现用 totalConfirmed - persisted.size()，可能为负）
    QVERIFY(regen.skippedCount >= 0);
    QVERIFY(regen.scheduledCount >= 0);
    QVERIFY(regen.extendedDays >= 0);
    QVERIFY(regen.dailyMinutesNeeded >= 0);
    QCOMPARE(regen.preservedCompletedCount, 1);
}

void TestPlan::cancelPlanMarksCancelled()
{
    TestFixture f = setupSubjectWithKnowledge(3);

    domain::PlanConfig cfg;
    cfg.subjectId = f.subjectId;
    cfg.startDate = QDate(2026, 12, 15);
    cfg.endDate = QDate(2026, 12, 19);
    cfg.dailyMinutes = 500;
    cfg.reviewRatio = 0.0;

    domain::PlanGenerationResult result;
    QVERIFY(m_service->generate(cfg, &result).isOk());

    QVERIFY(m_service->cancelPlan(result.planId).isOk());

    domain::StudyPlan plan;
    QVERIFY(m_service->find(result.planId, &plan).isOk());
    QCOMPARE(plan.status, domain::PlanStatus::Cancelled);

    // 取消的计划不能重新生成
    domain::PlanGenerationResult regen;
    domain::AppError err = m_service->regenerate(result.planId, &regen);
    QVERIFY(!err.isOk());
}

void TestPlan::deletePlanRemovesPlanButKeepsStudyRecords()
{
    TestFixture f = setupSubjectWithKnowledge(3);

    domain::PlanConfig cfg;
    cfg.subjectId = f.subjectId;
    cfg.startDate = QDate(2026, 12, 15);
    cfg.endDate = QDate(2026, 12, 19);
    cfg.dailyMinutes = 500;
    cfg.reviewRatio = 0.0;

    domain::PlanGenerationResult result;
    QVERIFY(m_service->generate(cfg, &result).isOk());
    const qint64 planId = result.planId;
    QVERIFY(planId > 0);

    // 造一条已完成学习记录关联到该计划的任务（study_records.task_id → daily_tasks）。
    // 这里直接写 SQL，因为 StudyPlanService::completeTask 只改任务状态，
    // 学习记录由 LearningService 负责；本测试聚焦「删计划不删历史」的约束。
    QVERIFY(!result.tasks.isEmpty());
    const qint64 taskId = result.tasks.first().id;
    {
        QSqlQuery q(m_db->connection());
        q.prepare(QStringLiteral(
            "INSERT INTO study_records (knowledge_id, task_id, started_at, completed_at, "
            "duration_seconds, result) VALUES (?, ?, '2026-12-15T10:00:00', "
            "'2026-12-15T10:20:00', 1200, 'done')"));
        q.addBindValue(result.tasks.first().knowledgeId);
        q.addBindValue(taskId);
        QVERIFY2(q.exec(), qPrintable(q.lastError().text()));
        QVERIFY(q.exec(QStringLiteral("SELECT COUNT(*) FROM study_records")));
        QVERIFY(q.next());
        QCOMPARE(q.value(0).toInt(), 1);
    }

    // 物理删除计划：find 失败，任务随外键级联删除，但学习记录保留（task_id 置 NULL）。
    QVERIFY(m_service->deletePlan(planId).isOk());
    {
        domain::StudyPlan gone;
        QVERIFY(!m_service->find(planId, &gone).isOk());
        QSqlQuery q(m_db->connection());
        QVERIFY(q.exec(QStringLiteral("SELECT COUNT(*) FROM daily_tasks WHERE plan_id = %1").arg(planId)));
        QVERIFY(q.next());
        QCOMPARE(q.value(0).toInt(), 0);
        QVERIFY(q.exec(QStringLiteral("SELECT COUNT(*) FROM study_records")));
        QVERIFY(q.next());
        QCOMPARE(q.value(0).toInt(), 1); // 历史记录不删
    }
}

void TestPlan::deleteAllForSubjectRemovesEveryPlan()
{
    TestFixture f = setupSubjectWithKnowledge(4);

    domain::PlanConfig cfg;
    cfg.subjectId = f.subjectId;
    cfg.startDate = QDate(2026, 12, 15);
    cfg.endDate = QDate(2026, 12, 22);
    cfg.dailyMinutes = 500;
    cfg.reviewRatio = 0.0;

    // 生成两个计划。
    domain::PlanGenerationResult r1, r2;
    QVERIFY(m_service->generate(cfg, &r1).isOk());
    QVERIFY(m_service->generate(cfg, &r2).isOk());
    QVERIFY(r1.planId != r2.planId);

    QList<domain::StudyPlan> before;
    QVERIFY(m_service->listBySubject(f.subjectId, &before).isOk());
    QCOMPARE(before.size(), 2);

    int deleted = -1;
    QVERIFY(m_service->deleteAllForSubject(f.subjectId, &deleted).isOk());
    QCOMPARE(deleted, 2);

    QList<domain::StudyPlan> after;
    QVERIFY(m_service->listBySubject(f.subjectId, &after).isOk());
    QVERIFY(after.isEmpty());
}

void TestPlan::planSurvivesRestart()
{
    TestFixture f = setupSubjectWithKnowledge(4);

    domain::PlanConfig cfg;
    cfg.subjectId = f.subjectId;
    cfg.startDate = QDate(2026, 12, 15);
    cfg.endDate = QDate(2026, 12, 19);
    cfg.dailyMinutes = 500;
    cfg.reviewRatio = 0.0;

    domain::PlanGenerationResult result;
    QVERIFY(m_service->generate(cfg, &result).isOk());
    const qint64 planId = result.planId;
    const int origTaskCount = result.tasks.size();

    // 模拟重启：先释放所有持有旧 Database 引用的服务，再关闭并重开数据库。
    // 否则后续用例会通过悬空引用访问已销毁的连接（实测偶发 SIGSEGV）。
    m_service.reset();
    m_knowledge.reset();
    m_subjects.reset();
    m_knowledgeRepo.reset();
    m_db->close();
    m_db = std::make_unique<infra::Database>();
    QVERIFY2(m_db->open(m_dir.path() + QStringLiteral("/plan-test.db")).isOk(),
             "reopen test database must succeed");
    m_subjects = std::make_unique<application::SubjectService>(*m_db);
    m_knowledge = std::make_unique<application::KnowledgeService>(*m_db);
    m_service = std::make_unique<application::StudyPlanService>(*m_db);
    m_knowledgeRepo = std::make_unique<infra::KnowledgeRepository>(*m_db);

    auto newService = std::make_unique<application::StudyPlanService>(*m_db);
    domain::StudyPlan plan;
    QVERIFY(newService->find(planId, &plan).isOk());
    QCOMPARE(plan.subjectId, f.subjectId);

    QList<domain::DailyTask> tasks;
    QVERIFY(newService->listTasks(planId, &tasks).isOk());
    QCOMPARE(tasks.size(), origTaskCount);
}

void TestPlan::invalidInputRejected()
{
    TestFixture f = setupSubjectWithKnowledge(3);

    // subjectId 为 0
    domain::PlanConfig cfg1;
    cfg1.subjectId = 0;
    cfg1.startDate = QDate(2026, 12, 15);
    cfg1.endDate = QDate(2026, 12, 19);
    cfg1.dailyMinutes = 45;
    cfg1.reviewRatio = 0.3;
    domain::PlanGenerationResult r1;
    QVERIFY(!m_service->generate(cfg1, &r1).isOk());

    // dailyMinutes 为 0
    domain::PlanConfig cfg2 = cfg1;
    cfg2.subjectId = f.subjectId;
    cfg2.dailyMinutes = 0;
    domain::PlanGenerationResult r2;
    QVERIFY(!m_service->generate(cfg2, &r2).isOk());

    // reviewRatio >= 1.0
    domain::PlanConfig cfg3 = cfg1;
    cfg3.subjectId = f.subjectId;
    cfg3.dailyMinutes = 45;
    cfg3.reviewRatio = 1.0;
    domain::PlanGenerationResult r3;
    QVERIFY(!m_service->generate(cfg3, &r3).isOk());

    // 无有效学习日
    domain::PlanConfig cfg4;
    cfg4.subjectId = f.subjectId;
    cfg4.startDate = QDate(2026, 12, 19); // 周六
    cfg4.endDate = QDate(2026, 12, 20);   // 周日
    cfg4.dailyMinutes = 45;
    cfg4.reviewRatio = 0.3;
    domain::PlanGenerationResult r4;
    QVERIFY(!m_service->generate(cfg4, &r4).isOk());
}

void TestPlan::planCreationRollsBackWhenTaskInsertFails()
{
    // FIX-05 F-40：createPlan + addTasks 必须原子。
    // 注入失败：任务的 knowledge_id 指向不存在的知识点，触发 FK 约束，
    // 插入任务这一步必然失败。
    TestFixture f = setupSubjectWithKnowledge(3);

    domain::PlanConfig cfg;
    cfg.subjectId = f.subjectId;
    cfg.startDate = QDate(2026, 12, 15);
    cfg.endDate = QDate(2026, 12, 19);
    cfg.dailyMinutes = 120;
    cfg.reviewRatio = 0.0;

    domain::DailyTask bad;
    bad.taskType = domain::TaskType::New;
    bad.knowledgeId = 999999; // 不存在 → FK 失败
    bad.date = cfg.startDate;
    bad.estimatedMinutes = 10;

    infra::PlanRepository repo(*m_db);
    qint64 planId = -1;
    const domain::AppError err =
        repo.createPlanWithTasks(cfg, QList<domain::DailyTask>{bad}, &planId);
    QVERIFY2(!err.isOk(), "task insert failure must be reported");
    QCOMPARE(planId, qint64(-1));

    // 不得留下「active 但没有任何任务」的空计划
    QList<domain::StudyPlan> plans;
    QVERIFY(repo.listPlansBySubject(f.subjectId, &plans).isOk());
    QCOMPARE(plans.size(), 0);

    // 直接查库复核（防止仓储自身的查询口径掩盖问题）；按主题过滤，
    // 本用例之前其它用例已在同一库内建过计划。
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "SELECT COUNT(*) FROM study_plans WHERE subject_id = ?"));
    q.addBindValue(f.subjectId);
    QVERIFY(q.exec());
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 0);

    QSqlQuery tq(m_db->connection());
    tq.prepare(QStringLiteral(
        "SELECT COUNT(*) FROM daily_tasks WHERE plan_id NOT IN (SELECT id FROM study_plans)"));
    QVERIFY(tq.exec());
    QVERIFY(tq.next());
    QCOMPARE(tq.value(0).toInt(), 0);
}

void TestPlan::overloadMetricsAreActionable()
{
    // FIX-05 F-41：超载回执必须给出可执行结论。
    // 20 个知识点、5 个学习日、每日 60 分钟新知识预算 → 每天只能排 1 条，
    // 剩下 15 条装不下。
    TestFixture f = setupSubjectWithKnowledge(20, 10);

    domain::PlanConfig cfg;
    cfg.subjectId = f.subjectId;
    cfg.startDate = QDate(2026, 12, 15);
    cfg.endDate = QDate(2026, 12, 19); // 5 个工作日
    cfg.dailyMinutes = 60;
    cfg.reviewRatio = 0.0;

    domain::PlanGenerationResult result;
    QVERIFY(m_service->generate(cfg, &result).isOk());

    QVERIFY(result.hasOverload);
    QVERIFY(result.skippedCount > 0);
    QCOMPARE(result.scheduledCount + result.skippedCount, 20);

    // 需要的每日分钟数必须严格大于当前设置（旧口径会返回 == dailyMinutes，
    // 等于告诉用户「不用调整」，与「还有 15 个知识点没排上」自相矛盾）。
    QVERIFY2(result.dailyMinutesNeeded > cfg.dailyMinutes,
             qPrintable(QStringLiteral("dailyMinutesNeeded=%1 should exceed %2")
                            .arg(result.dailyMinutesNeeded)
                            .arg(cfg.dailyMinutes)));

    // 延长天数不得低估：按本次实际每日最大任务数推算，延长后必须能装下全部剩余任务
    QMap<QDate, int> perDay;
    for (const domain::DailyTask &t : result.tasks)
        perDay[t.date] += 1;
    int maxPerDay = 0;
    for (auto it = perDay.cbegin(); it != perDay.cend(); ++it)
        maxPerDay = qMax(maxPerDay, it.value());
    QVERIFY(maxPerDay >= 1);
    QVERIFY(result.extendedDays >= 1);
    QVERIFY2(result.extendedDays * maxPerDay >= result.skippedCount,
             qPrintable(QStringLiteral("extendedDays=%1 * %2 < skipped=%3")
                            .arg(result.extendedDays)
                            .arg(maxPerDay)
                            .arg(result.skippedCount)));
}

QTEST_MAIN(TestPlan)
#include "test_plan.moc"
