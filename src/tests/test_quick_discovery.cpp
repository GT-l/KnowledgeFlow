#include <QtTest/QtTest>

#include <QHash>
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
#include "Application/ProviderRegistry.h"
#include "Application/StudyPlanService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Domain/Discovery.h"
#include "Domain/Knowledge.h"
#include "Infrastructure/Database.h"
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
 * 过程不允许要求选择来源、勾选关键词或逐条确认候选。
 */
class TestQuickDiscovery : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void oneClickBuildsCppKnowledgeSystem();
    void resultCardOffersPlanShortcut();
    void generateForSubjectCreatesVisiblePlan();
    void chipClickUsesTopicAndStartsGeneration();
    void liveZhipuDiscoveryProducesReadableKnowledge();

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
    QVERIFY(QTest::qWaitForWindowExposed(&page));

    auto *input = page.findChild<QLineEdit *>(QStringLiteral("topicInput"));
    auto *button = page.findChild<QPushButton *>(QStringLiteral("homeGenerateButton"));
    QVERIFY(input != nullptr);
    QVERIFY(button != nullptr);

    // 用户唯一操作：输入主题 + 点一次按钮。
    input->setText(QStringLiteral("C++"));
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
    QVERIFY2(confirmed >= 3, "generated knowledge points must be accepted automatically");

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
    QSignalSpy spy(&page, &HomePage::requestGeneratePlan);
    QTest::mouseClick(goPlan, Qt::LeftButton);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).toLongLong(), subjectId);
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
    QVERIFY(QTest::qWaitForWindowExposed(&page));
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
    QVERIFY(QTest::qWaitForWindowExposed(&page));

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
    QVERIFY(QTest::qWaitForWindowExposed(&page));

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
        QVERIFY(QTest::qWaitForWindowExposed(&page));
        QVERIFY2(page.generateKnowledgeSystem(QStringLiteral("C++")),
                 "应启动真实联网知识发现");
        auto *tree = page.findChild<QTreeWidget *>(QStringLiteral("quickResultTree"));
        QVERIFY(tree != nullptr);
        QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItemCount() > 0, 300000);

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
                qInfo().noquote() << "LIVE NODE:" << n.name << "|" << n.description.left(60)
                                  << "| contentLen=" << n.content.size();
            }
        }
        qInfo().noquote() << "LIVE SUMMARY: total=" << nodes.size() << "readable=" << readable
                          << "withExample=" << withExample;
        QVERIFY2(readable >= 3,
                 qPrintable(QStringLiteral("真实大模型应产出至少 3 条带正文的知识点，实际 %1")
                                .arg(readable)));
        db.close();
    }
    AppPaths::setOverrideRoot(m_dir.path());
}

QTEST_MAIN(TestQuickDiscovery)
#include "test_quick_discovery.moc"
