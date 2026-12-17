#include <QtTest/QtTest>

#include <QDate>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSignalSpy>

#include "Application/AdaptivePlanService.h"
#include "Application/KnowledgeCandidateExtractor.h"
#include "Application/KnowledgeService.h"
#include "Application/LearningContentService.h"
#include "Application/LearningService.h"
#include "Application/StudyPlanService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Domain/Discovery.h"
#include "Domain/Knowledge.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/DiscoveryRepository.h"
#include "Presentation/pages/PlanPage.h"
#include "Presentation/pages/TodayPage.h"

using namespace kf;

/**
 * @brief 今日学习内容（标题 / 内容 / 示例）与任务呈现（标题 + 预计时间）验收。
 *
 * 覆盖用户反馈：
 *  - 今日任务只显示「知识点 #175」，不知道学什么；
 *  - 看不到每天的任务细节；
 *  - 学习内容需要以「标题 / 内容 / 示例」呈现，任务需要以「标题 + 预计时间」呈现。
 */
class TestLearningContent : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void composePrefersNodeContentAndExtractsExample();
    void composeFallsBackToSourcesWhenContentEmpty();
    void composeGivesLearningPointsWhenNoMaterial();
    void forKnowledgeReadsDiscoverySnippet();
    void todayPageShowsTitleTimeAndContent();
    void planPageShowsTaskDetailAndStartTodaySignal();
    void githubChromeHeadingsAreFiltered();

private:
    qint64 createSubject(const QString &name);
    qint64 createKnowledge(qint64 subjectId, const QString &name, const QString &description,
                           const QString &content);
    qint64 createPlan(qint64 subjectId);

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
};

void TestLearningContent::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>();
    QVERIFY(m_db->open(m_dir.path() + QStringLiteral("/learning-content.db")).isOk());
}

qint64 TestLearningContent::createSubject(const QString &name)
{
    application::SubjectService subjects(*m_db);
    qint64 id = 0;
    const domain::AppError err = subjects.create(name, name, QString(), &id);
    return err.isOk() ? id : 0;
}

qint64 TestLearningContent::createKnowledge(qint64 subjectId, const QString &name,
                                            const QString &description, const QString &content)
{
    application::KnowledgeService knowledge(*m_db);
    qint64 id = 0;
    const domain::AppError err = knowledge.create(subjectId, name, description, content, &id);
    return err.isOk() ? id : 0;
}

qint64 TestLearningContent::createPlan(qint64 subjectId)
{
    application::StudyPlanService plans(*m_db);
    domain::PlanConfig config;
    config.subjectId = subjectId;
    config.startDate = QDate::currentDate();
    config.days = 14;
    config.dailyMinutes = 45;
    config.allowedWeekdays = {1, 2, 3, 4, 5, 6, 7};
    config.allowWeekend = true;
    domain::PlanGenerationResult result;
    if (!plans.generate(config, &result).isOk())
        return 0;
    return result.planId;
}

void TestLearningContent::composePrefersNodeContentAndExtractsExample()
{
    domain::KnowledgeNode node;
    node.id = 7;
    node.name = QStringLiteral("RAII");
    node.description = QStringLiteral("资源获取即初始化");
    node.content = QStringLiteral("RAII 把资源的生命周期绑定到对象生命周期上。\n"
                                  "示例：用 std::unique_ptr 管理动态内存，离开作用域自动释放。");
    const domain::LearningContent content =
        application::LearningContentService::compose(node, QStringLiteral("C++"), {}, {});
    QCOMPARE(content.title, QStringLiteral("RAII"));
    QVERIFY(content.fromNodeContent);
    QVERIFY(content.content.contains(QStringLiteral("生命周期绑定")));
    QVERIFY(content.example.contains(QStringLiteral("unique_ptr")));
}

void TestLearningContent::composeFallsBackToSourcesWhenContentEmpty()
{
    domain::KnowledgeNode node;
    node.id = 8;
    node.name = QStringLiteral("智能指针");
    // 一步式发现自动收录的通用占位简介不应被当成学习内容。
    node.description = QStringLiteral("知识发现候选（任务主题：C++）");

    domain::DiscoveryResultRecord r;
    r.title = QStringLiteral("cppreference - 智能指针");
    r.url = QStringLiteral("https://en.cppreference.com/w/cpp/memory");
    r.snippet = QStringLiteral("智能指针通过 RAII 管理动态分配的对象，例如 std::shared_ptr 支持共享所有权。");

    const domain::LearningContent content =
        application::LearningContentService::compose(node, QStringLiteral("C++"), {}, {r});
    QCOMPARE(content.title, QStringLiteral("智能指针"));
    QVERIFY(!content.fromNodeContent);
    QVERIFY2(content.content.contains(QStringLiteral("cppreference")), qPrintable(content.content));
    QVERIFY2(content.content.contains(QStringLiteral("shared_ptr")), qPrintable(content.content));
    QVERIFY(content.example.contains(QStringLiteral("shared_ptr")));
    QVERIFY(!content.sources.isEmpty());
    QVERIFY(content.sources.first().contains(QStringLiteral("https://en.cppreference.com")));
}

void TestLearningContent::composeGivesLearningPointsWhenNoMaterial()
{
    domain::KnowledgeNode node;
    node.id = 9;
    node.name = QStringLiteral("虚函数表");
    node.description = QStringLiteral("知识发现候选（任务主题：C++）");

    const domain::LearningContent content =
        application::LearningContentService::compose(node, QStringLiteral("C++"), {}, {});
    QCOMPARE(content.title, QStringLiteral("虚函数表"));
    QVERIFY2(content.content.contains(QStringLiteral("学习要点")), qPrintable(content.content));
    QVERIFY(content.content.contains(QStringLiteral("C++")));
    QVERIFY(!content.example.trimmed().isEmpty());
}

void TestLearningContent::forKnowledgeReadsDiscoverySnippet()
{
    const qint64 subjectId = createSubject(QStringLiteral("LC 来源主题"));
    QVERIFY(subjectId > 0);
    const qint64 knowledgeId = createKnowledge(
        subjectId, QStringLiteral("栈与堆"), QStringLiteral("知识发现候选（任务主题：C++）"),
        QString());
    QVERIFY(knowledgeId > 0);

    infra::DiscoveryRepository repo(*m_db);
    domain::DiscoveryTaskRecord task;
    task.subjectId = subjectId;
    task.rootTopic = QStringLiteral("C++");
    task.language = QStringLiteral("zh");
    qint64 taskId = 0;
    QVERIFY(repo.createTask(task, &taskId).isOk());

    domain::DiscoveryNodeRecord node;
    node.taskId = taskId;
    node.subjectId = subjectId;
    node.keyword = QStringLiteral("栈与堆");
    node.normalizedKeyword = QStringLiteral("栈与堆");
    node.depth = 1;
    node.priority = 1.0;
    node.sourceOrigin = QStringLiteral("heading");
    node.reason = QStringLiteral("页面标题");
    qint64 nodeId = 0;
    bool inserted = false;
    QVERIFY(repo.addNode(node, &nodeId, &inserted).isOk());
    QVERIFY(nodeId > 0);
    QVERIFY(repo.setNodeKnowledgeId(nodeId, knowledgeId).isOk());

    domain::DiscoveryResultRecord result;
    result.taskId = taskId;
    result.nodeId = nodeId;
    result.provider = QStringLiteral("fixture");
    result.sourceName = QStringLiteral("Fixture");
    result.title = QStringLiteral("C++ 内存模型");
    result.normalizedTitle = QStringLiteral("c++ 内存模型");
    result.url = QStringLiteral("https://example.test/cpp-memory");
    result.normalizedUrl = QStringLiteral("https://example.test/cpp-memory");
    result.language = QStringLiteral("zh");
    result.dedupGroupKey = QStringLiteral("url:https://example.test/cpp-memory");
    result.snippet = QStringLiteral("栈由编译器自动分配释放，堆由程序员手动申请与释放。");
    result.collectionStatus = domain::DiscoveryResultStatus::Fetched;
    qint64 resultId = 0;
    QVERIFY(repo.addResult(result, &resultId).isOk());

    application::LearningContentService service(*m_db);
    domain::LearningContent content;
    QVERIFY(service.forKnowledge(knowledgeId, &content).isOk());
    QCOMPARE(content.title, QStringLiteral("栈与堆"));
    QVERIFY2(content.content.contains(QStringLiteral("编译器自动分配")), qPrintable(content.content));
    QVERIFY(content.example.contains(QStringLiteral("example.test/cpp-memory"))
            || content.example.contains(QStringLiteral("C++ 内存模型")));

    QString title;
    QVERIFY(service.titleFor(knowledgeId, &title).isOk());
    QCOMPARE(title, QStringLiteral("栈与堆"));
}

void TestLearningContent::todayPageShowsTitleTimeAndContent()
{
    const qint64 subjectId = createSubject(QStringLiteral("LC 今日主题"));
    QVERIFY(subjectId > 0);
    QVERIFY(createKnowledge(subjectId, QStringLiteral("RAII 资源管理"),
                            QStringLiteral("资源获取即初始化"),
                            QStringLiteral("RAII 把资源生命周期绑定到对象生命周期。\n"
                                           "示例：std::unique_ptr 离开作用域自动释放内存。"))
            > 0);
    QVERIFY(createPlan(subjectId) > 0);

    application::SubjectService subjects(*m_db);
    application::StudyPlanService plans(*m_db);
    application::LearningService learning(*m_db);
    application::KnowledgeService knowledge(*m_db);
    application::LearningContentService contentService(*m_db);

    presentation::TodayPage page(&subjects, &plans, &learning, nullptr, &knowledge,
                                 &contentService);
    page.resize(1000, 760);
    page.show();
    QVERIFY(QTest::qWaitForWindowExposed(&page));

    auto *taskList = page.findChild<QListWidget *>(QStringLiteral("todayTaskList"));
    QVERIFY(taskList != nullptr);
    QVERIFY2(taskList->count() >= 1, "今天应有 1 个新学任务");
    taskList->setCurrentRow(0);

    // 任务以「标题 + 预计时间」呈现，不再只显示「知识点 #id」。
    QWidget *itemWidget = taskList->itemWidget(taskList->item(0));
    QVERIFY(itemWidget != nullptr);
    auto *titleLabel = itemWidget->findChild<QLabel *>(QStringLiteral("taskItemTitle"));
    auto *metaLabel = itemWidget->findChild<QLabel *>(QStringLiteral("taskItemMeta"));
    QVERIFY(titleLabel != nullptr && metaLabel != nullptr);
    QCOMPARE(titleLabel->text(), QStringLiteral("RAII 资源管理"));
    QVERIFY2(metaLabel->text().contains(QStringLiteral("预计")), qPrintable(metaLabel->text()));
    QVERIFY(metaLabel->text().contains(QStringLiteral("分钟")));

    // 学习内容以「标题 / 内容 / 示例」呈现。
    auto *contentTitle = page.findChild<QLabel *>(QStringLiteral("learningContentTitle"));
    auto *contentBody = page.findChild<QLabel *>(QStringLiteral("learningContentBody"));
    auto *contentExample = page.findChild<QLabel *>(QStringLiteral("learningContentExample"));
    QVERIFY(contentTitle != nullptr && contentBody != nullptr && contentExample != nullptr);
    QCOMPARE(contentTitle->text(), QStringLiteral("RAII 资源管理"));
    QVERIFY2(contentBody->text().contains(QStringLiteral("对象生命周期")),
             qPrintable(contentBody->text()));
    QVERIFY2(contentExample->text().contains(QStringLiteral("unique_ptr")),
             qPrintable(contentExample->text()));

    // 点开始学习后内容仍可见（不是只改状态）。
    auto *start = page.findChild<QPushButton *>(QStringLiteral("todayStartButton"));
    QVERIFY(start != nullptr);
    QTest::mouseClick(start, Qt::LeftButton);
    auto *note = page.findChild<QLabel *>(QStringLiteral("todayNote"));
    QVERIFY(note != nullptr);
    QVERIFY2(note->text().contains(QStringLiteral("已开始")), qPrintable(note->text()));
    QCOMPARE(contentTitle->text(), QStringLiteral("RAII 资源管理"));
}

void TestLearningContent::planPageShowsTaskDetailAndStartTodaySignal()
{
    const qint64 subjectId = createSubject(QStringLiteral("LC 计划主题"));
    QVERIFY(subjectId > 0);
    QVERIFY(createKnowledge(subjectId, QStringLiteral("多态与虚函数"),
                            QStringLiteral("运行时多态"),
                            QStringLiteral("通过基类指针调用虚函数，实际执行派生类实现。\n"
                                           "示例：Shape* s = new Circle(); s->draw();"))
            > 0);

    application::SubjectService subjects(*m_db);
    application::StudyPlanService plans(*m_db);
    application::AdaptivePlanService adaptive(*m_db);
    application::KnowledgeService knowledge(*m_db);
    application::LearningContentService contentService(*m_db);

    presentation::PlanPage page(&subjects, &plans, &adaptive, &knowledge, &contentService);
    page.resize(1000, 760);
    page.show();
    QVERIFY(QTest::qWaitForWindowExposed(&page));
    QVERIFY(page.generateForSubject(subjectId));

    auto *taskList = page.findChild<QListWidget *>(QStringLiteral("planTaskList"));
    QVERIFY(taskList != nullptr);
    QVERIFY2(taskList->count() >= 1, "生成计划后应显示每天的任务");
    taskList->setCurrentRow(0);

    QWidget *itemWidget = taskList->itemWidget(taskList->item(0));
    QVERIFY(itemWidget != nullptr);
    auto *titleLabel = itemWidget->findChild<QLabel *>(QStringLiteral("taskItemTitle"));
    auto *metaLabel = itemWidget->findChild<QLabel *>(QStringLiteral("taskItemMeta"));
    QVERIFY(titleLabel != nullptr && metaLabel != nullptr);
    QCOMPARE(titleLabel->text(), QStringLiteral("多态与虚函数"));
    QVERIFY(metaLabel->text().contains(QStringLiteral("预计")));
    QVERIFY(metaLabel->text().contains(QStringLiteral("分钟")));

    // 每天的任务细节：选中任务后展示「标题 / 内容 / 示例」。
    auto *contentTitle = page.findChild<QLabel *>(QStringLiteral("learningContentTitle"));
    auto *contentBody = page.findChild<QLabel *>(QStringLiteral("learningContentBody"));
    auto *contentExample = page.findChild<QLabel *>(QStringLiteral("learningContentExample"));
    QVERIFY(contentTitle != nullptr && contentBody != nullptr && contentExample != nullptr);
    QCOMPARE(contentTitle->text(), QStringLiteral("多态与虚函数"));
    QVERIFY(contentBody->text().contains(QStringLiteral("虚函数")));
    QVERIFY(contentExample->text().contains(QStringLiteral("Shape")));

    // 「开始今天的学习 →」入口必须发出信号（MainWindow 接到今日任务页并预选主题/计划）。
    auto *startToday = page.findChild<QPushButton *>(QStringLiteral("planGoStudyButton"));
    QVERIFY(startToday != nullptr);
    QVERIFY2(startToday->isEnabled(), "生成 active 计划后应开放开始学习入口");
    QSignalSpy spy(&page, &presentation::PlanPage::requestStartLearning);
    QTest::mouseClick(startToday, Qt::LeftButton);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.first().at(0).toLongLong(), subjectId);
    QVERIFY(spy.first().at(1).toLongLong() > 0);
}

void TestLearningContent::githubChromeHeadingsAreFiltered()
{
    const QString html = QStringLiteral(
        "<html><body><h1>TheAlgorithms/C</h1><h2>Navigation Menu</h2><h2>About</h2>"
        "<h2>Stars</h2><h2>智能指针</h2><h3>RAII</h3></body></html>");
    application::CandidateExtractionOptions options;
    QList<domain::DiscoveredCandidate> candidates;
    QVERIFY(application::KnowledgeCandidateExtractor::extract(
                html, QStringLiteral("https://github.com/TheAlgorithms/C"),
                QStringLiteral("C++"), options, &candidates)
                .isOk());
    QStringList keywords;
    for (const domain::DiscoveredCandidate &c : candidates)
        keywords.append(c.keyword);
    QVERIFY2(!keywords.contains(QStringLiteral("Navigation Menu")), qPrintable(keywords.join(",")));
    QVERIFY2(!keywords.contains(QStringLiteral("About")), qPrintable(keywords.join(",")));
    QVERIFY2(!keywords.contains(QStringLiteral("Stars")), qPrintable(keywords.join(",")));
    QVERIFY2(keywords.contains(QStringLiteral("智能指针")), qPrintable(keywords.join(",")));
    QVERIFY2(keywords.contains(QStringLiteral("RAII")), qPrintable(keywords.join(",")));
}

QTEST_MAIN(TestLearningContent)
#include "test_learning_content.moc"
