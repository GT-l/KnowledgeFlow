#include <QtTest/QtTest>

#include "TestUiUtils.h"

#include <QComboBox>
#include <QCoreApplication>
#include <QHash>
#include <QHostAddress>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QSqlQuery>
#include <QSpinBox>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QUrl>

#include <memory>

#include "Application/AcquisitionService.h"
#include "Application/KnowledgeService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Domain/Subject.h"
#include "Infrastructure/Database.h"
#include "Presentation/MainWindow.h"
#include "Presentation/pages/AcquisitionPage.h"
#include "Presentation/pages/KnowledgePage.h"

using namespace kf;

namespace
{

QByteArray reasonPhrase(int status)
{
    switch (status)
    {
    case 200: return "OK";
    case 500: return "Internal Server Error";
    default: return "Status";
    }
}

// macOS 使用 QPA 鼠标事件路由：位于 QScrollArea 可视区域外的控件收不到点击。
// E11-J 采集页内容放入 QScrollArea 后，点击前先把目标滚动到视口内（各平台一致行为）。
void clickControl(QWidget *target)
{
    QVERIFY(target != nullptr);
    for (QWidget *w = target; w != nullptr; w = w->parentWidget())
    {
        if (auto *scroll = qobject_cast<QScrollArea *>(w))
        {
            scroll->ensureWidgetVisible(target, 24, 24);
            QCoreApplication::processEvents();
            QTest::qWait(10);
            break;
        }
    }
    QTest::mouseClick(target, Qt::LeftButton);
}

class FixtureServer : public QTcpServer
{
public:
    struct Response
    {
        int status = 200;
        QByteArray body;
        QByteArray contentType = "text/html; charset=utf-8";
    };

    void setRoute(const QString &path, int status, const QByteArray &body,
                  const QByteArray &contentType = "text/html; charset=utf-8")
    {
        Response response;
        response.status = status;
        response.body = body;
        response.contentType = contentType;
        m_routes.insert(path, response);
    }

protected:
    void incomingConnection(qintptr handle) override
    {
        auto *socket = new QTcpSocket(this);
        socket->setSocketDescriptor(handle);
        connect(socket, &QTcpSocket::readyRead, socket, [this, socket]() {
            if (socket->property("kfHandled").toBool())
                return;
            if (!socket->canReadLine())
                return;
            const QByteArray requestLine = socket->readLine();
            while (socket->canReadLine())
                socket->readLine();
            socket->setProperty("kfHandled", true);

            const QList<QByteArray> parts = requestLine.trimmed().split(' ');
            QString path = QStringLiteral("/");
            QString action;
            if (parts.size() >= 2)
            {
                const QByteArray target = parts.at(1);
                const int qpos = target.indexOf('?');
                const QByteArray rawPath = qpos < 0 ? target : target.left(qpos);
                const QByteArray query = qpos < 0 ? QByteArray() : target.mid(qpos + 1);
                path = QUrl::fromPercentEncoding(rawPath);
                for (const QByteArray &pair : query.split('&'))
                {
                    const int epos = pair.indexOf('=');
                    const QByteArray key = epos < 0 ? pair : pair.left(epos);
                    if (key == "action")
                        action = QUrl::fromPercentEncoding(epos < 0 ? QByteArray() : pair.mid(epos + 1));
                }
            }
            // 优先按 path|action 精确匹配（E08：opensearch 与 query 走同一路径），回退到 path。
            const QString actionKey = path + QStringLiteral("|") + action;
            QString key = m_routes.contains(actionKey) ? actionKey : path;
            Response response = m_routes.value(key);
            if (!m_routes.contains(key))
            {
                response.status = 404;
                response.body = QByteArray("not found");
                response.contentType = "text/plain; charset=utf-8";
            }

            QByteArray out;
            out += "HTTP/1.1 " + QByteArray::number(response.status) + " " +
                   reasonPhrase(response.status) + "\r\n";
            out += "Content-Type: " + response.contentType + "\r\n";
            out += "Content-Length: " + QByteArray::number(response.body.size()) + "\r\n";
            out += "Connection: close\r\n\r\n";
            out += response.body;
            socket->write(out);
            socket->flush();
            socket->disconnectFromHost();
        });
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
    }

private:
    QHash<QString, Response> m_routes;
};

const char *kMutexHtml =
    "<html><head><title>互斥锁 - 测试百科</title></head><body>"
    "<h1>互斥锁</h1>"
    "<p>线程同步依赖互斥锁保护共享数据，避免数据竞争。</p>"
    "<p>互斥锁通过锁定机制保护共享数据，避免数据竞争。</p>"
    "</body></html>";

const char *kSemaphoreHtml =
    "<html><head><title>信号量 - 测试百科</title></head><body>"
    "<h1>信号量</h1>"
    "<p>信号量是另一种线程同步机制，信号量维护计数器并管理共享资源。</p>"
    "<p>二进制信号量类似互斥锁，计数信号量用于管理资源池。</p>"
    "</body></html>";

/// E10：维基 action=parse 的 fixture 响应与带章节标题的条目页。
const char *kExpandJson =
    "{\"parse\":{\"title\":\"互斥锁\",\"pageid\":1,"
    "\"sections\":["
    "{\"toclevel\":1,\"level\":\"2\",\"line\":\"概述\",\"number\":\"1\",\"index\":\"1\"},"
    "{\"toclevel\":2,\"level\":\"3\",\"line\":\"类型\",\"number\":\"1.1\",\"index\":\"2\"},"
    "{\"toclevel\":1,\"level\":\"2\",\"line\":\"实现\",\"number\":\"2\",\"index\":\"3\"}],"
    "\"links\":["
    "{\"*\":\"信号量\",\"ns\":0,\"exists\":\"\"},"
    "{\"*\":\"自旋锁\",\"ns\":0,\"exists\":\"\"},"
    "{\"*\":\"分类:同步\",\"ns\":14,\"exists\":\"\"}]}}";

const char *kMutexOutlineHtml =
    "<html><head><title>互斥锁 - 测试百科</title></head><body>"
    "<h1>互斥锁</h1>"
    "<p>互斥锁是线程同步机制，保护共享数据避免数据竞争。</p>"
    "<h2>概述</h2>"
    "<p>互斥锁让同一时刻只有一个线程进入临界区。</p>"
    "<h2>实现</h2>"
    "<p>互斥锁通常由操作系统内核或原子指令实现。</p>"
    "</body></html>";

int countTreeCandidates(QTreeWidgetItem *item)
{
    int count = 0;
    if (item->text(1) == QStringLiteral("候选"))
        ++count;
    for (int i = 0; i < item->childCount(); ++i)
        count += countTreeCandidates(item->child(i));
    return count;
}

} // namespace

/**
 * @brief E04 网络采集界面测试（L3）。
 *
 * 验收口径：
 *  1. 「网络采集」页接入 E04 AcquisitionService，导航 16 项且可切换；
 *  2. 服务不可用时明说「不可用」，不造按钮；
 *  3. 搜索 → 全选 → 抓取并提取候选，状态如实显示数量与「到知识体系页确认」；
 *     候选真实出现在知识体系页（状态「候选」，未自动确认）；
 *  4. 未选择结果时点抓取给出提示，不发请求；
 *  5. 搜索失败（空关键词 / HTTP 500）显示真实原因，不伪装空结果；
 *  6. 归档主题只读，搜索被拒并解释原因。
 */
class TestAcquisitionUi : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void acquisitionPageIsWiredAndNavigable();
    void acquisitionPageStatesUnavailable();
    void searchAndCollectBuildsCandidates();
    void collectWithoutSelectionAsksToSelect();
    void searchFailureShowsReason();
    void archivedSubjectSearchFailsHonestly();
    void directUrlCollectsAndExtracts();

    // ---- E06：用户报告的功能流程回归（采集后知识页空白 / 搜索不可达提示） ----
    void knowledgePageRefreshesOnNavigateWithoutManualRefresh();
    void collectFocusesKnowledgePageOnCollectedSubject();
    void recollectSkipsDuplicateButRefreshesCandidatesOnNavigate();
    void searchNetworkFailureShowsDirectUrlFallback();

    // ---- E08：关键词细化两步流程（细化 → 勾选确认 → 正式搜索） ----
    void suggestRefinesThenSearchWithCheckedWords();
    void directSearchStillWorksWithoutRefine();
    void suggestFailureShowsFallback();
    void suggestUncheckedShowsPrompt();

    // ---- E10：知识点展开（条目结构 → 候选知识点树） ----
    void expandShowsCheckableKnowledgePoints();
    void collectExpandedBuildsTreeAndFocusesKnowledgePage();
    void expandFailureShowsReasonAndFallback();

private:
    qint64 newSubject(const QString &name);
    std::unique_ptr<FixtureServer> standardServer() const;
    std::unique_ptr<application::AcquisitionService>
    newService(const FixtureServer &server) const;
    int countResources(qint64 subjectId, const QString &status) const;

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::SubjectService> m_subjects;
    std::unique_ptr<application::KnowledgeService> m_knowledge;
    int m_seq = 0;
};

void TestAcquisitionUi::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>(QStringLiteral("kf-acquisition-ui-test"));
    QVERIFY2(m_db->open(m_dir.path() + QStringLiteral("/acquisition-ui-test.db")).isOk(),
             "test database must open");
    m_subjects = std::make_unique<application::SubjectService>(*m_db);
    m_knowledge = std::make_unique<application::KnowledgeService>(*m_db);
}

qint64 TestAcquisitionUi::newSubject(const QString &name)
{
    qint64 id = 0;
    const domain::AppError err = m_subjects->create(name, QString(), QString(), &id);
    return err.isOk() ? id : 0;
}

std::unique_ptr<FixtureServer> TestAcquisitionUi::standardServer() const
{
    auto server = std::make_unique<FixtureServer>();
    if (!server->listen(QHostAddress::LocalHost, 0))
        return nullptr;
    const QByteArray json =
        "{\"query\":{\"search\":["
        "{\"title\":\"互斥锁\",\"snippet\":\"<span class=\\\"searchmatch\\\">互斥锁</span> 是同步机制\"},"
        "{\"title\":\"信号量\",\"snippet\":\"信号量 &amp; 互斥锁\"}]}}";
    server->setRoute(QStringLiteral("/w/api.php"), 200, json,
                     "application/json; charset=utf-8");
    server->setRoute(QStringLiteral("/wiki/互斥锁"), 200, QByteArray(kMutexHtml));
    server->setRoute(QStringLiteral("/wiki/信号量"), 200, QByteArray(kSemaphoreHtml));
    return server;
}

std::unique_ptr<application::AcquisitionService>
TestAcquisitionUi::newService(const FixtureServer &server) const
{
    domain::AcquisitionOptions options;
    options.retry.maxRetries = 0;
    options.retry.retryDelayMs = 0;
    options.retry.minIntervalMs = 0;
    options.http.timeoutMs = 3000;
    const QString endpoint =
        QStringLiteral("http://127.0.0.1:%1/w/api.php").arg(server.serverPort());
    const QString base = QStringLiteral("http://127.0.0.1:%1/wiki").arg(server.serverPort());
    return std::make_unique<application::AcquisitionService>(*m_db, endpoint, base, options);
}

int TestAcquisitionUi::countResources(qint64 subjectId, const QString &status) const
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral("SELECT COUNT(*) FROM resources WHERE subject_id=:s AND status=:st"));
    q.bindValue(QStringLiteral(":s"), subjectId);
    q.bindValue(QStringLiteral(":st"), status);
    if (!q.exec() || !q.next())
        return -1;
    return q.value(0).toInt();
}

void TestAcquisitionUi::acquisitionPageIsWiredAndNavigable()
{
    const qint64 subjectId = newSubject(QStringLiteral("采集界面主题 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);
    auto server = standardServer();
    QVERIFY(server != nullptr);
    auto acquisition = newService(*server);

    presentation::AppServices svc;
    svc.subjects = m_subjects.get();
    svc.knowledge = m_knowledge.get();
    svc.acquisition = acquisition.get();
    presentation::MainWindow win(svc);
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));

    const QList<QPushButton *> navButtons =
        win.findChildren<QPushButton *>(QStringLiteral("navItem"));
    QCOMPARE(navButtons.size(), 16);
    bool foundNav = false;
    for (QPushButton *btn : navButtons)
        if (btn->text() == QStringLiteral("网络采集"))
            foundNav = true;
    QVERIFY2(foundNav, "sidebar must offer 网络采集");

    win.navigateTo(presentation::MainWindow::PageAcquisition);
    QCOMPARE(win.currentPageIndex(), presentation::MainWindow::PageAcquisition);
    auto *page = win.findChild<presentation::AcquisitionPage *>();
    QVERIFY2(page != nullptr, "acquisition page must be a real AcquisitionPage");
    QVERIFY(win.findChild<QWidget *>(QStringLiteral("acquisitionPage")) != nullptr);
    QVERIFY(win.findChild<QLabel *>(QStringLiteral("acqUnavailable")) == nullptr);
    QVERIFY(win.findChild<QLineEdit *>(QStringLiteral("acqKeywordEdit")) != nullptr);
    QVERIFY(win.findChild<QSpinBox *>(QStringLiteral("acqMaxResultsSpin")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("acqSearchButton")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("acqSuggestButton")) != nullptr);
    QVERIFY(win.findChild<QListWidget *>(QStringLiteral("acqSuggestionList")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("acqUseSuggestionsButton")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("acqExpandButton")) != nullptr);
    QVERIFY(win.findChild<QListWidget *>(QStringLiteral("acqExpansionList")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("acqCollectExpandedButton")) != nullptr);
    QVERIFY(win.findChild<QListWidget *>(QStringLiteral("acqResultList")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("acqSelectAllButton")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("acqCollectButton")) != nullptr);
    QVERIFY(win.findChild<QLineEdit *>(QStringLiteral("acqUrlEdit")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("acqUrlFetchButton")) != nullptr);
    QVERIFY(win.findChild<QLabel *>(QStringLiteral("acqStatus")) != nullptr);
    auto *combo = win.findChild<QComboBox *>(QStringLiteral("acqSubjectCombo"));
    QVERIFY(combo != nullptr);
    QVERIFY2(combo->findData(subjectId) >= 0, "acquisition page must list real subjects");
}

void TestAcquisitionUi::acquisitionPageStatesUnavailable()
{
    presentation::MainWindow win(m_subjects.get());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageAcquisition);

    auto *unavailable = win.findChild<QLabel *>(QStringLiteral("acqUnavailable"));
    QVERIFY2(unavailable != nullptr, "acquisition page must state service unavailable");
    QVERIFY(unavailable->text().contains(QStringLiteral("不可用")));
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("acqSearchButton")) == nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("acqSuggestButton")) == nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("acqUseSuggestionsButton")) == nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("acqExpandButton")) == nullptr);
    QVERIFY(win.findChild<QListWidget *>(QStringLiteral("acqExpansionList")) == nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("acqCollectExpandedButton")) == nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("acqCollectButton")) == nullptr);
}

void TestAcquisitionUi::searchAndCollectBuildsCandidates()
{
    const qint64 subjectId = newSubject(QStringLiteral("采集全链路主题 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);
    auto server = standardServer();
    QVERIFY(server != nullptr);
    auto acquisition = newService(*server);

    presentation::AppServices svc;
    svc.subjects = m_subjects.get();
    svc.knowledge = m_knowledge.get();
    svc.acquisition = acquisition.get();
    presentation::MainWindow win(svc);
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageAcquisition);

    auto *combo = win.findChild<QComboBox *>(QStringLiteral("acqSubjectCombo"));
    auto *keyword = win.findChild<QLineEdit *>(QStringLiteral("acqKeywordEdit"));
    auto *maxSpin = win.findChild<QSpinBox *>(QStringLiteral("acqMaxResultsSpin"));
    auto *searchBtn = win.findChild<QPushButton *>(QStringLiteral("acqSearchButton"));
    auto *resultList = win.findChild<QListWidget *>(QStringLiteral("acqResultList"));
    auto *selectAllBtn = win.findChild<QPushButton *>(QStringLiteral("acqSelectAllButton"));
    auto *collectBtn = win.findChild<QPushButton *>(QStringLiteral("acqCollectButton"));
    auto *status = win.findChild<QLabel *>(QStringLiteral("acqStatus"));
    auto *page = win.findChild<presentation::AcquisitionPage *>();
    QVERIFY(combo && keyword && maxSpin && searchBtn && resultList && selectAllBtn
            && collectBtn && status && page);

    const int idx = combo->findData(subjectId);
    QVERIFY(idx >= 0);
    combo->setCurrentIndex(idx);
    keyword->setText(QStringLiteral("互斥锁"));
    maxSpin->setValue(5);

    clickControl(searchBtn);
    QCOMPARE(resultList->count(), 2);
    QCOMPARE(page->resultCount(), 2);
    QVERIFY2(status->text().contains(QStringLiteral("搜索到 2 条结果")), qPrintable(status->text()));
    QVERIFY(resultList->item(0)->text().contains(QStringLiteral("互斥锁")));
    // 搜索只预览，不落库。
    QCOMPARE(countResources(subjectId, QStringLiteral("raw")), 0);
    QCOMPARE(countResources(subjectId, QStringLiteral("cleaned")), 0);

    clickControl(selectAllBtn);
    QCOMPARE(resultList->selectedItems().size(), 2);

    clickControl(collectBtn);
    QVERIFY2(status->text().contains(QStringLiteral("抓取保存 2 篇")), qPrintable(status->text()));
    QVERIFY(status->text().contains(QStringLiteral("解析：成功 2 篇")));
    QVERIFY(status->text().contains(QStringLiteral("候选知识点")));
    QVERIFY(status->text().contains(QStringLiteral("知识体系")));
    QCOMPARE(countResources(subjectId, QStringLiteral("cleaned")), 2);
    QCOMPARE(countResources(subjectId, QStringLiteral("failed")), 0);

    // 候选真实进入知识体系页且状态为「候选」（未经人工确认不得自动成为已确认）。
    QList<domain::KnowledgeNode> nodes;
    QVERIFY(m_knowledge->list(subjectId, &nodes).isOk());
    int candidateCount = 0;
    for (const domain::KnowledgeNode &node : nodes)
        if (node.reviewStatus == domain::KnowledgeReviewStatus::Candidate)
            ++candidateCount;
    QVERIFY2(candidateCount > 0, "采集链路必须产出候选知识点");

    win.navigateTo(presentation::MainWindow::PageKnowledge);
    auto *knowledgePage = win.findChild<presentation::KnowledgePage *>();
    auto *knowledgeCombo = win.findChild<QComboBox *>(QStringLiteral("knowledgeSubjectCombo"));
    auto *tree = win.findChild<QTreeWidget *>(QStringLiteral("knowledgeTree"));
    QVERIFY(knowledgePage && knowledgeCombo && tree);
    const int kIdx = knowledgeCombo->findData(subjectId);
    QVERIFY(kIdx >= 0);
    knowledgeCombo->setCurrentIndex(kIdx);
    knowledgePage->refresh();
    int treeCandidates = 0;
    for (int i = 0; i < tree->topLevelItemCount(); ++i)
        treeCandidates += countTreeCandidates(tree->topLevelItem(i));
    QCOMPARE(treeCandidates, candidateCount);
}

void TestAcquisitionUi::collectWithoutSelectionAsksToSelect()
{
    const qint64 subjectId = newSubject(QStringLiteral("采集未选主题 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);
    auto server = standardServer();
    QVERIFY(server != nullptr);
    auto acquisition = newService(*server);

    presentation::AppServices svc;
    svc.subjects = m_subjects.get();
    svc.knowledge = m_knowledge.get();
    svc.acquisition = acquisition.get();
    presentation::MainWindow win(svc);
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageAcquisition);

    auto *combo = win.findChild<QComboBox *>(QStringLiteral("acqSubjectCombo"));
    auto *keyword = win.findChild<QLineEdit *>(QStringLiteral("acqKeywordEdit"));
    auto *searchBtn = win.findChild<QPushButton *>(QStringLiteral("acqSearchButton"));
    auto *collectBtn = win.findChild<QPushButton *>(QStringLiteral("acqCollectButton"));
    auto *status = win.findChild<QLabel *>(QStringLiteral("acqStatus"));
    QVERIFY(combo && keyword && searchBtn && collectBtn && status);
    combo->setCurrentIndex(combo->findData(subjectId));
    keyword->setText(QStringLiteral("互斥锁"));
    clickControl(searchBtn);

    // 不选任何结果直接抓取：给出明确提示，不抓取、不落库。
    clickControl(collectBtn);
    QVERIFY2(status->text().contains(QStringLiteral("请先")), qPrintable(status->text()));
    QVERIFY(status->text().contains(QStringLiteral("选中")));
    QCOMPARE(countResources(subjectId, QStringLiteral("raw")), 0);
    QCOMPARE(countResources(subjectId, QStringLiteral("cleaned")), 0);
}

void TestAcquisitionUi::searchFailureShowsReason()
{
    const qint64 subjectId = newSubject(QStringLiteral("采集失败主题 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);
    auto server = std::make_unique<FixtureServer>();
    QVERIFY(server->listen(QHostAddress::LocalHost, 0));
    server->setRoute(QStringLiteral("/w/api.php"), 500, QByteArray("backend down"));
    auto acquisition = newService(*server);

    presentation::AppServices svc;
    svc.subjects = m_subjects.get();
    svc.knowledge = m_knowledge.get();
    svc.acquisition = acquisition.get();
    presentation::MainWindow win(svc);
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageAcquisition);

    auto *combo = win.findChild<QComboBox *>(QStringLiteral("acqSubjectCombo"));
    auto *keyword = win.findChild<QLineEdit *>(QStringLiteral("acqKeywordEdit"));
    auto *searchBtn = win.findChild<QPushButton *>(QStringLiteral("acqSearchButton"));
    auto *resultList = win.findChild<QListWidget *>(QStringLiteral("acqResultList"));
    auto *status = win.findChild<QLabel *>(QStringLiteral("acqStatus"));
    QVERIFY(combo && keyword && searchBtn && resultList && status);
    combo->setCurrentIndex(combo->findData(subjectId));

    // 空关键词：不发起请求，直接提示。
    keyword->clear();
    clickControl(searchBtn);
    QVERIFY2(status->text().contains(QStringLiteral("搜索失败")), qPrintable(status->text()));
    QVERIFY(status->text().contains(QStringLiteral("关键词")));
    QCOMPARE(resultList->count(), 0);

    // 服务端 500：显示真实原因，不伪装成 0 条结果。
    keyword->setText(QStringLiteral("互斥锁"));
    clickControl(searchBtn);
    QVERIFY2(status->text().contains(QStringLiteral("搜索失败")), qPrintable(status->text()));
    QVERIFY2(status->text().contains(QStringLiteral("500")), qPrintable(status->text()));
    QCOMPARE(resultList->count(), 0);
    QCOMPARE(countResources(subjectId, QStringLiteral("raw")), 0);
}

void TestAcquisitionUi::archivedSubjectSearchFailsHonestly()
{
    const qint64 archivedId = newSubject(QStringLiteral("归档采集主题 %1").arg(++m_seq));
    QVERIFY(archivedId > 0);
    QVERIFY(m_subjects->archive(archivedId).isOk());
    auto server = standardServer();
    QVERIFY(server != nullptr);
    auto acquisition = newService(*server);

    presentation::AppServices svc;
    svc.subjects = m_subjects.get();
    svc.knowledge = m_knowledge.get();
    svc.acquisition = acquisition.get();
    presentation::MainWindow win(svc);
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageAcquisition);

    auto *combo = win.findChild<QComboBox *>(QStringLiteral("acqSubjectCombo"));
    auto *keyword = win.findChild<QLineEdit *>(QStringLiteral("acqKeywordEdit"));
    auto *searchBtn = win.findChild<QPushButton *>(QStringLiteral("acqSearchButton"));
    auto *status = win.findChild<QLabel *>(QStringLiteral("acqStatus"));
    QVERIFY(combo && keyword && searchBtn && status);
    const int idx = combo->findData(archivedId);
    QVERIFY(idx >= 0);
    QVERIFY2(combo->itemText(idx).contains(QStringLiteral("已归档")),
             "archived subject must be labelled in the selector");
    combo->setCurrentIndex(idx);
    keyword->setText(QStringLiteral("互斥锁"));

    clickControl(searchBtn);
    QVERIFY2(status->text().contains(QStringLiteral("搜索失败")), qPrintable(status->text()));
    QVERIFY(status->text().contains(QStringLiteral("archived")));
    QVERIFY(status->text().contains(QStringLiteral("归档主题只读")));
    QCOMPARE(countResources(archivedId, QStringLiteral("raw")), 0);
}

void TestAcquisitionUi::directUrlCollectsAndExtracts()
{
    const qint64 subjectId = newSubject(QStringLiteral("网址采集主题 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);
    auto server = standardServer();
    QVERIFY(server != nullptr);
    auto acquisition = newService(*server);

    presentation::AppServices svc;
    svc.subjects = m_subjects.get();
    svc.knowledge = m_knowledge.get();
    svc.acquisition = acquisition.get();
    presentation::MainWindow win(svc);
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageAcquisition);

    auto *combo = win.findChild<QComboBox *>(QStringLiteral("acqSubjectCombo"));
    auto *urlEdit = win.findChild<QLineEdit *>(QStringLiteral("acqUrlEdit"));
    auto *urlBtn = win.findChild<QPushButton *>(QStringLiteral("acqUrlFetchButton"));
    auto *status = win.findChild<QLabel *>(QStringLiteral("acqStatus"));
    QVERIFY(combo && urlEdit && urlBtn && status);
    combo->setCurrentIndex(combo->findData(subjectId));

    // 非 http/https 地址：明确提示，不发起抓取。
    urlEdit->setText(QStringLiteral("ftp://example.invalid/file"));
    clickControl(urlBtn);
    QVERIFY2(status->text().contains(QStringLiteral("http")), qPrintable(status->text()));
    QVERIFY(status->text().contains(QStringLiteral("有效网页地址")));
    QCOMPARE(countResources(subjectId, QStringLiteral("raw")), 0);

    // 直接抓取一个 http 网页地址：不经过搜索也能走完解析/候选链路。
    const QString urlText =
        QStringLiteral("http://127.0.0.1:%1/wiki/互斥锁").arg(server->serverPort());
    urlEdit->setText(urlText);
    clickControl(urlBtn);
    QVERIFY2(status->text().contains(QStringLiteral("抓取保存 1 篇")), qPrintable(status->text()));
    QVERIFY(status->text().contains(QStringLiteral("解析：成功 1 篇")));
    QVERIFY(status->text().contains(QStringLiteral("候选知识点")));
    QCOMPARE(countResources(subjectId, QStringLiteral("cleaned")), 1);

    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral("SELECT title, url FROM resources WHERE subject_id=:s"));
    q.bindValue(QStringLiteral(":s"), subjectId);
    QVERIFY(q.exec() && q.next());
    QVERIFY2(q.value(0).toString().contains(QStringLiteral("互斥锁")),
             qPrintable(q.value(0).toString()));
    QCOMPARE(q.value(1).toString(), QUrl(urlText).toString());
    q.finish();

    QList<domain::KnowledgeNode> nodes;
    QVERIFY(m_knowledge->list(subjectId, &nodes).isOk());
    int candidateCount = 0;
    for (const domain::KnowledgeNode &node : nodes)
        if (node.reviewStatus == domain::KnowledgeReviewStatus::Candidate)
            ++candidateCount;
    QVERIFY2(candidateCount > 0, "直接抓取网页也必须产出候选知识点");
}

// ---- E06 端到端流程回归 ----

void TestAcquisitionUi::knowledgePageRefreshesOnNavigateWithoutManualRefresh()
{
    // 用户报告：「候选知识点：更新 30 个 → 候选已生成 → 知识体系什么都没有」。
    // 本用例刻意**不**调用 knowledgePage->refresh()，只做导航，
    // 验证 showEvent 在切换时重新取数（修复前这里必然为 0）。
    const qint64 subjectId = newSubject(QStringLiteral("切页刷新主题 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);
    auto server = standardServer();
    QVERIFY(server != nullptr);
    auto acquisition = newService(*server);

    presentation::AppServices svc;
    svc.subjects = m_subjects.get();
    svc.knowledge = m_knowledge.get();
    svc.acquisition = acquisition.get();
    presentation::MainWindow win(svc);
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));

    // 先构造并停留在采集页，生成候选。
    win.navigateTo(presentation::MainWindow::PageAcquisition);
    auto *acqCombo = win.findChild<QComboBox *>(QStringLiteral("acqSubjectCombo"));
    auto *keyword = win.findChild<QLineEdit *>(QStringLiteral("acqKeywordEdit"));
    auto *searchBtn = win.findChild<QPushButton *>(QStringLiteral("acqSearchButton"));
    auto *selectAll = win.findChild<QPushButton *>(QStringLiteral("acqSelectAllButton"));
    auto *collectBtn = win.findChild<QPushButton *>(QStringLiteral("acqCollectButton"));
    QVERIFY(acqCombo && keyword && searchBtn && selectAll && collectBtn);
    acqCombo->setCurrentIndex(acqCombo->findData(subjectId));
    keyword->setText(QStringLiteral("互斥锁"));
    clickControl(searchBtn);
    clickControl(selectAll);
    clickControl(collectBtn);

    QList<domain::KnowledgeNode> nodes;
    QVERIFY(m_knowledge->list(subjectId, &nodes).isOk());
    int candidates = 0;
    for (const domain::KnowledgeNode &n : nodes)
        if (n.reviewStatus == domain::KnowledgeReviewStatus::Candidate)
            ++candidates;
    QVERIFY2(candidates > 0, "先决条件：必须有候选落库");

    // 关键：导航到知识体系页，不调用任何 refresh/focusSubject。
    win.navigateTo(presentation::MainWindow::PageKnowledge);
    auto *tree = win.findChild<QTreeWidget *>(QStringLiteral("knowledgeTree"));
    auto *knowledgeCombo = win.findChild<QComboBox *>(QStringLiteral("knowledgeSubjectCombo"));
    QVERIFY(tree && knowledgeCombo);
    QCOMPARE(knowledgeCombo->currentData().toLongLong(), subjectId);

    int shown = 0;
    for (int i = 0; i < tree->topLevelItemCount(); ++i)
        shown += countTreeCandidates(tree->topLevelItem(i));
    QVERIFY2(shown > 0, "切到知识体系页必须自动显示候选（showEvent 刷新）");
    QCOMPARE(shown, candidates);
}

void TestAcquisitionUi::collectFocusesKnowledgePageOnCollectedSubject()
{
    // 用户可能有多个主题：采集页选主题 B、知识页默认停在主题 A。
    // 修复前切过去看到的是 A 的空树，误以为候选没生成。
    const qint64 firstId = newSubject(QStringLiteral("首主题 %1").arg(++m_seq));
    const qint64 collectedId = newSubject(QStringLiteral("采集主题 %1").arg(++m_seq));
    QVERIFY(firstId > 0 && collectedId > 0 && firstId != collectedId);
    auto server = standardServer();
    QVERIFY(server != nullptr);
    auto acquisition = newService(*server);

    presentation::AppServices svc;
    svc.subjects = m_subjects.get();
    svc.knowledge = m_knowledge.get();
    svc.acquisition = acquisition.get();
    presentation::MainWindow win(svc);
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));

    // 让知识页先停在「首主题」。
    win.navigateTo(presentation::MainWindow::PageKnowledge);
    auto *knowledgeCombo = win.findChild<QComboBox *>(QStringLiteral("knowledgeSubjectCombo"));
    QVERIFY(knowledgeCombo);
    knowledgeCombo->setCurrentIndex(knowledgeCombo->findData(firstId));

    // 到采集页选「采集主题」抓取。
    win.navigateTo(presentation::MainWindow::PageAcquisition);
    auto *acqCombo = win.findChild<QComboBox *>(QStringLiteral("acqSubjectCombo"));
    auto *keyword = win.findChild<QLineEdit *>(QStringLiteral("acqKeywordEdit"));
    auto *searchBtn = win.findChild<QPushButton *>(QStringLiteral("acqSearchButton"));
    auto *selectAll = win.findChild<QPushButton *>(QStringLiteral("acqSelectAllButton"));
    auto *collectBtn = win.findChild<QPushButton *>(QStringLiteral("acqCollectButton"));
    QVERIFY(acqCombo && keyword && searchBtn && selectAll && collectBtn);
    acqCombo->setCurrentIndex(acqCombo->findData(collectedId));
    keyword->setText(QStringLiteral("互斥锁"));
    clickControl(searchBtn);
    clickControl(selectAll);
    clickControl(collectBtn);

    // 回到知识页：应自动聚焦到刚采集的主题，而不是停在首主题。
    win.navigateTo(presentation::MainWindow::PageKnowledge);
    QCOMPARE(knowledgeCombo->currentData().toLongLong(), collectedId);
    auto *tree = win.findChild<QTreeWidget *>(QStringLiteral("knowledgeTree"));
    QVERIFY(tree);
    int shown = 0;
    for (int i = 0; i < tree->topLevelItemCount(); ++i)
        shown += countTreeCandidates(tree->topLevelItem(i));
    QVERIFY2(shown > 0, "聚焦到采集主题后必须显示候选");
}

void TestAcquisitionUi::recollectSkipsDuplicateButRefreshesCandidatesOnNavigate()
{
    // 精确复现用户的「抓取保存 0 篇、跳过 1 篇、候选更新 N 个」场景。
    const qint64 subjectId = newSubject(QStringLiteral("重复采集主题 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);
    auto server = standardServer();
    QVERIFY(server != nullptr);
    auto acquisition = newService(*server);

    presentation::AppServices svc;
    svc.subjects = m_subjects.get();
    svc.knowledge = m_knowledge.get();
    svc.acquisition = acquisition.get();
    presentation::MainWindow win(svc);
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageAcquisition);

    auto *acqCombo = win.findChild<QComboBox *>(QStringLiteral("acqSubjectCombo"));
    auto *keyword = win.findChild<QLineEdit *>(QStringLiteral("acqKeywordEdit"));
    auto *searchBtn = win.findChild<QPushButton *>(QStringLiteral("acqSearchButton"));
    auto *selectAll = win.findChild<QPushButton *>(QStringLiteral("acqSelectAllButton"));
    auto *collectBtn = win.findChild<QPushButton *>(QStringLiteral("acqCollectButton"));
    auto *status = win.findChild<QLabel *>(QStringLiteral("acqStatus"));
    QVERIFY(acqCombo && keyword && searchBtn && selectAll && collectBtn && status);
    acqCombo->setCurrentIndex(acqCombo->findData(subjectId));
    keyword->setText(QStringLiteral("互斥锁"));

    // 第一次采集：落库 + 候选。
    clickControl(searchBtn);
    clickControl(selectAll);
    clickControl(collectBtn);
    QVERIFY2(status->text().contains(QStringLiteral("抓取保存 2 篇")), qPrintable(status->text()));

    // 离开再回来（模拟用户重新搜索同一批文章）。
    win.navigateTo(presentation::MainWindow::PageKnowledge);
    win.navigateTo(presentation::MainWindow::PageAcquisition);
    clickControl(searchBtn);
    clickControl(selectAll);
    clickControl(collectBtn);
    const QString text = status->text();
    QVERIFY2(text.contains(QStringLiteral("抓取保存 0 篇")), qPrintable(text));
    QVERIFY2(text.contains(QStringLiteral("跳过 2 篇")), qPrintable(text));
    QVERIFY2(text.contains(QStringLiteral("本次未新增资料")), qPrintable(text));
    QVERIFY2(text.contains(QStringLiteral("候选已生成")), qPrintable(text));

    // 关键：重复采集后切到知识页，候选必须可见（用户报告的失败点）。
    win.navigateTo(presentation::MainWindow::PageKnowledge);
    auto *tree = win.findChild<QTreeWidget *>(QStringLiteral("knowledgeTree"));
    QVERIFY(tree);
    int shown = 0;
    for (int i = 0; i < tree->topLevelItemCount(); ++i)
        shown += countTreeCandidates(tree->topLevelItem(i));
    QVERIFY2(shown > 0, "重复采集后切页也必须显示已刷新候选");
}

void TestAcquisitionUi::suggestRefinesThenSearchWithCheckedWords()
{
    const qint64 subjectId = newSubject(QStringLiteral("E08 细化流程主题 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);
    auto server = std::make_unique<FixtureServer>();
    QVERIFY(server->listen(QHostAddress::LocalHost, 0));
    const QByteArray opensearch =
        "[\"锁\",[\"互斥锁\",\"信号量\",\"读写锁\"],[\"\",\"\",\"\"],[\"\",\"\",\"\"]]";
    server->setRoute(QStringLiteral("/w/api.php|opensearch"), 200, opensearch,
                     "application/json; charset=utf-8");
    const QByteArray searchJson =
        "{\"query\":{\"search\":["
        "{\"title\":\"互斥锁\",\"snippet\":\"互斥锁 是同步机制\"}]}}";
    server->setRoute(QStringLiteral("/w/api.php|query"), 200, searchJson,
                     "application/json; charset=utf-8");
    server->setRoute(QStringLiteral("/wiki/互斥锁"), 200, QByteArray(kMutexHtml));
    auto acquisition = newService(*server);

    presentation::AppServices svc;
    svc.subjects = m_subjects.get();
    svc.knowledge = m_knowledge.get();
    svc.acquisition = acquisition.get();
    presentation::MainWindow win(svc);
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageAcquisition);

    auto *combo = win.findChild<QComboBox *>(QStringLiteral("acqSubjectCombo"));
    auto *keyword = win.findChild<QLineEdit *>(QStringLiteral("acqKeywordEdit"));
    auto *suggestBtn = win.findChild<QPushButton *>(QStringLiteral("acqSuggestButton"));
    auto *suggestList = win.findChild<QListWidget *>(QStringLiteral("acqSuggestionList"));
    auto *useBtn = win.findChild<QPushButton *>(QStringLiteral("acqUseSuggestionsButton"));
    auto *resultList = win.findChild<QListWidget *>(QStringLiteral("acqResultList"));
    auto *status = win.findChild<QLabel *>(QStringLiteral("acqStatus"));
    auto *page = win.findChild<presentation::AcquisitionPage *>();
    QVERIFY(combo && keyword && suggestBtn && suggestList && useBtn && resultList && status
            && page);

    combo->setCurrentIndex(combo->findData(subjectId));
    keyword->setText(QStringLiteral("锁"));

    // 1) 细化：取回 3 个候选词，默认不勾选。
    clickControl(suggestBtn);
    QCOMPARE(suggestList->count(), 3);
    QCOMPARE(page->suggestionCount(), 3);
    QVERIFY2(status->text().contains(QStringLiteral("更详细的关键词")),
             qPrintable(status->text()));
    QVERIFY(suggestList->item(0)->checkState() == Qt::Unchecked);

    // 2) 勾选 2 个词后确认：关键词框回填拼接词，正式搜索用 query 路由。
    suggestList->item(0)->setCheckState(Qt::Checked);
    suggestList->item(2)->setCheckState(Qt::Checked);
    clickControl(useBtn);
    QCOMPARE(keyword->text(), QStringLiteral("互斥锁 读写锁"));
    QCOMPARE(resultList->count(), 1);
    QVERIFY2(status->text().contains(QStringLiteral("搜索到 1 条结果")),
             qPrintable(status->text()));
    QVERIFY2(resultList->item(0)->text().contains(QStringLiteral("互斥锁")),
             qPrintable(resultList->item(0)->text()));
    // 细化与搜索都只预览、不落库。
    QCOMPARE(countResources(subjectId, QStringLiteral("raw")), 0);
}

void TestAcquisitionUi::directSearchStillWorksWithoutRefine()
{
    // 原有「输入 → 搜索」一步式入口必须保留，不被细化流程取代。
    const qint64 subjectId = newSubject(QStringLiteral("直接搜索保留主题 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);
    auto server = standardServer();
    QVERIFY(server != nullptr);
    auto acquisition = newService(*server);

    presentation::AppServices svc;
    svc.subjects = m_subjects.get();
    svc.knowledge = m_knowledge.get();
    svc.acquisition = acquisition.get();
    presentation::MainWindow win(svc);
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageAcquisition);

    auto *combo = win.findChild<QComboBox *>(QStringLiteral("acqSubjectCombo"));
    auto *keyword = win.findChild<QLineEdit *>(QStringLiteral("acqKeywordEdit"));
    auto *searchBtn = win.findChild<QPushButton *>(QStringLiteral("acqSearchButton"));
    auto *resultList = win.findChild<QListWidget *>(QStringLiteral("acqResultList"));
    QVERIFY(combo && keyword && searchBtn && resultList);
    combo->setCurrentIndex(combo->findData(subjectId));
    keyword->setText(QStringLiteral("互斥锁"));
    clickControl(searchBtn);
    QCOMPARE(resultList->count(), 2);
}

void TestAcquisitionUi::suggestFailureShowsFallback()
{
    const qint64 subjectId = newSubject(QStringLiteral("细化失败主题 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);
    auto server = std::make_unique<FixtureServer>();
    QVERIFY(server->listen(QHostAddress::LocalHost, 0));
    server->setRoute(QStringLiteral("/w/api.php|opensearch"), 500,
                     QByteArray("backend down"));
    auto acquisition = newService(*server);

    presentation::AppServices svc;
    svc.subjects = m_subjects.get();
    svc.knowledge = m_knowledge.get();
    svc.acquisition = acquisition.get();
    presentation::MainWindow win(svc);
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageAcquisition);

    auto *combo = win.findChild<QComboBox *>(QStringLiteral("acqSubjectCombo"));
    auto *keyword = win.findChild<QLineEdit *>(QStringLiteral("acqKeywordEdit"));
    auto *suggestBtn = win.findChild<QPushButton *>(QStringLiteral("acqSuggestButton"));
    auto *suggestList = win.findChild<QListWidget *>(QStringLiteral("acqSuggestionList"));
    auto *status = win.findChild<QLabel *>(QStringLiteral("acqStatus"));
    QVERIFY(combo && keyword && suggestBtn && suggestList && status);
    combo->setCurrentIndex(combo->findData(subjectId));
    keyword->setText(QStringLiteral("锁"));
    clickControl(suggestBtn);

    const QString text = status->text();
    QVERIFY2(text.contains(QStringLiteral("细化关键词失败")), qPrintable(text));
    QVERIFY2(text.contains(QStringLiteral("500")), qPrintable(text));
    QVERIFY2(text.contains(QStringLiteral("直接粘贴")), qPrintable(text));
    QCOMPARE(suggestList->count(), 0);
}

void TestAcquisitionUi::suggestUncheckedShowsPrompt()
{
    const qint64 subjectId = newSubject(QStringLiteral("细化未勾选主题 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);
    auto server = std::make_unique<FixtureServer>();
    QVERIFY(server->listen(QHostAddress::LocalHost, 0));
    const QByteArray opensearch =
        "[\"锁\",[\"互斥锁\",\"信号量\"],[\"\",\"\"],[\"\",\"\"]]";
    server->setRoute(QStringLiteral("/w/api.php|opensearch"), 200, opensearch,
                     "application/json; charset=utf-8");
    auto acquisition = newService(*server);

    presentation::AppServices svc;
    svc.subjects = m_subjects.get();
    svc.knowledge = m_knowledge.get();
    svc.acquisition = acquisition.get();
    presentation::MainWindow win(svc);
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageAcquisition);

    auto *combo = win.findChild<QComboBox *>(QStringLiteral("acqSubjectCombo"));
    auto *keyword = win.findChild<QLineEdit *>(QStringLiteral("acqKeywordEdit"));
    auto *suggestBtn = win.findChild<QPushButton *>(QStringLiteral("acqSuggestButton"));
    auto *suggestList = win.findChild<QListWidget *>(QStringLiteral("acqSuggestionList"));
    auto *useBtn = win.findChild<QPushButton *>(QStringLiteral("acqUseSuggestionsButton"));
    auto *resultList = win.findChild<QListWidget *>(QStringLiteral("acqResultList"));
    auto *status = win.findChild<QLabel *>(QStringLiteral("acqStatus"));
    QVERIFY(combo && keyword && suggestBtn && suggestList && useBtn && resultList && status);
    combo->setCurrentIndex(combo->findData(subjectId));
    keyword->setText(QStringLiteral("锁"));
    clickControl(suggestBtn);
    QCOMPARE(suggestList->count(), 2);

    // 不勾选任何候选就点「用所选词搜索」：提示先勾选，不发正式搜索请求。
    clickControl(useBtn);
    QVERIFY2(status->text().contains(QStringLiteral("勾选")), qPrintable(status->text()));
    QCOMPARE(resultList->count(), 0);
}

void TestAcquisitionUi::searchNetworkFailureShowsDirectUrlFallback()
{
    // 用户报告：「network error 2: Connection closed」/「fetch timeout after 15000 ms」。
    // 搜索来源不可达是环境事实，但必须告诉用户还有「直接粘贴 URL」这条路。
    const qint64 subjectId = newSubject(QStringLiteral("网络失败主题 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);
    auto server = std::make_unique<FixtureServer>();
    QVERIFY(server->listen(QHostAddress::LocalHost, 0));
    server->setRoute(QStringLiteral("/w/api.php"), 500, QByteArray("backend down"));
    auto acquisition = newService(*server);

    presentation::AppServices svc;
    svc.subjects = m_subjects.get();
    svc.knowledge = m_knowledge.get();
    svc.acquisition = acquisition.get();
    presentation::MainWindow win(svc);
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageAcquisition);

    auto *acqCombo = win.findChild<QComboBox *>(QStringLiteral("acqSubjectCombo"));
    auto *keyword = win.findChild<QLineEdit *>(QStringLiteral("acqKeywordEdit"));
    auto *searchBtn = win.findChild<QPushButton *>(QStringLiteral("acqSearchButton"));
    auto *urlEdit = win.findChild<QLineEdit *>(QStringLiteral("acqUrlEdit"));
    auto *status = win.findChild<QLabel *>(QStringLiteral("acqStatus"));
    QVERIFY(acqCombo && keyword && searchBtn && urlEdit && status);
    acqCombo->setCurrentIndex(acqCombo->findData(subjectId));
    keyword->setText(QStringLiteral("C++"));
    clickControl(searchBtn);

    const QString text = status->text();
    QVERIFY2(text.contains(QStringLiteral("搜索失败")), qPrintable(text));
    QVERIFY2(text.contains(QStringLiteral("500")), qPrintable(text));
    QVERIFY2(text.contains(QStringLiteral("http/https")), qPrintable(text));
    QVERIFY2(text.contains(QStringLiteral("直接粘贴网址")), qPrintable(text));
    QVERIFY2(text.contains(QStringLiteral("同样会生成候选知识点")), qPrintable(text));
    QVERIFY2(urlEdit != nullptr, "兜底入口必须真实存在");
}

void TestAcquisitionUi::expandShowsCheckableKnowledgePoints()
{
    // E10：输入关键词 → 展开知识点 → 列出条目章节大纲与相关条目（章节默认勾选、链接默认不勾选）。
    const qint64 subjectId = newSubject(QStringLiteral("展开界面主题 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);
    auto server = standardServer();
    QVERIFY(server != nullptr);
    server->setRoute(QStringLiteral("/w/api.php|parse"), 200, QByteArray(kExpandJson),
                     "application/json; charset=utf-8");
    auto acquisition = newService(*server);

    presentation::AppServices svc;
    svc.subjects = m_subjects.get();
    svc.knowledge = m_knowledge.get();
    svc.acquisition = acquisition.get();
    presentation::MainWindow win(svc);
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageAcquisition);

    auto *combo = win.findChild<QComboBox *>(QStringLiteral("acqSubjectCombo"));
    auto *keyword = win.findChild<QLineEdit *>(QStringLiteral("acqKeywordEdit"));
    auto *expandBtn = win.findChild<QPushButton *>(QStringLiteral("acqExpandButton"));
    auto *expansionList = win.findChild<QListWidget *>(QStringLiteral("acqExpansionList"));
    auto *collectExpandedBtn =
        win.findChild<QPushButton *>(QStringLiteral("acqCollectExpandedButton"));
    auto *status = win.findChild<QLabel *>(QStringLiteral("acqStatus"));
    auto *page = win.findChild<presentation::AcquisitionPage *>();
    QVERIFY(combo && keyword && expandBtn && expansionList && collectExpandedBtn && status && page);
    combo->setCurrentIndex(combo->findData(subjectId));
    keyword->setText(QStringLiteral("互斥锁"));
    clickControl(expandBtn);

    QCOMPARE(page->expansionPointCount(), 5);
    QCOMPARE(expansionList->count(), 5);
    QVERIFY2(expansionList->item(0)->text().contains(QStringLiteral("章节：概述")),
             qPrintable(expansionList->item(0)->text()));
    QVERIFY2(expansionList->item(3)->text().contains(QStringLiteral("相关条目：信号量")),
             qPrintable(expansionList->item(3)->text()));
    QCOMPARE(expansionList->item(0)->checkState(), Qt::Checked);   // 章节默认勾选
    QCOMPARE(expansionList->item(1)->checkState(), Qt::Checked);   // 子章节默认勾选
    QCOMPARE(expansionList->item(2)->checkState(), Qt::Checked);
    QCOMPARE(expansionList->item(3)->checkState(), Qt::Unchecked); // 相关条目需额外抓取
    QCOMPARE(expansionList->item(4)->checkState(), Qt::Unchecked);
    QVERIFY2(status->text().contains(QStringLiteral("候选知识点")), qPrintable(status->text()));
    QVERIFY2(status->text().contains(QStringLiteral("互斥锁")), qPrintable(status->text()));

    // 展开只读来源结构，不落资料。
    QCOMPARE(countResources(subjectId, QStringLiteral("raw")), 0);
    QCOMPARE(countResources(subjectId, QStringLiteral("cleaned")), 0);

    // 全不勾选点抓取：提示先勾选、不发请求、不落库。
    for (int i = 0; i < expansionList->count(); ++i)
        expansionList->item(i)->setCheckState(Qt::Unchecked);
    clickControl(collectExpandedBtn);
    QVERIFY2(status->text().contains(QStringLiteral("请至少勾选一个知识点")),
             qPrintable(status->text()));
    QCOMPARE(countResources(subjectId, QStringLiteral("cleaned")), 0);
}

void TestAcquisitionUi::collectExpandedBuildsTreeAndFocusesKnowledgePage()
{
    // E10：展开 → 勾选章节 + 相关条目 → 抓取 → 知识体系页出现「根条目 → 章节/相关条目」候选树。
    const qint64 subjectId = newSubject(QStringLiteral("展开树主题 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);
    auto server = standardServer();
    QVERIFY(server != nullptr);
    server->setRoute(QStringLiteral("/w/api.php|parse"), 200, QByteArray(kExpandJson),
                     "application/json; charset=utf-8");
    server->setRoute(QStringLiteral("/wiki/互斥锁"), 200, QByteArray(kMutexOutlineHtml));
    auto acquisition = newService(*server);

    presentation::AppServices svc;
    svc.subjects = m_subjects.get();
    svc.knowledge = m_knowledge.get();
    svc.acquisition = acquisition.get();
    presentation::MainWindow win(svc);
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageAcquisition);

    auto *combo = win.findChild<QComboBox *>(QStringLiteral("acqSubjectCombo"));
    auto *keyword = win.findChild<QLineEdit *>(QStringLiteral("acqKeywordEdit"));
    auto *expandBtn = win.findChild<QPushButton *>(QStringLiteral("acqExpandButton"));
    auto *expansionList = win.findChild<QListWidget *>(QStringLiteral("acqExpansionList"));
    auto *collectExpandedBtn =
        win.findChild<QPushButton *>(QStringLiteral("acqCollectExpandedButton"));
    auto *status = win.findChild<QLabel *>(QStringLiteral("acqStatus"));
    QVERIFY(combo && keyword && expandBtn && expansionList && collectExpandedBtn && status);
    combo->setCurrentIndex(combo->findData(subjectId));
    keyword->setText(QStringLiteral("互斥锁"));
    clickControl(expandBtn);
    QCOMPARE(expansionList->count(), 5);

    // 章节「概述」「实现」默认勾选；再手动勾上相关条目「信号量」（index 3）。
    expansionList->item(1)->setCheckState(Qt::Unchecked); // 子章节「类型」不选
    expansionList->item(3)->setCheckState(Qt::Checked);
    clickControl(collectExpandedBtn);

    const QString statusText = status->text();
    QVERIFY2(statusText.contains(QStringLiteral("候选知识点树")), qPrintable(statusText));
    QVERIFY2(statusText.contains(QStringLiteral("新建 4 个")), qPrintable(statusText));
    QCOMPARE(countResources(subjectId, QStringLiteral("cleaned")), 2);

    // 知识体系页：根条目「互斥锁」下挂章节/相关条目候选（树形层级）。
    win.navigateTo(presentation::MainWindow::PageKnowledge);
    auto *tree = win.findChild<QTreeWidget *>(QStringLiteral("knowledgeTree"));
    QVERIFY(tree != nullptr);
    QTreeWidgetItem *rootItem = nullptr;
    for (int i = 0; i < tree->topLevelItemCount(); ++i)
    {
        if (tree->topLevelItem(i)->text(0) == QStringLiteral("互斥锁"))
            rootItem = tree->topLevelItem(i);
    }
    QVERIFY2(rootItem != nullptr, "知识体系页必须出现根条目节点");
    QVERIFY2(rootItem->childCount() >= 3, "根条目下必须挂章节/相关条目候选节点");
    QCOMPARE(rootItem->text(1), QStringLiteral("候选"));
    QVERIFY2(countTreeCandidates(rootItem) >= 3, "候选树节点必须标「候选」，不自动确认");
}

void TestAcquisitionUi::expandFailureShowsReasonAndFallback()
{
    // E10：条目结构来源 HTTP 500 时必须如实报错，并给出「直接粘贴网址」兜底。
    const qint64 subjectId = newSubject(QStringLiteral("展开失败主题 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);
    auto server = std::make_unique<FixtureServer>();
    QVERIFY(server->listen(QHostAddress::LocalHost, 0));
    server->setRoute(QStringLiteral("/w/api.php|parse"), 500, QByteArray("backend down"));
    auto acquisition = newService(*server);

    presentation::AppServices svc;
    svc.subjects = m_subjects.get();
    svc.knowledge = m_knowledge.get();
    svc.acquisition = acquisition.get();
    presentation::MainWindow win(svc);
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageAcquisition);

    auto *combo = win.findChild<QComboBox *>(QStringLiteral("acqSubjectCombo"));
    auto *keyword = win.findChild<QLineEdit *>(QStringLiteral("acqKeywordEdit"));
    auto *expandBtn = win.findChild<QPushButton *>(QStringLiteral("acqExpandButton"));
    auto *expansionList = win.findChild<QListWidget *>(QStringLiteral("acqExpansionList"));
    auto *status = win.findChild<QLabel *>(QStringLiteral("acqStatus"));
    QVERIFY(combo && keyword && expandBtn && expansionList && status);
    combo->setCurrentIndex(combo->findData(subjectId));
    keyword->setText(QStringLiteral("互斥锁"));
    clickControl(expandBtn);

    const QString text = status->text();
    QVERIFY2(text.contains(QStringLiteral("展开知识点失败")), qPrintable(text));
    QVERIFY2(text.contains(QStringLiteral("500")), qPrintable(text));
    QVERIFY2(text.contains(QStringLiteral("直接粘贴网址")), qPrintable(text));
    QCOMPARE(expansionList->count(), 0);
}

QTEST_MAIN(TestAcquisitionUi)
#include "test_acquisition_ui.moc"
