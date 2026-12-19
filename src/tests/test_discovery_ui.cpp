#include <QtTest/QtTest>

#include "TestUiUtils.h"

#include <QComboBox>
#include <QCoreApplication>
#include <QHash>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QThread>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QTreeWidgetItemIterator>

#include <atomic>
#include <memory>

#include "Application/AcquisitionService.h"
#include "Application/DiscoveryRuntime.h"
#include "Application/KnowledgeCandidateExtractor.h"
#include "Application/KnowledgeDiscoveryEngine.h"
#include "Application/KnowledgeService.h"
#include "Application/ProviderRegistry.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Domain/Discovery.h"
#include "Domain/Knowledge.h"
#include "Domain/Relation.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/DiscoveryRepository.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/RelationRepository.h"
#include "Presentation/MainWindow.h"
#include "Presentation/pages/AcquisitionPage.h"
#include "Presentation/pages/KnowledgePage.h"
#include "TestSupport.h"

using namespace kf;
using namespace kf::domain;
using namespace kf::infra;
using namespace kf::application;
using namespace kf::presentation;

namespace
{

QString pageUrl(const QString &slug)
{
    return QStringLiteral("https://docs.test/") + slug;
}

// macOS 使用 QPA 鼠标事件路由：位于 QScrollArea 可视区域外的控件收不到点击，
// 点击前先把目标滚动到视口内（各平台一致行为）。
void clickInScrollArea(QWidget *scrollOwner, QWidget *target)
{
    QVERIFY(target != nullptr);
    if (auto *scroll = scrollOwner->findChild<QScrollArea *>(QStringLiteral("acquisitionScroll")))
    {
        scroll->ensureWidgetVisible(target, 24, 24);
        QCoreApplication::processEvents();
        QTest::qWait(10);
    }
    QTest::mouseClick(target, Qt::LeftButton);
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
    if (norm == KnowledgeCandidateExtractor::normalizeKeyword(QStringLiteral("shared_ptr")))
        return QStringLiteral("shared");
    if (norm == QStringLiteral("引用计数"))
        return QStringLiteral("refcount");
    return QString();
}

QHash<QString, QString> fixturePages()
{
    QHash<QString, QString> pages;
    pages.insert(QStringLiteral("cpp"),
                 QStringLiteral("<html><body><h1>C++</h1><h2>历史</h2><h2>概述</h2>"
                                "<h2>内存管理</h2><h2>参见</h2></body></html>"));
    pages.insert(QStringLiteral("memory"),
                 QStringLiteral("<html><body><h1>内存管理</h1><h2>智能指针</h2>"
                                "<h2>参考文献</h2></body></html>"));
    pages.insert(QStringLiteral("smart"),
                 QStringLiteral("<html><body><h1>智能指针</h1><h2>shared_ptr</h2>"
                                "</body></html>"));
    pages.insert(QStringLiteral("shared"),
                 QStringLiteral("<html><body><h1>shared_ptr</h1><h2>引用计数</h2>"
                                "</body></html>"));
    pages.insert(QStringLiteral("refcount"),
                 QStringLiteral("<html><body><h1>引用计数</h1><p>引用计数是一种内存管理技术。</p>"
                                "</body></html>"));
    return pages;
}

DiscoverySourceCallbacks makeCallbacks(int searchDelayMs, int fetchDelayMs,
                                       std::atomic_int *searches = nullptr)
{
    const QHash<QString, QString> pages = fixturePages();
    DiscoverySourceCallbacks cb;
    cb.search = [pages, searchDelayMs, searches](const QString &keyword, const QString &language,
                                                 int maxResults, const QStringList &providers,
                                                 domain::CancellationToken token,
                                                 QList<domain::SearchResultItem> *out) {
        Q_UNUSED(language);
        Q_UNUSED(providers);
        Q_UNUSED(token);
        Q_UNUSED(maxResults);
        if (searches)
            searches->fetch_add(1);
        if (searchDelayMs > 0)
            QThread::msleep(static_cast<unsigned long>(searchDelayMs));
        if (!out)
            return AppError(ErrorCode::InvalidArgument, QStringLiteral("null search output"));
        out->clear();
        const QString slug = slugFor(keyword);
        if (slug.isEmpty() || !pages.contains(slug))
            return AppError::ok();
        SearchResultItem item;
        item.providerId = QStringLiteral("fixture");
        item.sourceName = QStringLiteral("Fixture Docs");
        item.sourceType = QStringLiteral("official_docs");
        item.title = keyword;
        item.url = QUrl(pageUrl(slug));
        item.snippet = QStringLiteral("fixture page for %1").arg(keyword);
        item.credibility = 0.9;
        out->append(item);
        return AppError::ok();
    };
    cb.fetch = [pages, fetchDelayMs](const QString &url, domain::CancellationToken token,
                                     QString *content, QString *title,
                                     QString *effectiveUrl) {
        Q_UNUSED(token);
        if (fetchDelayMs > 0)
            QThread::msleep(static_cast<unsigned long>(fetchDelayMs));
        if (!content)
            return AppError(ErrorCode::InvalidArgument, QStringLiteral("null fetch content"));
        const QString prefix = QStringLiteral("https://docs.test/");
        const QString key = url.startsWith(prefix) ? url.mid(prefix.size()) : QString();
        if (key.isEmpty() || !pages.contains(key))
            return AppError(ErrorCode::NotFound,
                            QStringLiteral("fixture url not found: %1").arg(url));
        *content = pages.value(key);
        if (title)
            *title = key;
        if (effectiveUrl)
            *effectiveUrl = url;
        return AppError::ok();
    };
    return cb;
}

qint64 findKnowledgeId(Database &db, qint64 subjectId, const QString &name)
{
    KnowledgeRepository repo(db);
    QList<KnowledgeNode> nodes;
    if (!repo.listNodes(subjectId, &nodes).isOk())
        return 0;
    for (const KnowledgeNode &node : nodes)
    {
        if (node.name == name)
            return node.id;
    }
    return 0;
}

} // namespace

class TestDiscoveryUi : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();

    void discoveryUiSectionsAndControlsExist();
    void analyzeTopicShowsDomainAndKeywordPlanWithMetadata();
    void startDiscoveryShowsProgressAndCompletesWithCandidates();
    void pauseResumeAndCancelFromButtons();
    void treePreviewShowsDetailEvidenceAndRelations();
    void manualInterventionsReexpandMergeReparent();
    void coverageAssessmentShowsEstimateAndGaps();
    void discoveryUnavailableWhenDatabaseMissing();

private:
    qint64 newSubject(const QString &name);

    QTemporaryDir m_dir;
    std::unique_ptr<Database> m_db;
    std::unique_ptr<SubjectService> m_subjects;
    std::unique_ptr<KnowledgeService> m_knowledge;
    int m_seq = 0;
};

void TestDiscoveryUi::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<Database>(QStringLiteral("kf-discovery-ui-test"));
    QVERIFY2(m_db->open(m_dir.path() + QStringLiteral("/discovery-ui-test.db")).isOk(),
             "test database must open");
    m_subjects = std::make_unique<SubjectService>(*m_db);
    m_knowledge = std::make_unique<KnowledgeService>(*m_db);
}

void TestDiscoveryUi::cleanupTestCase()
{
    m_knowledge.reset();
    m_subjects.reset();
    if (m_db)
        m_db->close();
    m_db.reset();
}

qint64 TestDiscoveryUi::newSubject(const QString &name)
{
    qint64 id = 0;
    const AppError err = m_subjects->create(QStringLiteral("%1 %2").arg(name).arg(++m_seq),
                                            QString(), QString(), &id);
    return err.isOk() ? id : 0;
}

void TestDiscoveryUi::discoveryUiSectionsAndControlsExist()
{
    const qint64 subjectId = newSubject(QStringLiteral("发现界面主题"));
    QVERIFY(subjectId > 0);
    auto registry = std::make_unique<ProviderRegistry>();
    DefaultProviderOptions options;
    registerDefaultProviders(registry.get(), options);
    auto acquisition = std::make_unique<AcquisitionService>(*m_db, *registry,
                                                           QStringLiteral("wikipedia"));

    // 先准备离线 fixture 回调。
    AppServices svc;
    svc.subjects = m_subjects.get();
    svc.knowledge = m_knowledge.get();
    svc.acquisition = acquisition.get();
    svc.database = m_db.get();
    svc.discoveryCallbacks = makeCallbacks(0, 0);
    MainWindow win(svc);
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(MainWindow::PageAcquisition);

    auto *page = win.findChild<presentation::AcquisitionPage *>();
    QVERIFY(page != nullptr);
    QVERIFY(win.findChild<QScrollArea *>(QStringLiteral("acquisitionScroll")) != nullptr);
    QVERIFY(win.findChild<QWidget *>(QStringLiteral("discSection")) != nullptr);
    QVERIFY(win.findChild<QLabel *>(QStringLiteral("discUnavailable")) == nullptr);
    QVERIFY(win.findChild<QLineEdit *>(QStringLiteral("discTopicEdit")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("discAnalyzeButton")) != nullptr);
    QVERIFY(win.findChild<QLabel *>(QStringLiteral("discDomainLabel")) != nullptr);
    auto *depthSpin = win.findChild<QSpinBox *>(QStringLiteral("discDepthSpin"));
    auto *nodesSpin = win.findChild<QSpinBox *>(QStringLiteral("discMaxNodesSpin"));
    auto *pagesSpin = win.findChild<QSpinBox *>(QStringLiteral("discMaxPagesSpin"));
    QVERIFY(depthSpin && nodesSpin && pagesSpin);
    QCOMPARE(depthSpin->value(), 4);
    QCOMPARE(nodesSpin->value(), 40);
    QCOMPARE(pagesSpin->value(), 30);
    auto *sourceList = win.findChild<QListWidget *>(QStringLiteral("discSourceList"));
    QVERIFY(sourceList != nullptr);
    QVERIFY(sourceList->count() >= 1);
    QVERIFY(sourceList->item(0)->flags().testFlag(Qt::ItemIsUserCheckable));
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("discStartButton")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("discPauseButton")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("discResumeButton")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("discCancelButton")) != nullptr);
    QVERIFY(win.findChild<QLabel *>(QStringLiteral("discStatusLabel")) != nullptr);
    QVERIFY(win.findChild<QListWidget *>(QStringLiteral("discKeywordList")) != nullptr);
    QVERIFY(win.findChild<QLineEdit *>(QStringLiteral("discKeywordEdit")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("discAddKeywordButton")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("discRemoveKeywordButton")) != nullptr);
    QVERIFY(win.findChild<QLabel *>(QStringLiteral("discKeywordDetailLabel")) != nullptr);
    QVERIFY(win.findChild<QLabel *>(QStringLiteral("discProgressLabel")) != nullptr);
    QVERIFY(win.findChild<QLabel *>(QStringLiteral("discCountersLabel")) != nullptr);
    QVERIFY(win.findChild<QProgressBar *>(QStringLiteral("discProgressBar")) != nullptr);
    QVERIFY(win.findChild<QTreeWidget *>(QStringLiteral("discTreePreview")) != nullptr);
    QVERIFY(win.findChild<QLabel *>(QStringLiteral("discNodeDetailLabel")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("discReexpandButton")) != nullptr);
    QVERIFY(win.findChild<QComboBox *>(QStringLiteral("discMergeCombo")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("discMergeButton")) != nullptr);
    QVERIFY(win.findChild<QComboBox *>(QStringLiteral("discParentCombo")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("discReparentButton")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("discCoverageButton")) != nullptr);
    QVERIFY(win.findChild<QLabel *>(QStringLiteral("discCoverageLabel")) != nullptr);

    // E04/E08/E10 既有控件与 objectName 保留。
    QVERIFY(win.findChild<QLineEdit *>(QStringLiteral("acqKeywordEdit")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("acqSearchButton")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("acqSuggestButton")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("acqExpandButton")) != nullptr);
    QVERIFY(win.findChild<QListWidget *>(QStringLiteral("acqResultList")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("acqCollectButton")) != nullptr);
    QVERIFY(win.findChild<QLabel *>(QStringLiteral("acqStatus")) != nullptr);
}

void TestDiscoveryUi::analyzeTopicShowsDomainAndKeywordPlanWithMetadata()
{
    Q_UNUSED(newSubject(QStringLiteral("计划界面主题")));
    auto registry = std::make_unique<ProviderRegistry>();
    registerDefaultProviders(registry.get(), DefaultProviderOptions());
    auto acquisition = std::make_unique<AcquisitionService>(*m_db, *registry,
                                                           QStringLiteral("wikipedia"));
    AppServices svc;
    svc.subjects = m_subjects.get();
    svc.knowledge = m_knowledge.get();
    svc.acquisition = acquisition.get();
    svc.database = m_db.get();
    svc.discoveryCallbacks = makeCallbacks(0, 0);
    MainWindow win(svc);
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(MainWindow::PageAcquisition);
    auto *page = win.findChild<presentation::AcquisitionPage *>();
    auto *topic = win.findChild<QLineEdit *>(QStringLiteral("discTopicEdit"));
    auto *analyzeBtn = win.findChild<QPushButton *>(QStringLiteral("discAnalyzeButton"));
    auto *domainLabel = win.findChild<QLabel *>(QStringLiteral("discDomainLabel"));
    auto *keywordList = win.findChild<QListWidget *>(QStringLiteral("discKeywordList"));
    auto *detail = win.findChild<QLabel *>(QStringLiteral("discKeywordDetailLabel"));
    QVERIFY(page && topic && analyzeBtn && domainLabel && keywordList && detail);

    topic->setText(QStringLiteral("C++"));
    clickInScrollArea(page, analyzeBtn);
    QVERIFY2(domainLabel->text().contains(QStringLiteral("领域识别")), qPrintable(domainLabel->text()));
    QVERIFY(domainLabel->text().contains(QStringLiteral("置信度")));
    QVERIFY(page->discoveryKeywordCount() > 0);
    QCOMPARE(keywordList->count(), page->discoveryKeywordCount());
    QListWidgetItem *first = keywordList->item(0);
    QVERIFY(first != nullptr);
    QVERIFY(first->flags().testFlag(Qt::ItemIsUserCheckable));
    QVERIFY(first->flags().testFlag(Qt::ItemIsEditable));
    QVERIFY(first->data(Qt::UserRole + 2).toString().size() > 0); // 原因
    QVERIFY(first->data(Qt::UserRole + 1).toString().size() > 0); // 推荐查询
    QVERIFY(detail->text().contains(QStringLiteral("推荐查询")));
    QVERIFY(detail->text().contains(QStringLiteral("原因")));

    // 手动增删改与勾选。
    const int before = keywordList->count();
    QVERIFY(page->addDiscoveryKeyword(QStringLiteral("并发编程"), QStringLiteral("用户补充"),
                                      QStringLiteral("C++ 并发编程")));
    QCOMPARE(keywordList->count(), before + 1);
    QVERIFY(!page->addDiscoveryKeyword(QStringLiteral("并发编程"))); // 去重
    QCOMPARE(keywordList->count(), before + 1);
    const int addedIndex = keywordList->count() - 1;
    QVERIFY(page->editDiscoveryKeyword(addedIndex, QStringLiteral("并发与原子操作")));
    QCOMPARE(keywordList->item(addedIndex)->text(), QStringLiteral("并发与原子操作"));
    QVERIFY(page->setDiscoveryKeywordChecked(addedIndex, false));
    QCOMPARE(keywordList->item(addedIndex)->checkState(), Qt::Unchecked);
    QVERIFY(page->setDiscoveryKeywordChecked(addedIndex, true));
    QVERIFY(page->removeDiscoveryKeyword(addedIndex));
    QCOMPARE(keywordList->count(), before);
    // 点击按钮添加也可用。
    auto *kwEdit = win.findChild<QLineEdit *>(QStringLiteral("discKeywordEdit"));
    auto *addBtn = win.findChild<QPushButton *>(QStringLiteral("discAddKeywordButton"));
    QVERIFY(kwEdit && addBtn);
    kwEdit->setText(QStringLiteral("界面手动关键词XYZ"));
    clickInScrollArea(page, addBtn);
    QCOMPARE(keywordList->count(), before + 1);
}

void TestDiscoveryUi::startDiscoveryShowsProgressAndCompletesWithCandidates()
{
    const qint64 subjectId = newSubject(QStringLiteral("发现流程主题"));
    auto registry = std::make_unique<ProviderRegistry>();
    registerDefaultProviders(registry.get(), DefaultProviderOptions());
    auto acquisition = std::make_unique<AcquisitionService>(*m_db, *registry,
                                                           QStringLiteral("wikipedia"));
    AppServices svc;
    svc.subjects = m_subjects.get();
    svc.knowledge = m_knowledge.get();
    svc.acquisition = acquisition.get();
    svc.database = m_db.get();
    svc.discoveryCallbacks = makeCallbacks(25, 25);
    MainWindow win(svc);
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(MainWindow::PageAcquisition);
    auto *page = win.findChild<presentation::AcquisitionPage *>();
    auto *combo = win.findChild<QComboBox *>(QStringLiteral("acqSubjectCombo"));
    auto *topic = win.findChild<QLineEdit *>(QStringLiteral("discTopicEdit"));
    auto *startBtn = win.findChild<QPushButton *>(QStringLiteral("discStartButton"));
    auto *progressLabel = win.findChild<QLabel *>(QStringLiteral("discProgressLabel"));
    auto *countersLabel = win.findChild<QLabel *>(QStringLiteral("discCountersLabel"));
    auto *progressBar = win.findChild<QProgressBar *>(QStringLiteral("discProgressBar"));
    QVERIFY(page && combo && topic && startBtn && progressLabel && countersLabel && progressBar);
    combo->setCurrentIndex(combo->findData(subjectId));
    topic->setText(QStringLiteral("C++"));
    clickInScrollArea(page, startBtn);
    QVERIFY2(page->discoveryRunning(), qPrintable(page->discoveryStatusText()));
    QVERIFY(page->currentDiscoveryTaskId() > 0);

    // 运行中：进度标签/计数/进度条至少被主线程轮询刷新一次。
    QTRY_VERIFY_WITH_TIMEOUT(progressLabel->text().contains(QStringLiteral("当前阶段："))
                                 && !progressLabel->text().contains(QStringLiteral("准备中")),
                             8000);
    QTRY_VERIFY_WITH_TIMEOUT(countersLabel->text().contains(QStringLiteral("已发现")), 8000);

    QTRY_VERIFY_WITH_TIMEOUT(page->discoveryStatusText().contains(QStringLiteral("发现任务结束")), 15000);
    const QString status = page->discoveryStatusText();
    QVERIFY2(status.contains(QStringLiteral("发现任务结束")), qPrintable(status));
    QVERIFY(status.contains(QStringLiteral("completed")));
    QVERIFY(progressBar->value() >= 0);
    QTRY_VERIFY_WITH_TIMEOUT(page->discoveryTreeItemCount() == 5, 8000);

    // 最终候选进入知识体系页为「候选」，不自动确认。
    KnowledgeRepository knowledge(*m_db);
    QList<KnowledgeNode> nodes;
    QVERIFY(knowledge.listNodes(subjectId, &nodes).isOk());
    QCOMPARE(nodes.size(), 5);
    for (const KnowledgeNode &node : nodes)
    {
        QCOMPARE(node.reviewStatus, KnowledgeReviewStatus::Candidate);
        QCOMPARE(node.sourceType, QStringLiteral("auto"));
    }
    win.navigateTo(MainWindow::PageKnowledge);
    auto *tree = win.findChild<QTreeWidget *>(QStringLiteral("knowledgeTree"));
    QVERIFY(tree != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItemCount() > 0, 2000);
    bool sawCandidate = false;
    QTreeWidgetItemIterator it(tree);
    while (*it)
    {
        if ((*it)->text(1) == QStringLiteral("候选"))
            sawCandidate = true;
        ++it;
    }
    QVERIFY(sawCandidate);
}

void TestDiscoveryUi::pauseResumeAndCancelFromButtons()
{
    const qint64 subjectId = newSubject(QStringLiteral("暂停取消主题"));
    auto registry = std::make_unique<ProviderRegistry>();
    registerDefaultProviders(registry.get(), DefaultProviderOptions());
    auto acquisition = std::make_unique<AcquisitionService>(*m_db, *registry,
                                                           QStringLiteral("wikipedia"));
    std::atomic_int searches{0};
    AppServices svc;
    svc.subjects = m_subjects.get();
    svc.knowledge = m_knowledge.get();
    svc.acquisition = acquisition.get();
    svc.database = m_db.get();
    svc.discoveryCallbacks = makeCallbacks(35, 35, &searches);
    MainWindow win(svc);
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(MainWindow::PageAcquisition);
    auto *page = win.findChild<presentation::AcquisitionPage *>();
    auto *combo = win.findChild<QComboBox *>(QStringLiteral("acqSubjectCombo"));
    auto *topic = win.findChild<QLineEdit *>(QStringLiteral("discTopicEdit"));
    auto *startBtn = win.findChild<QPushButton *>(QStringLiteral("discStartButton"));
    auto *pauseBtn = win.findChild<QPushButton *>(QStringLiteral("discPauseButton"));
    auto *resumeBtn = win.findChild<QPushButton *>(QStringLiteral("discResumeButton"));
    auto *cancelBtn = win.findChild<QPushButton *>(QStringLiteral("discCancelButton"));
    QVERIFY(page && combo && topic && startBtn && pauseBtn && resumeBtn && cancelBtn);
    combo->setCurrentIndex(combo->findData(subjectId));
    topic->setText(QStringLiteral("C++"));
    clickInScrollArea(page, startBtn);
    QVERIFY(page->discoveryRunning());
    QTRY_VERIFY_WITH_TIMEOUT(pauseBtn->isEnabled(), 3000);
    clickInScrollArea(page, pauseBtn);
    QTRY_VERIFY_WITH_TIMEOUT(page->discoveryPaused(), 5000);
    QTest::qWait(120);
    const int frozen = searches.load();
    QTest::qWait(150);
    QCOMPARE(searches.load(), frozen);
    QVERIFY(page->discoveryRunning());
    QTRY_VERIFY_WITH_TIMEOUT(resumeBtn->isEnabled(), 3000);
    clickInScrollArea(page, resumeBtn);
    QTRY_VERIFY_WITH_TIMEOUT(!page->discoveryPaused(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(page->discoveryStatusText().contains(QStringLiteral("发现任务结束")), 15000);
    QVERIFY2(page->discoveryStatusText().contains(QStringLiteral("completed")),
             qPrintable(page->discoveryStatusText()));
    QCOMPARE(searches.load(), 5);

    // 再启动一个新任务并取消：保留结果与 pending 节点，状态 cancelled。
    QTRY_VERIFY_WITH_TIMEOUT(startBtn->isEnabled(), 3000);
    clickInScrollArea(page, startBtn);
    QVERIFY(page->discoveryRunning());
    QTest::qWait(60);
    QTRY_VERIFY_WITH_TIMEOUT(cancelBtn->isEnabled(), 3000);
    clickInScrollArea(page, cancelBtn);
    QTRY_VERIFY_WITH_TIMEOUT(page->discoveryStatusText().contains(QStringLiteral("发现任务结束")), 10000);
    const QString status = page->discoveryStatusText();
    QVERIFY2(status.contains(QStringLiteral("cancelled")) || status.contains(QStringLiteral("取消")),
             qPrintable(status));
    DiscoveryRepository repo(*m_db);
    QList<DiscoveryTaskRecord> tasks;
    QVERIFY(repo.listTasks(subjectId, 20, &tasks).isOk());
    QVERIFY(!tasks.isEmpty());
    bool sawCancelled = false;
    for (const DiscoveryTaskRecord &task : tasks)
    {
        if (task.status == DiscoveryTaskStatus::Cancelled)
            sawCancelled = true;
    }
    QVERIFY(sawCancelled);
}

void TestDiscoveryUi::treePreviewShowsDetailEvidenceAndRelations()
{
    const qint64 subjectId = newSubject(QStringLiteral("树预览主题"));
    // 用同步引擎生成 5 个候选与证据（离线 fixture）。
    DiscoveryRepository repo(*m_db);
    DiscoveryTaskRecord task;
    task.subjectId = subjectId;
    task.rootTopic = QStringLiteral("C++");
    task.language = QStringLiteral("zh");
    task.configJson = QStringLiteral(
        "{\"maxDepth\":4,\"maxNodes\":50,\"maxPages\":20,\"maxTotalQueries\":50,"
        "\"maxResultsPerQuery\":5,\"staleRoundsToStop\":5}");
    qint64 taskId = 0;
    QVERIFY(repo.createTask(task, &taskId).isOk());
    KnowledgeDiscoveryEngine engine(*m_db, makeCallbacks(0, 0));
    DiscoveryRunSummary summary;
    QVERIFY2(engine.run(taskId, std::make_shared<DiscoveryControl>(), nullptr, &summary).isOk(),
             "engine run");
    const qint64 memoryId = findKnowledgeId(*m_db, subjectId, QStringLiteral("内存管理"));
    const qint64 smartId = findKnowledgeId(*m_db, subjectId, QStringLiteral("智能指针"));
    QVERIFY(memoryId > 0 && smartId > 0);
    // 写入一条前置关系，验证详情中的「前置/关系」。
    KnowledgeRelation relation;
    relation.subjectId = subjectId;
    relation.sourceId = memoryId;
    relation.targetId = smartId;
    relation.type = RelationType::Prerequisite;
    relation.confidence = 0.8;
    relation.reason = QStringLiteral("内存管理是智能指针的前置知识");
    relation.algorithm = QStringLiteral("test");
    relation.algorithmVersion = QStringLiteral("v1");
    relation.sourceType = QStringLiteral("auto");
    relation.reviewStatus = RelationReviewStatus::Pending;
    RelationRepository relations(*m_db);
    RelationRepository::UpsertStat upsert;
    QVERIFY(relations.upsert(subjectId, {relation}, &upsert).isOk());

    auto registry = std::make_unique<ProviderRegistry>();
    registerDefaultProviders(registry.get(), DefaultProviderOptions());
    auto acquisition = std::make_unique<AcquisitionService>(*m_db, *registry,
                                                           QStringLiteral("wikipedia"));
    AppServices svc;
    svc.subjects = m_subjects.get();
    svc.knowledge = m_knowledge.get();
    svc.acquisition = acquisition.get();
    svc.database = m_db.get();
    svc.discoveryCallbacks = makeCallbacks(0, 0);
    MainWindow win(svc);
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(MainWindow::PageAcquisition);
    auto *page = win.findChild<presentation::AcquisitionPage *>();
    QVERIFY(page != nullptr);
    // 让页面刷新预览：用历史任务/当前主题的树预览通过重新选择主题触发（showEvent）。
    win.navigateTo(MainWindow::PageHome);
    win.navigateTo(MainWindow::PageAcquisition);
    // 若未自动填充树（m_currentSubjectId 为 0），通过一次分析/开始触发；这里直接调用公共入口前
    // 先确保页面选择对应主题并刷新：使用 startDiscovery? 为避免二次运行，改用公共 API 前需要树。
    // 页面在 startDiscovery 时设置当前主题；此处显式通过选择节点前调用 refresh 的替代：
    // 通过点击「估计覆盖度」后树预览可能仍空；因此触发一次极简开始并等待结束。
    auto *combo = win.findChild<QComboBox *>(QStringLiteral("acqSubjectCombo"));
    auto *topic = win.findChild<QLineEdit *>(QStringLiteral("discTopicEdit"));
    auto *startBtn = win.findChild<QPushButton *>(QStringLiteral("discStartButton"));
    QVERIFY(combo && topic && startBtn);
    combo->setCurrentIndex(combo->findData(subjectId));
    topic->setText(QStringLiteral("C++"));
    // 已有主题内容：引擎会基于现有知识点再次运行（幂等/受保护），随后刷新树预览。
    clickInScrollArea(page, startBtn);
    QTRY_VERIFY_WITH_TIMEOUT(page->discoveryStatusText().contains(QStringLiteral("发现任务结束")), 15000);
    QTRY_VERIFY_WITH_TIMEOUT(page->discoveryTreeItemCount() >= 5, 8000);

    QVERIFY(page->selectDiscoveryTreeNode(QStringLiteral("智能指针")));
    const QString detail = page->discoveryNodeDetailText();
    QVERIFY2(detail.contains(QStringLiteral("节点详情：智能指针")), qPrintable(detail));
    QVERIFY2(detail.contains(QStringLiteral("父级：内存管理")), qPrintable(detail));
    QVERIFY2(detail.contains(QStringLiteral("https://docs.test/memory")), qPrintable(detail));
    QVERIFY2(detail.contains(QStringLiteral("内存管理")), qPrintable(detail));
    QVERIFY2(detail.contains(QStringLiteral("前置")), qPrintable(detail));
    QVERIFY(detail.contains(QStringLiteral("来源与证据")));
    QVERIFY(detail.contains(QStringLiteral("前置/关系")));
}

void TestDiscoveryUi::manualInterventionsReexpandMergeReparent()
{
    const qint64 subjectId = newSubject(QStringLiteral("手动干预主题"));
    auto registry = std::make_unique<ProviderRegistry>();
    registerDefaultProviders(registry.get(), DefaultProviderOptions());
    auto acquisition = std::make_unique<AcquisitionService>(*m_db, *registry,
                                                           QStringLiteral("wikipedia"));
    AppServices svc;
    svc.subjects = m_subjects.get();
    svc.knowledge = m_knowledge.get();
    svc.acquisition = acquisition.get();
    svc.database = m_db.get();
    svc.discoveryCallbacks = makeCallbacks(0, 0);
    MainWindow win(svc);
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(MainWindow::PageAcquisition);
    auto *page = win.findChild<presentation::AcquisitionPage *>();
    auto *combo = win.findChild<QComboBox *>(QStringLiteral("acqSubjectCombo"));
    auto *topic = win.findChild<QLineEdit *>(QStringLiteral("discTopicEdit"));
    auto *startBtn = win.findChild<QPushButton *>(QStringLiteral("discStartButton"));
    QVERIFY(page && combo && topic && startBtn);
    combo->setCurrentIndex(combo->findData(subjectId));
    topic->setText(QStringLiteral("C++"));
    clickInScrollArea(page, startBtn);
    QTRY_VERIFY_WITH_TIMEOUT(page->discoveryStatusText().contains(QStringLiteral("发现任务结束")), 15000);
    QTRY_VERIFY_WITH_TIMEOUT(page->discoveryTreeItemCount() == 5, 8000);

    const qint64 cppId = findKnowledgeId(*m_db, subjectId, QStringLiteral("C++"));
    const qint64 memoryId = findKnowledgeId(*m_db, subjectId, QStringLiteral("内存管理"));
    const qint64 smartId = findKnowledgeId(*m_db, subjectId, QStringLiteral("智能指针"));
    const qint64 sharedId = findKnowledgeId(*m_db, subjectId, QStringLiteral("shared_ptr"));
    QVERIFY(cppId > 0 && memoryId > 0 && smartId > 0 && sharedId > 0);

    // 改层级：智能指针 原本在 内存管理 下，改挂到 C++ 根下。
    QVERIFY(page->selectDiscoveryTreeNode(QStringLiteral("智能指针")));
    QVERIFY2(page->reparentSelectedDiscoveryNode(cppId),
             qPrintable(page->discoveryStatusText()));
    KnowledgeRepository knowledge(*m_db);
    KnowledgeNode smart;
    QVERIFY(knowledge.findNode(smartId, &smart).isOk());
    QCOMPARE(smart.parentId, cppId);

    // 合并：shared_ptr 合并到 智能指针。
    QVERIFY(page->selectDiscoveryTreeNode(QStringLiteral("shared_ptr")));
    QVERIFY2(page->mergeSelectedDiscoveryNodeInto(smartId),
             qPrintable(page->discoveryStatusText()));
    KnowledgeNode shared;
    QVERIFY(knowledge.findNode(sharedId, &shared).isOk());
    QCOMPARE(shared.reviewStatus, KnowledgeReviewStatus::Merged);

    // 重新扩展：选择 内存管理 重新扩展，不破坏已有数据。
    QVERIFY(page->selectDiscoveryTreeNode(QStringLiteral("内存管理")));
    QVERIFY2(page->reexpandSelectedDiscoveryNode(), qPrintable(page->discoveryStatusText()));
    QVERIFY2(page->discoveryStatusText().contains(QStringLiteral("重新扩展")),
             qPrintable(page->discoveryStatusText()));
}

void TestDiscoveryUi::coverageAssessmentShowsEstimateAndGaps()
{
    const qint64 subjectId = newSubject(QStringLiteral("覆盖度界面主题"));
    auto registry = std::make_unique<ProviderRegistry>();
    registerDefaultProviders(registry.get(), DefaultProviderOptions());
    auto acquisition = std::make_unique<AcquisitionService>(*m_db, *registry,
                                                           QStringLiteral("wikipedia"));
    AppServices svc;
    svc.subjects = m_subjects.get();
    svc.knowledge = m_knowledge.get();
    svc.acquisition = acquisition.get();
    svc.database = m_db.get();
    svc.discoveryCallbacks = makeCallbacks(0, 0);
    MainWindow win(svc);
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(MainWindow::PageAcquisition);
    auto *page = win.findChild<presentation::AcquisitionPage *>();
    auto *combo = win.findChild<QComboBox *>(QStringLiteral("acqSubjectCombo"));
    auto *topic = win.findChild<QLineEdit *>(QStringLiteral("discTopicEdit"));
    auto *startBtn = win.findChild<QPushButton *>(QStringLiteral("discStartButton"));
    auto *coverageBtn = win.findChild<QPushButton *>(QStringLiteral("discCoverageButton"));
    auto *coverageLabel = win.findChild<QLabel *>(QStringLiteral("discCoverageLabel"));
    QVERIFY(page && combo && topic && startBtn && coverageBtn && coverageLabel);
    combo->setCurrentIndex(combo->findData(subjectId));
    topic->setText(QStringLiteral("C++"));
    clickInScrollArea(page, startBtn);
    QTRY_VERIFY_WITH_TIMEOUT(page->discoveryStatusText().contains(QStringLiteral("发现任务结束")), 15000);
    clickInScrollArea(page, coverageBtn);
    const QString text = coverageLabel->text();
    QVERIFY2(text.contains(QStringLiteral("估计覆盖度")), qPrintable(text));
    QVERIFY2(text.contains(QStringLiteral("/ 100")), qPrintable(text));
    QVERIFY2(text.contains(QStringLiteral("缺口")), qPrintable(text));
    QVERIFY2(!text.contains(QStringLiteral("完整覆盖")), qPrintable(text));
    QVERIFY2(!text.contains(QStringLiteral("全网")), qPrintable(text));
    QVERIFY(page->discoveryStatusText().contains(QStringLiteral("估计覆盖度评估")));
}

void TestDiscoveryUi::discoveryUnavailableWhenDatabaseMissing()
{
    const qint64 subjectId = newSubject(QStringLiteral("无数据库主题"));
    auto registry = std::make_unique<ProviderRegistry>();
    registerDefaultProviders(registry.get(), DefaultProviderOptions());
    auto acquisition = std::make_unique<AcquisitionService>(*m_db, *registry,
                                                           QStringLiteral("wikipedia"));
    AppServices svc;
    svc.subjects = m_subjects.get();
    svc.knowledge = m_knowledge.get();
    svc.acquisition = acquisition.get();
    // database 故意为空：知识发现区明确不可用，旧采集控件仍可用。
    MainWindow win(svc);
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(MainWindow::PageAcquisition);
    QVERIFY(win.findChild<QLabel *>(QStringLiteral("discUnavailable")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("discStartButton")) == nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("acqSearchButton")) != nullptr);
    auto *page = win.findChild<presentation::AcquisitionPage *>();
    QVERIFY(page != nullptr);
    QCOMPARE(page->currentDiscoveryTaskId(), qint64(0));
    QTest::qWait(10);
    Q_UNUSED(subjectId);
}

QTEST_MAIN(TestDiscoveryUi)
#include "test_discovery_ui.moc"
