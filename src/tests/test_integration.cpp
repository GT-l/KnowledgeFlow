#include <QtTest/QtTest>

#include <QDate>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <memory>

#include "Application/KnowledgeService.h"
#include "Application/LearningService.h"
#include "Application/QuizService.h"
#include "Application/StatsService.h"
#include "Application/StudyPlanService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Domain/Knowledge.h"
#include "Domain/Question.h"
#include "Domain/StudyPlan.h"
#include "Domain/StudySession.h"
#include "Infrastructure/Database.h"

using namespace kf;

static int g_testCounter = 0; ///< 给每个测试用唯一 DB 连接名

/**
 * @brief 辅助：在指定 DB 中创建 subject + n 个 confirmed 知识点。
 */
static void makeKnowledge(infra::Database &db,
                           application::KnowledgeService &kp,
                           qint64 subjectId, int n)
{
    for (int i = 0; i < n; ++i)
    {
        qint64 kid = 0;
        kp.create(subjectId, QString("K%1").arg(i),
                  QString(), QString(), &kid);
        QSqlQuery q(db.connection());
        q.prepare("UPDATE knowledge_points SET review_status = 'confirmed' WHERE id = ?");
        q.addBindValue(kid);
        q.exec();
    }
}

// ============ 声明 ============

class TestIntegration : public QObject
{
    Q_OBJECT

private slots:
    void happyPath_fullLearningLoop();
    void happyPath_quizAfterLearning();
    void planRegenerateKeepsCompletedAcrossRestart();
    void quizStatsAfterRestart();
    void concurrentStartRejected();
};

// ============ 测试用例 ============

void TestIntegration::happyPath_fullLearningLoop()
{
    QTemporaryDir tmp;
    domain::AppPaths::setOverrideRoot(tmp.path());
    auto db = std::make_unique<infra::Database>(QStringLiteral("int-e2e-%1").arg(++g_testCounter));
    db->open(tmp.path() + "/e2e.db");
    auto subs = std::make_unique<application::SubjectService>(*db);
    auto kp   = std::make_unique<application::KnowledgeService>(*db);
    auto planner = std::make_unique<application::StudyPlanService>(*db);
    auto learn = std::make_unique<application::LearningService>(*db);

    const int N = 3;

    qint64 sid = 0;
    QVERIFY(subs->create("E2E-Loop", "", "", &sid).isOk());
    makeKnowledge(*db, *kp, sid, N);

    domain::PlanConfig cfg;
    cfg.subjectId = sid;
    cfg.startDate = QDate::currentDate();
    cfg.days = N;
    cfg.dailyMinutes = 500;
    cfg.reviewRatio = 0.0;
    cfg.allowWeekend = true;

    domain::PlanGenerationResult gen;
    QVERIFY(planner->generate(cfg, &gen).isOk());
    QVERIFY(gen.planId > 0);
    QVERIFY(!gen.tasks.isEmpty());

    for (const domain::DailyTask &task : gen.tasks)
    {
        QVERIFY(learn->startTask(task.id, nullptr).isOk());
        QVERIFY(learn->completeTask(task.id, 45, QStringLiteral("done")).isOk());
    }

    QList<domain::DailyTask> done;
    planner->listTasks(gen.planId, &done);
    int completed = 0;
    for (const domain::DailyTask &t : done)
        if (t.status == domain::TaskStatus::Completed) completed++;
    QCOMPARE(completed, done.size());

    QList<domain::StudyRecord> records;
    learn->recordsByPlan(gen.planId, &records);
    QCOMPARE(records.size(), done.size());
}

void TestIntegration::happyPath_quizAfterLearning()
{
    QTemporaryDir tmp;
    domain::AppPaths::setOverrideRoot(tmp.path());
    auto db = std::make_unique<infra::Database>(QStringLiteral("int-quiz-%1").arg(++g_testCounter));
    db->open(tmp.path() + "/e2e-quiz.db");
    auto subs = std::make_unique<application::SubjectService>(*db);
    auto kp   = std::make_unique<application::KnowledgeService>(*db);
    auto planner = std::make_unique<application::StudyPlanService>(*db);
    auto learn = std::make_unique<application::LearningService>(*db);
    auto quiz = std::make_unique<application::QuizService>(*db);
    auto stats = std::make_unique<application::StatsService>(*db);

    const int N = 3;
    qint64 sid = 0;
    subs->create("E2E-Quiz", "", "", &sid);
    makeKnowledge(*db, *kp, sid, N);

    domain::PlanConfig cfg;
    cfg.subjectId = sid;
    cfg.startDate = QDate::currentDate();
    cfg.days = N;
    cfg.dailyMinutes = 500;
    cfg.reviewRatio = 0.0;
    cfg.allowWeekend = true;
    domain::PlanGenerationResult gen;
    QVERIFY(planner->generate(cfg, &gen).isOk());
    QVERIFY(gen.planId > 0);

    QList<domain::DailyTask> allTasks;
    planner->listTasks(gen.planId, &allTasks);
    QVERIFY(!allTasks.isEmpty());
    for (const domain::DailyTask &t : allTasks)
    {
        learn->startTask(t.id, nullptr);
        learn->completeTask(t.id, 45, QString());
    }

    for (int i = 1; i <= 2; ++i)
    {
        domain::Question q;
        q.subjectId = sid;
        q.questionType = domain::QuestionType::Single;
        q.content = QString("Q%1").arg(i);
        // answerData 按 Domain/Question.h 的 JSON 契约构造
        q.answerData = QStringLiteral(R"({"options":["A","B"],"answer":0})");
        q.verificationStatus = "verified";
        quiz->createQuestion(q, nullptr);
    }

    QString sessionId;
    QList<domain::Question> questions;
    QVERIFY(quiz->composeQuiz(sid, 2, &sessionId, &questions).isOk());
    QCOMPARE(questions.size(), 2);

    // 用户作答按契约：单选=选项下标；"0" 正确、"1" 错误
    quiz->submitAnswer(sessionId, questions[0].id, QStringLiteral("0"), 5, nullptr);
    quiz->submitAnswer(sessionId, questions[1].id, QStringLiteral("1"), 5, nullptr);

    domain::QuizSession session;
    QVERIFY(quiz->getSession(sessionId, &session).isOk());
    QCOMPARE(session.correctCount, 1);

    domain::StatsSummary s;
    QVERIFY(stats->summary(sid, &s).isOk());
    QCOMPARE(s.totalAttempts, 2);
    QCOMPARE(s.totalAnswered, 1);
}

void TestIntegration::planRegenerateKeepsCompletedAcrossRestart()
{
    QTemporaryDir tmp;
    domain::AppPaths::setOverrideRoot(tmp.path());
    auto db = std::make_unique<infra::Database>(QStringLiteral("int-restart-%1").arg(++g_testCounter));
    db->open(tmp.path() + "/restart.db");
    auto subs = std::make_unique<application::SubjectService>(*db);
    auto kp   = std::make_unique<application::KnowledgeService>(*db);
    auto planner = std::make_unique<application::StudyPlanService>(*db);
    auto learn = std::make_unique<application::LearningService>(*db);

    qint64 sid = 0;
    subs->create("RestartSubj", "", "", &sid);
    makeKnowledge(*db, *kp, sid, 3);

    domain::PlanConfig cfg;
    cfg.subjectId = sid;
    cfg.startDate = QDate::currentDate();
    cfg.days = 3;
    cfg.dailyMinutes = 500;
    cfg.reviewRatio = 0.0;
    cfg.allowWeekend = true;
    domain::PlanGenerationResult gen;
    QVERIFY(planner->generate(cfg, &gen).isOk());
    QVERIFY(gen.planId > 0);

    QList<domain::DailyTask> tasks;
    planner->listTasks(gen.planId, &tasks);
    QVERIFY(!tasks.isEmpty());
    const qint64 firstTaskId = tasks.first().id;

    learn->startTask(firstTaskId, nullptr);
    learn->completeTask(firstTaskId, 30, QStringLiteral("before restart"));

    // 重启：同一个连接名重新 open
    db->close();
    db->open(tmp.path() + "/restart.db");
    auto planner2 = std::make_unique<application::StudyPlanService>(*db);

    domain::StudyPlan plan;
    QVERIFY(planner2->find(gen.planId, &plan).isOk());
    QCOMPARE(plan.status, domain::PlanStatus::Active);

    QVERIFY(planner2->regenerate(gen.planId, nullptr).isOk());

    QList<domain::DailyTask> after;
    planner2->listTasks(gen.planId, &after);
    bool foundCompleted = false;
    for (const domain::DailyTask &t : after)
        if (t.status == domain::TaskStatus::Completed)
        {
            foundCompleted = true;
            break;
        }
    QVERIFY2(foundCompleted, "completed task must survive regenerate");
}

void TestIntegration::quizStatsAfterRestart()
{
    QTemporaryDir tmp;
    domain::AppPaths::setOverrideRoot(tmp.path());
    auto db = std::make_unique<infra::Database>(QStringLiteral("int-stats-restart-%1").arg(++g_testCounter));
    db->open(tmp.path() + "/stats-restart.db");
    auto subs = std::make_unique<application::SubjectService>(*db);
    auto quiz = std::make_unique<application::QuizService>(*db);
    auto stats = std::make_unique<application::StatsService>(*db);

    qint64 sid = 0;
    subs->create("QuizRestart", "", "", &sid);

    domain::Question q1, q2;
    q1.subjectId = q2.subjectId = sid;
    q1.questionType = q2.questionType = domain::QuestionType::Single;
    q1.content = "Q1"; q1.answerData = R"({"options":["A","B"],"answer":0})";
    q1.verificationStatus = "verified";
    q2.content = "Q2"; q2.answerData = R"({"options":["A","B"],"answer":1})";
    q2.verificationStatus = "verified";
    quiz->createQuestion(q1, nullptr);
    quiz->createQuestion(q2, nullptr);

    QString sessionId;
    QList<domain::Question> questions;
    QVERIFY(quiz->composeQuiz(sid, 2, &sessionId, &questions).isOk());
    QVERIFY(questions.size() == 2);
    quiz->submitAnswer(sessionId, questions[0].id, QStringLiteral("0"), 5, nullptr);
    quiz->submitAnswer(sessionId, questions[1].id, QStringLiteral("0"), 5, nullptr);

    db->close();
    db->open(tmp.path() + "/stats-restart.db");
    auto stats2 = std::make_unique<application::StatsService>(*db);
    auto quiz2 = std::make_unique<application::QuizService>(*db);

    domain::StatsSummary s;
    QVERIFY(stats2->summary(sid, &s).isOk());
    QCOMPARE(s.totalAttempts, 2);
    QCOMPARE(s.totalAnswered, 1);

    domain::QuizSession session;
    QVERIFY(quiz2->getSession(sessionId, &session).isOk());
    QCOMPARE(session.correctCount, 1);
}

void TestIntegration::concurrentStartRejected()
{
    QTemporaryDir tmp;
    domain::AppPaths::setOverrideRoot(tmp.path());
    auto db = std::make_unique<infra::Database>(QStringLiteral("int-conc-%1").arg(++g_testCounter));
    db->open(tmp.path() + "/conc.db");
    auto subs = std::make_unique<application::SubjectService>(*db);
    auto kp   = std::make_unique<application::KnowledgeService>(*db);
    auto planner = std::make_unique<application::StudyPlanService>(*db);
    auto learn = std::make_unique<application::LearningService>(*db);

    qint64 sid = 0;
    subs->create("Conc", "", "", &sid);
    makeKnowledge(*db, *kp, sid, 1);

    domain::PlanConfig cfg;
    cfg.subjectId = sid;
    cfg.startDate = QDate::currentDate();
    cfg.days = 1;
    cfg.dailyMinutes = 500;
    cfg.reviewRatio = 0.0;
    cfg.allowWeekend = true;

    domain::PlanGenerationResult gen;
    QVERIFY(planner->generate(cfg, &gen).isOk());
    QVERIFY(gen.planId > 0);

    QList<domain::DailyTask> tasks;
    planner->listTasks(gen.planId, &tasks);
    QVERIFY(!tasks.isEmpty());
    const qint64 taskId = tasks.first().id;

    QVERIFY(learn->startTask(taskId, nullptr).isOk());
    QVERIFY(!learn->startTask(taskId, nullptr).isOk()); // 第二次被拒绝
}

QTEST_MAIN(TestIntegration)
#include "test_integration.moc"
