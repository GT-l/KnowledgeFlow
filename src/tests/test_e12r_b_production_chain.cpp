#include <QtTest/QtTest>

#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QSqlQuery>
#include <QTemporaryDir>

#include <memory>

#include "Application/ContentGenerationService.h"
#include "Application/ExerciseService.h"
#include "Application/GenerationOrchestrator.h"
#include "Application/GenerationOrchestratorJob.h"
#include "Application/KnowledgeService.h"
#include "Application/LearningLoopService.h"
#include "Application/LessonProgressService.h"
#include "Application/StudyPlanService.h"
#include "Application/SubjectService.h"
#include "Domain/Curriculum.h"
#include "Domain/GenerationTask.h"
#include "Domain/Llm.h"
#include "Infrastructure/CurriculumRepository.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/GenerationTaskRepository.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Application/LessonProgressService.h"

using namespace kf;
using namespace kf::domain;
using namespace kf::application;
using namespace kf::infra;

namespace
{

QString richContent(const QString &title)
{
    return QStringLiteral(
               "%1 是 C++ 编程中的核心概念，用于在对象作用域结束时自动管理资源并避免内存泄漏。\n"
               "核心原理：%1 通过 RAII（资源获取即初始化）把资源生命周期绑定到对象上，"
               "对象析构时自动释放资源，从而避免忘记释放或异常路径下的泄漏。\n"
               "```cpp\n#include <memory>\nint main() { std::unique_ptr<int> p(new int(42)); return *p; }\n```\n"
               "使用时注意：不要手动释放同一资源；传入函数时留意所有权是否转移；多线程共享时保证访问安全。")
        .arg(title);
}

/// Mock LLM 协议测试用增强器：只返回带明确水印的结构化微课，不访问网络。
/// 记录调用次数以证明生产链确实调用了 enhancer（而非只增加接口）。
class MockLessonEnhancer : public ISemanticEnhancer
{
public:
    explicit MockLessonEnhancer(bool shouldFail = false) : m_shouldFail(shouldFail) {}

    bool available() const override { return true; }
    QString name() const override { return QStringLiteral("mock-llm-protocol"); }

    int callCount() const { return m_callCount; }

    AppError enhanceTopic(const QString &, const QStringList &, TopicProfile *) const override
    {
        return AppError::ok();
    }
    AppError suggestDimensions(const TopicProfile &, QList<DiscoveryDimension> *) const override
    {
        return AppError::ok();
    }
    AppError suggestKeywords(const TopicProfile &, const QList<ExpandedKeyword> &,
                             QList<ExpandedKeyword> *) const override
    {
        return AppError::ok();
    }
    AppError summarize(const QString &, const QStringList &, QString *out) const override
    {
        if (out)
            *out = QStringLiteral("mock 摘要");
        return AppError::ok();
    }
    AppError suggestRelations(const QList<SemanticNodeRef> &,
                              QList<SemanticRelationSuggestion> *) const override
    {
        return AppError::ok();
    }

    AppError generateLesson(const QString &parentTopic, const QString &name,
                            const QString &hintText, ResourceKnowledgePoint *out) const override
    {
        ++m_callCount;
        m_lastTopic = parentTopic;
        m_lastName = name;
        m_lastHint = hintText;
        if (!out)
            return AppError(ErrorCode::InvalidArgument, QStringLiteral("null out"));
        if (m_shouldFail)
            return AppError(ErrorCode::LlmUnavailable, QStringLiteral("mock 不可用"));
        out->title = name;
        out->summary = QStringLiteral("【MOCK】%1 的概要说明").arg(name);
        out->content = QStringLiteral(
                           "【MOCK-PRINCIPLE】%1 的核心原理：它把资源生命周期绑定到对象上，"
                           "对象构造时获取资源、析构时自动释放，因此异常路径也不会泄漏。"
                           "这样做的关键是让资源的获取与初始化在同一个表达式中完成，"
                           "编译器保证无论正常返回还是抛出异常，栈上对象的析构函数都会被调用，"
                           "从而把「记得释放」这一人工纪律转化为语言层面的确定性行为。"
                           "学习者需要理解对象所有权与作用域边界的对应关系，"
                           "并能在拷贝与移动语义之间做出正确选择。")
                           .arg(name);
        out->example = QStringLiteral("【MOCK-EXAMPLE】%1 的完整示例：\n"
                                      "```cpp\n#include <memory>\nint main(){ auto p = std::make_unique<int>(42); return *p; }\n```\n"
                                      "参考答案：p 离开作用域时自动释放。")
                           .arg(name);
        out->pitfalls = QStringLiteral("【MOCK-PITFALL】不要对同一资源重复释放。");
        out->selfCheck = QStringLiteral("【MOCK-SELFCHECK】自测：谁负责释放资源？参考答案：对象析构时自动释放。");
        out->evidence = QStringLiteral("mock 生成，非原文证据");
        out->knowledgeType = QStringLiteral("concept");
        return AppError::ok();
    }

    QString lastTopic() const { return m_lastTopic; }
    QString lastName() const { return m_lastName; }
    QString lastHint() const { return m_lastHint; }

private:
    bool m_shouldFail = false;
    mutable int m_callCount = 0;
    mutable QString m_lastTopic;
    mutable QString m_lastName;
    mutable QString m_lastHint;
};

struct Fx
{
    QTemporaryDir dir;
    std::unique_ptr<Database> db;

    bool open(const QString &tag)
    {
        if (!dir.isValid())
            return false;
        db = std::make_unique<Database>(QStringLiteral("e12rb-%1").arg(tag));
        return db->open(dir.path() + QStringLiteral("/%1.db").arg(tag)).isOk();
    }

    qint64 newSubject(const QString &name)
    {
        qint64 id = 0;
        if (!SubjectService(*db).create(name, QString(), QString(), &id).isOk())
            return 0;
        return id;
    }

    qint64 addNode(qint64 subjectId, const QString &name, const QString &content)
    {
        KnowledgeCandidate c;
        c.name = name;
        c.summary = name + QStringLiteral(" 简介");
        c.score = 0.5;
        c.confidence = 0.5;
        c.algorithm = QStringLiteral("fixture");
        c.algorithmVersion = QStringLiteral("v1");
        qint64 id = 0;
        if (!KnowledgeRepository(*db).upsertCandidate(subjectId, c, nullptr, &id).isOk())
            return 0;
        QSqlQuery q(db->acquireForCurrentThread());
        if (!q.prepare(QStringLiteral("UPDATE knowledge_points SET description=?,content=? WHERE id=?")))
            return 0;
        q.addBindValue(name + QStringLiteral(" 简介"));
        q.addBindValue(content);
        q.addBindValue(id);
        if (!q.exec())
            return 0;
        if (!KnowledgeService(*db).confirm(id).isOk())
            return 0;
        return id;
    }
};

} // namespace

class TestE12RbProductionChain : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { qRegisterMetaType<qint64>("qint64"); }
    void migrationCreatesTaskTableAndPreservesData();
    void orchestratorBuildsCurriculumContentAndPlan();
    void orchestratorIsIdempotent();
    void addKnowledgePreservesLessonNotesAndPlan();
    void taskStateMachineAndRetry();
    void recoverableSubjectsScan();
    void noLlmDegradeStillProducesRealContent();
    void mockLlmProtocolIsInvokedAndContentMarkedAsModelGenerated();
    void failingMockLlmFallsBackWithoutFakingLlmUsage();
    void generationJobRunsInBackground();
};

void TestE12RbProductionChain::migrationCreatesTaskTableAndPreservesData()
{
    Fx fx;
    QVERIFY(fx.open(QStringLiteral("migration")));
    QCOMPARE(fx.db->schemaVersion(), Database::latestSchemaVersion());
    QVERIFY(fx.db->schemaVersion() >= 28);

    const qint64 sid = fx.newSubject(QStringLiteral("迁移兼容主题"));
    QVERIFY(sid > 0);
    QVERIFY(fx.addNode(sid, QStringLiteral("RAII"), richContent(QStringLiteral("RAII"))) > 0);

    QSqlQuery q(fx.db->acquireForCurrentThread());
    QVERIFY(q.exec(QStringLiteral("SELECT COUNT(*) FROM content_generation_tasks")));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 0);
    QVERIFY(q.exec(QStringLiteral("SELECT COUNT(*) FROM knowledge_points")));
    QVERIFY(q.next());
    QVERIFY(q.value(0).toInt() >= 1);
}

void TestE12RbProductionChain::orchestratorBuildsCurriculumContentAndPlan()
{
    Fx fx;
    QVERIFY(fx.open(QStringLiteral("chain")));
    const qint64 sid = fx.newSubject(QStringLiteral("C++ 生产链"));
    QVERIFY(sid > 0);
    QVERIFY(fx.addNode(sid, QStringLiteral("RAII 资源管理"), richContent(QStringLiteral("RAII 资源管理"))) > 0);
    QVERIFY(fx.addNode(sid, QStringLiteral("智能指针"), richContent(QStringLiteral("智能指针"))) > 0);

    GenerationOrchestrator orch(*fx.db);
    GenerationOptions opt;
    opt.days = 7;
    opt.dailyMinutes = 45;
    opt.allowLlm = false; // 无 AI 降级：真实资料 + 规则
    GenerationReport report;
    QVERIFY2(orch.generate(sid, opt, &report).isOk(), qPrintable(report.notes.join(QStringLiteral("；"))));

    QVERIFY(report.curriculumBuilt);
    QVERIFY(report.lessonCount >= 2);
    QVERIFY(report.lessonsReady >= 1);
    QVERIFY(report.sectionsWritten >= ContentGenerationService::moduleCount(DomainTemplate::Programming));
    QVERIFY(report.planId > 0);
    QVERIFY(report.taskCount > 0);

    // 真实 DB 校验：课时/章节/计划任务都落库，均为真实生成。
    QList<CurriculumRepository::LessonRow> lessons;
    QVERIFY(CurriculumRepository(*fx.db).listLessons(sid, &lessons).isOk());
    QVERIFY(lessons.size() >= 2);
    int ready = 0;
    for (const auto &l : lessons)
    {
        if (l.status != LessonStatus::Ready)
            continue;
        ++ready;
        QList<CurriculumRepository::SectionRow> sections;
        QVERIFY(CurriculumRepository(*fx.db).listSections(l.id, &sections).isOk());
        QVERIFY(sections.size() >= ContentGenerationService::moduleCount(DomainTemplate::Programming));
        bool hasCode = false;
        for (const auto &s : sections)
            if (s.content.contains(QStringLiteral("```")))
                hasCode = true;
        QVERIFY(hasCode); // 编程模板的可复制代码来自真实资料
    }
    QVERIFY(ready >= 1);

    StudyPlanService plans(*fx.db);
    QList<StudyPlan> planList;
    QVERIFY(plans.listBySubject(sid, &planList).isOk());
    QVERIFY(!planList.isEmpty());

    // 编排任务终态 = completed
    GenerationTaskRepository::TaskRow task;
    QVERIFY(orch.statusFor(sid, &task).isOk());
    QCOMPARE(toString(task.status), QStringLiteral("completed"));
    QCOMPARE(task.progressPct, 100);
}

void TestE12RbProductionChain::orchestratorIsIdempotent()
{
    Fx fx;
    QVERIFY(fx.open(QStringLiteral("idem")));
    const qint64 sid = fx.newSubject(QStringLiteral("幂等主题"));
    QVERIFY(sid > 0);
    QVERIFY(fx.addNode(sid, QStringLiteral("引用与 const"), richContent(QStringLiteral("引用与 const"))) > 0);

    GenerationOrchestrator orch(*fx.db);
    GenerationOptions opt;
    opt.allowLlm = false;
    GenerationReport first;
    QVERIFY(orch.generate(sid, opt, &first).isOk());

    // 第二次执行：课程不重建、章节不重复、计划不重复
    GenerationReport second;
    QVERIFY(orch.generate(sid, opt, &second).isOk());
    QVERIFY(!second.curriculumBuilt);
    QCOMPARE(second.sectionsWritten, 0);

    QList<StudyPlan> plans;
    QVERIFY(StudyPlanService(*fx.db).listBySubject(sid, &plans).isOk());
    QCOMPARE(plans.size(), 1);

    QSqlQuery q(fx.db->acquireForCurrentThread());
    QVERIFY(q.exec(QStringLiteral("SELECT COUNT(*) FROM content_generation_tasks WHERE subject_id=%1")
                       .arg(sid)));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 1); // UNIQUE(subject_id, stage) 幂等
}

void TestE12RbProductionChain::addKnowledgePreservesLessonNotesAndPlan()
{
    Fx fx;
    QVERIFY(fx.open(QStringLiteral("append")));
    const qint64 sid = fx.newSubject(QStringLiteral("C++"));
    const auto first = fx.addNode(sid, QStringLiteral("RAII"), richContent(QStringLiteral("RAII")));
    QVERIFY(first > 0);
    GenerationOrchestrator orch(*fx.db);
    GenerationOptions options;
    options.allowLlm = false;
    GenerationReport report;
    QVERIFY(orch.generate(sid, options, &report).isOk());
    const auto planId = report.planId;
    CurriculumRepository repo(*fx.db);
    QList<CurriculumRepository::LessonRow> lessons;
    QVERIFY(repo.listLessons(sid, &lessons).isOk());
    QCOMPARE(lessons.size(), 1);
    const qint64 original = lessons.first().id;
    LessonProgressService progress(*fx.db);
    QVERIFY(progress.start(original).isOk());
    QVERIFY(progress.setPosition(original, 2).isOk());
    QVERIFY(progress.addNote(original, QStringLiteral("复习资源生命周期"), true, 0, first).isOk());
    QVERIFY(fx.addNode(sid, QStringLiteral("智能指针"), richContent(QStringLiteral("智能指针"))) > 0);
    options.days = 21;
    options.dailyMinutes = 55;
    QVERIFY(orch.generate(sid, options, &report).isOk());
    QCOMPARE(report.planId, planId);
    QVERIFY(repo.listLessons(sid, &lessons).isOk());
    QCOMPARE(lessons.size(), 2);
    QCOMPARE(lessons.first().id, original);
    QList<LessonNote> notes;
    QVERIFY(progress.listNotes(original, &notes).isOk());
    QCOMPARE(notes.size(), 1);
    LessonSessionView session;
    QVERIFY(progress.loadSession(original, &session).isOk());
    QCOMPARE(session.progress.lastPosition, 2);
    StudyPlanService plans(*fx.db);
    StudyPlan plan;
    QVERIFY(plans.find(planId, &plan).isOk());
    QCOMPARE(plan.dailyMinutes, 55);
    QCOMPARE(plan.startDate.daysTo(plan.endDate), 20);
    QList<DailyTask> tasks;
    QVERIFY(plans.listTasks(planId, &tasks).isOk());
    bool scheduled = false;
    for (const auto &task : tasks)
        if (task.lessonId == lessons.last().id)
            scheduled = true;
    QVERIFY(scheduled);
}

void TestE12RbProductionChain::taskStateMachineAndRetry()
{
    Fx fx;
    QVERIFY(fx.open(QStringLiteral("state")));
    const qint64 sid = fx.newSubject(QStringLiteral("状态机主题"));
    QVERIFY(sid > 0);

    GenerationTaskRepository repo(*fx.db);
    qint64 id = 0;
    QVERIFY(repo.enqueue(sid, QStringLiteral("all"), QStringLiteral("{}"), &id).isOk());
    GenerationTaskRepository::TaskRow row;
    QVERIFY(repo.find(sid, QStringLiteral("all"), &row).isOk());
    QCOMPARE(toString(row.status), QStringLiteral("pending"));

    QVERIFY(repo.updateState(id, GenerationStatus::Generating, 30, QString(), QStringLiteral("{}")).isOk());
    QVERIFY(repo.find(sid, QStringLiteral("all"), &row).isOk());
    QCOMPARE(toString(row.status), QStringLiteral("generating"));
    QCOMPARE(row.progressPct, 30);

    QVERIFY(repo.markFailed(id, QStringLiteral("网络超时"), QStringLiteral("{}")).isOk());
    QVERIFY(repo.find(sid, QStringLiteral("all"), &row).isOk());
    QCOMPARE(toString(row.status), QStringLiteral("needs_retry"));
    QCOMPARE(row.retryCount, 1);
    QVERIFY(row.errorMessage.contains(QStringLiteral("网络超时")));

    QVERIFY(repo.markFailed(id, QStringLiteral("再次失败"), QStringLiteral("{}")).isOk());
    QVERIFY(repo.find(sid, QStringLiteral("all"), &row).isOk());
    QCOMPARE(toString(row.status), QStringLiteral("failed"));
    QCOMPARE(row.retryCount, 2);
    QVERIFY(!row.finishedAt.isEmpty());

    bool active = true;
    QVERIFY(repo.hasActive(sid, &active).isOk());
    QVERIFY(!active); // Failed 不是 active，不再阻止新触发
}

void TestE12RbProductionChain::recoverableSubjectsScan()
{
    Fx fx;
    QVERIFY(fx.open(QStringLiteral("recovery")));
    const qint64 s1 = fx.newSubject(QStringLiteral("恢复1"));
    const qint64 s2 = fx.newSubject(QStringLiteral("恢复2"));
    QVERIFY(s1 > 0 && s2 > 0);
    GenerationTaskRepository repo(*fx.db);
    qint64 id = 0;
    QVERIFY(repo.enqueue(s1, QStringLiteral("all"), QStringLiteral("{}"), &id).isOk());
    QVERIFY(repo.updateState(id, GenerationStatus::Generating, 20, QString(), QStringLiteral("{}")).isOk());
    QVERIFY(repo.enqueue(s2, QStringLiteral("all"), QStringLiteral("{}"), &id).isOk());
    QVERIFY(repo.markFailed(id, QStringLiteral("临时失败"), QStringLiteral("{}")).isOk());

    GenerationOrchestrator orch(*fx.db);
    QList<qint64> subjects;
    QVERIFY(orch.recoverableSubjects(&subjects).isOk());
    QVERIFY(subjects.contains(s1));
    QVERIFY(subjects.contains(s2));
}

void TestE12RbProductionChain::noLlmDegradeStillProducesRealContent()
{
    Fx fx;
    QVERIFY(fx.open(QStringLiteral("nollm")));
    const qint64 sid = fx.newSubject(QStringLiteral("无 AI 降级主题"));
    QVERIFY(sid > 0);
    QVERIFY(fx.addNode(sid, QStringLiteral("移动语义"), richContent(QStringLiteral("移动语义"))) > 0);

    GenerationOrchestrator orch(*fx.db, nullptr); // 无 enhancer = 无 Key 降级
    GenerationOptions opt;
    opt.allowLlm = true; // 即使允许，nullptr enhancer 也必须降级
    GenerationReport report;
    QVERIFY(orch.generate(sid, opt, &report).isOk());
    QVERIFY(!report.llmUsed);
    QVERIFY(report.lessonsReady >= 1);
    QVERIFY(report.sectionsWritten >= ContentGenerationService::moduleCount(DomainTemplate::Programming));
    QVERIFY(report.notes.join(QStringLiteral(" ")).contains(QStringLiteral("资料"))
            || !report.notes.isEmpty());
}

void TestE12RbProductionChain::mockLlmProtocolIsInvokedAndContentMarkedAsModelGenerated()
{
    Fx fx;
    QVERIFY(fx.open(QStringLiteral("mockllm")));
    const qint64 sid = fx.newSubject(QStringLiteral("Mock LLM 协议主题"));
    QVERIFY(sid > 0);
    QVERIFY(fx.addNode(sid, QStringLiteral("RAII 资源管理"), richContent(QStringLiteral("RAII 资源管理"))) > 0);

    auto mock = std::make_shared<MockLessonEnhancer>(false);
    GenerationOrchestrator orch(*fx.db, mock);
    GenerationOptions opt;
    opt.allowLlm = true;
    opt.days = 7;
    opt.dailyMinutes = 45;
    GenerationReport report;
    const AppError genErr = orch.generate(sid, opt, &report);
    QVERIFY2(genErr.isOk(), qPrintable(QStringLiteral("code=%1 msg=%2 notes=%3")
                                           .arg(static_cast<int>(genErr.code()))
                                           .arg(genErr.message())
                                           .arg(report.notes.join(QStringLiteral("；")))));

    // 协议层：enhancer 确实被调用，且收到真实主题 / 课时 / 资料线索。
    QVERIFY(mock->callCount() >= 1);
    QVERIFY(!mock->lastTopic().isEmpty());
    QVERIFY(!mock->lastName().isEmpty());
    QVERIFY(!mock->lastHint().isEmpty()); // 传入了资料线索（简介/正文/证据）
    QVERIFY(report.llmUsed);

    // 内容层：mock 产出真正进入章节，且来源被诚实标记为 model_generated / hybrid。
    QList<CurriculumRepository::LessonRow> lessons;
    QVERIFY(CurriculumRepository(*fx.db).listLessons(sid, &lessons).isOk());
    bool foundModelContent = false;
    bool foundHybridOrigin = false;
    for (const auto &l : lessons)
    {
        if (l.status != LessonStatus::Ready)
            continue;
        if (l.contentOrigin.contains(QStringLiteral("hybrid")))
            foundHybridOrigin = true;
        QList<CurriculumRepository::SectionRow> sections;
        QVERIFY(CurriculumRepository(*fx.db).listSections(l.id, &sections).isOk());
        for (const auto &s : sections)
        {
            if (s.content.contains(QStringLiteral("MOCK-PRINCIPLE"))
                || s.content.contains(QStringLiteral("MOCK-EXAMPLE"))
                || s.content.contains(QStringLiteral("MOCK-SELFCHECK")))
                foundModelContent = true;
            if (s.origin == QStringLiteral("model_generated"))
                foundHybridOrigin = true;
        }
    }
    QVERIFY(foundModelContent);
    QVERIFY(foundHybridOrigin);
}

void TestE12RbProductionChain::failingMockLlmFallsBackWithoutFakingLlmUsage()
{
    Fx fx;
    QVERIFY(fx.open(QStringLiteral("mockfail")));
    const qint64 sid = fx.newSubject(QStringLiteral("Mock LLM 失败降级主题"));
    QVERIFY(sid > 0);
    QVERIFY(fx.addNode(sid, QStringLiteral("移动语义"), richContent(QStringLiteral("移动语义"))) > 0);

    auto mock = std::make_shared<MockLessonEnhancer>(true);
    GenerationOrchestrator orch(*fx.db, mock);
    GenerationOptions opt;
    opt.allowLlm = true;
    GenerationReport report;
    QVERIFY2(orch.generate(sid, opt, &report).isOk(), qPrintable(report.notes.join(QStringLiteral("；"))));

    // 失败也必须回落：不伪造 llmUsed，不写入任何 mock 水印内容，课时仍有真实资料内容。
    QVERIFY(mock->callCount() >= 1);
    QVERIFY(!report.llmUsed);
    QVERIFY(report.lessonsReady >= 1);
    // LlmUnavailable 是「无可用增强」的正常降级码，不额外写「回落」note；
    // 关键是绝不写入任何 mock 水印内容、也不把 llmUsed 标成 true。

    QList<CurriculumRepository::LessonRow> lessons;
    QVERIFY(CurriculumRepository(*fx.db).listLessons(sid, &lessons).isOk());
    for (const auto &l : lessons)
    {
        QList<CurriculumRepository::SectionRow> sections;
        QVERIFY(CurriculumRepository(*fx.db).listSections(l.id, &sections).isOk());
        for (const auto &s : sections)
            QVERIFY(!s.content.contains(QStringLiteral("MOCK-")));
    }
}

void TestE12RbProductionChain::generationJobRunsInBackground()
{
    Fx fx;
    QVERIFY(fx.open(QStringLiteral("job")));
    const qint64 sid = fx.newSubject(QStringLiteral("后台任务主题"));
    QVERIFY(sid > 0);
    QVERIFY(fx.addNode(sid, QStringLiteral("模板与泛型"), richContent(QStringLiteral("模板与泛型"))) > 0);

    GenerationOrchestratorJob job(*fx.db, nullptr);
    QSignalSpy spy(&job, &GenerationOrchestratorJob::finished);
    GenerationOptions opt;
    opt.allowLlm = false;
    job.start(sid, opt);
    QVERIFY(spy.wait(10000));
    QCOMPARE(spy.size(), 1);
    const QList<QVariant> args = spy.takeFirst();
    QCOMPARE(args.at(0).toLongLong(), sid);
    QCOMPARE(args.at(1).toInt(), 0);
    QVERIFY(args.at(3).toInt() >= 1); // lessonsReady

    QList<CurriculumRepository::LessonRow> lessons;
    QVERIFY(CurriculumRepository(*fx.db).listLessons(sid, &lessons).isOk());
    QVERIFY(!lessons.isEmpty());
}

QTEST_MAIN(TestE12RbProductionChain)
#include "test_e12r_b_production_chain.moc"
