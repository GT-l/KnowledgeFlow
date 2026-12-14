#include <QtTest/QtTest>

#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <memory>

#include "Application/AdaptivePlanService.h"
#include "Application/MasteryService.h"
#include "Application/StudyPlanService.h"
#include "Domain/AdaptivePlan.h"
#include "Domain/AppPaths.h"
#include "Domain/StudyPlan.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/PlanRepository.h"

using namespace kf;

/**
 * @brief B08 自适应计划 V2 测试。
 *
 * 验收口径（批次提示词）：
 *  1. 基于依赖、掌握度、重要性、到期复习与时间预算重排；
 *  2. 已完成任务、用户锁定任务、历史记录必须保留；
 *  3. 重排之前必须能拿到差异预览，且预览与应用结果一致；
 *  4. 排不下/被阻塞/被跳过的知识点都要如实计数，不静默丢弃。
 */
class TestAdaptive : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void preservesCompletedAndLockedTasks();
    void dependencyOrdersNewKnowledge();
    void masteredKnowledgeIsSkipped();
    void dueReviewIsScheduledAndNotDuplicated();
    void reviewOverloadIsReported();
    void diffCountsAreConsistent();
    void applyPersistsTasksAndRevision();
    void previewDoesNotModifyDatabase();
    void cycleNodesAreBlocked();
    void capacityShortageIsReported();
    void maxNewPerDayRespected();
    void lockedTaskConsumesBudget();
    void invalidPlanStateIsRejected();
    void secondApplyIsIdempotent();

private:
    qint64 newSubject(const QString &name);
    qint64 addKnowledge(qint64 subjectId, const QString &name, int importance, int minutes);
    qint64 addPrerequisite(qint64 subjectId, qint64 fromId, qint64 toId);
    qint64 addCorrectAttempts(qint64 subjectId, qint64 knowledgeId, int count);
    void addReviewState(qint64 subjectId, qint64 knowledgeId, const QDate &dueDate);
    qint64 makePlan(qint64 subjectId, const QDate &start, int days, int dailyMinutes,
                    double reviewRatio = 0.0, int maxNewPerDay = 0);
    QList<domain::DailyTask> tasksOf(qint64 planId);
    domain::DailyTask taskFor(qint64 planId, qint64 knowledgeId);

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::StudyPlanService> m_planService;
    std::unique_ptr<application::AdaptivePlanService> m_adaptive;
    std::unique_ptr<application::MasteryService> m_mastery;
    std::unique_ptr<infra::PlanRepository> m_plans;
};

void TestAdaptive::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>(QStringLiteral("kf-adaptive-test"));
    QVERIFY2(m_db->open(m_dir.path() + QStringLiteral("/adaptive-test.db")).isOk(),
             "test database must open");
    QCOMPARE(m_db->schemaVersion(), 16);
    m_planService = std::make_unique<application::StudyPlanService>(*m_db);
    m_adaptive = std::make_unique<application::AdaptivePlanService>(*m_db);
    m_mastery = std::make_unique<application::MasteryService>(*m_db);
    m_plans = std::make_unique<infra::PlanRepository>(*m_db);
}

qint64 TestAdaptive::newSubject(const QString &name)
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

qint64 TestAdaptive::addKnowledge(qint64 subjectId, const QString &name, int importance,
                                int minutes)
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

qint64 TestAdaptive::addPrerequisite(qint64 subjectId, qint64 fromId, qint64 toId)
{
    Q_UNUSED(subjectId);
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO knowledge_relations (source_knowledge_id,target_knowledge_id,relation_type,"
        "confidence,source_type,review_status) VALUES (?,?,'prerequisite',0.9,'user','confirmed')"));
    q.addBindValue(fromId);
    q.addBindValue(toId);
    return q.exec() ? q.lastInsertId().toLongLong() : 0;
}

qint64 TestAdaptive::addCorrectAttempts(qint64 subjectId, qint64 knowledgeId, int count)
{
    QSqlQuery question(m_db->connection());
    question.prepare(QStringLiteral(
        "INSERT INTO questions (subject_id,knowledge_id,question_type,content,answer_data,"
        "explanation,difficulty,verification_status,created_at,updated_at) "
        "VALUES (?,?,'judge','题干','{\"answer\":true}','',2,'verified',?,?)"));
    question.addBindValue(subjectId);
    question.addBindValue(knowledgeId);
    question.addBindValue(infra::Database::nowIsoUtc());
    question.addBindValue(infra::Database::nowIsoUtc());
    if (!question.exec())
        return 0;
    const qint64 questionId = question.lastInsertId().toLongLong();
    for (int i = 0; i < count; ++i)
    {
        QSqlQuery record(m_db->connection());
        record.prepare(QStringLiteral(
            "INSERT INTO question_records (question_id,session_id,user_answer,is_correct,"
            "duration_seconds,answered_at) VALUES (?,'','',1,10,?)"));
        record.addBindValue(questionId);
        record.addBindValue(infra::Database::nowIsoUtc());
        if (!record.exec())
            return 0;
    }
    return questionId;
}

void TestAdaptive::addReviewState(qint64 subjectId, qint64 knowledgeId, const QDate &dueDate)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO review_states (subject_id,knowledge_id,repetition,interval_days,ease_factor,"
        "due_date,last_reviewed_at,lapses,algorithm,algorithm_version,updated_at) "
        "VALUES (?,?,1,1,2.5,?,'',0,'b06-sm2','b06-sm2-v1',?)"));
    q.addBindValue(subjectId);
    q.addBindValue(knowledgeId);
    q.addBindValue(dueDate.toString(Qt::ISODate));
    q.addBindValue(infra::Database::nowIsoUtc());
    QVERIFY(q.exec());
}

qint64 TestAdaptive::makePlan(qint64 subjectId, const QDate &start, int days, int dailyMinutes,
                              double reviewRatio, int maxNewPerDay)
{
    domain::PlanConfig config;
    config.subjectId = subjectId;
    config.startDate = start;
    config.days = days;
    config.dailyMinutes = dailyMinutes;
    config.reviewRatio = reviewRatio;
    config.allowedWeekdays = {1, 2, 3, 4, 5, 6, 7};
    config.allowWeekend = true;
    config.maxNewPerDay = maxNewPerDay;
    domain::PlanGenerationResult result;
    const domain::AppError err = m_planService->generate(config, &result);
    return err.isOk() ? result.planId : 0;
}

QList<domain::DailyTask> TestAdaptive::tasksOf(qint64 planId)
{
    QList<domain::DailyTask> tasks;
    m_plans->listTasks(planId, &tasks);
    return tasks;
}

domain::DailyTask TestAdaptive::taskFor(qint64 planId, qint64 knowledgeId)
{
    const QList<domain::DailyTask> tasks = tasksOf(planId);
    for (const domain::DailyTask &task : tasks)
    {
        if (task.knowledgeId == knowledgeId)
            return task;
    }
    return domain::DailyTask();
}

void TestAdaptive::preservesCompletedAndLockedTasks()
{
    const qint64 subjectId = newSubject(QStringLiteral("自适应-保留"));
    QList<qint64> ids;
    for (int i = 1; i <= 4; ++i)
    {
        const qint64 id = addKnowledge(subjectId, QStringLiteral("保留%1").arg(i), 2, 15);
        QVERIFY(id > 0);
        ids.append(id);
    }
    const QDate start(2026, 5, 11);
    const qint64 planId = makePlan(subjectId, start, 4, 60);
    QVERIFY(planId > 0);

    const domain::DailyTask first = tasksOf(planId).first();
    QVERIFY(m_planService->completeTask(first.id).isOk());
    const domain::DailyTask second = tasksOf(planId).at(1);
    QSqlQuery lock(m_db->connection());
    lock.prepare(QStringLiteral("UPDATE daily_tasks SET locked_by_user = 1 WHERE id = ?"));
    lock.addBindValue(second.id);
    QVERIFY(lock.exec());

    domain::AdaptivePlanResult preview;
    QVERIFY(m_adaptive->preview(planId, domain::AdaptivePlanOptions(), &preview).isOk());
    QVERIFY2(preview.diff.keptCompleted >= 1, qPrintable(preview.summary));
    QVERIFY2(preview.diff.keptLocked >= 1, qPrintable(preview.summary));

    QVERIFY(m_adaptive->apply(planId, domain::AdaptivePlanOptions(), nullptr).isOk());
    const QList<domain::DailyTask> after = tasksOf(planId);
    bool completedKept = false;
    bool lockedKept = false;
    for (const domain::DailyTask &task : after)
    {
        if (task.id == first.id && task.status == domain::TaskStatus::Completed)
            completedKept = true;
        if (task.id == second.id && task.lockedByUser && task.date == second.date)
            lockedKept = true;
    }
    QVERIFY2(completedKept, "已完成任务必须保留");
    QVERIFY2(lockedKept, "用户锁定任务必须保留且不改期");
}

void TestAdaptive::dependencyOrdersNewKnowledge()
{
    const qint64 subjectId = newSubject(QStringLiteral("自适应-依赖"));
    const qint64 prereq = addKnowledge(subjectId, QStringLiteral("前置甲"), 3, 15);
    const qint64 dependent = addKnowledge(subjectId, QStringLiteral("后续乙"), 1, 15);
    QVERIFY(prereq > 0 && dependent > 0);
    QVERIFY(addPrerequisite(subjectId, prereq, dependent) > 0);

    // 取消现有任务，直接构造一个空计划起点：先建计划再删任务
    const qint64 planId = makePlan(subjectId, QDate(2026, 5, 11), 4, 20, 0.0);
    QVERIFY(planId > 0);
    QSqlQuery clear(m_db->connection());
    clear.prepare(QStringLiteral("DELETE FROM daily_tasks WHERE plan_id = ?"));
    clear.addBindValue(planId);
    QVERIFY(clear.exec());

    domain::AdaptivePlanResult result;
    QVERIFY(m_adaptive->apply(planId, domain::AdaptivePlanOptions(), &result).isOk());
    const domain::DailyTask a = taskFor(planId, prereq);
    const domain::DailyTask b = taskFor(planId, dependent);
    QVERIFY2(a.id > 0, qPrintable(result.summary));
    QVERIFY2(b.id > 0, qPrintable(result.summary));
    QVERIFY2(a.date < b.date,
             qPrintable(QStringLiteral("前置 %1 应早于后续 %2")
                            .arg(a.date.toString(Qt::ISODate), b.date.toString(Qt::ISODate))));
}

void TestAdaptive::masteredKnowledgeIsSkipped()
{
    const qint64 subjectId = newSubject(QStringLiteral("自适应-已掌握"));
    const qint64 mastered = addKnowledge(subjectId, QStringLiteral("已掌握"), 3, 15);
    const qint64 fresh = addKnowledge(subjectId, QStringLiteral("未掌握"), 1, 15);
    QVERIFY(mastered > 0 && fresh > 0);
    QVERIFY(addCorrectAttempts(subjectId, mastered, 12) > 0);
    domain::MasteryResult masteryResult;
    QVERIFY(m_mastery->compute(subjectId, QDate(2026, 5, 11), domain::MasteryOptions(),
                               &masteryResult).isOk());

    const qint64 planId = makePlan(subjectId, QDate(2026, 5, 11), 3, 40, 0.0);
    QVERIFY(planId > 0);

    domain::AdaptivePlanResult preview;
    QVERIFY(m_adaptive->preview(planId, domain::AdaptivePlanOptions(), &preview).isOk());
    QCOMPARE(preview.skippedMastered, 1);
    QVERIFY2(preview.summary.contains(QStringLiteral("掌握度已达标")), qPrintable(preview.summary));

    QVERIFY(m_adaptive->apply(planId, domain::AdaptivePlanOptions(), nullptr).isOk());
    const QList<domain::DailyTask> tasks = tasksOf(planId);
    for (const domain::DailyTask &task : tasks)
        QVERIFY2(task.knowledgeId != mastered, "已掌握知识点不应再排新学");
    QVERIFY(taskFor(planId, fresh).id > 0);
}

void TestAdaptive::dueReviewIsScheduledAndNotDuplicated()
{
    const qint64 subjectId = newSubject(QStringLiteral("自适应-复习"));
    const qint64 due = addKnowledge(subjectId, QStringLiteral("到期复习"), 2, 15);
    const qint64 other = addKnowledge(subjectId, QStringLiteral("普通新学"), 2, 15);
    QVERIFY(due > 0 && other > 0);
    const QDate start(2026, 5, 11);
    addReviewState(subjectId, due, start);

    const qint64 planId = makePlan(subjectId, start, 3, 60, 0.3);
    QVERIFY(planId > 0);
    QSqlQuery clear(m_db->connection());
    clear.prepare(QStringLiteral("DELETE FROM daily_tasks WHERE plan_id = ?"));
    clear.addBindValue(planId);
    QVERIFY(clear.exec());

    domain::AdaptivePlanResult result;
    QVERIFY(m_adaptive->apply(planId, domain::AdaptivePlanOptions(), &result).isOk());
    const QList<domain::DailyTask> tasks = tasksOf(planId);
    int reviewCount = 0;
    int newCountForDue = 0;
    for (const domain::DailyTask &task : tasks)
    {
        if (task.knowledgeId != due)
            continue;
        if (task.taskType == domain::TaskType::Review)
            ++reviewCount;
        if (task.taskType == domain::TaskType::New)
            ++newCountForDue;
    }
    QCOMPARE(reviewCount, 1);
    QCOMPARE(newCountForDue, 0);
    QCOMPARE(result.scheduledReviews, 1);
}

void TestAdaptive::reviewOverloadIsReported()
{
    const qint64 subjectId = newSubject(QStringLiteral("自适应-复习超载"));
    const qint64 due = addKnowledge(subjectId, QStringLiteral("超载复习"), 2, 30);
    QVERIFY(due > 0);
    const QDate start(2026, 5, 11);
    addReviewState(subjectId, due, start);
    const qint64 planId = makePlan(subjectId, start, 2, 20, 0.3); // 复习预算 6 分钟
    QVERIFY(planId > 0);

    domain::AdaptivePlanResult preview;
    QVERIFY(m_adaptive->preview(planId, domain::AdaptivePlanOptions(), &preview).isOk());
    QCOMPARE(preview.scheduledReviews, 1); // 不因为预算不够就丢掉复习
    QVERIFY2(!preview.diff.overloadedDates.isEmpty(), qPrintable(preview.summary));
    QVERIFY2(preview.summary.contains(QStringLiteral("复习超载")), qPrintable(preview.summary));
}

void TestAdaptive::diffCountsAreConsistent()
{
    const qint64 subjectId = newSubject(QStringLiteral("自适应-差异"));
    QList<qint64> ids;
    for (int i = 1; i <= 3; ++i)
    {
        const qint64 id = addKnowledge(subjectId, QStringLiteral("差异%1").arg(i), 2, 15);
        QVERIFY(id > 0);
        ids.append(id);
    }
    const qint64 planId = makePlan(subjectId, QDate(2026, 5, 11), 3, 45);
    QVERIFY(planId > 0);

    domain::AdaptivePlanResult preview;
    QVERIFY(m_adaptive->preview(planId, domain::AdaptivePlanOptions(), &preview).isOk());
    int counted = preview.diff.added + preview.diff.removed + preview.diff.moved
                  + preview.diff.keptCompleted + preview.diff.keptLocked + preview.diff.unchanged;
    QCOMPARE(counted, preview.diff.changes.size());

    domain::AdaptivePlanResult applied;
    QVERIFY(m_adaptive->apply(planId, domain::AdaptivePlanOptions(), &applied).isOk());
    QCOMPARE(applied.diff.added, preview.diff.added);
    QCOMPARE(applied.diff.removed, preview.diff.removed);
    QCOMPARE(applied.diff.moved, preview.diff.moved);
}

void TestAdaptive::applyPersistsTasksAndRevision()
{
    const qint64 subjectId = newSubject(QStringLiteral("自适应-留痕"));
    const qint64 id = addKnowledge(subjectId, QStringLiteral("留痕知识点"), 2, 15);
    QVERIFY(id > 0);
    const qint64 planId = makePlan(subjectId, QDate(2026, 5, 11), 2, 40);
    QVERIFY(planId > 0);

    qint64 revisionId = 0;
    domain::AdaptivePlanResult result;
    QVERIFY(m_adaptive->apply(planId, domain::AdaptivePlanOptions(), &result, &revisionId).isOk());
    QVERIFY(revisionId > 0);

    QList<domain::PlanRevision> revisions;
    QVERIFY(m_adaptive->listRevisions(planId, &revisions).isOk());
    QCOMPARE(revisions.size(), 1);
    QCOMPARE(revisions.first().added, result.diff.added);
    QCOMPARE(revisions.first().algorithmVersion, QStringLiteral("b08-adaptive-v1"));
    QVERIFY(!revisions.first().summary.isEmpty());
    QVERIFY2(tasksOf(planId).size() >= result.tasks.size(), "写入后任务数不应少于新任务数");
}

void TestAdaptive::previewDoesNotModifyDatabase()
{
    const qint64 subjectId = newSubject(QStringLiteral("自适应-预览"));
    QVERIFY(addKnowledge(subjectId, QStringLiteral("预览知识点"), 2, 15) > 0);
    const qint64 planId = makePlan(subjectId, QDate(2026, 5, 11), 2, 40);
    QVERIFY(planId > 0);
    const QList<domain::DailyTask> before = tasksOf(planId);

    domain::AdaptivePlanResult preview;
    QVERIFY(m_adaptive->preview(planId, domain::AdaptivePlanOptions(), &preview).isOk());
    const QList<domain::DailyTask> after = tasksOf(planId);
    QCOMPARE(after.size(), before.size());
    for (int i = 0; i < before.size(); ++i)
    {
        QCOMPARE(after.at(i).id, before.at(i).id);
        QCOMPARE(after.at(i).date, before.at(i).date);
        QCOMPARE(after.at(i).status, before.at(i).status);
    }

    QList<domain::PlanRevision> revisions;
    QVERIFY(m_adaptive->listRevisions(planId, &revisions).isOk());
    QVERIFY(revisions.isEmpty());
}

void TestAdaptive::cycleNodesAreBlocked()
{
    const qint64 subjectId = newSubject(QStringLiteral("自适应-环"));
    const qint64 a = addKnowledge(subjectId, QStringLiteral("环甲"), 3, 15);
    const qint64 b = addKnowledge(subjectId, QStringLiteral("环乙"), 2, 15);
    QVERIFY(a > 0 && b > 0);
    QVERIFY(addPrerequisite(subjectId, a, b) > 0);
    QVERIFY(addPrerequisite(subjectId, b, a) > 0);

    const qint64 planId = makePlan(subjectId, QDate(2026, 5, 11), 3, 60);
    QVERIFY(planId > 0);

    domain::AdaptivePlanResult preview;
    QVERIFY(m_adaptive->preview(planId, domain::AdaptivePlanOptions(), &preview).isOk());
    QCOMPARE(preview.blockedByCycle, 2);
    QVERIFY2(preview.summary.contains(QStringLiteral("循环依赖")), qPrintable(preview.summary));

    QVERIFY(m_adaptive->apply(planId, domain::AdaptivePlanOptions(), nullptr).isOk());
    QVERIFY(taskFor(planId, a).id == 0);
    QVERIFY(taskFor(planId, b).id == 0);
}

void TestAdaptive::capacityShortageIsReported()
{
    const qint64 subjectId = newSubject(QStringLiteral("自适应-容量"));
    for (int i = 1; i <= 10; ++i)
        QVERIFY(addKnowledge(subjectId, QStringLiteral("容量%1").arg(i), 2, 15) > 0);
    const qint64 planId = makePlan(subjectId, QDate(2026, 5, 11), 2, 20, 0.0);
    QVERIFY(planId > 0);

    domain::AdaptivePlanResult preview;
    QVERIFY(m_adaptive->preview(planId, domain::AdaptivePlanOptions(), &preview).isOk());
    QCOMPARE(preview.scheduledNew, 2); // 每天 20 分钟只放得下 1 个 15 分钟
    QCOMPARE(preview.unscheduledNew, 8);
    QVERIFY2(preview.summary.contains(QStringLiteral("容量不足")), qPrintable(preview.summary));
}

void TestAdaptive::maxNewPerDayRespected()
{
    const qint64 subjectId = newSubject(QStringLiteral("自适应-每日上限"));
    for (int i = 1; i <= 6; ++i)
        QVERIFY(addKnowledge(subjectId, QStringLiteral("上限%1").arg(i), 2, 10) > 0);
    const qint64 planId = makePlan(subjectId, QDate(2026, 5, 11), 3, 120, 0.0, 2);
    QVERIFY(planId > 0);

    domain::AdaptivePlanOptions options;
    options.maxNewPerDay = 1;
    domain::AdaptivePlanResult preview;
    QVERIFY(m_adaptive->preview(planId, options, &preview).isOk());

    const QList<domain::DailyTask> tasks = tasksOf(planId);
    Q_UNUSED(tasks);
    QHash<QDate, int> perDay;
    for (const domain::DailyTask &task : preview.tasks)
    {
        if (task.taskType == domain::TaskType::New)
            ++perDay[task.date];
    }
    for (auto it = perDay.constBegin(); it != perDay.constEnd(); ++it)
        QVERIFY2(it.value() <= 1, "每日新学上限必须生效");
    QCOMPARE(preview.scheduledNew, 3);
}

void TestAdaptive::lockedTaskConsumesBudget()
{
    const qint64 subjectId = newSubject(QStringLiteral("自适应-锁定预算"));
    const qint64 lockedKnowledge = addKnowledge(subjectId, QStringLiteral("锁定项"), 3, 30);
    const qint64 other = addKnowledge(subjectId, QStringLiteral("其他项"), 1, 30);
    QVERIFY(lockedKnowledge > 0 && other > 0);
    const QDate start(2026, 5, 11);
    const qint64 planId = makePlan(subjectId, start, 1, 40, 0.0); // 当天新学预算 40 分钟
    QVERIFY(planId > 0);

    const domain::DailyTask task = taskFor(planId, lockedKnowledge);
    QVERIFY(task.id > 0);
    QSqlQuery lock(m_db->connection());
    lock.prepare(QStringLiteral("UPDATE daily_tasks SET locked_by_user = 1 WHERE id = ?"));
    lock.addBindValue(task.id);
    QVERIFY(lock.exec());
    // 清掉另一个未锁定任务，避免它占预算
    QSqlQuery clear(m_db->connection());
    clear.prepare(QStringLiteral("DELETE FROM daily_tasks WHERE plan_id = ? AND locked_by_user = 0"));
    clear.addBindValue(planId);
    QVERIFY(clear.exec());

    domain::AdaptivePlanResult preview;
    QVERIFY(m_adaptive->preview(planId, domain::AdaptivePlanOptions(), &preview).isOk());
    // 锁定任务占掉 30 分钟，剩余 10 分钟放不下 30 分钟的 other
    QCOMPARE(preview.scheduledNew, 0);
    QCOMPARE(preview.unscheduledNew, 1);
}

void TestAdaptive::invalidPlanStateIsRejected()
{
    domain::AdaptivePlanResult result;
    QCOMPARE(m_adaptive->preview(0, domain::AdaptivePlanOptions(), &result).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(m_adaptive->preview(999999, domain::AdaptivePlanOptions(), &result).code(),
             domain::ErrorCode::NotFound);

    const qint64 subjectId = newSubject(QStringLiteral("自适应-状态"));
    QVERIFY(addKnowledge(subjectId, QStringLiteral("状态知识点"), 2, 15) > 0);
    const qint64 planId = makePlan(subjectId, QDate(2026, 5, 11), 2, 40);
    QVERIFY(planId > 0);
    QVERIFY(m_planService->cancelPlan(planId).isOk());
    QCOMPARE(m_adaptive->preview(planId, domain::AdaptivePlanOptions(), &result).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(m_adaptive->apply(planId, domain::AdaptivePlanOptions(), &result).code(),
             domain::ErrorCode::InvalidArgument);
}

void TestAdaptive::secondApplyIsIdempotent()
{
    const qint64 subjectId = newSubject(QStringLiteral("自适应-幂等"));
    for (int i = 1; i <= 3; ++i)
        QVERIFY(addKnowledge(subjectId, QStringLiteral("幂等%1").arg(i), 2, 15) > 0);
    const qint64 planId = makePlan(subjectId, QDate(2026, 5, 11), 3, 45);
    QVERIFY(planId > 0);

    QVERIFY(m_adaptive->apply(planId, domain::AdaptivePlanOptions(), nullptr).isOk());
    const int firstCount = tasksOf(planId).size();

    domain::AdaptivePlanResult second;
    QVERIFY(m_adaptive->apply(planId, domain::AdaptivePlanOptions(), &second).isOk());
    QCOMPARE(tasksOf(planId).size(), firstCount);
    QCOMPARE(second.diff.added, 0);
    QCOMPARE(second.diff.removed, 0);
    QCOMPARE(second.diff.moved, 0);
    QCOMPARE(second.diff.unchanged, second.tasks.size());

    QList<domain::PlanRevision> revisions;
    QVERIFY(m_adaptive->listRevisions(planId, &revisions).isOk());
    QCOMPARE(revisions.size(), 2); // 历史只增不减
}

QTEST_MAIN(TestAdaptive)
#include "test_adaptive.moc"
