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
            if (parts.size() >= 2)
            {
                path = QUrl::fromPercentEncoding(parts.at(1));
                path = path.section(QLatin1Char('?'), 0, 0);
            }
            Response response = m_routes.value(path);
            if (!m_routes.contains(path))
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
    void collectSelectedSavesParsesAndBuildsCandidates();
    void recollectSkipsDuplicatesAndProtectsConfirmed();
    void partialFailureIsReportedAndPersisted();
    void parseFailureIsReportedNotHidden();
    void archivedSubjectCannotSearchOrCollect();
    void invalidInputsAreRejected();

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

QTEST_GUILESS_MAIN(TestAcquisitionService)
#include "test_acquisition_service.moc"
