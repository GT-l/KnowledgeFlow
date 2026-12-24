#include <QtTest/QtTest>

#include <QJsonObject>
#include <QSignalSpy>
#include <QSqlQuery>
#include <QTemporaryDir>

#include <algorithm>

#include "Application/ContentGenerationJob.h"
#include "Application/ContentGenerationService.h"
#include "Application/CurriculumService.h"
#include "Application/SubjectService.h"
#include "Domain/Curriculum.h"
#include "Domain/Llm.h"
#include "Infrastructure/CurriculumRepository.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/KnowledgeRepository.h"

using namespace kf;
using namespace kf::domain;
using namespace kf::application;
using namespace kf::infra;

namespace
{

/// 便于测试的假 LLM 增强器：只实现 generateLesson，其余返回不可用。
class StubLessonEnhancer : public domain::ISemanticEnhancer
{
public:
    bool available() const override { return true; }
    QString name() const override { return QStringLiteral("stub-llm"); }

    AppError enhanceTopic(const QString &, const QStringList &, domain::TopicProfile *) const override
    {
        return AppError(ErrorCode::LlmUnavailable, QStringLiteral("stub"));
    }
    AppError suggestDimensions(const domain::TopicProfile &, QList<domain::DiscoveryDimension> *) const override
    {
        return AppError(ErrorCode::LlmUnavailable, QStringLiteral("stub"));
    }
    AppError suggestKeywords(const domain::TopicProfile &, const QList<domain::ExpandedKeyword> &,
                             QList<domain::ExpandedKeyword> *) const override
    {
        return AppError(ErrorCode::LlmUnavailable, QStringLiteral("stub"));
    }
    AppError summarize(const QString &, const QStringList &, QString *) const override
    {
        return AppError(ErrorCode::LlmUnavailable, QStringLiteral("stub"));
    }
    AppError suggestRelations(const QList<domain::SemanticNodeRef> &,
                              QList<domain::SemanticRelationSuggestion> *) const override
    {
        return AppError(ErrorCode::LlmUnavailable, QStringLiteral("stub"));
    }
    AppError generateLesson(const QString &, const QString &, const QString &,
                            domain::ResourceKnowledgePoint *out) const override
    {
        if (!out)
            return AppError(ErrorCode::InvalidArgument, QStringLiteral("out 为空"));
        out->title = QStringLiteral("智能指针");
        out->summary = QStringLiteral("模型总结：智能指针是自动管理动态内存生命周期的 RAII 包装器。");
        out->content = QStringLiteral(
            "模型讲解：智能指针在对象离开作用域时自动释放其持有的资源，避免手动 delete 遗漏导致的泄漏。"
            "unique_ptr 表达独占所有权，同一时刻只能有一个所有者；shared_ptr 通过引用计数支持共享所有权，"
            "但要注意循环引用会阻止释放，此时应配合 weak_ptr 打破环。");
        out->example = QStringLiteral(
            "```cpp\n#include <memory>\nint main() { std::unique_ptr<int> p(new int(7)); return *p; }\n```\n"
            "代码创建一个 unique_ptr 并在 main 返回时自动释放，无需手动 delete。");
        out->pitfalls = QStringLiteral("不要用同一个裸指针构造两个 unique_ptr，否则会重复释放。");
        out->selfCheck = QStringLiteral(
            "自测：unique_ptr 何时释放资源？\n参考答案：当 unique_ptr 离开作用域或被 reset/移动赋值时自动释放。");
        return AppError::ok();
    }
};

} // namespace

class TestE12DContentGeneration : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        m_db = new Database(QStringLiteral("e12d-content-test"));
        const AppError err = m_db->open(m_dir.path() + QStringLiteral("/content.db"));
        QVERIFY2(err.isOk(), qPrintable(err.message()));
        QCOMPARE(m_db->schemaVersion(), 29);
    }

    void cleanupTestCase()
    {
        delete m_db;
        m_db = nullptr;
    }

    void everyLessonHasSixteenSections()
    {
        static int counter = 0;
        const qint64 subjectId = newSubject(QStringLiteral("C++ 编程%1").arg(++counter));
        QVERIFY(subjectId > 0);
        const qint64 nodeId = addNode(subjectId, QStringLiteral("智能指针"),
                                      QStringLiteral("智能指针自动管理动态内存生命周期"),
                                      richProgrammingContent(QStringLiteral("智能指针")));
        QVERIFY(nodeId > 0);
        QVERIFY(addEvidence(nodeId, QStringLiteral("智能指针通过 RAII 在离开作用域时自动释放资源。")) > 0);

        QList<qint64> lessonIds;
        QVERIFY(buildCourse(subjectId, &lessonIds));
        QCOMPARE(lessonIds.size(), 1);

        ContentGenerationService service(*m_db);
        ContentGenerationOptions options;
        options.days = 3;
        ContentGenerationReport report;
        QVERIFY(service.generateForSubject(subjectId, options, &report).isOk());

        QCOMPARE(report.processed, 1);
        const int expectedModules = ContentGenerationService::moduleCount(DomainTemplate::Programming);
        QVERIFY(expectedModules > 0);
        QCOMPARE(report.sectionsWritten, expectedModules);
        QCOMPARE(report.lessonsReady, 1);
        QCOMPARE(report.domainTemplate, QStringLiteral("programming"));

        CurriculumRepository repo(*m_db);
        QList<CurriculumRepository::SectionRow> rows;
        QVERIFY(repo.listSections(lessonIds.first(), &rows).isOk());
        QCOMPARE(rows.size(), expectedModules);

        // E12-R-C：按策略的动态教学模块顺序（不再固定 16 项）。
        const QList<SectionType> expected = ContentGenerationService::moduleTypes(DomainTemplate::Programming);
        for (int i = 0; i < expectedModules; ++i)
        {
            QCOMPARE(static_cast<int>(rows.at(i).type), static_cast<int>(expected.at(i)));
            QVERIFY2(!rows.at(i).content.trimmed().isEmpty(), qPrintable(toString(rows.at(i).type)));
            QCOMPARE(rows.at(i).domainTemplate, QStringLiteral("programming"));
        }

        // 示例代码可直接复制：含围栏代码块与真实代码语句。
        const auto it = std::find_if(rows.begin(), rows.end(), [](const CurriculumRepository::SectionRow &r) {
            return r.type == SectionType::Example;
        });
        QVERIFY(it != rows.end());
        QVERIFY(it->content.contains(QStringLiteral("```")));
        QVERIFY(it->content.contains(QStringLiteral("unique_ptr")));

        CurriculumRepository::LessonRow lesson;
        QVERIFY(repo.findLesson(lessonIds.first(), &lesson).isOk());
        QCOMPARE(static_cast<int>(lesson.status), static_cast<int>(LessonStatus::Ready));
    }

    void defaultContentCombinesDescriptionContentAndEvidence()
    {
        static int counter = 0;
        const qint64 subjectId = newSubject(QStringLiteral("C++ 内容体量%1").arg(++counter));
        QVERIFY(subjectId > 0);
        const qint64 nodeId = addNode(subjectId, QStringLiteral("智能指针"),
                                      QStringLiteral("智能指针通过对象作用域自动管理动态内存，是 RAII 的典型应用。"),
                                      richProgrammingContent(QStringLiteral("智能指针")));
        QVERIFY(nodeId > 0);
        const QString evidence = QStringLiteral(
            "公开资料摘录：std::shared_ptr 使用控制块维护强引用计数，"
            "计数归零时自动销毁对象；std::weak_ptr 用于打破循环引用，避免内存泄漏。");
        QVERIFY(addEvidence(nodeId, evidence) > 0);

        QList<qint64> lessonIds;
        QVERIFY(buildCourse(subjectId, &lessonIds));
        ContentGenerationService service(*m_db);
        ContentGenerationOptions options;
        options.days = 3;
        ContentGenerationReport report;
        QVERIFY(service.generateForSubject(subjectId, options, &report).isOk());
        QCOMPARE(report.lessonsReady, 1);

        CurriculumRepository repo(*m_db);
        QList<CurriculumRepository::SectionRow> rows;
        QVERIFY(repo.listSections(lessonIds.first(), &rows).isOk());
        int totalChars = 0;
        for (const auto &row : rows)
            totalChars += row.content.size();
        QVERIFY2(totalChars >= 1200,
                 qPrintable(QStringLiteral("默认生成内容过少：%1 字").arg(totalChars)));
        const auto it = std::find_if(rows.begin(), rows.end(), [](const CurriculumRepository::SectionRow &r) {
            return r.type == SectionType::Principle;
        });
        QVERIFY(it != rows.end());
        QVERIFY(it->content.contains(QStringLiteral("智能指针通过对象作用域自动管理动态内存")));
        QVERIFY(it->content.contains(QStringLiteral("核心原理：")));
        QVERIFY(it->content.contains(QStringLiteral("控制块维护强引用计数")));
    }

    void programmingWithoutCodeStaysDraft()
    {
        static int counter = 0;
        const qint64 subjectId = newSubject(QStringLiteral("C++ 编程模板%1").arg(++counter));
        QVERIFY(subjectId > 0);
        const qint64 nodeId = addNode(subjectId, QStringLiteral("模板元编程"),
                                      QStringLiteral("编译期计算技术"),
                                      QStringLiteral("模板元编程是在编译期通过模板实例化完成计算的技术，常用于类型萃取与编译期常量求值。"
                                                     "它依赖模板特化与递归实例化规则，能把运行时开销转移到编译阶段。"
                                                     "学习时先理解模板参数推导、偏特化与约束条件，再练习把简单循环改写为递归模板。"));
        QVERIFY(nodeId > 0);
        QList<qint64> lessonIds;
        QVERIFY(buildCourse(subjectId, &lessonIds));

        ContentGenerationService service(*m_db);
        ContentGenerationOptions options;
        options.maxLessons = 1;
        ContentGenerationReport report;
        QVERIFY(service.generateForSubject(subjectId, options, &report).isOk());

        // 编程模板要求示例含可运行代码；资料无代码 → 门槛不通过 → 保持 draft，不伪造代码。
        QCOMPARE(report.processed, 1);
        QCOMPARE(report.lessonsReady, 0);
        QCOMPARE(report.lessonsDraft, 1);
        QCOMPARE(report.domainTemplate, QStringLiteral("programming"));
        CurriculumRepository repo(*m_db);
        CurriculumRepository::LessonRow lesson;
        QVERIFY(repo.findLesson(lessonIds.first(), &lesson).isOk());
        QCOMPARE(static_cast<int>(lesson.status), static_cast<int>(LessonStatus::Draft));

        // 显式切到理论模板并强制重生成 → 理论模板不要求代码 → 门槛通过。
        options.force = true;
        options.templateOverride = QStringLiteral("theory");
        ContentGenerationReport report2;
        QVERIFY(service.generateForSubject(subjectId, options, &report2).isOk());
        QCOMPARE(report2.domainTemplate, QStringLiteral("theory"));
        QCOMPARE(report2.lessonsReady, 1);
        QVERIFY(repo.findLesson(lessonIds.first(), &lesson).isOk());
        QCOMPARE(static_cast<int>(lesson.status), static_cast<int>(LessonStatus::Ready));
    }

    void detectTemplateByDomain()
    {
        QCOMPARE(static_cast<int>(ContentGenerationService::detectTemplate(QStringLiteral("C++"))), static_cast<int>(DomainTemplate::Programming));
        QCOMPARE(static_cast<int>(ContentGenerationService::detectTemplate(QStringLiteral("Python"))), static_cast<int>(DomainTemplate::Programming));
        QCOMPARE(static_cast<int>(ContentGenerationService::detectTemplate(QStringLiteral("线性代数"))), static_cast<int>(DomainTemplate::Math));
        QCOMPARE(static_cast<int>(ContentGenerationService::detectTemplate(QStringLiteral("微服务架构与部署"))), static_cast<int>(DomainTemplate::Engineering));
        QCOMPARE(static_cast<int>(ContentGenerationService::detectTemplate(QStringLiteral("信号与系统"))), static_cast<int>(DomainTemplate::Engineering));
        QCOMPARE(static_cast<int>(ContentGenerationService::detectTemplate(QStringLiteral("认识论"))), static_cast<int>(DomainTemplate::Theory));
    }

    void cachedLessonNotRegenerated()
    {
        static int counter = 0;
        const qint64 subjectId = newSubject(QStringLiteral("C++ 缓存%1").arg(++counter));
        QVERIFY(subjectId > 0);
        QVERIFY(addNode(subjectId, QStringLiteral("智能指针"), QStringLiteral("内存管理"),
                        richProgrammingContent(QStringLiteral("智能指针"))) > 0);
        QVERIFY(addNode(subjectId, QStringLiteral("移动语义"), QStringLiteral("所有权转移"),
                        richProgrammingContent(QStringLiteral("移动语义"))) > 0);
        QList<qint64> lessonIds;
        QVERIFY(buildCourse(subjectId, &lessonIds));
        QCOMPARE(lessonIds.size(), 2);

        ContentGenerationService service(*m_db);
        ContentGenerationOptions options;
        options.maxLessons = 2;
        ContentGenerationReport first;
        QVERIFY(service.generateForSubject(subjectId, options, &first).isOk());
        QCOMPARE(first.processed, 2);
        QCOMPARE(first.skippedCached, 0);
        QCOMPARE(first.sectionsWritten, 2 * ContentGenerationService::moduleCount(DomainTemplate::Programming));

        CurriculumRepository repo(*m_db);
        QList<CurriculumRepository::JobRow> jobs;
        QVERIFY(repo.listJobs(subjectId, QStringLiteral("content"), &jobs).isOk());
        QCOMPARE(jobs.size(), 2);

        // 第二次：已 done 且有 16 项章节 → 缓存命中，不重复生成、不新增任务。
        ContentGenerationReport second;
        QVERIFY(service.generateForSubject(subjectId, options, &second).isOk());
        QCOMPARE(second.processed, 0);
        QCOMPARE(second.skippedCached, 2);
        QCOMPARE(second.sectionsWritten, 0);
        QVERIFY(repo.listJobs(subjectId, QStringLiteral("content"), &jobs).isOk());
        QCOMPARE(jobs.size(), 2);

        // force 强制重生成：复用原任务行（不重复建 job），retry_count 递增。
        options.force = true;
        ContentGenerationReport third;
        QVERIFY(service.generateForSubject(subjectId, options, &third).isOk());
        QCOMPARE(third.processed, 2);
        QVERIFY(repo.listJobs(subjectId, QStringLiteral("content"), &jobs).isOk());
        QCOMPARE(jobs.size(), 2);
        QCOMPARE(jobs.first().retryCount, 1);
    }

    void resumeFromInterruptedJob()
    {
        static int counter = 0;
        const qint64 subjectId = newSubject(QStringLiteral("C++ 断点%1").arg(++counter));
        QVERIFY(subjectId > 0);
        QVERIFY(addNode(subjectId, QStringLiteral("智能指针"), QStringLiteral("内存管理"),
                        richProgrammingContent(QStringLiteral("智能指针"))) > 0);
        QVERIFY(addNode(subjectId, QStringLiteral("异常安全"), QStringLiteral("错误处理"),
                        richProgrammingContent(QStringLiteral("异常安全"))) > 0);
        QList<qint64> lessonIds;
        QVERIFY(buildCourse(subjectId, &lessonIds));
        QCOMPARE(lessonIds.size(), 2);

        // 模拟上次运行在第 2 节课生成中崩溃：留下 running 任务、没有章节。
        CurriculumRepository repo(*m_db);
        QJsonObject payload;
        payload.insert(QStringLiteral("lessonId"), lessonIds.at(1));
        qint64 interruptedJobId = 0;
        const AppError cj = repo.createJob(subjectId, QStringLiteral("content"), payload, &interruptedJobId);
        QVERIFY2(cj.isOk(), qPrintable(cj.message()));
        QVERIFY(repo.updateJob(interruptedJobId, QStringLiteral("running"), 0, 0, QString()).isOk());

        ContentGenerationService service(*m_db);
        ContentGenerationOptions options;
        options.maxLessons = 2;
        ContentGenerationReport report;
        QVERIFY(service.generateForSubject(subjectId, options, &report).isOk());
        QCOMPARE(report.processed, 2);
        QCOMPARE(report.sectionsWritten, 2 * ContentGenerationService::moduleCount(DomainTemplate::Programming));

        QList<CurriculumRepository::JobRow> jobs;
        QVERIFY(repo.listJobs(subjectId, QStringLiteral("content"), &jobs).isOk());
        QCOMPARE(jobs.size(), 2);
        bool resumed = false;
        for (const auto &job : jobs)
        {
            QCOMPARE(job.status, QStringLiteral("done"));
            if (job.id == interruptedJobId)
            {
                resumed = true;
                QCOMPARE(job.retryCount, 1); // 断点续跑：复用原任务并记重试次数
            }
        }
        QVERIFY(resumed);

        // 续跑完成后再跑一次：全部命中缓存，不重复请求。
        ContentGenerationReport again;
        QVERIFY(service.generateForSubject(subjectId, options, &again).isOk());
        QCOMPARE(again.processed, 0);
        QCOMPARE(again.skippedCached, 2);
    }

    void prewarmRespectsDaysBudget()
    {
        static int counter = 0;
        const qint64 subjectId = newSubject(QStringLiteral("C++ 预生成%1").arg(++counter));
        QVERIFY(subjectId > 0);
        for (int i = 0; i < 6; ++i)
        {
            const QString title = QStringLiteral("概念%1").arg(i + 1);
            QVERIFY(addNode(subjectId, title, QStringLiteral("预生成测试"),
                            richProgrammingContent(title)) > 0);
        }
        QList<qint64> lessonIds;
        QVERIFY(buildCourse(subjectId, &lessonIds));
        QCOMPARE(lessonIds.size(), 6);

        // days=3 × 15 分钟 = 45 分钟预算；每节 15 分钟 → 只预生成 3 节。
        ContentGenerationService service(*m_db);
        ContentGenerationOptions options;
        options.days = 3;
        options.minutesPerDay = 15;
        ContentGenerationReport report;
        QVERIFY(service.generateForSubject(subjectId, options, &report).isOk());
        QCOMPARE(report.lessonTotal, 6);
        QCOMPARE(report.planned, 3);
        QCOMPARE(report.processed, 3);
        QCOMPARE(report.sectionsWritten, 3 * ContentGenerationService::moduleCount(DomainTemplate::Programming));

        CurriculumRepository repo(*m_db);
        QList<CurriculumRepository::SectionRow> rows;
        QVERIFY(repo.listSections(lessonIds.at(2), &rows).isOk());
        QCOMPARE(rows.size(), ContentGenerationService::moduleCount(DomainTemplate::Programming));
        QVERIFY(repo.listSections(lessonIds.at(3), &rows).isOk());
        QCOMPARE(rows.size(), 0); // 预算外课时留给后台续生成

        // days 上限 7：days=30 被钳到 7 天，预算 105 分钟 → 6 节全部预生成。
        ContentGenerationOptions wide;
        wide.days = 30;
        wide.minutesPerDay = 15;
        ContentGenerationReport report2;
        QVERIFY(service.generateForSubject(subjectId, wide, &report2).isOk());
        QCOMPARE(report2.planned, 6);
        QCOMPARE(report2.processed, 3); // 前 3 节缓存命中
        QCOMPARE(report2.skippedCached, 3);
    }

    void userModifiedLessonNotOverwritten()
    {
        static int counter = 0;
        const qint64 subjectId = newSubject(QStringLiteral("C++ 用户保护%1").arg(++counter));
        QVERIFY(subjectId > 0);
        QVERIFY(addNode(subjectId, QStringLiteral("智能指针"), QStringLiteral("内存管理"),
                        richProgrammingContent(QStringLiteral("智能指针"))) > 0);
        QVERIFY(addNode(subjectId, QStringLiteral("移动语义"), QStringLiteral("所有权转移"),
                        richProgrammingContent(QStringLiteral("移动语义"))) > 0);
        QList<qint64> lessonIds;
        QVERIFY(buildCourse(subjectId, &lessonIds));
        QCOMPARE(lessonIds.size(), 2);

        QSqlQuery q(m_db->acquireForCurrentThread());
        QVERIFY(q.prepare(QStringLiteral(
            "UPDATE curriculum_lessons SET user_modified=1 WHERE id=?")));
        q.addBindValue(lessonIds.first());
        QVERIFY(q.exec());

        ContentGenerationService service(*m_db);
        ContentGenerationOptions options;
        options.maxLessons = 2;
        ContentGenerationReport report;
        QVERIFY(service.generateForSubject(subjectId, options, &report).isOk());
        QCOMPARE(report.skippedUserModified, 1);
        QCOMPARE(report.processed, 1);

        CurriculumRepository repo(*m_db);
        QList<CurriculumRepository::SectionRow> rows;
        QVERIFY(repo.listSections(lessonIds.first(), &rows).isOk());
        QCOMPARE(rows.size(), 0);
        QList<CurriculumRepository::JobRow> jobs;
        QVERIFY(repo.listJobs(subjectId, QStringLiteral("content"), &jobs).isOk());
        QCOMPARE(jobs.size(), 1);
    }

    void llmEnhancementMapsToSections()
    {
        static int counter = 0;
        const qint64 subjectId = newSubject(QStringLiteral("C++ 模型增强%1").arg(++counter));
        QVERIFY(subjectId > 0);
        QVERIFY(addNode(subjectId, QStringLiteral("智能指针"),
                        QStringLiteral("自动管理内存生命周期"),
                        QStringLiteral("智能指针用于自动释放动态内存。")) > 0);
        QList<qint64> lessonIds;
        QVERIFY(buildCourse(subjectId, &lessonIds));

        auto enhancer = std::make_shared<StubLessonEnhancer>();
        ContentGenerationService service(*m_db, enhancer);
        ContentGenerationOptions options;
        options.maxLessons = 1;
        ContentGenerationReport report;
        QVERIFY(service.generateForSubject(subjectId, options, &report).isOk());
        QCOMPARE(report.processed, 1);
        QCOMPARE(report.llmUsed, 1);
        QCOMPARE(report.lessonsReady, 1);

        CurriculumRepository repo(*m_db);
        QList<CurriculumRepository::SectionRow> rows;
        QVERIFY(repo.listSections(lessonIds.first(), &rows).isOk());
        QCOMPARE(rows.size(), ContentGenerationService::moduleCount(DomainTemplate::Programming));
        QString principle, pitfall, selfCheck, example;
        for (const auto &row : rows)
        {
            if (row.type == SectionType::Principle) principle = row.content;
            if (row.type == SectionType::Pitfall) pitfall = row.content;
            if (row.type == SectionType::SelfCheck) selfCheck = row.content;
            if (row.type == SectionType::Example) example = row.content;
        }
        QVERIFY(principle.contains(QStringLiteral("模型讲解")));
        QVERIFY(pitfall.contains(QStringLiteral("不要用同一个裸指针")));
        QVERIFY(selfCheck.contains(QStringLiteral("unique_ptr")));
        QVERIFY(example.contains(QStringLiteral("```cpp")));

        CurriculumRepository::LessonRow lesson;
        QVERIFY(repo.findLesson(lessonIds.first(), &lesson).isOk());
        QCOMPARE(lesson.contentOrigin, QStringLiteral("hybrid"));
        QCOMPARE(static_cast<int>(lesson.status), static_cast<int>(LessonStatus::Ready));
    }

    void backgroundJobRunsContentGeneration()
    {
        static int counter = 0;
        const qint64 subjectId = newSubject(QStringLiteral("C++ 后台%1").arg(++counter));
        QVERIFY(subjectId > 0);
        QVERIFY(addNode(subjectId, QStringLiteral("智能指针"), QStringLiteral("内存管理"),
                        richProgrammingContent(QStringLiteral("智能指针"))) > 0);
        QVERIFY(addNode(subjectId, QStringLiteral("移动语义"), QStringLiteral("所有权转移"),
                        richProgrammingContent(QStringLiteral("移动语义"))) > 0);
        QList<qint64> lessonIds;
        QVERIFY(buildCourse(subjectId, &lessonIds));

        ContentGenerationJob job(*m_db, nullptr);
        QSignalSpy spy(&job, &ContentGenerationJob::finished);
        ContentGenerationOptions options;
        options.maxLessons = 2;
        job.start(subjectId, options);
        QVERIFY2(spy.wait(5000), "background content generation must finish");
        QCOMPARE(spy.size(), 1);
        const QList<QVariant> args = spy.takeFirst();
        QCOMPARE(args.at(0).toInt(), static_cast<int>(ErrorCode::NoError));
        QVERIFY(args.at(2).toString().contains(QStringLiteral("sections=")));
        QCOMPARE(args.at(3).toInt(), 2 * ContentGenerationService::moduleCount(DomainTemplate::Programming));
        QCOMPARE(args.at(4).toDouble(), 1.0);

        CurriculumRepository repo(*m_db);
        QList<CurriculumRepository::SectionRow> rows;
        QVERIFY(repo.listSections(lessonIds.first(), &rows).isOk());
        QCOMPARE(rows.size(), ContentGenerationService::moduleCount(DomainTemplate::Programming));
    }

private:
    qint64 newSubject(const QString &name)
    {
        qint64 id = 0;
        if (!SubjectService(*m_db).create(name, QString(), QString(), &id).isOk())
            return 0;
        return id;
    }

    qint64 addNode(qint64 subjectId, const QString &name, const QString &description,
                   const QString &content)
    {
        KnowledgeCandidate candidate;
        candidate.name = name;
        candidate.summary = description;
        candidate.score = 0.5;
        candidate.confidence = 0.5;
        candidate.algorithm = QStringLiteral("fixture");
        candidate.algorithmVersion = QStringLiteral("v1");
        qint64 id = 0;
        if (!KnowledgeRepository(*m_db).upsertCandidate(subjectId, candidate, nullptr, &id).isOk())
            return 0;
        QSqlQuery q(m_db->acquireForCurrentThread());
        if (!q.prepare(QStringLiteral(
                "UPDATE knowledge_points SET description=?,content=?,estimated_minutes=15 WHERE id=?")))
            return 0;
        q.addBindValue(description);
        q.addBindValue(content);
        q.addBindValue(id);
        if (!q.exec())
            return 0;
        return id;
    }

    qint64 addEvidence(qint64 knowledgeId, const QString &text)
    {
        QSqlQuery q(m_db->acquireForCurrentThread());
        if (!q.prepare(QStringLiteral(
                "INSERT INTO knowledge_sources(knowledge_id,evidence_text,relation_type) VALUES(?,?,?)")))
            return 0;
        q.addBindValue(knowledgeId);
        q.addBindValue(text);
        q.addBindValue(QStringLiteral("evidence"));
        if (!q.exec())
            return 0;
        return q.lastInsertId().toLongLong();
    }

    bool buildCourse(qint64 subjectId, QList<qint64> *lessonIds)
    {
        CurriculumService service(*m_db);
        QList<ModuleDraft> modules;
        if (!service.preview(subjectId, {}, &modules).isOk())
            return false;
        CurriculumRepository repo(*m_db);
        return repo.rebuildFromKnowledge(subjectId, modules,
                                         CurriculumService::algorithmVersion(), lessonIds).isOk();
    }

    static QString richProgrammingContent(const QString &title)
    {
        return QStringLiteral(
                   "%1 是 C++ 编程中的核心概念，用于在对象作用域结束时自动管理资源并避免内存泄漏。\n"
                   "核心原理：%1 通过 RAII（资源获取即初始化）把资源生命周期绑定到对象上，"
                   "对象析构时自动释放持有的资源，从而避免忘记释放或异常路径下的泄漏。\n"
                   "```cpp\n#include <memory>\nint main() { std::unique_ptr<int> p(new int(42)); return *p; }\n```\n"
                   "使用时注意：不要手动释放同一资源；传入函数时留意所有权是否转移；多线程共享时保证访问安全。")
            .arg(title);
    }

    QTemporaryDir m_dir;
    Database *m_db = nullptr;
};

QTEST_MAIN(TestE12DContentGeneration)
#include "test_e12d_content_generation.moc"
