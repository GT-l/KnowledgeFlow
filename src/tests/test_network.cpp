#include <QtTest/QtTest>

#include <QHostAddress>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtConcurrent/QtConcurrentRun>

#include "Application/CollectService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Domain/Resource.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/HttpFetcher.h"
#include "Infrastructure/ResourceRepository.h"
#include "Infrastructure/WikipediaSearchProvider.h"

using namespace kf;

namespace
{
const char *kSearchFixture =
    R"({"batchcomplete":"","query":{"search":[
        {"ns":0,"title":"测试条目一","snippet":"这是<Span class=\"searchmatch\">高亮</span>摘要"},
        {"ns":0,"title":"测试条目二","snippet":"第二个摘要"}]}})";

const char *kSearchMalformed = "{\"query\": broken";
const char *kPageHtml = "<html><head><title>ok</title></head><body><p>正文内容</p></body></html>";

QByteArray httpResponse(int status, const char *reason, const QByteArray &body)
{
    return QByteArray("HTTP/1.1 ") + QByteArray::number(status) + " " + reason +
           "\r\nContent-Type: text/html; charset=utf-8\r\n"
           "Content-Length: " + QByteArray::number(body.size()) +
           "\r\nConnection: close\r\n\r\n" + body;
}

/**
 * @brief 本地回环 HTTP 测试服务器：按路径路由固定响应，可记录命中与 UA。
 * A05 测试不依赖真实外网（docs/decisions/0005 §3）。
 */
class LoopbackServer : public QObject
{
    Q_OBJECT

public:
    bool start()
    {
        connect(&m_server, &QTcpServer::newConnection, this, &LoopbackServer::onNewConnection);
        return m_server.listen(QHostAddress::LocalHost);
    }

    QUrl url(const QString &path) const
    {
        return QUrl(QStringLiteral("http://127.0.0.1:%1%2")
                        .arg(m_server.serverPort()).arg(path));
    }

    QString baseUrl() const
    {
        return QStringLiteral("http://127.0.0.1:%1").arg(m_server.serverPort());
    }

    int hits(const QString &pathPrefix) const { return m_hits.value(pathPrefix); }

    void setSearchResponse(const QByteArray &body) { m_searchBody = body; }

signals:
    void requestSeen(QString path, QString userAgent);

private:
    void onNewConnection()
    {
        while (QTcpSocket *sock = m_server.nextPendingConnection())
        {
            connect(sock, &QTcpSocket::readyRead, this, [this, sock] { onReadyRead(sock); });
        }
    }

    void onReadyRead(QTcpSocket *sock)
    {
        m_bufs[sock] += sock->readAll();
        const QByteArray &buf = m_bufs[sock];
        if (!buf.contains("\r\n\r\n"))
            return; // 头部未完（GET 无 body，等头部即可）

        const QByteArray head = buf.left(buf.indexOf("\r\n\r\n"));
        const QList<QByteArray> lines = head.split('\n');
        QString path, ua;
        if (!lines.isEmpty())
        {
            const QByteArray reqLine = lines.first();
            const int sp1 = reqLine.indexOf(' ');
            const int sp2 = reqLine.lastIndexOf(' ');
            if (sp1 > 0 && sp2 > sp1)
                path = QString::fromUtf8(reqLine.mid(sp1 + 1, sp2 - sp1 - 1));
        }
        for (const QByteArray &line : lines)
        {
            // Qt 6 会把请求头名规范化为小写（user-agent），故大小写不敏感匹配。
            const QByteArray colon = line.mid(0, line.indexOf(':'));
            if (colon.compare("User-Agent", Qt::CaseInsensitive) == 0)
                ua = QString::fromUtf8(line.mid(line.indexOf(':') + 1).trimmed());
        }
        m_bufs.remove(sock);

        const int qmark = path.indexOf('?');
        const QString pathOnly = qmark >= 0 ? path.left(qmark) : path;
        m_hits[pathOnly] = m_hits.value(pathOnly) + 1;
        emit requestSeen(path, ua);

        // Provider 生成的条目 URL 前缀是 /wiki/（见 0005），测试路由同时接受 /page/ 与 /wiki/。
        QString route = pathOnly;
        if (route.startsWith(QStringLiteral("/wiki/")))
            route = QStringLiteral("/page/") + route.mid(QStringLiteral("/wiki/").size());

        if (pathOnly == QStringLiteral("/w/api.php"))
        {
            writeAndClose(sock, httpResponse(200, "OK", m_searchBody.isEmpty()
                                                        ? QByteArray(kSearchFixture)
                                                        : m_searchBody));
        }
        else if (route == QStringLiteral("/page/ok"))
        {
            writeAndClose(sock, httpResponse(200, "OK", QByteArray(kPageHtml)));
        }
        else if (route == QStringLiteral("/page/404"))
        {
            writeAndClose(sock, httpResponse(404, "Not Found", "nope"));
        }
        else if (route == QStringLiteral("/page/403"))
        {
            writeAndClose(sock, httpResponse(403, "Forbidden", "denied"));
        }
        else if (route == QStringLiteral("/page/429"))
        {
            writeAndClose(sock, httpResponse(429, "Too Many Requests", "slow down"));
        }
        else if (route == QStringLiteral("/page/500"))
        {
            writeAndClose(sock, httpResponse(500, "Internal Server Error", "boom"));
        }
        else if (route == QStringLiteral("/page/retry"))
        {
            if (m_hits.value(pathOnly) <= 2)
                writeAndClose(sock, httpResponse(500, "Internal Server Error", "flaky"));
            else
                writeAndClose(sock, httpResponse(200, "OK", "recovered"));
        }
        else if (route == QStringLiteral("/page/slow") || pathOnly == QStringLiteral("/slow"))
        {
            // 保持连接 1.2s 后才响应——用于超时/取消
            auto *timer = new QTimer(sock);
            timer->setSingleShot(true);
            connect(timer, &QTimer::timeout, this, [this, sock] {
                writeAndClose(sock, httpResponse(200, "OK", "finally"));
            });
            timer->start(1200);
        }
        else
        {
            writeAndClose(sock, httpResponse(404, "Not Found", "?"));
        }
    }

    void writeAndClose(QTcpSocket *sock, const QByteArray &resp)
    {
        connect(sock, &QTcpSocket::disconnected, sock, &QTcpSocket::deleteLater);
        sock->write(resp);
        sock->disconnectFromHost();
    }

    QTcpServer m_server;
    QHash<QTcpSocket *, QByteArray> m_bufs;
    QHash<QString, int> m_hits;
    QByteArray m_searchBody;
};
} // namespace

/**
 * @brief A05 网络采集测试：HTTP 状态、重试、超时、取消、UA、离线解析、采集落库。
 */
class TestNetwork : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    // 离线解析（无网络）
    void wikiParseFixture();
    void wikiParseMalformed();
    void wikiParseApiError();

    // HttpFetcher（回环服务器）
    void fetchStatusCodes();
    void fetchRetryRecovers();
    void fetchTimeout();
    void fetchCancel();
    void userAgentSent();

    // CollectService 全流程
    void collectSavesRawAndFailed();
    void collectDedupesByUrl();
    void collectSearchFailureEmitsFailed();
    void collectCancelPreservesPartial();

private:
    /// 每个采集用例使用独立主题，避免彼此的已插入 URL 互相干扰去重逻辑。
    qint64 newSubject(const QString &name)
    {
        qint64 id = 0;
        if (!m_subjects->create(name, QString(), QString(), &id).isOk())
            return -1; // 调用方用 subjectId<=0 会触发采集参数校验失败，测试随之暴露
        return id;
    }

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::SubjectService> m_subjects;
    std::unique_ptr<infra::ResourceRepository> m_resources;
    LoopbackServer m_server;
    qint64 m_subjectId = 0;
};

void TestNetwork::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    qRegisterMetaType<domain::AppError>("domain::AppError");
    QVERIFY(m_server.start());

    m_db = std::make_unique<infra::Database>();
    QVERIFY(m_db->open(m_dir.path() + QStringLiteral("/net-test.db")).isOk());
    m_subjects = std::make_unique<application::SubjectService>(*m_db);
    m_resources = std::make_unique<infra::ResourceRepository>(*m_db);
    QVERIFY(m_subjects->create(QStringLiteral("采集测试主题"), QString(), QString(), &m_subjectId).isOk());
}

void TestNetwork::wikiParseFixture()
{
    const domain::SearchResult r = infra::WikipediaSearchProvider::parseResponse(
        QByteArray(kSearchFixture), QStringLiteral("zh"), QStringLiteral("https://%1.wikipedia.org"));
    QVERIFY(r.error.isOk());
    QCOMPARE(r.items.size(), 2);
    QCOMPARE(r.items[0].title, QStringLiteral("测试条目一"));
    QVERIFY(r.items[0].url.startsWith(QStringLiteral("https://zh.wikipedia.org/wiki/")));
    QVERIFY(!r.items[0].snippet.contains('<')); // 高亮标签已剥
    QVERIFY(r.items[0].snippet.contains(QStringLiteral("高亮")));
}

void TestNetwork::wikiParseMalformed()
{
    const domain::SearchResult r = infra::WikipediaSearchProvider::parseResponse(
        QByteArray(kSearchMalformed), QStringLiteral("zh"), QStringLiteral("https://%1.wikipedia.org"));
    QVERIFY(!r.error.isOk());
    QCOMPARE(r.error.code(), domain::ErrorCode::InvalidArgument);
}

void TestNetwork::wikiParseApiError()
{
    const QByteArray body = R"({"error":{"code":"maxlag","info":"waiting for replication"}})";
    const domain::SearchResult r = infra::WikipediaSearchProvider::parseResponse(
        body, QStringLiteral("zh"), QStringLiteral("https://%1.wikipedia.org"));
    QVERIFY(!r.error.isOk());
    QVERIFY(r.error.message().contains(QStringLiteral("maxlag")));
}

void TestNetwork::fetchStatusCodes()
{
    infra::HttpFetcher fetcher(QStringLiteral("KnowledgeFlow/0.1.0 (test)"));
    const domain::CancelFlag cancel;

    const auto ok = fetcher.fetch(m_server.url(QStringLiteral("/page/ok")), 3000, cancel, 0, 0);
    QVERIFY(ok.error.isOk());
    QCOMPARE(ok.statusCode, 200);
    QVERIFY(ok.body.contains("正文内容"));

    for (const QString &p : {QStringLiteral("/page/404"), QStringLiteral("/page/403"),
                             QStringLiteral("/page/429"), QStringLiteral("/page/500")})
    {
        const auto resp = fetcher.fetch(m_server.url(p), 3000, cancel, 0, 0);
        QVERIFY2(!resp.error.isOk(), qPrintable(QStringLiteral("%1 must fail").arg(p)));
        QVERIFY2(resp.error.message().contains(p.mid(5)), // 状态码出现在错误消息里
                 qPrintable(resp.error.message()));
    }
}

void TestNetwork::fetchRetryRecovers()
{
    infra::HttpFetcher fetcher(QStringLiteral("KnowledgeFlow/0.1.0 (test)"));
    const domain::CancelFlag cancel;

    const auto resp = fetcher.fetch(m_server.url(QStringLiteral("/page/retry")), 3000,
                                    cancel, /*maxRetries*/ 3, /*backoff*/ 20);
    QVERIFY2(resp.error.isOk(), qPrintable(resp.error.message()));
    QCOMPARE(resp.statusCode, 200);
    QCOMPARE(m_server.hits(QStringLiteral("/page/retry")), 3); // 失败 2 次 + 成功 1 次
}

void TestNetwork::fetchTimeout()
{
    infra::HttpFetcher fetcher(QStringLiteral("KnowledgeFlow/0.1.0 (test)"));
    const domain::CancelFlag cancel;

    const auto resp = fetcher.fetch(m_server.url(QStringLiteral("/slow")), 150, cancel, 0, 0);
    QVERIFY(!resp.error.isOk());
    QVERIFY(resp.error.message().contains(QStringLiteral("timed out")));
}

void TestNetwork::fetchCancel()
{
    infra::HttpFetcher fetcher(QStringLiteral("KnowledgeFlow/0.1.0 (test)"));
    const domain::CancelFlag cancel;

    auto future = QtConcurrent::run([&fetcher, &cancel] {
        return fetcher.fetch(QUrl(QStringLiteral("http://127.0.0.1:1/unreachable")), 5000, cancel);
    });
    QTest::qWait(50);
    cancel.cancel();
    future.waitForFinished(); // Qt 6：取消后 abort 立即触发 finished，无参版本不会长时间阻塞
    QCOMPARE(future.result().error.code(), domain::ErrorCode::Cancelled);
}

void TestNetwork::userAgentSent()
{
    infra::HttpFetcher fetcher(QStringLiteral("KnowledgeFlow/0.1.0 (https://github.com/GT-l/KnowledgeFlow)"));
    // requestSeen 由回环服务器 emit；用 QSignalSpy 等待，避免依赖直连/队列时序。
    QSignalSpy spy(&m_server, &LoopbackServer::requestSeen);
    const domain::CancelFlag cancel;
    const auto resp = fetcher.fetch(m_server.url(QStringLiteral("/page/ok")), 3000, cancel, 0, 0);
    QVERIFY(resp.error.isOk());
    // fetch 内嵌事件循环会同步处理服务器回调，信号可能在 wait 之前已到达。
    if (spy.isEmpty())
        QVERIFY(spy.wait(3000));
    QVERIFY(spy.size() >= 1);
    const QString ua = spy.first().at(1).toString();
    QVERIFY2(ua.startsWith(QStringLiteral("KnowledgeFlow/")),
             qPrintable(QStringLiteral("UA='%1'").arg(ua)));
}

void TestNetwork::collectSavesRawAndFailed()
{
    const qint64 subjectId = newSubject(QStringLiteral("采集-成功与失败"));
    // fixture title → 条目 URL {base}/wiki/{title}：
    //   "ok"  → /wiki/ok  → 200（原始内容入库，status=raw）
    //   "404" → /wiki/404 → 404（失败记录入库，status=failed，error_message 含状态码）
    m_server.setSearchResponse(QByteArray(
        R"({"query":{"search":[{"title":"ok","snippet":"s1"},{"title":"404","snippet":"s2"}]}})"));

    infra::HttpFetcher fetcher(QStringLiteral("KnowledgeFlow/0.1.0 (test)"));
    infra::WikipediaSearchProvider provider(fetcher, m_server.baseUrl());
    application::CollectService service(fetcher, provider, *m_db, *m_resources);

    application::CollectRequest req;
    req.subjectId = subjectId;
    req.keyword = QStringLiteral("测试");
    req.maxResults = 2;
    req.minIntervalMs = 0;
    req.fetchTimeoutMs = 3000;

    QSignalSpy finishedSpy(&service, &application::CollectService::finished);
    QSignalSpy progressSpy(&service, &application::CollectService::progress);
    service.start(req);
    QVERIFY(finishedSpy.wait(15000));
    QCoreApplication::processEvents();

    QCOMPARE(finishedSpy.size(), 1);
    const auto args = finishedSpy.first();
    QCOMPARE(args.at(0).toInt(), 2); // saved（含失败记录）
    QCOMPARE(args.at(1).toInt(), 1); // failed
    QVERIFY(progressSpy.size() >= 1);

    QList<domain::Resource> rows;
    QVERIFY(m_resources->listBySubject(subjectId, &rows).isOk());
    QCOMPARE(rows.size(), 2);

    int rawCount = 0, failedCount = 0;
    for (const domain::Resource &r : rows)
    {
        QVERIFY(!r.fetchedAt.isEmpty());
        QCOMPARE(r.sourceName, QStringLiteral("Wikipedia"));
        if (r.status == domain::ResourceStatus::Raw)
        {
            ++rawCount;
            QVERIFY(r.content.contains("正文内容"));
            QCOMPARE(r.contentHash,
                     QString::fromLatin1(QCryptographicHash::hash(
                                             QByteArray(kPageHtml),
                                             QCryptographicHash::Sha256).toHex()));
        }
        else if (r.status == domain::ResourceStatus::Failed)
        {
            ++failedCount;
            QVERIFY(r.errorMessage.contains(QStringLiteral("404")));
        }
    }
    QCOMPARE(rawCount, 1);
    QCOMPARE(failedCount, 1);

    int rawInDb = 0;
    QVERIFY(m_resources->countByStatus(subjectId, domain::ResourceStatus::Raw, &rawInDb).isOk());
    QCOMPARE(rawInDb, 1);
}

void TestNetwork::collectDedupesByUrl()
{
    const qint64 subjectId = newSubject(QStringLiteral("采集-去重"));
    const QString existingUrl = m_server.baseUrl() + QStringLiteral("/wiki/ok");

    // 预置一条同 URL 资源，制造"已采集过"的状态
    domain::Resource seeded;
    seeded.subjectId = subjectId;
    seeded.title = QStringLiteral("ok");
    seeded.url = existingUrl;
    seeded.sourceName = QStringLiteral("Wikipedia");
    seeded.fetchedAt = infra::Database::nowIsoUtc();
    seeded.status = domain::ResourceStatus::Raw;
    seeded.content = QStringLiteral("pre-existing");
    qint64 seededId = 0;
    QVERIFY(m_resources->insert(seeded, &seededId).isOk());

    m_server.setSearchResponse(QByteArray(
        R"({"query":{"search":[{"title":"ok","snippet":"s1"}]}})"));

    infra::HttpFetcher fetcher(QStringLiteral("KnowledgeFlow/0.1.0 (test)"));
    infra::WikipediaSearchProvider provider(fetcher, m_server.baseUrl());
    application::CollectService service(fetcher, provider, *m_db, *m_resources);

    application::CollectRequest req;
    req.subjectId = subjectId;
    req.keyword = QStringLiteral("测试");
    req.maxResults = 1;
    req.minIntervalMs = 0;

    QSignalSpy finishedSpy(&service, &application::CollectService::finished);
    service.start(req);
    QVERIFY(finishedSpy.wait(15000));
    const auto args = finishedSpy.first();
    QCOMPARE(args.at(0).toInt(), 0); // 同主题 URL 已存在 → 跳过，不新增

    QList<domain::Resource> rows;
    QVERIFY(m_resources->listBySubject(subjectId, &rows).isOk());
    QCOMPARE(rows.size(), 1); // 仍只有预置的那条
    QCOMPARE(rows.first().content, QStringLiteral("pre-existing")); // 未被覆盖
}

void TestNetwork::collectSearchFailureEmitsFailed()
{
    const qint64 subjectId = newSubject(QStringLiteral("采集-搜索失败"));
    m_server.setSearchResponse(QByteArray(kSearchMalformed));

    infra::HttpFetcher fetcher(QStringLiteral("KnowledgeFlow/0.1.0 (test)"));
    infra::WikipediaSearchProvider provider(fetcher, m_server.baseUrl());
    application::CollectService service(fetcher, provider, *m_db, *m_resources);

    application::CollectRequest req;
    req.subjectId = subjectId;
    req.keyword = QStringLiteral("测试");
    req.minIntervalMs = 0;

    QSignalSpy failedSpy(&service, &application::CollectService::failed);
    service.start(req);
    QVERIFY(failedSpy.wait(15000));
    QVERIFY(failedSpy.size() >= 1);

    QList<domain::Resource> rows;
    QVERIFY(m_resources->listBySubject(subjectId, &rows).isOk());
    // 搜索整体失败：不发 finished、不落任何资源行（不伪造成功）
    QCOMPARE(rows.size(), 0);
}

void TestNetwork::collectCancelPreservesPartial()
{
    const qint64 subjectId = newSubject(QStringLiteral("采集-取消保留"));
    m_server.setSearchResponse(QByteArray(
        R"({"query":{"search":[{"title":"ok","snippet":"s1"},{"title":"slow","snippet":"s2"}]}})"));

    infra::HttpFetcher fetcher(QStringLiteral("KnowledgeFlow/0.1.0 (test)"));
    infra::WikipediaSearchProvider provider(fetcher, m_server.baseUrl());
    application::CollectService service(fetcher, provider, *m_db, *m_resources);

    application::CollectRequest req;
    req.subjectId = subjectId;
    req.keyword = QStringLiteral("测试");
    req.maxResults = 2;
    req.minIntervalMs = 0;
    req.fetchTimeoutMs = 10000; // 不超时，靠取消中断 /slow

    QSignalSpy cancelledSpy(&service, &application::CollectService::cancelled);
    service.start(req);
    QTest::qWait(300); // 第一条（快）已完成抓取，第二条在 /slow 上
    service.cancel();
    QVERIFY(cancelledSpy.wait(15000));

    const auto args = cancelledSpy.first();
    QCOMPARE(args.at(0).toInt(), 1); // 已完成的第一条保留落库

    QList<domain::Resource> rows;
    QVERIFY(m_resources->listBySubject(subjectId, &rows).isOk());
    QCOMPARE(rows.size(), 1); // 只有第一条 ok 落库，slow 未被保存为成功
    QCOMPARE(rows.first().status, domain::ResourceStatus::Raw);
}

QTEST_MAIN(TestNetwork)
#include "test_network.moc"
