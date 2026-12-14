#include <QtTest/QtTest>

#include <QEventLoop>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QSignalSpy>
#include <QSqlQuery>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>

#include <memory>

#include "Application/AcquisitionJob.h"
#include "Application/CollectResourcesUseCase.h"
#include "Domain/AppPaths.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/HttpFetcher.h"
#include "Infrastructure/ResourceRepository.h"
#include "Infrastructure/WikipediaSearchProvider.h"

using namespace kf;

namespace
{

QByteArray reasonPhrase(int status)
{
    switch (status)
    {
    case 200: return "OK";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 429: return "Too Many Requests";
    case 500: return "Internal Server Error";
    default: return "Status";
    }
}

/// 固定响应的本地 HTTP 服务；测试永不访问外部网络。
class FakeHttpServer : public QTcpServer
{
public:
    enum class Mode { Respond, Silent };

    void respondWith(int status, const QByteArray &body,
                     const QByteArray &contentType = "text/html; charset=utf-8")
    {
        m_status = status;
        m_body = body;
        m_contentType = contentType;
        m_mode = Mode::Respond;
    }

    void goSilent() { m_mode = Mode::Silent; }

    quint16 port() const { return serverPort(); }
    int requestCount() const { return m_requestCount; }

protected:
    void incomingConnection(qintptr handle) override
    {
        QTcpSocket *socket = new QTcpSocket(this);
        socket->setSocketDescriptor(handle);
        ++m_requestCount;

        if (m_mode == Mode::Silent)
            return; // 接受连接但不响应，用于超时测试

        connect(socket, &QTcpSocket::readyRead, socket, [this, socket]() {
            if (socket->property("kfReplied").toBool())
                return;
            if (!socket->canReadLine())
                return;
            while (socket->canReadLine())
                socket->readLine();
            socket->setProperty("kfReplied", true);

            QByteArray response;
            response += "HTTP/1.1 " + QByteArray::number(m_status) + " " +
                        reasonPhrase(m_status) + "\r\n";
            response += "Content-Type: " + m_contentType + "\r\n";
            response += "Content-Length: " + QByteArray::number(m_body.size()) + "\r\n";
            response += "Connection: close\r\n\r\n";
            response += m_body;
            socket->write(response);
            socket->flush();
            socket->disconnectFromHost();
        });
    }

private:
    int m_status = 200;
    QByteArray m_body = "<html><head><title>t</title></head><body>mutex content</body></html>";
    QByteArray m_contentType = "text/html; charset=utf-8";
    Mode m_mode = Mode::Respond;
    int m_requestCount = 0;
};

class FakeProvider : public domain::ISearchProvider
{
public:
    QString name() const override { return QStringLiteral("Fixture"); }

    domain::AppError search(const domain::SearchRequest &,
                            domain::CancellationToken token,
                            QList<domain::SearchResultItem> *out) const override
    {
        if (!out)
            return domain::AppError(domain::ErrorCode::InvalidArgument, QStringLiteral("null out"));
        *out = m_results;
        if (token.isCancelled())
            return domain::AppError(domain::ErrorCode::UserCancelled, QStringLiteral("cancelled"));
        if (!m_error.isOk())
            return m_error;
        return domain::AppError::ok();
    }

    QList<domain::SearchResultItem> m_results;
    domain::AppError m_error;
};

domain::SearchRequest makeRequest(qint64 subjectId, const QString &keyword = QStringLiteral("mutex"))
{
    domain::SearchRequest request;
    request.subjectId = subjectId;
    request.keyword = keyword;
    request.language = QStringLiteral("zh");
    request.maxResults = 10;
    return request;
}

domain::AcquisitionOptions fastOptions()
{
    domain::AcquisitionOptions options;
    options.retry.maxRetries = 0;
    options.retry.retryDelayMs = 0;
    options.retry.minIntervalMs = 0;
    options.http.timeoutMs = 3000;
    return options;
}

QUrl serverUrl(FakeHttpServer &server, const QString &path = QStringLiteral("/article"))
{
    return QUrl(QStringLiteral("http://127.0.0.1:%1%2").arg(server.port()).arg(path));
}

} // namespace

/**
 * @brief A05 采集管线测试：HTTP 状态、超时/取消、重试上限、进度事件、
 *        来源与采集时间持久化、URL/内容去重、搜索 Provider fixture。
 */
class TestAcquisition : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void fetch200SavesRealSource();
    void httpStatusesAreExplicitAndPersisted();
    void timeoutAndCancelAreDistinguished();
    void retryHasUpperBound();
    void duplicateUrlAndContentAreSkipped();
    // ---- FIX-03 F-19：唯一索引兜底并发/竞态，二次保存返回 AlreadyExists ----
    void duplicateUrlSaveReturnsAlreadyExists();
    void emptyBodyIsNotSuccess();
    void nonUtf8FailsExplicitly();
    void wikipediaProviderParsesFixture();
    void asyncJobEmitsProgressAndFinish();
    // ---- FIX-04 F-31：采集中销毁 Job 不崩溃且后台有界结束 ----
    void jobDestructionDuringCollectIsBounded();
    // ---- FIX-05 F-36：超大响应按容量错误中止，不读满内存 ----
    void oversizedResponseFailsWithCapacityError();

private:
    qint64 newSubject(const QString &name);
    int countResources(qint64 subjectId, const QString &status);
    QString firstError(qint64 subjectId);

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<infra::ResourceRepository> m_repo;
    int m_subjectSeq = 0;
};

void TestAcquisition::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>();
    QVERIFY(m_db->open(m_dir.path() + QStringLiteral("/acquisition-test.db")).isOk());
    m_repo = std::make_unique<infra::ResourceRepository>(*m_db);
}

qint64 TestAcquisition::newSubject(const QString &name)
{
    QSqlQuery q(m_db->connection());
    const bool ok = q.prepare(QStringLiteral(
        "INSERT INTO subjects (name,keyword,description,status,created_at,updated_at) "
        "VALUES (:name,'','','active',:ts,:ts)"));
    Q_ASSERT(ok);
    Q_UNUSED(ok);
    q.bindValue(QStringLiteral(":name"), name);
    q.bindValue(QStringLiteral(":ts"), infra::Database::nowIsoUtc());
    if (!q.exec())
        return 0;
    return q.lastInsertId().toLongLong();
}

int TestAcquisition::countResources(qint64 subjectId, const QString &status)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral("SELECT COUNT(*) FROM resources WHERE subject_id=:s AND status=:st"));
    q.bindValue(QStringLiteral(":s"), subjectId);
    q.bindValue(QStringLiteral(":st"), status);
    if (!q.exec() || !q.next())
        return -1;
    return q.value(0).toInt();
}

QString TestAcquisition::firstError(qint64 subjectId)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "SELECT error_message FROM resources WHERE subject_id=:s ORDER BY id DESC LIMIT 1"));
    q.bindValue(QStringLiteral(":s"), subjectId);
    if (!q.exec() || !q.next())
        return QString();
    return q.value(0).toString();
}

void TestAcquisition::fetch200SavesRealSource()
{
    FakeHttpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    server.respondWith(200, "<html><body>mutex is a lock</body></html>");

    const qint64 subjectId = newSubject(QStringLiteral("A05-200-%1").arg(++m_subjectSeq));
    QVERIFY(subjectId > 0);

    FakeProvider provider;
    domain::SearchResultItem item;
    item.title = QStringLiteral("Mutex 百科");
    item.url = serverUrl(server);
    item.sourceName = QStringLiteral("Fixture");
    item.author = QStringLiteral("本地测试");
    item.publishedAt = QStringLiteral("2026-01-02T00:00:00.000Z");
    provider.m_results.append(item);

    application::CollectResourcesUseCase useCase(provider, *m_repo, fastOptions());
    QList<domain::AcquisitionProgress> progresses;
    application::CollectResourcesUseCase::Result result;
    const domain::AppError error = useCase.collect(
        makeRequest(subjectId), domain::CancellationToken(),
        [&](const domain::AcquisitionProgress &p) { progresses.append(p); }, &result);

    QVERIFY2(error.isOk(), qPrintable(error.message()));
    QCOMPARE(result.saved, 1);
    QCOMPARE(result.failed, 0);
    QCOMPARE(result.resourceIds.size(), 1);
    QVERIFY(!result.taskId.isEmpty());
    QVERIFY(progresses.size() >= 4);
    QCOMPARE(progresses.first().stage, domain::AcquisitionStage::Queued);
    QCOMPARE(progresses.last().stage, domain::AcquisitionStage::Completed);

    QList<domain::ResourceRecord> records;
    QVERIFY(m_repo->listBySubject(subjectId, &records).isOk());
    QCOMPARE(records.size(), 1);
    QCOMPARE(records.first().title, item.title);
    QCOMPARE(records.first().url, item.url.toString());
    QCOMPARE(records.first().sourceName, item.sourceName);
    QCOMPARE(records.first().author, item.author);
    QCOMPARE(records.first().publishedAt, item.publishedAt);
    QCOMPARE(records.first().language, QStringLiteral("zh"));
    QCOMPARE(records.first().status, QStringLiteral("raw"));
    QVERIFY(!records.first().fetchedAt.isEmpty());
    QVERIFY(!records.first().contentHash.isEmpty());
    QVERIFY(records.first().content.contains(QStringLiteral("mutex")));
}

void TestAcquisition::httpStatusesAreExplicitAndPersisted()
{
    const int statuses[] = {403, 404, 429, 500};
    for (int status : statuses)
    {
        FakeHttpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        server.respondWith(status, QStringLiteral("blocked").toUtf8());

        const qint64 subjectId =
            newSubject(QStringLiteral("A05-HTTP-%1-%2").arg(status).arg(++m_subjectSeq));
        QVERIFY(subjectId > 0);

        infra::HttpFetcher fetcher(fastOptions().http);
        infra::FetchedContent fetched;
        const domain::AppError direct = fetcher.fetch(serverUrl(server),
                                                      domain::CancellationToken(), &fetched);
        QCOMPARE(direct.code(), domain::ErrorCode::HttpStatusError);
        QCOMPARE(direct.statusCode(), status);

        FakeProvider provider;
        domain::SearchResultItem item;
        item.title = QStringLiteral("blocked page");
        item.url = serverUrl(server);
        item.sourceName = QStringLiteral("Fixture");
        provider.m_results.append(item);

        application::CollectResourcesUseCase useCase(provider, *m_repo, fastOptions());
        application::CollectResourcesUseCase::Result result;
        const domain::AppError error = useCase.collect(
            makeRequest(subjectId), domain::CancellationToken(), nullptr, &result);

        QVERIFY2(error.isOk(), qPrintable(error.message()));
        QCOMPARE(result.saved, 0);
        QCOMPARE(result.failed, 1);
        QCOMPARE(countResources(subjectId, QStringLiteral("failed")), 1);
        QCOMPARE(countResources(subjectId, QStringLiteral("raw")), 0);
        QVERIFY(firstError(subjectId).contains(QString::number(status)));
    }
}

void TestAcquisition::timeoutAndCancelAreDistinguished()
{
    FakeHttpServer silent;
    QVERIFY(silent.listen(QHostAddress::LocalHost, 0));
    silent.goSilent();

    domain::AcquisitionOptions options = fastOptions();
    options.http.timeoutMs = 120;
    infra::HttpFetcher fetcher(options.http);
    infra::FetchedContent fetched;
    const domain::AppError timeoutError = fetcher.fetch(serverUrl(silent),
                                                        domain::CancellationToken(), &fetched);
    QCOMPARE(timeoutError.code(), domain::ErrorCode::NetworkError);
    QVERIFY(timeoutError.message().contains(QStringLiteral("timeout")));

    FakeHttpServer normal;
    QVERIFY(normal.listen(QHostAddress::LocalHost, 0));
    normal.respondWith(200, "<html>ok</html>");
    domain::CancellationToken token;
    token.cancel();
    const domain::AppError cancelError = fetcher.fetch(serverUrl(normal), token, &fetched);
    QCOMPARE(cancelError.code(), domain::ErrorCode::UserCancelled);

    const qint64 subjectId = newSubject(QStringLiteral("A05-CANCEL-%1").arg(++m_subjectSeq));
    FakeProvider provider;
    domain::SearchResultItem item;
    item.title = QStringLiteral("cancel");
    item.url = serverUrl(normal);
    provider.m_results.append(item);
    application::CollectResourcesUseCase useCase(provider, *m_repo, fastOptions());
    application::CollectResourcesUseCase::Result result;
    const domain::AppError collectError = useCase.collect(makeRequest(subjectId), token,
                                                          nullptr, &result);
    QCOMPARE(collectError.code(), domain::ErrorCode::UserCancelled);
}

void TestAcquisition::retryHasUpperBound()
{
    FakeHttpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    server.respondWith(500, QStringLiteral("temporary failure").toUtf8());

    const qint64 subjectId = newSubject(QStringLiteral("A05-RETRY-%1").arg(++m_subjectSeq));
    domain::AcquisitionOptions options = fastOptions();
    options.retry.maxRetries = 2;
    options.retry.retryDelayMs = 10;

    FakeProvider provider;
    domain::SearchResultItem item;
    item.title = QStringLiteral("retry");
    item.url = serverUrl(server);
    provider.m_results.append(item);

    application::CollectResourcesUseCase useCase(provider, *m_repo, options);
    application::CollectResourcesUseCase::Result result;
    QVERIFY(useCase.collect(makeRequest(subjectId), domain::CancellationToken(),
                            nullptr, &result).isOk());
    QCOMPARE(server.requestCount(), 3); // 首次 + 2 次重试，不多不少
    QCOMPARE(result.failed, 1);
    QCOMPARE(countResources(subjectId, QStringLiteral("failed")), 1);
}

void TestAcquisition::duplicateUrlAndContentAreSkipped()
{
    FakeHttpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    server.respondWith(200, "<html><body>same content</body></html>");

    const qint64 subjectId = newSubject(QStringLiteral("A05-DEDUP-%1").arg(++m_subjectSeq));
    FakeProvider provider;
    domain::SearchResultItem item;
    item.title = QStringLiteral("first");
    item.url = serverUrl(server, QStringLiteral("/a"));
    provider.m_results.append(item);

    application::CollectResourcesUseCase useCase(provider, *m_repo, fastOptions());
    application::CollectResourcesUseCase::Result first;
    QVERIFY(useCase.collect(makeRequest(subjectId), domain::CancellationToken(),
                            nullptr, &first).isOk());
    QCOMPARE(first.saved, 1);
    QCOMPARE(server.requestCount(), 1);

    application::CollectResourcesUseCase::Result second;
    QVERIFY(useCase.collect(makeRequest(subjectId), domain::CancellationToken(),
                            nullptr, &second).isOk());
    QCOMPARE(second.saved, 0);
    QCOMPARE(second.skipped, 1);
    QCOMPARE(server.requestCount(), 1); // URL 命中后不再下载

    provider.m_results.clear();
    item.title = QStringLiteral("mirror");
    item.url = serverUrl(server, QStringLiteral("/b"));
    provider.m_results.append(item);

    application::CollectResourcesUseCase::Result third;
    QVERIFY(useCase.collect(makeRequest(subjectId), domain::CancellationToken(),
                            nullptr, &third).isOk());
    QCOMPARE(third.saved, 0);
    QCOMPARE(third.skipped, 1);
    QCOMPARE(server.requestCount(), 2); // 下载后发现内容哈希重复
    QCOMPARE(countResources(subjectId, QStringLiteral("raw")), 1);
}

void TestAcquisition::emptyBodyIsNotSuccess()
{
    FakeHttpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    server.respondWith(200, QByteArray());

    const qint64 subjectId = newSubject(QStringLiteral("A05-EMPTY-%1").arg(++m_subjectSeq));
    FakeProvider provider;
    domain::SearchResultItem item;
    item.title = QStringLiteral("empty");
    item.url = serverUrl(server);
    provider.m_results.append(item);

    application::CollectResourcesUseCase useCase(provider, *m_repo, fastOptions());
    application::CollectResourcesUseCase::Result result;
    QVERIFY(useCase.collect(makeRequest(subjectId), domain::CancellationToken(),
                            nullptr, &result).isOk());
    QCOMPARE(result.saved, 0);
    QCOMPARE(result.failed, 1);
    QCOMPARE(countResources(subjectId, QStringLiteral("raw")), 0);
    QVERIFY(firstError(subjectId).contains(QStringLiteral("empty")));
}

void TestAcquisition::nonUtf8FailsExplicitly()
{
    FakeHttpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    server.respondWith(200, QByteArray::fromHex("d6d0cec4"),
                       "text/html; charset=gb18030");

    const qint64 subjectId = newSubject(QStringLiteral("A05-ENC-%1").arg(++m_subjectSeq));
    FakeProvider provider;
    domain::SearchResultItem item;
    item.title = QStringLiteral("gbk");
    item.url = serverUrl(server);
    provider.m_results.append(item);

    application::CollectResourcesUseCase useCase(provider, *m_repo, fastOptions());
    application::CollectResourcesUseCase::Result result;
    QVERIFY(useCase.collect(makeRequest(subjectId), domain::CancellationToken(),
                            nullptr, &result).isOk());
    QCOMPARE(result.saved, 0);
    QCOMPARE(result.failed, 1);
    QVERIFY(firstError(subjectId).contains(QStringLiteral("charset")));
    QCOMPARE(countResources(subjectId, QStringLiteral("raw")), 0);
}

void TestAcquisition::wikipediaProviderParsesFixture()
{
    FakeHttpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    const QByteArray json =
        "{\"query\":{\"search\":["
        "{\"title\":\"Mutex\",\"snippet\":\"<span class=\\\"searchmatch\\\">mutex</span> 是锁\"},"
        "{\"title\":\"Thread\",\"snippet\":\"thread &amp; join\"}]}}";
    server.respondWith(200, json, "application/json; charset=utf-8");

    const QString endpoint = QStringLiteral("http://127.0.0.1:%1/api.php").arg(server.port());
    infra::WikipediaSearchProvider provider(fastOptions(), endpoint);
    QCOMPARE(provider.name(), QStringLiteral("Wikipedia"));

    QList<domain::SearchResultItem> results;
    const domain::AppError error = provider.search(makeRequest(0, QStringLiteral("mutex")),
                                                   domain::CancellationToken(), &results);
    QVERIFY2(error.isOk(), qPrintable(error.message()));
    QCOMPARE(results.size(), 2);
    QCOMPARE(results.first().title, QStringLiteral("Mutex"));
    QCOMPARE(results.first().sourceName, QStringLiteral("Wikipedia"));
    QCOMPARE(results.first().snippet, QStringLiteral("mutex 是锁"));
    QVERIFY(results.first().url.toString().startsWith(QStringLiteral("https://en.wikipedia.org/wiki/")));
    QCOMPARE(results.at(1).snippet, QStringLiteral("thread & join"));
}

void TestAcquisition::asyncJobEmitsProgressAndFinish()
{
    FakeHttpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    server.respondWith(200, "<html><body>async worker</body></html>");

    const qint64 subjectId = newSubject(QStringLiteral("A05-ASYNC-%1").arg(++m_subjectSeq));
    FakeProvider provider;
    domain::SearchResultItem item;
    item.title = QStringLiteral("async");
    item.url = serverUrl(server);
    provider.m_results.append(item);

    application::CollectResourcesUseCase useCase(provider, *m_repo, fastOptions());
    application::AcquisitionJob job(useCase);

    QSignalSpy progressSpy(&job, &application::AcquisitionJob::progress);
    QSignalSpy finishedSpy(&job, &application::AcquisitionJob::finished);
    job.start(makeRequest(subjectId));

    QTRY_VERIFY_WITH_TIMEOUT(finishedSpy.count() == 1, 5000);
    QVERIFY(progressSpy.count() >= 3);
    const QList<QVariant> args = finishedSpy.takeFirst();
    QCOMPARE(args.at(0).toInt(), static_cast<int>(domain::ErrorCode::NoError));
    QCOMPARE(args.at(3).toInt(), 1);
    QCOMPARE(args.at(4).toInt(), 0);
    QCOMPARE(args.at(5).toInt(), 0);
    QCOMPARE(countResources(subjectId, QStringLiteral("raw")), 1);
}

void TestAcquisition::duplicateUrlSaveReturnsAlreadyExists()
{
    // FIX-03 F-19：数据库唯一索引是去重的最终裁判；先查后插的竞态被消除。
    const qint64 subjectId = newSubject(QStringLiteral("F19-DEDUP-%1").arg(++m_subjectSeq));

    domain::ResourceRecord rec;
    rec.subjectId = subjectId;
    rec.title = QStringLiteral("first");
    rec.url = QStringLiteral("https://example.test/f19-page");
    rec.content = QStringLiteral("unique content body");
    rec.status = QStringLiteral("raw");

    qint64 firstId = 0;
    QVERIFY2(m_repo->save(rec, &firstId).isOk(), "first save must succeed");
    QVERIFY(firstId > 0);

    domain::ResourceRecord dup = rec;
    dup.title = QStringLiteral("mirror");
    qint64 secondId = 0;
    const domain::AppError err = m_repo->save(dup, &secondId);
    QCOMPARE(err.code(), domain::ErrorCode::AlreadyExists);
    QCOMPARE(secondId, qint64(0));
    QCOMPARE(countResources(subjectId, QStringLiteral("raw")), 1);
}

void TestAcquisition::jobDestructionDuringCollectIsBounded()
{
    // FIX-04 F-31：旧实现在工作线程读 QPointer<Job> 并把裸用例指针捕获进 lambda，
    // 析构只 cancel 不等待。这里在采集中直接销毁 Job：
    // 不得崩溃、不得悬挂，析构必须有界返回。
    FakeHttpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    server.goSilent(); // 永不响应：模拟慢网络，让采集仍在进行

    const qint64 subjectId = newSubject(QStringLiteral("F31-ASYNC-%1").arg(++m_subjectSeq));
    FakeProvider provider;
    domain::SearchResultItem item;
    item.title = QStringLiteral("slow");
    item.url = serverUrl(server);
    provider.m_results.append(item);

    application::CollectResourcesUseCase useCase(provider, *m_repo, fastOptions());
    QElapsedTimer timer;
    timer.start();
    {
        application::AcquisitionJob job(useCase);
        job.start(makeRequest(subjectId));
        QTest::qWait(60); // 让后台任务真正跑起来
    } // 析构点：必须取消 + 有界等待
    const qint64 elapsed = timer.elapsed();
    QVERIFY2(elapsed < 8000,
             qPrintable(QStringLiteral("shutdown must be bounded, took %1 ms").arg(elapsed)));
    // 慢响应不该被记成成功资料
    QCOMPARE(countResources(subjectId, QStringLiteral("raw")), 0);
}

void TestAcquisition::oversizedResponseFailsWithCapacityError()
{
    // FIX-05 F-36：旧实现先把整个响应读进内存再比对 maxBytes，
    // 上限形同虚设（一个 2GB 的响应会先把进程撑爆）。
    // 现在 readyRead 边读边累计，超限立即 abort 并返回 OutOfCapacity。
    FakeHttpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    const QByteArray big(2 * 1024 * 1024, 'x'); // 2MB
    server.respondWith(200, big);

    domain::AcquisitionOptions options = fastOptions();
    options.http.maxBytes = 64 * 1024; // 64KB 上限
    infra::HttpFetcher fetcher(options.http);
    infra::FetchedContent fetched;
    const domain::AppError err =
        fetcher.fetch(serverUrl(server), domain::CancellationToken(), &fetched);

    QCOMPARE(err.code(), domain::ErrorCode::OutOfCapacity);
    QVERIFY2(err.message().contains(QStringLiteral("65536")),
             qPrintable(err.message()));
    QVERIFY2(fetched.raw.size() < big.size(),
             "oversized body must be aborted before it is fully buffered");
}

QTEST_MAIN(TestAcquisition)
#include "test_acquisition.moc"
