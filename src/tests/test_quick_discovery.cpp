#include <QtTest/QtTest>

#include "TestUiUtils.h"

#include <atomic>
#include <QCheckBox>
#include <QHash>
#include "Infrastructure/ResourceRepository.h"
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <QUrl>

#include <memory>

#include "Application/AcquisitionService.h"
#include "Application/AdaptivePlanService.h"
#include "Application/DiscoveryRuntime.h"
#include "Application/KnowledgeCandidateExtractor.h"
#include "Application/KnowledgeService.h"
#include "Application/LearningContentService.h"
#include "Application/ProviderRegistry.h"
#include "Application/StudyPlanService.h"
#include "Application/SubjectService.h"
#include "Application/StarterCourse.h"
#include "Domain/AppPaths.h"
#include "Domain/Discovery.h"
#include "Domain/Knowledge.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/NetworkProxy.h"
#include "Infrastructure/OpenAiCompatibleEnhancer.h"
#include "Presentation/pages/HomePage.h"
#include "Presentation/pages/PlanPage.h"

using namespace kf;
using namespace kf::domain;
using namespace kf::infra;
using namespace kf::application;
using namespace kf::presentation;

namespace
{

QString fixtureUrl(const QString &slug)
{
    return QStringLiteral("https://docs.test/") + slug;
}

QString slugFor(const QString &keyword)
{
    const QString norm = KnowledgeCandidateExtractor::normalizeKeyword(keyword);
    if (norm == QStringLiteral("c++"))
        return QStringLiteral("cpp");
    if (norm == QStringLiteral("内存管理"))
        return QStringLiteral("memory");
    if (norm == QStringLiteral("智能指针"))
        return QStringLiteral("smart");
    return QString();
}

DiscoverySourceCallbacks makeOfflineCallbacks()
{
    const QHash<QString, QString> pages{
        {QStringLiteral("cpp"), QStringLiteral(
             "<html><body><h1>C++</h1><h2>内存管理</h2><h2>智能指针</h2></body></html>")},
        {QStringLiteral("memory"), QStringLiteral(
             "<html><body><h1>内存管理</h1><h2>智能指针</h2></body></html>")},
        {QStringLiteral("smart"), QStringLiteral(
             "<html><body><h1>智能指针</h1><p>智能指针用于自动释放内存。</p></body></html>")},
    };
    DiscoverySourceCallbacks cb;
    cb.search = [pages](const QString &keyword, const QString &, int,
                        const QStringList &, CancellationToken,
                        QList<SearchResultItem> *out) -> AppError {
        if (!out)
            return AppError(ErrorCode::InvalidArgument, QStringLiteral("null output"));
        out->clear();
        const QString slug = slugFor(keyword);
        if (slug.isEmpty() || !pages.contains(slug))
            return AppError::ok();
        SearchResultItem item;
        item.providerId = QStringLiteral("fixture");
        item.sourceName = QStringLiteral("Fixture Docs");
        item.sourceType = QStringLiteral("official_docs");
        item.title = keyword;
        item.url = QUrl(fixtureUrl(slug));
        item.snippet = QStringLiteral("fixture %1").arg(keyword);
        out->append(item);
        return AppError::ok();
    };
    cb.fetch = [pages](const QString &url, CancellationToken, QString *content, QString *title,
                       QString *effectiveUrl) -> AppError {
        if (!content)
            return AppError(ErrorCode::InvalidArgument, QStringLiteral("null content"));
        const QString prefix = QStringLiteral("https://docs.test/");
        const QString key = url.startsWith(prefix) ? url.mid(prefix.size()) : QString();
        if (key.isEmpty() || !pages.contains(key))
            return AppError(ErrorCode::NotFound, QStringLiteral("not found"));
        *content = pages.value(key);
        if (title)
            *title = key;
        if (effectiveUrl)
            *effectiveUrl = url;
        return AppError::ok();
    };
    return cb;
}

} // namespace

/**
 * 验收标准：用户输入 C++，一次点击后得到知识体系。
 * 检索阶段无需手动配置，只有人工勾选后才确认并排课。
 */
class TestQuickDiscovery : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void oneClickBuildsCppKnowledgeSystem();
    void resultCardOffersPlanShortcut();
    void localOnlyUsesStoredPassagesWithoutSearch_data()
    {
        QTest::addColumn<QString>("topic");
        QTest::newRow("inherited-heading") << QStringLiteral("潮汐入门");
        QTest::newRow("supplement-existing-course") << QStringLiteral("C++");
    }
    void localOnlyUsesStoredPassagesWithoutSearch();
    void generateForSubjectCreatesVisiblePlan();
    void chipClickUsesTopicAndStartsGeneration();
    void liveZhipuDiscoveryProducesReadableKnowledge();
    void liveZhipuLessonQuality();

private:
    QTemporaryDir m_dir;
    std::unique_ptr<Database> m_db;
    std::unique_ptr<SubjectService> m_subjects;
    std::unique_ptr<KnowledgeService> m_knowledge;
};

void TestQuickDiscovery::initTestCase()
{
    AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<Database>();
    QVERIFY(m_db->open(m_dir.path() + QStringLiteral("/quick.db")).isOk());
    m_subjects = std::make_unique<SubjectService>(*m_db);
    m_knowledge = std::make_unique<KnowledgeService>(*m_db);
}

void TestQuickDiscovery::oneClickBuildsCppKnowledgeSystem()
{
    QuickDiscoveryServices services;
    services.subjects = m_subjects.get();
    services.knowledge = m_knowledge.get();
    services.database = m_db.get();

    // 离线 fixture：完全不访问网络，证明一步式流程自身可用。
    services.discoveryCallbacks = makeOfflineCallbacks();

    HomePage page(services);
    page.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&page));

    auto *input = page.findChild<QLineEdit *>(QStringLiteral("topicInput"));
    auto *button = page.findChild<QPushButton *>(QStringLiteral("homeGenerateButton"));
    QVERIFY(input != nullptr);
    QVERIFY(button != nullptr);

    // 用户唯一操作：输入主题 + 点一次按钮。
    input->setText(QStringLiteral("C++"));
    page.findChild<QCheckBox *>(QStringLiteral("homeWebSearch"))->setChecked(true);
    QTest::mouseClick(button, Qt::LeftButton);

    auto *tree = page.findChild<QTreeWidget *>(QStringLiteral("quickResultTree"));
    QVERIFY(tree != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItemCount() > 0, 20000);

    bool hasCpp = false;
    for (int i = 0; i < tree->topLevelItemCount(); ++i)
    {
        if (tree->topLevelItem(i)->text(0).contains(QStringLiteral("C++")))
            hasCpp = true;
    }
    QVERIFY(hasCpp);

    QList<Subject> subjects;
    int count = 0;
    QVERIFY(m_subjects->list(&count, &subjects).isOk());
    QVERIFY(count >= 1);
    qint64 subjectId = 0;
    for (const Subject &s : subjects)
    {
        if (s.name == QStringLiteral("C++"))
            subjectId = s.id;
    }
    QVERIFY(subjectId > 0);

    QList<KnowledgeNode> nodes;
    QVERIFY(m_knowledge->list(subjectId, &nodes).isOk());
    QVERIFY2(nodes.size() >= 3, "one click must produce a knowledge system, not just a root node");
    int confirmed = 0;
    for (const KnowledgeNode &n : nodes)
    {
        if (n.reviewStatus == KnowledgeReviewStatus::Confirmed)
            ++confirmed;
    }
    QCOMPARE(confirmed, 0);
    for (const auto &node : nodes)
        QVERIFY(node.reviewedBy.isEmpty());

    // UX v0.0.8：结果卡必须给出「生成学习计划」下一步入口，且点击后带出刚生成的主题 id。
    auto *goPlan = page.findChild<QPushButton *>(QStringLiteral("homeGoPlanButton"));
    QVERIFY2(goPlan != nullptr, "result card must offer a next-step shortcut to study plan");
    QVERIFY(goPlan->isVisible());
    // 结果卡位于滚动区内：点击前先把它滚进视口并让布局生效，
    // 避免不同平台/窗口尺寸下按钮落在视口外导致点击未命中（macOS x64 车道曾失败）。
    if (auto *scroll = page.findChild<QScrollArea *>(QStringLiteral("homeScroll")))
    {
        scroll->ensureWidgetVisible(goPlan, 0, 12);
        QCoreApplication::processEvents();
    }
    QSignalSpy spy(&page, &HomePage::courseGenerationReady);
    QTest::mouseClick(goPlan, Qt::LeftButton);
    QCOMPARE(spy.count(), 0);
    // 无选择时即使点按钮也不能把目录伪装成已确认课程。
    QVERIFY(m_knowledge->list(subjectId, &nodes).isOk());
    for (const auto &node : nodes)
        QCOMPARE(node.reviewStatus, KnowledgeReviewStatus::Candidate);
}

void TestQuickDiscovery::localOnlyUsesStoredPassagesWithoutSearch()
{
    QFETCH(QString, topic);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    Database db(QStringLiteral("local-sources"));
    QVERIFY(db.open(dir.path() + QStringLiteral("/local.db")).isOk());
    SubjectService subjects(db);
    KnowledgeService knowledge(db);
    const bool starter = StarterCourse::supports(topic);
    qint64 sid = 0;
    QVERIFY(subjects.create(topic, QString(), QString(), &sid).isOk());
    ResourceRepository resources(db);
    ResourceRecord resource;
    resource.subjectId = sid;
    resource.url = QStringLiteral("file:///fixture/ocean.txt");
    resource.title = QStringLiteral("海洋笔记");
    resource.content = starter ? QStringLiteral("编译器可以通过静态检查发现不符合语法规则的表达式。")
                               : QStringLiteral("潮汐是海水在月球和太阳引潮力作用下产生的周期性涨落。");
    resource.fetchedAt = Database::nowIsoUtc();
    qint64 rid = 0;
    QVERIFY(resources.save(resource, &rid).isOk());
    DocumentSegment segment;
    segment.text = resource.content;
    segment.heading = QStringLiteral("第一章 ") + topic;
    segment.sectionPath = segment.heading;
    segment.headingLevel = 1;
    QVERIFY(resources.applyCleaned(rid, resource.title, QStringLiteral("zh"),
                                   ResourceRepository::hashContent(resource.content), {segment}).isOk());
    std::atomic_int requests{0};
    QuickDiscoveryServices services;
    services.subjects = &subjects;
    services.knowledge = &knowledge;
    services.database = &db;
    services.discoveryCallbacks.search = [&requests](const QString &, const QString &, int,
        const QStringList &, CancellationToken, QList<SearchResultItem> *) {
        ++requests;
        return AppError::ok();
    };
    HomePage page(services);
    auto *local = page.findChild<QCheckBox *>(QStringLiteral("homeLocalOnly"));
    auto *tree = page.findChild<QTreeWidget *>(QStringLiteral("quickResultTree"));
    auto *preview = page.findChild<QLabel *>(QStringLiteral("homeEvidencePreview"));
    QVERIFY(local && tree && preview);
    if (starter) QVERIFY(StarterCourse::prepare(db, sid).isOk());
    local->setChecked(true);
    QVERIFY(page.generateKnowledgeSystem(topic));
    QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItemCount() > 0, 10000);
    QCOMPARE(requests.load(), 0);
    QCOMPARE(page.currentSubjectId(), sid);
    QVERIFY(page.usingLocalSourcesOnly());
    const auto roots = tree->findItems(topic, Qt::MatchExactly | Qt::MatchRecursive);
    QVERIFY(!roots.isEmpty());
    tree->setCurrentItem(roots.first());
    QVERIFY(!preview->text().contains(QStringLiteral("内置讲义")));
    QVERIFY2(preview->text().contains(resource.content), qPrintable(preview->text()));
    QVERIFY(preview->text().contains(resource.url));
}

void TestQuickDiscovery::resultCardOffersPlanShortcut()
{
    // 独立核对：未生成前不显示下一步入口，生成后才出现（避免空结果给错误引导）。
    QuickDiscoveryServices services;
    services.subjects = m_subjects.get();
    services.knowledge = m_knowledge.get();
    services.database = m_db.get();
    HomePage page(services);
    page.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&page));
    auto *goPlan = page.findChild<QPushButton *>(QStringLiteral("homeGoPlanButton"));
    QVERIFY(goPlan != nullptr);
    QVERIFY(!goPlan->isVisible());
}

void TestQuickDiscovery::generateForSubjectCreatesVisiblePlan()
{
    // 造一个带已确认知识点的主题，验证一步式直达入口能选中它并立刻生成可见计划。
    qint64 sid = 0;
    QVERIFY(m_subjects->create(QStringLiteral("PlanDirect"), QString(), QString(), &sid).isOk());
    QVERIFY(sid > 0);
    for (int i = 1; i <= 4; ++i)
    {
        qint64 kid = 0;
        QVERIFY(m_knowledge->create(sid, QStringLiteral("直接生成知识点%1").arg(i),
                                    QString(), QString(), &kid).isOk());
        // manual 创建的知识点默认即 confirmed，无需再次 confirm。
    }

    StudyPlanService plans(*m_db);
    AdaptivePlanService adaptive(*m_db);
    PlanPage page(m_subjects.get(), &plans, &adaptive);
    page.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&page));

    QVERIFY2(page.generateForSubject(sid), "direct plan generation from result card must succeed");

    auto *list = page.findChild<QListWidget *>(QStringLiteral("planList"));
    auto *note = page.findChild<QLabel *>(QStringLiteral("planNote"));
    QVERIFY(list != nullptr);
    QVERIFY(note != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(list->count() > 0, 3000);
    QVERIFY2(note->text().contains(QStringLiteral("计划已生成")),
             "success feedback must be visible on the plan page");
}

void TestQuickDiscovery::chipClickUsesTopicAndStartsGeneration()
{
    // 用户反馈：首页「试试：」示例可点击，但点了没有直接用到。
    // 验收：点一次示例 chip 就把主题填入输入框并立即开始生成，无需再点主按钮。
    QuickDiscoveryServices services;
    services.subjects = m_subjects.get();
    services.knowledge = m_knowledge.get();
    services.database = m_db.get();
    services.discoveryCallbacks = makeOfflineCallbacks();

    HomePage page(services);
    page.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&page));

    auto *input = page.findChild<QLineEdit *>(QStringLiteral("topicInput"));
    QVERIFY(input != nullptr);
    QPushButton *cppChip = nullptr;
    const QList<QPushButton *> chips = page.findChildren<QPushButton *>(QStringLiteral("chip"));
    for (QPushButton *chip : chips)
    {
        if (chip->property("topic").toString() == QStringLiteral("C++"))
            cppChip = chip;
    }
    QVERIFY2(cppChip != nullptr, "home must offer a C++ example chip");

    QTest::mouseClick(cppChip, Qt::LeftButton);
    QCOMPARE(input->text(), QStringLiteral("C++"));

    auto *tree = page.findChild<QTreeWidget *>(QStringLiteral("quickResultTree"));
    QVERIFY(tree != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItemCount() > 0, 20000);
    QVERIFY2(!cppChip->isEnabled() || tree->topLevelItemCount() > 0,
             "chip click must actually start generation");
}


void TestQuickDiscovery::liveZhipuDiscoveryProducesReadableKnowledge()
{
    // 真实联网 + 真实大模型端到端验收：默认跳过（CI 无 Key/网络），
    // 本地显式设置 KF_LIVE_LLM_TEST=1 与 KF_LLM_API_KEY 后运行。
    if (qEnvironmentVariableIsEmpty("KF_LIVE_LLM_TEST")
        || qEnvironmentVariableIsEmpty("KF_LLM_API_KEY"))
    {
        QTest::qSkip("未设置 KF_LIVE_LLM_TEST / KF_LLM_API_KEY，跳过真实大模型联网测试",
                     __FILE__, __LINE__);
        return;
    }
    // 真实联网测试：如果运行环境通过环境变量指定代理，让 Qt 请求走代理。
    kf::infra::applyEnvironmentProxy();
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    AppPaths::setOverrideRoot(dir.path());
    {
        Database db(QStringLiteral("kf-live-llm-test"));
        QVERIFY(db.open(dir.path() + QStringLiteral("/live.db")).isOk());
        SubjectService subjects(db);
        KnowledgeService knowledge(db);
        ProviderRegistry providers;
        DefaultProviderOptions options;
        options.braveApiKey = qEnvironmentVariable("KF_BRAVE_API_KEY");
        options.githubToken = qEnvironmentVariable("KF_GITHUB_TOKEN");
        options.crossrefMailto = qEnvironmentVariable("KF_CROSSREF_MAILTO");
        QVERIFY(registerDefaultProviders(&providers, options).isOk());
        AcquisitionService acquisition(db, providers, QStringLiteral("wikipedia"));

        LlmConfig config;
        config.enabled = true;
        config.baseUrl = qEnvironmentVariable(
            "KF_LLM_BASE_URL", QStringLiteral("https://open.bigmodel.cn/api/paas/v4"));
        config.model = qEnvironmentVariable("KF_LLM_MODEL", QStringLiteral("glm-4-flash-250414"));
        config.fallbackModel =
            qEnvironmentVariable("KF_LLM_FALLBACK_MODEL", QStringLiteral("glm-4.7-flash"));
        config.timeoutMs = 60000;
        config.maxRetries = 2;
        auto enhancer = std::make_shared<OpenAiCompatibleEnhancer>(
            config, qEnvironmentVariable("KF_LLM_API_KEY"));
        QVERIFY2(enhancer->available(), "真实 LLM 增强器应可用");

        QuickDiscoveryServices services;
        services.subjects = &subjects;
        services.knowledge = &knowledge;
        services.acquisition = &acquisition;
        services.database = &db;
        services.discoveryCallbacks = makeDiscoverySourceCallbacks(providers);
        services.enhancer = enhancer;

        HomePage page(services);
        page.show();
        QVERIFY(kf::testutil::waitForWindowExposed(&page));
        page.findChild<QCheckBox *>(QStringLiteral("homeWebSearch"))->setChecked(true);
        QVERIFY2(page.generateKnowledgeSystem(QStringLiteral("C++")),
                 "应启动真实联网知识发现");
        auto *tree = page.findChild<QTreeWidget *>(QStringLiteral("quickResultTree"));
        QVERIFY(tree != nullptr);
        QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItemCount() > 0, 480000);

        QList<KnowledgeNode> nodes;
        QList<Subject> subjectsList;
        int count = 0;
        QVERIFY(subjects.list(&count, &subjectsList).isOk());
        qint64 subjectId = 0;
        for (const Subject &s : subjectsList)
            if (s.name == QStringLiteral("C++"))
                subjectId = s.id;
        QVERIFY(subjectId > 0);
        nodes.clear();
        QVERIFY(knowledge.list(subjectId, &nodes).isOk());

        const QStringList junkTitles = {
            QStringLiteral("Navigation Menu"), QStringLiteral("Repository navigation"),
            QStringLiteral("About"), QStringLiteral("Latest commit"),
            QStringLiteral("Folders and files"), QStringLiteral("Features"),
            QStringLiteral("Documentation"), QStringLiteral("Contributors")};
        int readable = 0;
        int withExample = 0;
        int deepLessons = 0;
        int structuredLessons = 0;
        qint64 thinNodeId = 0;
        for (const KnowledgeNode &n : nodes)
        {
            QVERIFY2(!junkTitles.contains(n.name),
                     qPrintable(QStringLiteral("碎片标题不应成为知识点：%1").arg(n.name)));
            if (!n.content.trimmed().isEmpty())
            {
                ++readable;
                QVERIFY2(!n.description.startsWith(QStringLiteral("知识发现候选")),
                         qPrintable(QStringLiteral("有正文的知识点不应保留占位简介：%1").arg(n.name)));
                if (n.content.contains(QStringLiteral("示例")))
                    ++withExample;
                if (n.content.size() >= 150)
                    ++deepLessons;
                if (n.content.contains(QStringLiteral("常见误区"))
                    || n.content.contains(QStringLiteral("自测")))
                    ++structuredLessons;
                qInfo().noquote() << "LIVE NODE:" << n.name << "|" << n.description.left(60)
                                  << "| contentLen=" << n.content.size();
            }
            else if (thinNodeId == 0 && n.id > 0)
            {
                thinNodeId = n.id;
            }
        }
        qInfo().noquote() << "LIVE SUMMARY: total=" << nodes.size() << "readable=" << readable
                          << "withExample=" << withExample << "deep=" << deepLessons
                          << "structured=" << structuredLessons;
        // 发现流程受搜索/抓取网络速度影响，带正文节点数量会有波动；
        // 这里只要求端到端至少产出 1 条微课，内容深度由 liveZhipuLessonQuality 直接校验。
        QVERIFY2(readable >= 1,
                 qPrintable(QStringLiteral("真实大模型应产出至少 1 条带正文的知识点，实际 %1")
                                .arg(readable)));
        QVERIFY2(deepLessons >= 1,
                 qPrintable(QStringLiteral("带正文知识点应是 150 字以上的微课，实际 %1")
                                .arg(deepLessons)));
        QVERIFY2(structuredLessons >= 1,
                 qPrintable(QStringLiteral("带正文知识点应包含常见误区或自测，实际 %1")
                                .arg(structuredLessons)));

        // 按需微课生成：对没有正文的知识点（或新建的空壳知识点）生成 300+ 字微课，
        // 验证「打开任务即可学习」，不必再让用户自己打开网页。
        qint64 lessonTargetId = thinNodeId;
        if (lessonTargetId == 0)
        {
            QVERIFY(knowledge
                        .create(subjectId, QStringLiteral("RAII"),
                                QStringLiteral("知识发现候选（任务主题：C++）"), QString(),
                                &lessonTargetId)
                        .isOk());
        }
        LearningContentService contentService(db);
        LearningContent lesson;
        bool generated = false;
        const AppError lessonErr =
            contentService.generateLesson(lessonTargetId, enhancer, &lesson, &generated);
        QVERIFY2(lessonErr.isOk(), qPrintable(lessonErr.message()));
        QVERIFY2(generated, "空壳知识点应按需生成微课并写回");
        qInfo().noquote() << "LIVE LESSON:" << lesson.title << "| contentLen="
                          << lesson.content.size();
        QVERIFY2(lesson.content.size() >= 200,
                 qPrintable(QStringLiteral("按需生成的微课正文应不少于 200 字，实际 %1")
                                .arg(lesson.content.size())));
        QVERIFY2(lesson.content.contains(QStringLiteral("示例")),
                 "微课正文应包含示例");
        QVERIFY2(lesson.content.contains(QStringLiteral("常见误区"))
                     || lesson.content.contains(QStringLiteral("自测")),
                 "微课正文应包含常见误区或自测");
        KnowledgeRepository repo(db);
        KnowledgeNode storedLesson;
        QVERIFY(repo.findNode(lessonTargetId, &storedLesson).isOk());
        QCOMPARE(storedLesson.contentOrigin, QStringLiteral("model_generated"));
        QVERIFY(storedLesson.content.size() >= 200);
        db.close();
    }
    AppPaths::setOverrideRoot(m_dir.path());
}

void TestQuickDiscovery::liveZhipuLessonQuality()
{
    // 真实大模型内容质量验收：直接用固定中文资料调用「资料校对」与「按需微课生成」，
    // 不依赖搜索/抓取网络波动，稳定检查输出是否为可学习的微课而非一句简介。
    if (qEnvironmentVariableIsEmpty("KF_LIVE_LLM_TEST")
        || qEnvironmentVariableIsEmpty("KF_LLM_API_KEY"))
    {
        QTest::qSkip("未设置 KF_LIVE_LLM_TEST / KF_LLM_API_KEY，跳过真实大模型联网测试",
                     __FILE__, __LINE__);
        return;
    }
    kf::infra::applyEnvironmentProxy();

    LlmConfig config;
    config.enabled = true;
    config.baseUrl = qEnvironmentVariable(
        "KF_LLM_BASE_URL", QStringLiteral("https://open.bigmodel.cn/api/paas/v4"));
    config.model = qEnvironmentVariable("KF_LLM_MODEL", QStringLiteral("glm-4-flash-250414"));
    config.fallbackModel =
        qEnvironmentVariable("KF_LLM_FALLBACK_MODEL", QStringLiteral("glm-4.7-flash"));
    config.timeoutMs = 90000;
    config.maxRetries = 2;
    auto enhancer = std::make_shared<OpenAiCompatibleEnhancer>(
        config, qEnvironmentVariable("KF_LLM_API_KEY"));
    QVERIFY2(enhancer->available(), "真实 LLM 增强器应可用");

    const QString pageText = QStringLiteral(
        "导航 首页 登录 注册\n"
        "C++ 智能指针用于自动管理动态内存。std::unique_ptr 独占所有权，离开作用域时自动释放；"
        "std::shared_ptr 通过引用计数共享所有权，最后一个 shared_ptr 销毁时释放对象。\n"
        "例如：std::unique_ptr<int> p = std::make_unique<int>(42);\n"
        "RAII（资源获取即初始化）把资源的生命周期绑定到对象生命周期上：构造函数获取资源，"
        "析构函数释放资源。即使发生异常，栈展开时析构函数也会被调用，从而避免资源泄漏。\n"
        "页脚 关于我们 联系我们\n");

    QList<ResourceKnowledgePoint> points;
    const AppError perr = enhancer->proofreadResource(
        QStringLiteral("C++"), QStringLiteral("C++ 智能指针与 RAII"), pageText, &points);
    QVERIFY2(perr.isOk(), qPrintable(perr.message()));
    QVERIFY2(points.size() >= 2,
             qPrintable(QStringLiteral("一页资料应整理出至少 2 条知识点，实际 %1")
                            .arg(points.size())));
    for (const ResourceKnowledgePoint &pt : points)
    {
        qInfo().noquote() << "LIVE POINT:" << pt.title << "| contentLen=" << pt.content.size()
                          << "| exampleLen=" << pt.example.size()
                          << "| pitfallsLen=" << pt.pitfalls.size()
                          << "| selfCheckLen=" << pt.selfCheck.size();
        QVERIFY2(pt.content.size() >= 100,
                 qPrintable(QStringLiteral("知识点「%1」正文应为可学习的讲解（>=100 字），实际 %2")
                                .arg(pt.title)
                                .arg(pt.content.size())));
        QVERIFY2(!pt.example.trimmed().isEmpty(),
                 qPrintable(QStringLiteral("知识点「%1」应带示例").arg(pt.title)));
        QVERIFY2(!pt.pitfalls.trimmed().isEmpty(),
                 qPrintable(QStringLiteral("知识点「%1」应带常见误区").arg(pt.title)));
        QVERIFY2(!pt.selfCheck.trimmed().isEmpty(),
                 qPrintable(QStringLiteral("知识点「%1」应带自测题").arg(pt.title)));
        const QString formatted = formatLessonContent(pt);
        QVERIFY(formatted.contains(QStringLiteral("示例")));
        QVERIFY(formatted.contains(QStringLiteral("常见误区")));
        QVERIFY(formatted.contains(QStringLiteral("自测")));
    }

    ResourceKnowledgePoint lesson;
    const AppError lerr = enhancer->generateLesson(
        QStringLiteral("C++"), QStringLiteral("RAII"),
        QStringLiteral("RAII 把资源生命周期绑定到对象生命周期上。"), &lesson);
    QVERIFY2(lerr.isOk(), qPrintable(lerr.message()));
    qInfo().noquote() << "LIVE ON-DEMAND LESSON: contentLen=" << lesson.content.size()
                      << "| exampleLen=" << lesson.example.size()
                      << "| pitfallsLen=" << lesson.pitfalls.size()
                      << "| selfCheckLen=" << lesson.selfCheck.size();
    QVERIFY2(lesson.content.size() >= 150,
             qPrintable(QStringLiteral("按需生成的微课正文应 >=150 字，实际 %1")
                            .arg(lesson.content.size())));
    QVERIFY2(lesson.example.size() >= 30, "微课应带完整示例");
    QVERIFY2(lesson.pitfalls.size() >= 20, "微课应带常见误区");
    QVERIFY2(lesson.selfCheck.size() >= 20, "微课应带自测题与参考答案");
    QVERIFY(formatLessonContent(lesson).contains(QStringLiteral("自测")));
}

QTEST_MAIN(TestQuickDiscovery)
#include "test_quick_discovery.moc"
