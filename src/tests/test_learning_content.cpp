#include <QtTest/QtTest>

#include "TestUiUtils.h"

#include <QDate>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>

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
#include "Infrastructure/KnowledgeRepository.h"
#include "Presentation/pages/PlanPage.h"
#include "Presentation/pages/TodayPage.h"

using namespace kf;

namespace
{

QByteArray chatCompletionBody(const QString &content)
{
    QJsonObject message;
    message.insert(QStringLiteral("role"), QStringLiteral("assistant"));
    message.insert(QStringLiteral("content"), content);
    QJsonObject choice;
    choice.insert(QStringLiteral("index"), 0);
    choice.insert(QStringLiteral("message"), message);
    choice.insert(QStringLiteral("finish_reason"), QStringLiteral("stop"));
    QJsonObject root;
    root.insert(QStringLiteral("choices"), QJsonArray{choice});
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

/// 极简 OpenAI 兼容本地服务：收到一次 chat/completions 请求后返回固定的微课 JSON。
class MiniLessonServer : public QObject
{
    Q_OBJECT
public:
    explicit MiniLessonServer(QObject *parent = nullptr)
        : QObject(parent)
    {
        connect(&m_server, &QTcpServer::newConnection, this, [this]() {
            while (QTcpSocket *sock = m_server.nextPendingConnection())
            {
                auto buffer = std::make_shared<QByteArray>();
                connect(sock, &QTcpSocket::readyRead, this, [this, sock, buffer]() {
                    buffer->append(sock->readAll());
                    const int headerEnd = buffer->indexOf("\r\n\r\n");
                    if (headerEnd < 0)
                        return;
                    int contentLength = 0;
                    for (const QByteArray &line : buffer->left(headerEnd).split('\n'))
                    {
                        if (line.toLower().startsWith("content-length:"))
                            contentLength = line.mid(15).trimmed().toInt();
                    }
                    if (buffer->size() < headerEnd + 4 + contentLength)
                        return;
                    ++requestCount;
                    QJsonObject lesson;
                    lesson.insert(QStringLiteral("summary"),
                                  QStringLiteral("通过对象生命周期管理资源"));
                    lesson.insert(QStringLiteral("content"),
                                  QStringLiteral("1. 是什么：虚函数表是编译器为含虚函数的类生成的函数指针表。\n"
                                                 "2. 为什么重要：它让基类指针在运行时找到派生类的正确实现。\n"
                                                 "3. 核心原理：每个多态对象保存指向虚函数表的指针，调用虚函数时查表跳转。"));
                    lesson.insert(QStringLiteral("example"),
                                  QStringLiteral("Shape *s = new Circle(); s->draw(); // 通过虚函数表调用 Circle::draw"));
                    lesson.insert(QStringLiteral("pitfalls"),
                                  QJsonArray{QStringLiteral("误区：构造函数里调用虚函数不会分派到派生类。")});
                    QJsonObject selfCheck;
                    selfCheck.insert(QStringLiteral("question"),
                                     QStringLiteral("虚函数表何时创建？"));
                    selfCheck.insert(QStringLiteral("answer"), QStringLiteral("编译期为每个多态类创建。"));
                    lesson.insert(QStringLiteral("selfCheck"), selfCheck);
                    lesson.insert(QStringLiteral("knowledgeType"), QStringLiteral("原理"));
                    const QByteArray body = chatCompletionBody(
                        QString::fromUtf8(QJsonDocument(lesson).toJson(QJsonDocument::Compact)));
                    QByteArray response = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
                                          "Content-Length: " + QByteArray::number(body.size())
                                          + "\r\nConnection: close\r\n\r\n" + body;
                    sock->write(response);
                    sock->flush();
                    sock->disconnectFromHost();
                });
            }
        });
    }

    bool start() { return m_server.listen(QHostAddress::LocalHost, 0); }
    QString baseUrl() const
    {
        return QStringLiteral("http://127.0.0.1:%1/v1").arg(m_server.serverPort());
    }

    int requestCount = 0;

private:
    QTcpServer m_server;
};

struct LlmEnvGuard
{
    ~LlmEnvGuard()
    {
        for (const char *name : {"KF_LLM_ENABLED", "KF_LLM_BASE_URL", "KF_LLM_MODEL",
                                 "KF_LLM_FALLBACK_MODEL", "KF_LLM_API_KEY", "KF_LLM_TIMEOUT_MS",
                                 "KF_LLM_MAX_RETRIES"})
            qunsetenv(name);
    }
};

} // namespace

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
    void composeExtractsMultilineExampleSection();
    void hasLessonContentMatchesLessonDepth();
    void composeFallsBackToSourcesWhenContentEmpty();
    void composeGivesLearningPointsWhenNoMaterial();
    void forKnowledgeReadsDiscoverySnippet();
    void todayPageShowsTitleTimeAndContent();
    void todayPageGeneratesLessonOnDemand();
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

void TestLearningContent::composeExtractsMultilineExampleSection()
{
    domain::KnowledgeNode node;
    node.id = 11;
    node.name = QStringLiteral("RAII");
    node.description = QStringLiteral("资源获取即初始化");
    node.content = QStringLiteral(
        "1. 是什么：RAII 把资源生命周期绑定到对象生命周期上。\n\n"
        "示例：\n"
        "std::unique_ptr<int> p = std::make_unique<int>(42);\n"
        "// 离开作用域自动释放\n\n"
        "常见误区：\n"
        "手动 delete 容易在异常路径泄漏。\n\n"
        "自测：\n"
        "问题：unique_ptr 何时释放？参考答案：析构时。");
    const domain::LearningContent content =
        application::LearningContentService::compose(node, QStringLiteral("C++"), {}, {});
    QVERIFY(content.content.contains(QStringLiteral("常见误区")));
    QVERIFY(content.example.contains(QStringLiteral("unique_ptr")));
    QVERIFY2(content.example.contains(QStringLiteral("离开作用域自动释放")),
             qPrintable(content.example));
    QVERIFY(!content.example.contains(QStringLiteral("常见误区")));
}

void TestLearningContent::hasLessonContentMatchesLessonDepth()
{
    domain::KnowledgeNode node;
    QVERIFY(!application::LearningContentService::hasLessonContent(node));

    node.content = QStringLiteral("很短");
    node.description = QStringLiteral("知识发现候选（任务主题：C++）");
    QVERIFY(!application::LearningContentService::hasLessonContent(node));

    node.contentOrigin = QStringLiteral("model_generated");
    QVERIFY(!application::LearningContentService::hasLessonContent(node));
    node.content = QString(140, QChar(0x5b66));
    QVERIFY(application::LearningContentService::hasLessonContent(node));

    domain::KnowledgeNode manual;
    manual.content = QStringLiteral("用户自己写的简短正文");
    manual.description = QStringLiteral("真实简介");
    QVERIFY(application::LearningContentService::hasLessonContent(manual));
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
    QVERIFY(kf::testutil::waitForWindowExposed(&page));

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

void TestLearningContent::todayPageGeneratesLessonOnDemand()
{
    MiniLessonServer server;
    QVERIFY(server.start());
    LlmEnvGuard envGuard;
    qputenv("KF_LLM_ENABLED", "1");
    qputenv("KF_LLM_BASE_URL", server.baseUrl().toUtf8());
    qputenv("KF_LLM_MODEL", "test-model");
    qputenv("KF_LLM_FALLBACK_MODEL", "test-model");
    qputenv("KF_LLM_API_KEY", "test-key");
    qputenv("KF_LLM_TIMEOUT_MS", "5000");
    qputenv("KF_LLM_MAX_RETRIES", "0");

    const qint64 subjectId = createSubject(QStringLiteral("LC 按需微课主题"));
    QVERIFY(subjectId > 0);
    qint64 knowledgeId = 0;
    {
        application::KnowledgeService knowledge(*m_db);
        QVERIFY(knowledge
                    .create(subjectId, QStringLiteral("虚函数表"),
                            QStringLiteral("知识发现候选（任务主题：C++）"), QString(),
                            &knowledgeId)
                    .isOk());
    }
    QVERIFY(knowledgeId > 0);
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
    QVERIFY(kf::testutil::waitForWindowExposed(&page));

    auto *taskList = page.findChild<QListWidget *>(QStringLiteral("todayTaskList"));
    QVERIFY(taskList != nullptr);
    QVERIFY(taskList->count() >= 1);
    taskList->setCurrentRow(0);

    auto *contentBody = page.findChild<QLabel *>(QStringLiteral("learningContentBody"));
    auto *contentExample = page.findChild<QLabel *>(QStringLiteral("learningContentExample"));
    QVERIFY(contentBody != nullptr && contentExample != nullptr);

    // 空壳知识点：选中任务后先显示「正在生成微课」，后台完成后自动刷新为可学习的微课正文，
    // 不再只显示资料摘要并让用户自己去打开网页。
    QTRY_VERIFY_WITH_TIMEOUT(
        contentBody->text().contains(QStringLiteral("虚函数表是编译器")), 15000);
    QVERIFY2(contentBody->text().contains(QStringLiteral("常见误区")),
             qPrintable(contentBody->text()));
    QVERIFY2(contentBody->text().contains(QStringLiteral("自测")),
             qPrintable(contentBody->text()));
    QVERIFY2(contentExample->text().contains(QStringLiteral("虚函数表")),
             qPrintable(contentExample->text()));
    QVERIFY(server.requestCount >= 1);

    infra::KnowledgeRepository repo(*m_db);
    domain::KnowledgeNode stored;
    QVERIFY(repo.findNode(knowledgeId, &stored).isOk());
    QCOMPARE(stored.contentOrigin, QStringLiteral("model_generated"));
    QVERIFY(stored.content.contains(QStringLiteral("虚函数表是编译器")));
    QVERIFY(!stored.description.startsWith(QStringLiteral("知识发现候选")));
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
    QVERIFY(kf::testutil::waitForWindowExposed(&page));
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
