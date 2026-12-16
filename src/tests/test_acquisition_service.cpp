#include <QtTest/QtTest>

#include <QHash>
#include <QHostAddress>
#include <QSqlError>
#include <QSqlQuery>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QUrl>

#include <memory>

#include "Application/AcquisitionService.h"
#include "Application/KnowledgeService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Domain/Subject.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/KnowledgeRepository.h"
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
    case 404: return "Not Found";
    case 500: return "Internal Server Error";
    default: return "Status";
    }
}

/// 本地 fixture HTTP 服务：按路径返回搜索 JSON / HTML 页面，测试永不访问外部网络。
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
            // E10：优先按 path|action 精确匹配（search/suggest/expand 同为 /w/api.php），回退到 path。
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

/// E10：维基 action=parse&prop=sections|links 的 fixture 响应（含层级章节 + ns=14 噪声 + 自身 + 重复）。
const char *kExpandJson =
    "{\"parse\":{\"title\":\"互斥锁\",\"pageid\":1,"
    "\"sections\":["
    "{\"toclevel\":1,\"level\":\"2\",\"line\":\"概述\",\"number\":\"1\",\"index\":\"1\"},"
    "{\"toclevel\":2,\"level\":\"3\",\"line\":\"类型\",\"number\":\"1.1\",\"index\":\"2\"},"
    "{\"toclevel\":1,\"level\":\"2\",\"line\":\"实现\",\"number\":\"2\",\"index\":\"3\"}],"
    "\"links\":["
    "{\"*\":\"信号量\",\"ns\":0,\"exists\":\"\"},"
    "{\"*\":\"自旋锁\",\"ns\":0,\"exists\":\"\"},"
    "{\"*\":\"分类:同步\",\"ns\":14,\"exists\":\"\"},"
    "{\"*\":\"互斥锁\",\"ns\":0,\"exists\":\"\"},"
    "{\"*\":\"信号量\",\"ns\":0,\"exists\":\"\"}]}}";

const char *kMutexOutlineHtml =
    "<html><head><title>互斥锁 - 测试百科</title></head><body>"
    "<h1>互斥锁</h1>"
    "<p>互斥锁是线程同步机制，保护共享数据避免数据竞争。</p>"
    "<h2>概述</h2>"
    "<p>互斥锁让同一时刻只有一个线程进入临界区。</p>"
    "<h2>实现</h2>"
    "<p>互斥锁通常由操作系统内核或原子指令实现。</p>"
    "</body></html>";

} // namespace

/**
 * @brief E04 联网获取知识链路（L2）：搜索 → 抓取所选 → 解析 → 候选知识点。
 *
 * 全部使用本地 fixture HTTP 服务，不访问真实外网；验证去重、失败落库、
 * 候选保护与归档主题门禁。
 */
class TestAcquisitionService : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void searchReturnsResultsFromFixture();
    void suggestKeywordsReturnsRefinedWordsFromOpensearch();
    void suggestKeywordsRejectsInvalidAndArchived();
    void suggestKeywordsReportsFailureHonestly();
    void expandReturnsSectionsAndLinksFromArticle();
    void expandRejectsInvalidAndArchived();
    void expandReportsSourceFailureHonestly();
    void collectExpandedBuildsKnowledgeTree();
    void collectSelectedSavesParsesAndBuildsCandidates();
    void recollectSkipsDuplicatesAndProtectsConfirmed();
    void partialFailureIsReportedAndPersisted();
    void parseFailureIsReportedNotHidden();
    void archivedSubjectCannotSearchOrCollect();
    void invalidInputsAreRejected();

    // ---- E11-A：Provider 元数据 / 能力 / 默认健康检查 ----
    void providerMetadataDeclaresSourceAndCapabilities();

private:
    qint64 newSubject(const QString &name);
    domain::AcquisitionOptions fastOptions() const;
    std::unique_ptr<application::AcquisitionService> newService(const FixtureServer &server) const;
    void installStandardRoutes(FixtureServer &server) const;
    int countResources(qint64 subjectId, const QString &status) const;
    int countSegments(qint64 subjectId) const;
    QString latestResourceError(qint64 subjectId) const;

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::SubjectService> m_subjects;
    std::unique_ptr<infra::KnowledgeRepository> m_knowledgeRepo;
    int m_seq = 0;
};

void TestAcquisitionService::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>(QStringLiteral("kf-acquisition-service-test"));
    QVERIFY2(m_db->open(m_dir.path() + QStringLiteral("/acquisition-service-test.db")).isOk(),
             "test database must open");
    m_subjects = std::make_unique<application::SubjectService>(*m_db);
    m_knowledgeRepo = std::make_unique<infra::KnowledgeRepository>(*m_db);
}

qint64 TestAcquisitionService::newSubject(const QString &name)
{
    qint64 id = 0;
    const domain::AppError err = m_subjects->create(name, QString(), QString(), &id);
    return err.isOk() ? id : 0;
}

domain::AcquisitionOptions TestAcquisitionService::fastOptions() const
{
    domain::AcquisitionOptions options;
    options.retry.maxRetries = 0;
    options.retry.retryDelayMs = 0;
    options.retry.minIntervalMs = 0;
    options.http.timeoutMs = 3000;
    return options;
}

std::unique_ptr<application::AcquisitionService>
TestAcquisitionService::newService(const FixtureServer &server) const
{
    const QString endpoint =
        QStringLiteral("http://127.0.0.1:%1/w/api.php").arg(server.serverPort());
    const QString base = QStringLiteral("http://127.0.0.1:%1/wiki").arg(server.serverPort());
    return std::make_unique<application::AcquisitionService>(*m_db, endpoint, base, fastOptions());
}

void TestAcquisitionService::installStandardRoutes(FixtureServer &server) const
{
    const QByteArray json =
        "{\"query\":{\"search\":["
        "{\"title\":\"互斥锁\",\"snippet\":\"<span class=\\\"searchmatch\\\">互斥锁</span> 是同步机制\"},"
        "{\"title\":\"信号量\",\"snippet\":\"信号量 &amp; 互斥锁\"}]}}";
    server.setRoute(QStringLiteral("/w/api.php"), 200, json,
                    "application/json; charset=utf-8");
    server.setRoute(QStringLiteral("/wiki/互斥锁"), 200, QByteArray(kMutexHtml));
    server.setRoute(QStringLiteral("/wiki/信号量"), 200, QByteArray(kSemaphoreHtml));
}

int TestAcquisitionService::countResources(qint64 subjectId, const QString &status) const
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral("SELECT COUNT(*) FROM resources WHERE subject_id=:s AND status=:st"));
    q.bindValue(QStringLiteral(":s"), subjectId);
    q.bindValue(QStringLiteral(":st"), status);
    if (!q.exec() || !q.next())
        return -1;
    return q.value(0).toInt();
}

int TestAcquisitionService::countSegments(qint64 subjectId) const
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "SELECT COUNT(*) FROM resource_segments rs JOIN resources r ON r.id=rs.resource_id "
        "WHERE r.subject_id=:s"));
    q.bindValue(QStringLiteral(":s"), subjectId);
    if (!q.exec() || !q.next())
        return -1;
    return q.value(0).toInt();
}

QString TestAcquisitionService::latestResourceError(qint64 subjectId) const
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "SELECT error_message FROM resources WHERE subject_id=:s ORDER BY id DESC LIMIT 1"));
    q.bindValue(QStringLiteral(":s"), subjectId);
    if (!q.exec() || !q.next())
        return QString();
    return q.value(0).toString();
}

void TestAcquisitionService::searchReturnsResultsFromFixture()
{
    FixtureServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    installStandardRoutes(server);

    const qint64 subjectId = newSubject(QStringLiteral("E04 搜索主题 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);
    auto service = newService(server);

    QList<domain::SearchResultItem> results;
    const domain::AppError err =
        service->search(subjectId, QStringLiteral("互斥锁"), 5, &results);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(results.size(), 2);
    QCOMPARE(results.first().title, QStringLiteral("互斥锁"));
    QCOMPARE(results.first().sourceName, QStringLiteral("Wikipedia"));
    QCOMPARE(results.first().snippet, QStringLiteral("互斥锁 是同步机制"));
    QVERIFY2(results.first().url.toString().startsWith(
                 QStringLiteral("http://127.0.0.1:%1/wiki/").arg(server.serverPort())),
             qPrintable(results.first().url.toString()));
    QCOMPARE(results.at(1).snippet, QStringLiteral("信号量 & 互斥锁"));

    // 搜索只预览，不落任何资料或知识点。
    QCOMPARE(countResources(subjectId, QStringLiteral("raw")), 0);
    QCOMPARE(countResources(subjectId, QStringLiteral("cleaned")), 0);
    QList<domain::KnowledgeCandidate> candidates;
    QVERIFY(m_knowledgeRepo->listCandidates(subjectId, &candidates).isOk());
    QVERIFY(candidates.isEmpty());
}

void TestAcquisitionService::suggestKeywordsReturnsRefinedWordsFromOpensearch()
{
    FixtureServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    // opensearch 返回：查询词、候选词数组、描述数组、URL 数组。
    const QByteArray opensearch =
        "[\"C++\",[\"C++ 教程\",\"C++ 入门指南\",\"C++11 新特性\"],"
        "[\"\",\"编程入门\",\"标准更新\"],[\"\",\"\",\"\"]]";
    server.setRoute(QStringLiteral("/w/api.php"), 200, opensearch,
                    "application/json; charset=utf-8");

    const qint64 subjectId = newSubject(QStringLiteral("E08 细化主题 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);
    auto service = newService(server);

    QList<domain::KeywordSuggestion> suggestions;
    const domain::AppError err =
        service->suggestKeywords(subjectId, QStringLiteral("C++"), 10, &suggestions);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(suggestions.size(), 3);
    QCOMPARE(suggestions.at(0).keyword, QStringLiteral("C++ 教程"));
    QCOMPARE(suggestions.at(1).keyword, QStringLiteral("C++ 入门指南"));
    QCOMPARE(suggestions.at(1).description, QStringLiteral("编程入门"));
    QCOMPARE(suggestions.at(2).keyword, QStringLiteral("C++11 新特性"));

    // 建议只预览，不落库、不生成候选。
    QCOMPARE(countResources(subjectId, QStringLiteral("raw")), 0);
    QCOMPARE(countResources(subjectId, QStringLiteral("cleaned")), 0);
    QList<domain::KnowledgeCandidate> candidates;
    QVERIFY(m_knowledgeRepo->listCandidates(subjectId, &candidates).isOk());
    QVERIFY(candidates.isEmpty());
}

void TestAcquisitionService::suggestKeywordsRejectsInvalidAndArchived()
{
    FixtureServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    installStandardRoutes(server);
    const qint64 subjectId = newSubject(QStringLiteral("E08 细化校验主题 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);
    auto service = newService(server);

    QList<domain::KeywordSuggestion> out;
    QVERIFY(service->suggestKeywords(0, QStringLiteral("x"), 5, &out)
                .code() == domain::ErrorCode::InvalidArgument);
    QVERIFY(service->suggestKeywords(subjectId, QStringLiteral("  "), 5, &out)
                .code() == domain::ErrorCode::InvalidArgument);
    QVERIFY(service->suggestKeywords(subjectId, QStringLiteral("x"), 0, &out)
                .code() == domain::ErrorCode::InvalidArgument);
    QVERIFY(service->suggestKeywords(subjectId, QStringLiteral("x"), 51, &out)
                .code() == domain::ErrorCode::InvalidArgument);
    QVERIFY(service->suggestKeywords(subjectId, QStringLiteral("x"), 5, nullptr)
                .code() == domain::ErrorCode::InvalidArgument);

    QVERIFY(m_subjects->archive(subjectId).isOk());
    QCOMPARE(service->suggestKeywords(subjectId, QStringLiteral("x"), 5, &out).code(),
             domain::ErrorCode::PermissionDenied);
}

void TestAcquisitionService::suggestKeywordsReportsFailureHonestly()
{
    FixtureServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    // 非 JSON 内容类型必须如实报解析错误，不伪装成空候选。
    server.setRoute(QStringLiteral("/w/api.php"), 200, QByteArray("<html>not json</html>"),
                    "text/html; charset=utf-8");
    const qint64 subjectId = newSubject(QStringLiteral("E08 细化失败主题 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);
    auto service = newService(server);

    QList<domain::KeywordSuggestion> out;
    const domain::AppError err =
        service->suggestKeywords(subjectId, QStringLiteral("x"), 5, &out);
    QCOMPARE(err.code(), domain::ErrorCode::ParseError);
    QVERIFY(err.message().contains(QStringLiteral("did not return JSON")));
    QVERIFY(out.isEmpty());
}

void TestAcquisitionService::expandReturnsSectionsAndLinksFromArticle()
{
    FixtureServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    server.setRoute(QStringLiteral("/w/api.php|parse"), 200, QByteArray(kExpandJson),
                    "application/json; charset=utf-8");

    const qint64 subjectId = newSubject(QStringLiteral("E10 展开主题 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);
    auto service = newService(server);

    domain::KnowledgeExpansion expansion;
    const domain::AppError err =
        service->expandKnowledgePoints(subjectId, QStringLiteral("互斥锁"), &expansion);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(expansion.entryTitle, QStringLiteral("互斥锁"));
    QVERIFY(expansion.entryUrl.isValid());
    QCOMPARE(expansion.entryUrl.scheme(), QStringLiteral("http"));
    QVERIFY2(expansion.entryUrl.toString().contains(QStringLiteral("/wiki/")),
             qPrintable(expansion.entryUrl.toString()));

    // 3 个章节 + 2 个相关条目（分类 ns=14、条目自身、重复链接都被过滤）。
    QCOMPARE(expansion.points.size(), 5);
    QCOMPARE(expansion.points.at(0).title, QStringLiteral("概述"));
    QCOMPARE(expansion.points.at(0).kind, QStringLiteral("section"));
    QCOMPARE(expansion.points.at(0).level, 1);
    QVERIFY(expansion.points.at(0).parentTitle.isEmpty());
    QCOMPARE(expansion.points.at(1).title, QStringLiteral("类型"));
    QCOMPARE(expansion.points.at(1).level, 2);
    QCOMPARE(expansion.points.at(1).parentTitle, QStringLiteral("概述"));
    QCOMPARE(expansion.points.at(2).title, QStringLiteral("实现"));
    QCOMPARE(expansion.points.at(2).level, 1);
    QVERIFY(expansion.points.at(2).parentTitle.isEmpty());
    QCOMPARE(expansion.points.at(3).title, QStringLiteral("信号量"));
    QCOMPARE(expansion.points.at(3).kind, QStringLiteral("link"));
    QVERIFY(expansion.points.at(3).parentTitle.isEmpty());
    QCOMPARE(expansion.points.at(4).title, QStringLiteral("自旋锁"));
    QCOMPARE(expansion.points.at(4).kind, QStringLiteral("link"));

    // 展开只读来源结构，不落资料、不生成候选。
    QCOMPARE(countResources(subjectId, QStringLiteral("raw")), 0);
    QCOMPARE(countResources(subjectId, QStringLiteral("cleaned")), 0);
    QList<domain::KnowledgeCandidate> candidates;
    QVERIFY(m_knowledgeRepo->listCandidates(subjectId, &candidates).isOk());
    QVERIFY(candidates.isEmpty());
}

void TestAcquisitionService::expandRejectsInvalidAndArchived()
{
    FixtureServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    server.setRoute(QStringLiteral("/w/api.php|parse"), 200, QByteArray(kExpandJson),
                    "application/json; charset=utf-8");
    const qint64 subjectId = newSubject(QStringLiteral("E10 展开校验主题 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);
    auto service = newService(server);

    domain::KnowledgeExpansion out;
    QVERIFY(service->expandKnowledgePoints(0, QStringLiteral("互斥锁"), &out).code()
            == domain::ErrorCode::InvalidArgument);
    QVERIFY(service->expandKnowledgePoints(subjectId, QStringLiteral("  "), &out).code()
            == domain::ErrorCode::InvalidArgument);
    QVERIFY(service->expandKnowledgePoints(subjectId, QStringLiteral("互斥锁"), nullptr).code()
            == domain::ErrorCode::InvalidArgument);

    QVERIFY(m_subjects->archive(subjectId).isOk());
    QCOMPARE(service->expandKnowledgePoints(subjectId, QStringLiteral("互斥锁"), &out).code(),
             domain::ErrorCode::PermissionDenied);
}

void TestAcquisitionService::expandReportsSourceFailureHonestly()
{
    FixtureServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    // MediaWiki 页面不存在时返回 HTTP 200 + {"error":{code,info}}，必须如实暴露，不能当空成功。
    server.setRoute(
        QStringLiteral("/w/api.php|parse"), 200,
        QByteArray("{\"error\":{\"code\":\"missingtitle\","
                   "\"info\":\"The page you specified doesn't exist.\"}}"),
        "application/json; charset=utf-8");
    const qint64 subjectId = newSubject(QStringLiteral("E10 展开失败主题 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);
    auto service = newService(server);

    domain::KnowledgeExpansion out;
    const domain::AppError missing =
        service->expandKnowledgePoints(subjectId, QStringLiteral("不存在条目"), &out);
    QCOMPARE(missing.code(), domain::ErrorCode::NotFound);
    QVERIFY2(missing.message().contains(QStringLiteral("missingtitle")),
             qPrintable(missing.message()));
    QVERIFY2(missing.message().contains(QStringLiteral("doesn't exist")),
             qPrintable(missing.message()));
    QVERIFY(out.points.isEmpty());

    // 非 JSON 内容类型如实报解析错误。
    server.setRoute(QStringLiteral("/w/api.php|parse"), 200,
                    QByteArray("<html>not json</html>"), "text/html; charset=utf-8");
    const domain::AppError badJson =
        service->expandKnowledgePoints(subjectId, QStringLiteral("互斥锁"), &out);
    QCOMPARE(badJson.code(), domain::ErrorCode::ParseError);
    QVERIFY2(badJson.message().contains(QStringLiteral("did not return JSON")),
             qPrintable(badJson.message()));
    QVERIFY(out.points.isEmpty());
}

void TestAcquisitionService::collectExpandedBuildsKnowledgeTree()
{
    FixtureServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    server.setRoute(QStringLiteral("/w/api.php|parse"), 200, QByteArray(kExpandJson),
                    "application/json; charset=utf-8");
    server.setRoute(QStringLiteral("/wiki/互斥锁"), 200, QByteArray(kMutexOutlineHtml));
    server.setRoute(QStringLiteral("/wiki/信号量"), 200, QByteArray(kSemaphoreHtml));

    const qint64 subjectId = newSubject(QStringLiteral("E10 树主题 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);
    auto service = newService(server);

    domain::KnowledgeExpansion expansion;
    QVERIFY2(service->expandKnowledgePoints(subjectId, QStringLiteral("互斥锁"), &expansion).isOk(),
             "expand must succeed on fixture");
    QCOMPARE(expansion.points.size(), 5);

    // 勾选 2 个章节 + 1 个相关条目（「类型」「自旋锁」未选）。
    const QStringList selected{QStringLiteral("概述"), QStringLiteral("实现"),
                               QStringLiteral("信号量")};
    application::AcquisitionService::Result result;
    const domain::AppError err = service->collectExpanded(
        subjectId, expansion, selected, domain::CancellationToken(), &result);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QVERIFY2(result.errors.isEmpty(), qPrintable(result.errors.join(QStringLiteral("; "))));
    QCOMPARE(result.selected, 2); // 根条目 + 信号量（章节不另抓页面）
    QCOMPARE(result.saved, 2);
    QCOMPARE(result.skipped, 0);
    QCOMPARE(result.failed, 0);
    QCOMPARE(result.parsed, 2);
    QCOMPARE(result.parseFailed, 0);
    QCOMPARE(result.candidatesCreated, 4); // 根条目 + 概述 + 实现 + 信号量
    QCOMPARE(result.candidatesUpdated, 0);
    QCOMPARE(result.candidatesFailed, 0);
    QCOMPARE(countResources(subjectId, QStringLiteral("cleaned")), 2);

    // 候选知识点树：根条目 parent=0，章节/相关条目挂在根下，且都是「候选」不自动确认。
    QList<domain::KnowledgeNode> nodes;
    QVERIFY(m_knowledgeRepo->listNodes(subjectId, &nodes).isOk());
    QCOMPARE(nodes.size(), 4);
    auto findNode = [&nodes](const QString &name) -> domain::KnowledgeNode {
        for (const domain::KnowledgeNode &node : nodes)
            if (node.name == name)
                return node;
        return domain::KnowledgeNode();
    };
    const domain::KnowledgeNode root = findNode(QStringLiteral("互斥锁"));
    const domain::KnowledgeNode overview = findNode(QStringLiteral("概述"));
    const domain::KnowledgeNode impl = findNode(QStringLiteral("实现"));
    const domain::KnowledgeNode semaphore = findNode(QStringLiteral("信号量"));
    QVERIFY(root.id > 0 && overview.id > 0 && impl.id > 0 && semaphore.id > 0);
    QCOMPARE(root.parentId, 0);
    QCOMPARE(overview.parentId, root.id);
    QCOMPARE(impl.parentId, root.id);
    QCOMPARE(semaphore.parentId, root.id);
    QCOMPARE(root.reviewStatus, domain::KnowledgeReviewStatus::Candidate);
    QCOMPARE(overview.reviewStatus, domain::KnowledgeReviewStatus::Candidate);
    QVERIFY(!root.description.isEmpty());
    QVERIFY(overview.description.contains(QStringLiteral("临界区")));

    // 证据回指来源：章节节点指向根条目资料的标题段/正文段，相关条目指向其页面资料。
    QSqlQuery ev(m_db->connection());
    ev.prepare(QStringLiteral("SELECT COUNT(*) FROM knowledge_sources WHERE knowledge_id=:k"));
    ev.bindValue(QStringLiteral(":k"), overview.id);
    QVERIFY(ev.exec() && ev.next());
    QVERIFY2(ev.value(0).toInt() >= 2, "章节候选必须带标题段 + 正文段证据");

    // 验证章节证据确实来自根条目（非相关条目页面）。
    QSqlQuery evResource(m_db->connection());
    evResource.prepare(QStringLiteral(
        "SELECT COUNT(*) FROM knowledge_sources WHERE knowledge_id=:k AND resource_id=:r "
        "AND evidence_text=:t"));
    qint64 mutexResourceId = 0;
    domain::ResourceRecord mutexRecord;
    infra::ResourceRepository resources(*m_db);
    QVERIFY(resources.findByUrl(subjectId,
                                QStringLiteral("http://127.0.0.1:%1/wiki/互斥锁")
                                    .arg(server.serverPort()),
                                &mutexRecord)
                .isOk());
    mutexResourceId = mutexRecord.id;
    QVERIFY(mutexResourceId > 0);
    evResource.bindValue(QStringLiteral(":k"), overview.id);
    evResource.bindValue(QStringLiteral(":r"), mutexResourceId);
    evResource.bindValue(QStringLiteral(":t"), QStringLiteral("概述"));
    QVERIFY(evResource.exec() && evResource.next());
    QVERIFY2(evResource.value(0).toInt() == 1, "章节证据应来自根条目同名标题段");

    // 重复执行幂等：不新增节点、不改变父子关系，只更新已有候选。
    application::AcquisitionService::Result again;
    const domain::AppError againErr = service->collectExpanded(
        subjectId, expansion, selected, domain::CancellationToken(), &again);
    QVERIFY2(againErr.isOk(), qPrintable(againErr.message()));
    QCOMPARE(again.saved, 0);
    QCOMPARE(again.skipped, 2);
    QCOMPARE(again.candidatesCreated, 0);
    QCOMPARE(again.candidatesUpdated, 4);
    QList<domain::KnowledgeNode> nodesAfter;
    QVERIFY(m_knowledgeRepo->listNodes(subjectId, &nodesAfter).isOk());
    QCOMPARE(nodesAfter.size(), 4);
    for (const domain::KnowledgeNode &node : nodesAfter)
    {
        if (node.name == QStringLiteral("概述") || node.name == QStringLiteral("信号量"))
            QCOMPARE(node.parentId, root.id);
    }
}

void TestAcquisitionService::collectSelectedSavesParsesAndBuildsCandidates()
{
    FixtureServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    installStandardRoutes(server);

    const qint64 subjectId = newSubject(QStringLiteral("E04 采集主题 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);
    auto service = newService(server);

    QList<domain::SearchResultItem> results;
    QVERIFY(service->search(subjectId, QStringLiteral("互斥锁"), 5, &results).isOk());
    QCOMPARE(results.size(), 2);

    application::AcquisitionService::Result result;
    const domain::AppError err = service->collectSelected(
        subjectId, results, domain::CancellationToken(), &result);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QVERIFY2(result.errors.isEmpty(), qPrintable(result.errors.join(QStringLiteral("; "))));
    QCOMPARE(result.selected, 2);
    QCOMPARE(result.saved, 2);
    QCOMPARE(result.skipped, 0);
    QCOMPARE(result.failed, 0);
    QCOMPARE(result.resourceIds.size(), 2);
    QCOMPARE(result.parsed, 2);
    QCOMPARE(result.parseFailed, 0);
    QVERIFY2(result.candidatesCreated > 0, "清洗后的正文必须能被 A07 提取出候选知识点");
    QCOMPARE(result.candidatesFailed, 0);

    // 资料已清洗并带段落（A07 证据可回指），来源 URL 保留。
    QCOMPARE(countResources(subjectId, QStringLiteral("cleaned")), 2);
    QCOMPARE(countResources(subjectId, QStringLiteral("raw")), 0);
    QVERIFY(countSegments(subjectId) > 0);
    QList<domain::ResourceRecord> resources;
    infra::ResourceRepository resourcesRepo(*m_db);
    QVERIFY(resourcesRepo.listBySubject(subjectId, &resources).isOk());
    QCOMPARE(resources.size(), 2);
    for (const domain::ResourceRecord &record : resources)
    {
        QCOMPARE(record.status, QStringLiteral("cleaned"));
        QVERIFY(record.url.startsWith(QStringLiteral("http://127.0.0.1:")));
        QVERIFY(!record.contentHash.isEmpty());
    }

    // 候选一律 candidate/auto，并带可追溯证据；未经人工确认不得成为 confirmed。
    QList<domain::KnowledgeCandidate> candidates;
    QVERIFY(m_knowledgeRepo->listCandidates(subjectId, &candidates).isOk());
    QVERIFY(!candidates.isEmpty());
    for (const domain::KnowledgeCandidate &candidate : candidates)
    {
        QVERIFY(!candidate.name.isEmpty());
        QVERIFY(!candidate.evidence.isEmpty());
        QVERIFY(candidate.score > 0.0);
    }
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "SELECT COUNT(*) FROM knowledge_points WHERE subject_id=:s AND review_status<>'candidate'"));
    q.bindValue(QStringLiteral(":s"), subjectId);
    QVERIFY(q.exec() && q.next());
    QCOMPARE(q.value(0).toInt(), 0);
    q.finish();
}

void TestAcquisitionService::recollectSkipsDuplicatesAndProtectsConfirmed()
{
    FixtureServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    installStandardRoutes(server);

    const qint64 subjectId = newSubject(QStringLiteral("E04 幂等主题 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);
    auto service = newService(server);

    QList<domain::SearchResultItem> results;
    QVERIFY(service->search(subjectId, QStringLiteral("互斥锁"), 5, &results).isOk());
    application::AcquisitionService::Result first;
    QVERIFY(service->collectSelected(subjectId, results, domain::CancellationToken(), &first).isOk());
    QCOMPARE(first.saved, 2);
    QVERIFY(first.candidatesCreated > 0);

    // 人工确认一个候选，随后重复采集：不得新增资料，也不得覆盖用户确认。
    qint64 confirmedId = 0;
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "SELECT id FROM knowledge_points WHERE subject_id=:s AND review_status='candidate' "
        "ORDER BY id LIMIT 1"));
    q.bindValue(QStringLiteral(":s"), subjectId);
    QVERIFY(q.exec() && q.next());
    confirmedId = q.value(0).toLongLong();
    q.finish();
    QVERIFY(confirmedId > 0);

    application::KnowledgeService knowledge(*m_db);
    QVERIFY(knowledge.confirm(confirmedId).isOk());

    application::AcquisitionService::Result second;
    QVERIFY(service->collectSelected(subjectId, results, domain::CancellationToken(), &second).isOk());
    QCOMPARE(second.selected, 2);
    QCOMPARE(second.saved, 0);
    QCOMPARE(second.skipped, 2);
    QCOMPARE(second.failed, 0);
    QCOMPARE(countResources(subjectId, QStringLiteral("cleaned")), 2);
    QVERIFY2(second.candidatesSkipped >= 1, "用户已确认候选必须被保护并计入跳过");

    domain::KnowledgeNode node;
    QVERIFY(knowledge.find(confirmedId, &node).isOk());
    QCOMPARE(node.reviewStatus, domain::KnowledgeReviewStatus::Confirmed);
    QCOMPARE(node.sourceType, QStringLiteral("user"));
}

void TestAcquisitionService::partialFailureIsReportedAndPersisted()
{
    FixtureServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    installStandardRoutes(server);
    server.setRoute(QStringLiteral("/wiki/信号量"), 500, QByteArray("server error"));

    const qint64 subjectId = newSubject(QStringLiteral("E04 部分失败 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);
    auto service = newService(server);

    QList<domain::SearchResultItem> results;
    QVERIFY(service->search(subjectId, QStringLiteral("互斥锁"), 5, &results).isOk());
    application::AcquisitionService::Result result;
    const domain::AppError err = service->collectSelected(
        subjectId, results, domain::CancellationToken(), &result);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(result.selected, 2);
    QCOMPARE(result.saved, 1);
    QCOMPARE(result.failed, 1);
    QCOMPARE(result.parsed, 1);
    QCOMPARE(result.parseFailed, 0);
    QVERIFY(result.candidatesCreated > 0);

    // 失败原因必须落库并可读，不得伪装成功。
    QVERIFY(!result.errors.isEmpty());
    bool mentions500 = false;
    for (const QString &line : result.errors)
        if (line.contains(QStringLiteral("500")))
            mentions500 = true;
    QVERIFY2(mentions500, qPrintable(result.errors.join(QStringLiteral(" | "))));
    QCOMPARE(countResources(subjectId, QStringLiteral("cleaned")), 1);
    QCOMPARE(countResources(subjectId, QStringLiteral("failed")), 1);
    QVERIFY(!latestResourceError(subjectId).isEmpty());
}

void TestAcquisitionService::parseFailureIsReportedNotHidden()
{
    FixtureServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    installStandardRoutes(server);
    // 只有脚本、没有任何可读正文：A06 必须明确失败，而不是存一份空清洗内容。
    server.setRoute(QStringLiteral("/wiki/互斥锁"), 200,
                    QByteArray("<html><head><title>空页面</title></head>"
                               "<body><script>var x = 1;</script></body></html>"));

    const qint64 subjectId = newSubject(QStringLiteral("E04 解析失败 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);
    auto service = newService(server);

    QList<domain::SearchResultItem> results;
    QVERIFY(service->search(subjectId, QStringLiteral("互斥锁"), 5, &results).isOk());
    QList<domain::SearchResultItem> onlyMutex;
    onlyMutex.append(results.first());

    application::AcquisitionService::Result result;
    const domain::AppError err = service->collectSelected(
        subjectId, onlyMutex, domain::CancellationToken(), &result);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(result.saved, 1);
    QCOMPARE(result.failed, 0);
    QCOMPARE(result.parsed, 0);
    QCOMPARE(result.parseFailed, 1);
    QCOMPARE(result.candidatesCreated, 0);
    QVERIFY(!result.errors.isEmpty());
    QCOMPARE(countResources(subjectId, QStringLiteral("failed")), 1);
    QCOMPARE(countResources(subjectId, QStringLiteral("cleaned")), 0);
    QVERIFY2(!latestResourceError(subjectId).isEmpty(),
             "解析失败原因必须落库（资源 error_message）");
}

void TestAcquisitionService::archivedSubjectCannotSearchOrCollect()
{
    FixtureServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    installStandardRoutes(server);

    const qint64 subjectId = newSubject(QStringLiteral("E04 归档主题 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);
    QVERIFY(m_subjects->archive(subjectId).isOk());
    auto service = newService(server);

    QList<domain::SearchResultItem> results;
    const domain::AppError searchError =
        service->search(subjectId, QStringLiteral("互斥锁"), 5, &results);
    QCOMPARE(searchError.code(), domain::ErrorCode::PermissionDenied);
    QVERIFY(searchError.message().contains(QStringLiteral("archived")));
    QVERIFY(results.isEmpty());

    domain::SearchResultItem item;
    item.title = QStringLiteral("互斥锁");
    item.url = QUrl(QStringLiteral("http://127.0.0.1:%1/wiki/互斥锁").arg(server.serverPort()));
    application::AcquisitionService::Result result;
    const domain::AppError collectError =
        service->collectSelected(subjectId, {item}, domain::CancellationToken(), &result);
    QCOMPARE(collectError.code(), domain::ErrorCode::PermissionDenied);
    QCOMPARE(result.saved, 0);
    QCOMPARE(countResources(subjectId, QStringLiteral("raw")), 0);
    QCOMPARE(countResources(subjectId, QStringLiteral("cleaned")), 0);
}

void TestAcquisitionService::invalidInputsAreRejected()
{
    FixtureServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    installStandardRoutes(server);
    auto service = newService(server);

    const qint64 subjectId = newSubject(QStringLiteral("E04 参数校验 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);

    QList<domain::SearchResultItem> results;
    QCOMPARE(service->search(subjectId, QStringLiteral("   "), 5, &results).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(service->search(subjectId, QStringLiteral("互斥锁"), 0, &results).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(service->search(subjectId, QStringLiteral("互斥锁"), 51, &results).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(service->search(subjectId, QStringLiteral("互斥锁"), 5, nullptr).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(service->search(99999999, QStringLiteral("互斥锁"), 5, &results).code(),
             domain::ErrorCode::NotFound);
    QCOMPARE(service->search(0, QStringLiteral("互斥锁"), 5, &results).code(),
             domain::ErrorCode::InvalidArgument);

    application::AcquisitionService::Result result;
    QCOMPARE(service->collectSelected(subjectId, {}, domain::CancellationToken(), &result).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(service->collectSelected(subjectId, {}, domain::CancellationToken(), nullptr).code(),
             domain::ErrorCode::InvalidArgument);
}

void TestAcquisitionService::providerMetadataDeclaresSourceAndCapabilities()
{
    // 默认接口：旧 Provider / Fake 无需修改即可获得安全默认值，且不误报健康。
    class MinimalProvider : public domain::ISearchProvider
    {
    public:
        QString name() const override { return QStringLiteral("Minimal"); }
        domain::AppError search(const domain::SearchRequest &, domain::CancellationToken,
                                 QList<domain::SearchResultItem> *) const override
        {
            return domain::AppError::ok();
        }
    };
    MinimalProvider minimal;
    const domain::ProviderInfo info = minimal.providerInfo();
    QCOMPARE(info.id, QStringLiteral("Minimal"));
    QCOMPARE(info.displayName, QStringLiteral("Minimal"));
    QCOMPARE(info.sourceType, QStringLiteral("other"));
    QCOMPARE(info.credibility, 0.5);
    QVERIFY(info.baseUrl.isEmpty());
    QVERIFY(info.termsUrl.isEmpty());
    const domain::ProviderCapabilities caps = minimal.capabilities();
    QVERIFY(!caps.keywordSearch);
    QVERIFY(!caps.suggest);
    QVERIFY(!caps.outline);
    QVERIFY(!caps.fullText);
    QVERIFY(!caps.requiresKey);
    QVERIFY(caps.languages.isEmpty());
    QString detail = QStringLiteral("stale");
    const domain::AppError health = minimal.healthCheck(domain::CancellationToken(), &detail);
    QCOMPARE(health.code(), domain::ErrorCode::NotFound);
    QVERIFY(detail.isEmpty());

    // 维基元数据：纯数据，不发起任何网络请求；语言按端点主机推断。
    infra::WikipediaSearchProvider zh({}, QStringLiteral("https://zh.wikipedia.org/w/api.php"),
                                      QStringLiteral("https://zh.wikipedia.org/wiki"));
    const domain::ProviderInfo zhInfo = zh.providerInfo();
    QCOMPARE(zhInfo.id, QStringLiteral("wikipedia"));
    QCOMPARE(zhInfo.displayName, QStringLiteral("维基百科"));
    QCOMPARE(zhInfo.sourceType, QStringLiteral("encyclopedia"));
    QCOMPARE(zhInfo.baseUrl, QStringLiteral("https://zh.wikipedia.org/wiki"));
    QVERIFY(zhInfo.termsUrl.contains(QStringLiteral("Terms_of_Use")));
    QCOMPARE(zhInfo.credibility, 0.7);
    const domain::ProviderCapabilities zhCaps = zh.capabilities();
    QVERIFY(zhCaps.keywordSearch);
    QVERIFY(zhCaps.suggest);
    QVERIFY(zhCaps.outline);
    QVERIFY(zhCaps.fullText);
    QVERIFY(!zhCaps.requiresKey);
    QCOMPARE(zhCaps.languages, QStringList{QStringLiteral("zh")});
    QCOMPARE(zh.name(), QStringLiteral("Wikipedia"));

    infra::WikipediaSearchProvider en({}, QStringLiteral("https://en.wikipedia.org/w/api.php"),
                                      QStringLiteral("https://en.wikipedia.org/wiki"));
    QCOMPARE(en.capabilities().languages, QStringList{QStringLiteral("en")});

    // 本地 fixture / 非语言主机：语言列表为空 = 未声明（不瞎猜）。
    infra::WikipediaSearchProvider local({}, QStringLiteral("http://127.0.0.1:18080/w/api.php"),
                                         QStringLiteral("http://127.0.0.1:18080/wiki"));
    QVERIFY(local.capabilities().languages.isEmpty());
    QCOMPARE(local.providerInfo().id, QStringLiteral("wikipedia"));
}

QTEST_GUILESS_MAIN(TestAcquisitionService)
#include "test_acquisition_service.moc"
