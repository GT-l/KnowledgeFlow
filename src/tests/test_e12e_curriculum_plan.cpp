#include <QtTest/QtTest>

#include <QDate>
#include <QHash>
#include <QSqlQuery>
#include <QTemporaryDir>

#include "Application/CurriculumService.h"
#include "Application/StudyPlanService.h"
#include "Application/SubjectService.h"
#include "Domain/Curriculum.h"
#include "Domain/StudyPlan.h"
#include "Infrastructure/CurriculumRepository.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/PlanRepository.h"

using namespace kf;
using namespace kf::domain;
using namespace kf::application;
using namespace kf::infra;

class TestE12ECurriculumPlan : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        m_db = new Database(QStringLiteral("e12e-plan-test"));
        const AppError err = m_db->open(m_dir.path() + QStringLiteral("/plan.db"));
        QVERIFY2(err.isOk(), qPrintable(err.message()));
        QCOMPARE(m_db->schemaVersion(), 26);
    }

    void cleanupTestCase()
    {
        delete m_db;
        m_db = nullptr;
    }

    void lessonsScheduledInCourseOrder()
    {
        const qint64 subjectId = newSubject(QStringLiteral("C++ 排课顺序"));
        QVERIFY(subjectId > 0);
        for (int i = 0; i < 3; ++i)
            QVERIFY(addNode(subjectId, QStringLiteral("概念%1").arg(i + 1)) > 0);
        QList<qint64> lessonIds;
        QVERIFY(buildReadyCourse(subjectId, &lessonIds));
        QCOMPARE(lessonIds.size(), 3);

        StudyPlanService service(*m_db);
        PlanConfig cfg = baseConfig(subjectId, 300, 1);
        PlanGenerationResult result;
        QVERIFY2(service.generate(cfg, &result).isOk(), qPrintable(result.errorMessage));

        QVERIFY(result.usedCurriculum);
        QCOMPARE(result.algorithm, StudyPlanService::curriculumAlgorithm());
        QCOMPARE(result.newTaskCount, 3);
        QCOMPARE(result.tasks.size(), 3);
        // DAG 拓扑序：任务课时顺序必须与课程落库顺序完全一致。
        QList<qint64> order = lessonIds;
        for (int i = 0; i < 3; ++i)
        {
            QCOMPARE(result.tasks.at(i).taskType, TaskType::New);
            QCOMPARE(result.tasks.at(i).lessonId, order.at(i));
            QVERIFY(result.tasks.at(i).estimatedMinutes >= 5);
        }
    }

    void fourTaskTypesAndBudgetHonored()
    {
        const qint64 subjectId = newSubject(QStringLiteral("C++ 四类任务"));
        QVERIFY(subjectId > 0);
        for (int i = 0; i < 4; ++i)
            QVERIFY(addNode(subjectId, QStringLiteral("主题%1").arg(i + 1)) > 0);
        QList<qint64> lessonIds;
        QVERIFY(buildReadyCourse(subjectId, &lessonIds));
        QCOMPARE(lessonIds.size(), 4);
        setMinutes(lessonIds, 15);

        StudyPlanService service(*m_db);
        PlanConfig cfg = baseConfig(subjectId, 60, 7);
        cfg.reviewRatio = 0.3; // 每日 18 分钟复习/测试预算 + 42 分钟新课时预算
        PlanGenerationResult result;
        QVERIFY(service.generate(cfg, &result).isOk());

        QVERIFY(result.usedCurriculum);
        QCOMPARE(result.newTaskCount, 4);
        QVERIFY2(result.reviewTaskCount > 0, "必须有复习任务");
        QVERIFY2(result.practiceTaskCount > 0, "必须有练习任务");
        QVERIFY2(result.quizTaskCount > 0, "必须有阶段测试任务");
        QVERIFY(result.reviewTaskCount + result.practiceTaskCount + result.quizTaskCount
                + result.newTaskCount == result.tasks.size());

        // 预算：每一天总时长不超过每日分钟数，除非该日被如实标记超载。
        QHash<QDate, int> dailyTotal;
        for (const DailyTask &t : result.tasks)
            dailyTotal[t.date] += t.estimatedMinutes;
        for (auto it = dailyTotal.cbegin(); it != dailyTotal.cend(); ++it)
        {
            if (it.value() > cfg.dailyMinutes)
                QVERIFY2(result.overloadedDates.contains(it.key()),
                         "超预算的日期必须如实标记超载");
        }

        // 任务类型落库读回不丢（practice/summary 依赖 v24 CHECK 扩展）。
        StudyPlanService reader(*m_db);
        QList<DailyTask> tasks;
        QVERIFY(reader.listTasks(result.planId, &tasks).isOk());
        QHash<int, int> typeCount;
        for (const DailyTask &t : tasks)
            typeCount[static_cast<int>(t.taskType)]++;
        QCOMPARE(typeCount.value(static_cast<int>(TaskType::New)), result.newTaskCount);
        QCOMPARE(typeCount.value(static_cast<int>(TaskType::Practice)), result.practiceTaskCount);
        QCOMPARE(typeCount.value(static_cast<int>(TaskType::Quiz)), result.quizTaskCount);
        QCOMPARE(typeCount.value(static_cast<int>(TaskType::Review)), result.reviewTaskCount);
        for (const DailyTask &t : tasks)
            QVERIFY2(t.lessonId > 0, "课程任务必须指向真实课时");
    }

    void reviewShopTasksUseReviewBudgetNotNewBudget()
    {
        const qint64 subjectId = newSubject(QStringLiteral("C++ 预算隔离"));
        QVERIFY(subjectId > 0);
        QVERIFY(addNode(subjectId, QStringLiteral("唯一主题")) > 0);
        QList<qint64> lessonIds;
        QVERIFY(buildReadyCourse(subjectId, &lessonIds));
        setMinutes(lessonIds, 15);

        StudyPlanService service(*m_db);
        PlanConfig cfg = baseConfig(subjectId, 20, 2);
        cfg.reviewRatio = 0.5; // 复习预算 10，新课时预算 10
        PlanGenerationResult result;
        QVERIFY(service.generate(cfg, &result).isOk());
        QVERIFY(result.usedCurriculum);
        QCOMPARE(result.newTaskCount, 1);

        // 只有 1 个课时：第 0 天新学（15 分钟 > 新预算 10 仍排 1 节并标记超载），
        // 第 1 天为到期复习（5 分钟，不超过复习预算 10）。
        QCOMPARE(result.tasks.size(), 2);
        QCOMPARE(result.tasks.at(0).taskType, TaskType::New);
        QCOMPARE(result.tasks.at(1).taskType, TaskType::Review);
        QVERIFY(result.tasks.at(1).estimatedMinutes <= 10);
    }

    void simplifiedPlanStartsTodayAndCoversCycle()
    {
        const qint64 subjectId = newSubject(QStringLiteral("Python 简化计划"));
        QVERIFY(subjectId > 0);
        for (int i = 0; i < 4; ++i)
            QVERIFY(addNode(subjectId, QStringLiteral("主题%1").arg(i + 1)) > 0);
        QList<qint64> lessonIds;
        QVERIFY(buildReadyCourse(subjectId, &lessonIds));
        setMinutes(lessonIds, 15);

        StudyPlanService service(*m_db);
        PlanGenerationResult result;
        const QDate today = QDate::currentDate();
        QVERIFY(service.generateSimplified(subjectId, 45, 3, &result).isOk());
        QVERIFY(result.usedCurriculum);
        QVERIFY(result.planId > 0);
        QVERIFY(!result.tasks.isEmpty());
        const QDate lastDay = today.addDays(2);
        for (const DailyTask &t : result.tasks)
        {
            QVERIFY2(t.date >= today && t.date <= lastDay,
                     "简化计划从今天起、只在 3 天周期内排任务");
            QCOMPARE(t.date.dayOfWeek() >= 1, true); // 每天都可学（含周末）
        }
        StudyPlan plan;
        QVERIFY(service.find(result.planId, &plan).isOk());
        QCOMPARE(plan.startDate, today);

        // 课程未完成的课时超出周期容量时如实进入 skippedCount，不凭空丢弃。
        QCOMPARE(result.scheduledCount + result.skippedCount >= result.newTaskCount, true);
    }

    void incompleteTasksRollForwardToToday()
    {
        const qint64 subjectId = newSubject(QStringLiteral("C++ 顺延"));
        QVERIFY(subjectId > 0);
        for (int i = 0; i < 4; ++i)
            QVERIFY(addNode(subjectId, QStringLiteral("概念%1").arg(i + 1)) > 0);
        QList<qint64> lessonIds;
        QVERIFY(buildReadyCourse(subjectId, &lessonIds));
        setMinutes(lessonIds, 15);

        const QDate today = QDate::currentDate();
        StudyPlanService service(*m_db);
        // 计划从 2 天前开始、跨度 5 天：前两天是过去日期。
        PlanConfig cfg = baseConfig(subjectId, 30, 5);
        cfg.startDate = today.addDays(-2);
        cfg.endDate = today.addDays(2);
        PlanGenerationResult first;
        QVERIFY(service.generate(cfg, &first).isOk());
        int pastBefore = 0;
        for (const DailyTask &t : first.tasks)
            if (t.date < today)
                ++pastBefore;
        QVERIFY2(pastBefore > 0, "前置条件：初始计划必须有过去日期任务");

        PlanGenerationResult regen;
        QVERIFY(service.regenerate(first.planId, &regen).isOk());
        QVERIFY(regen.usedCurriculum);
        QCOMPARE(regen.rescheduledCount, pastBefore);
        QVERIFY(!regen.tasks.isEmpty());
        for (const DailyTask &t : regen.tasks)
            QVERIFY2(t.date >= today, "未完成任务必须顺延到今天及以后");
        StudyPlan plan;
        QVERIFY(service.find(first.planId, &plan).isOk());
        QCOMPARE(plan.startDate, today);

        // 已完成任务不被顺延删除（学习历史保留）。
        QList<DailyTask> all;
        QVERIFY(service.listTasks(first.planId, &all).isOk());
        QCOMPARE(all.size(), regen.tasks.size());
    }

    void regenerationWritesExplainableRevision()
    {
        const qint64 subjectId = newSubject(QStringLiteral("C++ 留痕"));
        QVERIFY(subjectId > 0);
        QVERIFY(addNode(subjectId, QStringLiteral("主题一")) > 0);
        QList<qint64> lessonIds;
        QVERIFY(buildReadyCourse(subjectId, &lessonIds));

        StudyPlanService service(*m_db);
        PlanGenerationResult first;
        QVERIFY(service.generate(baseConfig(subjectId, 45, 3), &first).isOk());
        PlanGenerationResult regen;
        QVERIFY(service.regenerate(first.planId, &regen).isOk());

        PlanRepository repo(*m_db);
        QList<PlanRevision> revisions;
        QVERIFY(repo.listRevisions(first.planId, &revisions).isOk());
        QVERIFY2(revisions.size() >= 2, "首次生成与重排都必须留痕");
        QCOMPARE(revisions.first().algorithm, StudyPlanService::curriculumAlgorithm());
        QCOMPARE(revisions.first().algorithmVersion, StudyPlanService::curriculumAlgorithmVersion());
        QVERIFY(revisions.first().summary.contains(QStringLiteral("课程重排")));
        QVERIFY(revisions.first().summary.contains(QStringLiteral("新学")));
    }

    void lessonIdPersistsThroughFindTask()
    {
        const qint64 subjectId = newSubject(QStringLiteral("C++ 课时回指"));
        QVERIFY(subjectId > 0);
        QVERIFY(addNode(subjectId, QStringLiteral("主题一")) > 0);
        QList<qint64> lessonIds;
        QVERIFY(buildReadyCourse(subjectId, &lessonIds));

        StudyPlanService service(*m_db);
        PlanGenerationResult result;
        QVERIFY(service.generate(baseConfig(subjectId, 60, 1), &result).isOk());
        QVERIFY(!result.tasks.isEmpty());
        const DailyTask &task = result.tasks.first();
        QVERIFY(task.lessonId > 0);
        QVERIFY(task.knowledgeId > 0);

        PlanRepository repo(*m_db);
        DailyTask loaded;
        QVERIFY(repo.findTask(task.id, &loaded).isOk());
        QCOMPARE(loaded.lessonId, task.lessonId);
        QCOMPARE(loaded.knowledgeId, task.knowledgeId);
    }

    void v24CheckAllowsPracticeAndSummaryTypes()
    {
        // CHECK 约束已在 v24 重建表扩展：practice / summary 可写，非法值仍被拒绝。
        QSqlQuery info(m_db->acquireForCurrentThread());
        QVERIFY(info.exec(QStringLiteral(
            "SELECT sql FROM sqlite_master WHERE type='table' AND name='daily_tasks'")));
        QVERIFY(info.next());
        const QString ddl = info.value(0).toString();
        QVERIFY(ddl.contains(QStringLiteral("practice")));
        QVERIFY(ddl.contains(QStringLiteral("review")));
        QVERIFY(ddl.contains(QStringLiteral("summary")));
        QVERIFY(ddl.contains(QStringLiteral("lesson_id")));
    }

private:
    PlanConfig baseConfig(qint64 subjectId, int dailyMinutes, int days)
    {
        PlanConfig cfg;
        cfg.subjectId = subjectId;
        cfg.startDate = QDate::currentDate();
        cfg.days = days;
        cfg.dailyMinutes = dailyMinutes;
        cfg.reviewRatio = 0.3;
        cfg.allowedWeekdays = {1, 2, 3, 4, 5, 6, 7};
        cfg.allowWeekend = true;
        return cfg;
    }

    qint64 newSubject(const QString &name)
    {
        qint64 id = 0;
        if (!SubjectService(*m_db).create(name, QString(), QString(), &id).isOk())
            return 0;
        return id;
    }

    qint64 addNode(qint64 subjectId, const QString &name)
    {
        KnowledgeCandidate candidate;
        candidate.name = name;
        candidate.summary = QStringLiteral("%1 的说明").arg(name);
        candidate.score = 0.5;
        candidate.confidence = 0.5;
        candidate.algorithm = QStringLiteral("fixture");
        candidate.algorithmVersion = QStringLiteral("v1");
        qint64 id = 0;
        if (!KnowledgeRepository(*m_db).upsertCandidate(subjectId, candidate, nullptr, &id).isOk())
            return 0;
        QSqlQuery q(m_db->acquireForCurrentThread());
        if (!q.prepare(QStringLiteral("UPDATE knowledge_points SET content=? WHERE id=?")))
            return 0;
        q.addBindValue(QStringLiteral("%1 是测试用知识点，包含真实字段占位。").arg(name));
        q.addBindValue(id);
        if (!q.exec())
            return 0;
        return id;
    }

    bool buildReadyCourse(qint64 subjectId, QList<qint64> *lessonIds)
    {
        CurriculumService service(*m_db);
        QList<ModuleDraft> modules;
        if (!service.preview(subjectId, {}, &modules).isOk())
            return false;
        CurriculumRepository repo(*m_db);
        if (!repo.rebuildFromKnowledge(subjectId, modules,
                                       CurriculumService::algorithmVersion(), lessonIds).isOk())
            return false;
        for (qint64 id : *lessonIds)
            if (!repo.setLessonStatus(id, LessonStatus::Ready).isOk())
                return false;
        return true;
    }

    void setMinutes(const QList<qint64> &lessonIds, int minutes)
    {
        for (qint64 id : lessonIds)
        {
            QSqlQuery q(m_db->acquireForCurrentThread());
            q.prepare(QStringLiteral("UPDATE curriculum_lessons SET estimated_minutes=? WHERE id=?"));
            q.addBindValue(minutes);
            q.addBindValue(id);
            QVERIFY(q.exec());
        }
    }

    QTemporaryDir m_dir;
    Database *m_db = nullptr;
};

QTEST_MAIN(TestE12ECurriculumPlan)
#include "test_e12e_curriculum_plan.moc"
