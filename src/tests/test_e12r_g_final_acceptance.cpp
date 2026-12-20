#include <QtTest/QtTest>

#include <QDate>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlQuery>
#include <QTemporaryDir>

#include <memory>

#include "Application/ContentGenerationService.h"
#include "Application/CurriculumService.h"
#include "Application/ExerciseService.h"
#include "Application/GenerationOrchestrator.h"
#include "Application/KnowledgeService.h"
#include "Application/LearningLoopService.h"
#include "Application/LessonProgressService.h"
#include "Application/MasteryService.h"
#include "Application/ReviewService.h"
#include "Application/SubjectService.h"
#include "Application/StudyPlanService.h"
#include "Domain/Curriculum.h"
#include "Domain/Exercise.h"
#include "Domain/GenerationTask.h"
#include "Domain/LearningLoop.h"
#include "Domain/Mastery.h"
#include "Domain/StudyPlan.h"
#include "Infrastructure/CurriculumRepository.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/GenerationTaskRepository.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/LlmConfigStore.h"
#include "Infrastructure/OpenAiCompatibleEnhancer.h"

using namespace kf;
using namespace kf::domain;
using namespace kf::application;
using namespace kf::infra;

namespace
{

QString richProgramming(const QString &title)
{
    return QStringLiteral(
               "%1 是 C++ 编程中的核心概念：它把资源生命周期绑定到对象作用域，离开作用域时自动释放。\n"
               "核心原理：%1 通过 RAII（资源获取即初始化）在构造时获取资源、析构时释放资源，"
               "因此正常返回与异常路径都不会泄漏；unique_ptr 独占所有权，shared_ptr 通过引用计数共享所有权。\n"
               "```cpp\n#include <memory>\nint main() {\n    std::unique_ptr<int> p(new int(42));\n"
               "    return *p;\n}\n```\n"
               "使用时注意：不要手动释放同一资源；传参时留意所有权是否转移；多线程共享要保证访问安全。")
        .arg(title);
}

QString judgeResponse(const Exercise &e, bool correct)
{
    const QJsonObject ans = QJsonDocument::fromJson(e.answerJson.toUtf8()).object();
    const bool value = ans.value(QStringLiteral("answer")).toBool();
    QJsonObject resp;
    resp.insert(QStringLiteral("value"), correct ? value : !value);
    return QString::fromUtf8(QJsonDocument(resp).toJson(QJsonDocument::Compact));
}

} // namespace

class TestE12RgFinalAcceptance : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        m_db = new Database(QStringLiteral("e12rg-acceptance"));
        const AppError err = m_db->open(m_dir.path() + QStringLiteral("/acceptance.db"));
        QVERIFY2(err.isOk(), qPrintable(err.message()));
        QCOMPARE(m_db->schemaVersion(), 29);
    }

    void cleanupTestCase()
    {
        delete m_db;
        m_db = nullptr;
    }

    void endToEndCourseToMasteryAndReview();
    void outOfDomainMarkedCoverageLimitedAndNoFakeContent();
    void realAiIntegrationSkippedWithoutKey();

private:
    qint64 newSubject(const QString &name)
    {
        qint64 id = 0;
        if (!SubjectService(*m_db).create(name, QString(), QString(), &id).isOk())
            return 0;
        return id;
    }

    qint64 addConfirmedNode(qint64 subjectId, const QString &name, const QString &desc,
                            const QString &content)
    {
        KnowledgeCandidate candidate;
        candidate.name = name;
        candidate.summary = desc;
        candidate.score = 0.5;
        candidate.confidence = 0.5;
        candidate.algorithm = QStringLiteral("fixture");
        candidate.algorithmVersion = QStringLiteral("v1");
        qint64 id = 0;
        if (!KnowledgeRepository(*m_db).upsertCandidate(subjectId, candidate, nullptr, &id).isOk())
            return 0;
        QSqlQuery q(m_db->acquireForCurrentThread());
        q.prepare(QStringLiteral(
            "UPDATE knowledge_points SET description=?,content=?,estimated_minutes=15 WHERE id=?"));
        q.addBindValue(desc.isNull() ? QStringLiteral("") : desc);
        q.addBindValue(content.isNull() ? QStringLiteral("") : content);
        q.addBindValue(id);
        if (!q.exec())
            return 0;
        if (!KnowledgeService(*m_db).confirm(id).isOk())
            return 0;
        return id;
    }

    qint64 addPrerequisite(qint64 subjectId, qint64 from, qint64 to)
    {
        Q_UNUSED(subjectId);
        QSqlQuery q(m_db->acquireForCurrentThread());
        q.prepare(QStringLiteral(
            "INSERT INTO knowledge_relations(source_knowledge_id,target_knowledge_id,relation_type,"
            "confidence,source_type,review_status) VALUES(?,?,?,?,?,?)"));
        q.addBindValue(from);
        q.addBindValue(to);
        q.addBindValue(QStringLiteral("prerequisite"));
        q.addBindValue(0.9);
        q.addBindValue(QStringLiteral("user"));
        q.addBindValue(QStringLiteral("confirmed"));
        if (!q.exec())
            return 0;
        return q.lastInsertId().toLongLong();
    }

    QTemporaryDir m_dir;
    Database *m_db = nullptr;
};

void TestE12RgFinalAcceptance::endToEndCourseToMasteryAndReview()
{
    const qint64 subjectId = newSubject(QStringLiteral("C++ 综合验收"));
    QVERIFY(subjectId > 0);
    const qint64 a = addConfirmedNode(subjectId, QStringLiteral("内存模型"),
                                      QStringLiteral("对象存储与生命周期"), richProgramming(QStringLiteral("内存模型")));
    const qint64 b = addConfirmedNode(subjectId, QStringLiteral("RAII 资源管理"),
                                      QStringLiteral("资源获取即初始化"), richProgramming(QStringLiteral("RAII 资源管理")));
    const qint64 c = addConfirmedNode(subjectId, QStringLiteral("智能指针"),
                                      QStringLiteral("所有权与引用计数"), richProgramming(QStringLiteral("智能指针")));
    QVERIFY(a > 0 && b > 0 && c > 0);
    QVERIFY(addPrerequisite(subjectId, a, b) > 0);
    QVERIFY(addPrerequisite(subjectId, b, c) > 0);

    // 1) 唯一生产编排层：课程组织 → 内容生成 + 质量验证 → 每日计划。
    GenerationOrchestrator orch(*m_db, nullptr);
    GenerationOptions options;
    options.dailyMinutes = 60;
    options.days = 3;
    options.allowLlm = false;
    GenerationReport report;
    const AppError genErr = orch.generate(subjectId, options, &report);
    QVERIFY2(genErr.isOk(), qPrintable(report.notes.join(QStringLiteral("；"))));
    QVERIFY(report.curriculumBuilt);
    QCOMPARE(report.moduleCount, 3);
    QVERIFY2(report.lessonsReady >= 3, qPrintable(report.notes.join(QStringLiteral("；"))));
    QCOMPARE(report.lessonsDraft, 0);
    QVERIFY(report.planId > 0);
    QVERIFY(report.taskCount > 0);
    QVERIFY(report.usedCurriculum);

    GenerationTaskRepository::TaskRow taskRow;
    QVERIFY(GenerationTaskRepository(*m_db).find(subjectId, QStringLiteral("all"), &taskRow).isOk());
    QCOMPARE(toString(taskRow.status), QStringLiteral("completed"));

    // 2) 课程模块来自真实知识结构（不是「课程体系/第N阶段」占位），并有真实说明与目标。
    {
        QSqlQuery q(m_db->acquireForCurrentThread());
        QVERIFY(q.exec(QStringLiteral(
            "SELECT title,description,learning_goal FROM curriculum_modules WHERE subject_id=%1 "
            "ORDER BY order_index").arg(subjectId)));
        QStringList titles;
        while (q.next())
        {
            const QString title = q.value(0).toString();
            titles << title;
            QVERIFY(!title.isEmpty());
            QVERIFY(title != QStringLiteral("课程体系"));
            QVERIFY(!title.startsWith(QStringLiteral("第")));
            QVERIFY(!q.value(1).toString().trimmed().isEmpty());
            QVERIFY(!q.value(2).toString().trimmed().isEmpty());
        }
        QCOMPARE(titles, QStringList({ QStringLiteral("内存模型"), QStringLiteral("RAII 资源管理"),
                                       QStringLiteral("智能指针") }));
    }

    // 3) 课时顺序 = DAG 拓扑序；先修课时 id 已落库；内容真实可学。
    CurriculumRepository repo(*m_db);
    QList<qint64> readyLessonIds;
    QList<CurriculumRepository::LessonRow> lessons;
    QVERIFY(repo.listReadyLessons(subjectId, &lessons).isOk());
    QCOMPARE(lessons.size(), 3);
    QCOMPARE(lessons.at(0).title, QStringLiteral("内存模型"));
    QCOMPARE(lessons.at(1).title, QStringLiteral("RAII 资源管理"));
    QCOMPARE(lessons.at(2).title, QStringLiteral("智能指针"));
    for (const auto &l : lessons)
    {
        readyLessonIds << l.id;
        QList<CurriculumRepository::SectionRow> sections;
        QVERIFY(repo.listSections(l.id, &sections).isOk());
        QVERIFY(sections.size() >= 10); // 策略动态模块，不再是空壳
    }
    QVERIFY(lessons.at(1).prerequisiteTitles.contains(QString::number(lessons.at(0).id)));
    QVERIFY(lessons.at(2).prerequisiteTitles.contains(QString::number(lessons.at(1).id)));

    // 4) 每日计划是具体课程：任务指向真实课时、按课程顺序、估时来自内容体量。
    StudyPlanService plans(*m_db);
    QList<DailyTask> tasks;
    QVERIFY(plans.listTasks(report.planId, &tasks).isOk());
    QVERIFY(!tasks.isEmpty());
    QList<qint64> newOrder;
    for (const DailyTask &t : tasks)
    {
        if (t.taskType != TaskType::New)
            continue;
        QVERIFY(t.lessonId > 0);
        newOrder << t.lessonId;
        QString title;
        QVERIFY(plans.lessonTitleFor(t.lessonId, &title).isOk());
        QVERIFY(!title.trimmed().isEmpty());
    }
    QCOMPARE(newOrder, readyLessonIds);
    // 估时由生成内容反推（至少 8 分钟，不再统一 15）。
    QVERIFY(lessons.at(0).estimatedMinutes >= 8);

    // 5) 练习 → 掌握度 → 复习闭环。
    const QDate today = QDate::currentDate();
    ExerciseService exercises(*m_db);
    QVERIFY(exercises.generateForLesson(readyLessonIds.at(0)).isOk());
    QList<Exercise> exerciseList;
    QVERIFY(exercises.listForLesson(readyLessonIds.at(0), true, &exerciseList).isOk());
    Exercise judge;
    for (const Exercise &e : exerciseList)
        if (e.type == ExerciseType::Judge)
        {
            judge = e;
            break;
        }
    QVERIFY(judge.id > 0);

    LearningLoopService loop(*m_db);
    QVERIFY(loop.finishLesson(readyLessonIds.at(0), today).isOk());
    ExerciseResult result;
    LoopEvaluation eval;
    for (int i = 0; i < 5; ++i)
        QVERIFY(loop.recordAttempt(readyLessonIds.at(0), judge.id,
                                   judgeResponse(judge, true), today, &result, &eval)
                    .isOk());
    QVERIFY2(static_cast<int>(eval.status) >= static_cast<int>(LessonProgressStatus::Verified),
             qPrintable(QStringLiteral("status=%1 score=%2").arg(static_cast<int>(eval.status))
                            .arg(eval.masteryScore)));

    MasteryService mastery(*m_db);
    MasteryResult mr;
    QVERIFY(mastery.compute(subjectId, &mr).isOk());
    bool foundMastery = false;
    for (const MasteryScore &s : mr.scores)
        if (s.knowledgeId == a)
        {
            foundMastery = true;
            QVERIFY(s.quizAttempts >= 5);
            QVERIFY(!s.uncertain);
        }
    QVERIFY(foundMastery);

    DailySummary summary;
    QVERIFY(loop.summarizeDay(subjectId, today, &summary).isOk());
    QVERIFY(summary.tasksPlanned > 0);
    QVERIFY(summary.hasAttempts);
    QVERIFY(summary.attemptCount >= 5);
    QVERIFY(!summary.payloadJson.trimmed().isEmpty());
}

void TestE12RgFinalAcceptance::outOfDomainMarkedCoverageLimitedAndNoFakeContent()
{
    // 域外主题：不命中内置领域包/策略关键词 → 通用策略 + 真实资料，但必须明确标记专业覆盖不足。
    const qint64 subjectId = newSubject(QStringLiteral("星图织造工艺"));
    QVERIFY(subjectId > 0);
    const qint64 node = addConfirmedNode(subjectId, QStringLiteral("经纬交织"),
                                         QStringLiteral("经线与纬线的交织方式"),
                                         richProgramming(QStringLiteral("经纬交织")));
    QVERIFY(node > 0);

    CurriculumService planner(*m_db);
    QList<ModuleDraft> modules;
    QVERIFY(planner.preview(subjectId, {}, &modules).isOk());
    QList<qint64> lessonIds;
    QVERIFY(CurriculumRepository(*m_db)
                .rebuildFromKnowledge(subjectId, modules, CurriculumService::algorithmVersion(), &lessonIds)
                .isOk());

    ContentGenerationService content(*m_db, nullptr);
    ContentGenerationOptions options;
    options.days = 1;
    options.minutesPerDay = 60;
    options.allowLlm = false;
    ContentGenerationReport report;
    QVERIFY(content.generateForSubject(subjectId, options, &report).isOk());
    QCOMPARE(report.domainTemplate, QStringLiteral("theory")); // 回退通用策略而非硬编码领域
    QVERIFY2(report.professionalCoverageLimited, "域外主题必须标记专业覆盖不足");
    const QString notes = report.notes.join(QStringLiteral("\n"));
    QVERIFY2(notes.contains(QStringLiteral("专业覆盖不足")), qPrintable(notes));

    // 资料不足的课时必须保持 draft、给出原因，绝不用占位模板冒充完整课程。
    const qint64 thinSubject = newSubject(QStringLiteral("星图织造薄资料"));
    QVERIFY(thinSubject > 0);
    const qint64 thinNode = addConfirmedNode(thinSubject, QStringLiteral("空壳概念"),
                                             QStringLiteral("只有一句话"), QString());
    QVERIFY(thinNode > 0);
    QList<ModuleDraft> thinModules;
    QVERIFY(planner.preview(thinSubject, {}, &thinModules).isOk());
    QList<qint64> thinLessonIds;
    QVERIFY(CurriculumRepository(*m_db)
                .rebuildFromKnowledge(thinSubject, thinModules, CurriculumService::algorithmVersion(),
                                      &thinLessonIds)
                .isOk());
    ContentGenerationReport thinReport;
    QVERIFY(content.generateForSubject(thinSubject, options, &thinReport).isOk());
    QVERIFY2(thinReport.lessonsReady == 0, "资料不足时不得产出 ready 课时");
    QVERIFY(thinReport.lessonsDraft >= 1);
    const QString thinNotes = thinReport.notes.join(QStringLiteral("\n"));
    QVERIFY2(thinNotes.contains(QStringLiteral("未通过教学质量验证")), qPrintable(thinNotes));
    CurriculumRepository::LessonRow thinRow;
    QVERIFY(CurriculumRepository(*m_db).findLesson(thinLessonIds.first(), &thinRow).isOk());
    QCOMPARE(static_cast<int>(thinRow.status), static_cast<int>(LessonStatus::Draft));
}

void TestE12RgFinalAcceptance::realAiIntegrationSkippedWithoutKey()
{
    QString note;
    const std::shared_ptr<ISemanticEnhancer> enhancer = LlmConfigStore::makeEnhancer(&note);
    if (!enhancer)
    {
        // 用户决策 #4：没有真实 Key 时真实 AI 集成测试必须标记未实测，不得冒充通过。
        // 不用 QSKIP：它是变参宏，C++17 下省略变参会被 Apple clang 判为 C++20 扩展告警
        // （-Wvariadic-macro-arguments-omitted），触发 0-warning 门禁；直接 qSkip + return 语义一致。
        QTest::qSkip("未配置 KF_LLM_API_KEY：真实 AI 集成测试未实测（不得冒充通过）",
                     __FILE__, __LINE__);
        return;
    }
    QVERIFY(enhancer->available());

    const qint64 subjectId = newSubject(QStringLiteral("C++ 真实 AI 验收"));
    QVERIFY(subjectId > 0);
    const qint64 node = addConfirmedNode(subjectId, QStringLiteral("智能指针"),
                                         QStringLiteral("自动管理生命周期"),
                                         richProgramming(QStringLiteral("智能指针")));
    QVERIFY(node > 0);

    GenerationOrchestrator orch(*m_db, enhancer);
    GenerationOptions options;
    options.dailyMinutes = 60;
    options.days = 1;
    options.allowLlm = true;
    GenerationReport report;
    const AppError err = orch.generate(subjectId, options, &report);
    QVERIFY2(err.isOk(), qPrintable(report.notes.join(QStringLiteral("；"))));
    QVERIFY2(report.llmUsed, "配置了真实 Key 时 LLM 必须真实参与内容生成");
    QVERIFY(report.lessonsReady >= 1);
}

QTEST_MAIN(TestE12RgFinalAcceptance)
#include "test_e12r_g_final_acceptance.moc"
