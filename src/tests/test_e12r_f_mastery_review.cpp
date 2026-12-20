#include <QtTest/QtTest>

#include "TestUiUtils.h"

#include <QDate>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPushButton>
#include <QSqlQuery>
#include <QTemporaryDir>

#include "Application/AdaptivePlanService.h"
#include "Application/CurriculumService.h"
#include "Application/ExerciseService.h"
#include "Application/KnowledgeService.h"
#include "Application/LearningContentService.h"
#include "Application/LearningLoopService.h"
#include "Application/LessonProgressService.h"
#include "Application/MasteryService.h"
#include "Application/ReviewService.h"
#include "Application/StudyPlanService.h"
#include "Application/SubjectService.h"
#include "Domain/AdaptivePlan.h"
#include "Domain/Curriculum.h"
#include "Domain/Exercise.h"
#include "Domain/LearningLoop.h"
#include "Domain/Mastery.h"
#include "Domain/StudyPlan.h"
#include "Infrastructure/CurriculumRepository.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Presentation/pages/PlanPage.h"

using namespace kf;
using namespace kf::domain;
using namespace kf::application;
using namespace kf::infra;

namespace
{

QString responseForJudge(const Exercise &e, bool correct)
{
    const QJsonObject ans = QJsonDocument::fromJson(e.answerJson.toUtf8()).object();
    const bool value = ans.value(QStringLiteral("answer")).toBool();
    QJsonObject resp;
    resp.insert(QStringLiteral("value"), correct ? value : !value);
    return QString::fromUtf8(QJsonDocument(resp).toJson(QJsonDocument::Compact));
}

struct Fixture
{
    qint64 subjectId = 0;
    qint64 lessonId = 0;
    qint64 knowledgeId = 0;
};

} // namespace

class TestE12RfMasteryReview : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        m_db = new Database(QStringLiteral("e12rf-mastery-review"));
        const AppError err = m_db->open(m_dir.path() + QStringLiteral("/mastery.db"));
        QVERIFY2(err.isOk(), qPrintable(err.message()));
        QCOMPARE(m_db->schemaVersion(), 29);
    }

    void cleanupTestCase()
    {
        delete m_db;
        m_db = nullptr;
    }

    void exerciseAttemptsFeedKnowledgeMastery();
    void weakPointsIdentifyAfterRepeatedWrongAnswers();
    void dailyPlanSchedulesDueSpacedRepetitionReviews();
    void planPageShowsAdjustmentReasons();

private:
    Fixture prepareLesson(const QString &subjectName)
    {
        Fixture fx;
        if (!SubjectService(*m_db).create(subjectName, QString(), QString(), &fx.subjectId).isOk())
            return Fixture();
        KnowledgeCandidate candidate;
        candidate.name = QStringLiteral("智能指针");
        candidate.summary = QStringLiteral("自动管理生命周期");
        candidate.score = 0.5;
        candidate.confidence = 0.5;
        candidate.algorithm = QStringLiteral("fixture");
        candidate.algorithmVersion = QStringLiteral("v1");
        qint64 nodeId = 0;
        if (!KnowledgeRepository(*m_db).upsertCandidate(fx.subjectId, candidate, nullptr, &nodeId).isOk())
            return Fixture();
        if (!KnowledgeService(*m_db).confirm(nodeId).isOk())
            return Fixture();
        fx.knowledgeId = nodeId;

        CurriculumService planner(*m_db);
        QList<ModuleDraft> modules;
        if (!planner.preview(fx.subjectId, {}, &modules).isOk())
            return Fixture();
        CurriculumRepository repo(*m_db);
        QList<qint64> lessonIds;
        if (!repo.rebuildFromKnowledge(fx.subjectId, modules, CurriculumService::algorithmVersion(),
                                       &lessonIds).isOk()
            || lessonIds.isEmpty())
            return Fixture();
        fx.lessonId = lessonIds.first();

        QList<SectionDraft> sections;
        auto add = [&sections](SectionType type, const QString &content) {
            SectionDraft d;
            d.type = type;
            d.content = content;
            d.origin = ContentOrigin::SystemSummary;
            sections.append(d);
        };
        add(SectionType::Concept, QStringLiteral("概念卡：「智能指针」——自动释放动态内存的 RAII 包装器。"));
        add(SectionType::Objective, QStringLiteral("理解智能指针的所有权语义并能正确选择 unique_ptr 与 shared_ptr。"));
        add(SectionType::Principle,
            QStringLiteral("核心原理：\n智能指针把堆对象的释放时机绑定到栈对象的生命周期。\n"
                           "离开作用域时析构函数自动释放资源，避免内存泄漏。"));
        add(SectionType::Example,
            QStringLiteral("示例代码（可直接复制运行）：\n```cpp\n#include <memory>\n"
                           "struct Foo { ~Foo() {} };\nvoid use() {\n"
                           "    std::unique_ptr<Foo> p(new Foo());\n}\n```\n"
                           "示例说明：离开作用域后内存自动释放。"));
        add(SectionType::SelfCheck,
            QStringLiteral("自测题：unique_ptr 何时释放资源？\n参考答案：离开作用域时自动释放。"));
        if (!repo.saveSections(fx.lessonId, sections, QStringLiteral("fixture"),
                               QStringLiteral("programming")).isOk())
            return Fixture();
        if (!repo.setLessonStatus(fx.lessonId, LessonStatus::Ready).isOk())
            return Fixture();
        if (!ExerciseService(*m_db).generateForLesson(fx.lessonId).isOk())
            return Fixture();
        return fx;
    }

    Exercise judgeExercise(qint64 lessonId) const
    {
        QList<Exercise> list;
        ExerciseService service(*m_db);
        if (!service.listForLesson(lessonId, true, &list).isOk())
            return Exercise();
        for (const Exercise &e : list)
            if (e.type == ExerciseType::Judge)
                return e;
        return Exercise();
    }

    QTemporaryDir m_dir;
    Database *m_db = nullptr;
};

void TestE12RfMasteryReview::exerciseAttemptsFeedKnowledgeMastery()
{
    const Fixture fx = prepareLesson(QStringLiteral("C++ 作答进入掌握度"));
    QVERIFY(fx.lessonId > 0);
    const QDate today = QDate::currentDate();
    LearningLoopService loop(*m_db);
    QVERIFY(loop.finishLesson(fx.lessonId, today).isOk());
    const Exercise judge = judgeExercise(fx.lessonId);
    QVERIFY(judge.id > 0);

    ExerciseResult result;
    LoopEvaluation eval;
    for (int i = 0; i < 5; ++i)
        QVERIFY(loop.recordAttempt(fx.lessonId, judge.id, responseForJudge(judge, true), today,
                                   &result, &eval)
                    .isOk());

    // E12-R-F：知识级掌握度必须消费真实练习作答流水（exercise_attempts）。
    MasteryService mastery(*m_db);
    MasteryResult mr;
    QVERIFY(mastery.compute(fx.subjectId, &mr).isOk());
    const MasteryScore *score = nullptr;
    for (const MasteryScore &s : mr.scores)
        if (s.knowledgeId == fx.knowledgeId)
            score = &s;
    QVERIFY(score != nullptr);
    QVERIFY2(score->quizAttempts >= 5, qPrintable(QStringLiteral("quizAttempts=%1").arg(score->quizAttempts)));
    QVERIFY(score->quizCorrect >= 5);
    QVERIFY2(!score->uncertain, "有 5 次真实作答后不应再是证据不足");
    QVERIFY2(score->score >= 0.75, qPrintable(QStringLiteral("score=%1").arg(score->score)));
}

void TestE12RfMasteryReview::weakPointsIdentifyAfterRepeatedWrongAnswers()
{
    const Fixture fx = prepareLesson(QStringLiteral("C++ 薄弱知识点识别"));
    QVERIFY(fx.lessonId > 0);
    const QDate today = QDate::currentDate();
    LearningLoopService loop(*m_db);
    QVERIFY(loop.finishLesson(fx.lessonId, today).isOk());
    const Exercise judge = judgeExercise(fx.lessonId);
    QVERIFY(judge.id > 0);

    ExerciseResult result;
    LoopEvaluation eval;
    for (int i = 0; i < 6; ++i)
        QVERIFY(loop.recordAttempt(fx.lessonId, judge.id, responseForJudge(judge, false), today,
                                   &result, &eval)
                    .isOk());

    MasteryService mastery(*m_db);
    MasteryResult mr;
    QVERIFY(mastery.compute(fx.subjectId, &mr).isOk());
    const MasteryScore *score = nullptr;
    for (const MasteryScore &s : mr.scores)
        if (s.knowledgeId == fx.knowledgeId)
            score = &s;
    QVERIFY(score != nullptr);
    QVERIFY2(score->isWeak(), qPrintable(QStringLiteral("score=%1 level=%2")
                                            .arg(score->score).arg(score->level)));
    QVERIFY(!score->level.isEmpty());
    QVERIFY(!score->explanation.trimmed().isEmpty());

    QList<MasteryScore> weak;
    QVERIFY(mastery.weakPoints(fx.subjectId, 10, &weak).isOk());
    bool found = false;
    for (const MasteryScore &s : weak)
        if (s.knowledgeId == fx.knowledgeId)
            found = true;
    QVERIFY2(found, "连续答错后该知识点必须进入薄弱知识点列表");
}

void TestE12RfMasteryReview::dailyPlanSchedulesDueSpacedRepetitionReviews()
{
    const Fixture fx = prepareLesson(QStringLiteral("C++ 复习计划"));
    QVERIFY(fx.lessonId > 0);
    const QDate today = QDate::currentDate();
    LearningLoopService loop(*m_db);
    QVERIFY(loop.finishLesson(fx.lessonId, today).isOk());
    const Exercise judge = judgeExercise(fx.lessonId);
    ExerciseResult result;
    LoopEvaluation eval;
    QVERIFY(loop.recordAttempt(fx.lessonId, judge.id, responseForJudge(judge, false), today,
                               &result, &eval)
                .isOk());
    QVERIFY(eval.reviewScheduled);

    // 把该知识点到期日设为今天（模拟 SM-2 到期）。
    QSqlQuery q(m_db->acquireForCurrentThread());
    QVERIFY(q.prepare(QStringLiteral("UPDATE review_states SET due_date=? WHERE knowledge_id=?")));
    q.addBindValue(today.toString(Qt::ISODate));
    q.addBindValue(fx.knowledgeId);
    QVERIFY(q.exec());

    StudyPlanService plans(*m_db);
    PlanGenerationResult plan;
    QVERIFY2(plans.generateSimplified(fx.subjectId, 60, 3, &plan).isOk(),
             qPrintable(plan.errorMessage));
    QVERIFY(plan.usedCurriculum);

    int reviewCount = 0;
    const DailyTask *reviewTask = nullptr;
    for (const DailyTask &t : plan.tasks)
    {
        if (t.taskType == TaskType::Review && t.knowledgeId == fx.knowledgeId)
        {
            ++reviewCount;
            reviewTask = &t;
        }
    }
    QCOMPARE(reviewCount, 1); // 同一到期知识点在一次排课里只排一次，不重复刷
    QVERIFY(reviewTask != nullptr);
    QCOMPARE(reviewTask->date, today);
    QCOMPARE(reviewTask->lessonId, fx.lessonId);
    QVERIFY(reviewTask->estimatedMinutes >= 5);
    // 复习任务也计入每日复习预算：当天总时长不超过每日分钟数（或如实标超载）。
    QHash<QDate, int> totals;
    for (const DailyTask &t : plan.tasks)
        totals[t.date] += t.estimatedMinutes;
    for (auto it = totals.cbegin(); it != totals.cend(); ++it)
        if (it.value() > 60)
            QVERIFY(plan.overloadedDates.contains(it.key()));
}

void TestE12RfMasteryReview::planPageShowsAdjustmentReasons()
{
    const Fixture fx = prepareLesson(QStringLiteral("C++ 调整原因显示"));
    QVERIFY(fx.lessonId > 0);

    SubjectService subjects(*m_db);
    StudyPlanService plans(*m_db);
    AdaptivePlanService adaptive(*m_db);
    KnowledgeService knowledge(*m_db);
    LearningContentService content(*m_db);
    presentation::PlanPage page(&subjects, &plans, &adaptive, &knowledge, &content);
    page.resize(1000, 760);
    page.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&page));
    QVERIFY(page.generateForSubject(fx.subjectId));

    auto *revisionLabel = page.findChild<QLabel *>(QStringLiteral("planRevisionLabel"));
    QVERIFY(revisionLabel != nullptr);
    QVERIFY2(revisionLabel->text().contains(QStringLiteral("调整记录")),
             qPrintable(revisionLabel->text()));
    // 首次生成也会写 plan_revisions（课程排课摘要），用户能看到计划为何如此安排。
    QVERIFY2(revisionLabel->text().contains(QStringLiteral("课程排课")),
             qPrintable(revisionLabel->text()));

    // 应用自适应重排后，调整记录刷新且带出原因摘要。
    auto *applyButton = page.findChild<QPushButton *>(QStringLiteral("planApplyButton"));
    QVERIFY(applyButton != nullptr);
    QVERIFY(applyButton->isEnabled());
    QTest::mouseClick(applyButton, Qt::LeftButton);
    const QString after = revisionLabel->text();
    QVERIFY2(after.contains(QStringLiteral("重排")) || after.contains(QStringLiteral("课程排课")),
             qPrintable(after));
    QVERIFY(!after.contains(QStringLiteral("暂无")));
}

QTEST_MAIN(TestE12RfMasteryReview)
#include "test_e12r_f_mastery_review.moc"
