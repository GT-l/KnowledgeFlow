#include <QtTest/QtTest>

#include <QElapsedTimer>
#include <QFile>
#include <QHostAddress>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QUrl>

#include <memory>

#include "Application/AcquisitionService.h"
#include "Application/ProviderRegistry.h"
#include "Application/SearchFusion.h"
#include "Application/SubjectService.h"
#include "Domain/Acquisition.h"
#include "Domain/AppPaths.h"
#include "Domain/CancellationToken.h"
#include "Domain/Parsing.h"
#include "Infrastructure/ArxivSearchProvider.h"
#include "Infrastructure/BraveSearchProvider.h"
#include "Infrastructure/CrossrefSearchProvider.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/DiscoveryRepository.h"
#include "Infrastructure/GitHubSearchProvider.h"
#include "Infrastructure/HtmlLinkExtractor.h"
#include "Infrastructure/HttpFetcher.h"
#include "Infrastructure/OfficialDocsSearchProvider.h"
#include "Infrastructure/RobotsTxtCache.h"
#include "Infrastructure/StackExchangeSearchProvider.h"
#include "Infrastructure/WikipediaSearchProvider.h"

using namespace kf;

namespace
{

QByteArray reasonPhrase(int status)
{
    switch (status)
    {
    case 200: return "OK";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 410: return "Gone";
    case 429: return "Too Many Requests";
    case 500: return "Internal Server Error";
    case 503: return "Service Unavailable";
    default: return "Status";
    }
}

/// E11-C 本地 fixture HTTP 服务：支持按路径入队响应（用于 429→200 重试）、记录请求头/目标与计数。
class FixtureServer : public QTcpServer
{
public:
    struct Response
    {
        int status = 200;
        QByteArray body;
        QByteArray contentType = "application/json; charset=utf-8";
    };

    void addRoute(const QString &path, int status, const QByteArray &body,
                  const QByteArray &contentType = "application/json; charset=utf-8")
    {
        Response response;
        response.status = status;
        response.body = body;
        response.contentType = contentType;
        m_routes[path].append(response);
    }

    void setRoute(const QString &path, int status, const QByteArray &body,
                  const QByteArray &contentType = "application/json; charset=utf-8")
    {
        m_routes.remove(path);
        addRoute(path, status, body, contentType);
    }

    void setSilent(bool silent) { m_silent = silent; }

    int requestCount(const QString &path = QString()) const
    {
        if (path.isEmpty())
            return m_requests.size();
        int count = 0;
        for (const RequestRecord &record : m_requests)
        {
            if (record.path == path)
                ++count;
        }
        return count;
    }

    QStringList targets() const
    {
        QStringList result;
        for (const RequestRecord &record : m_requests)
            result.append(record.target);
        return result;
    }

    QByteArray headerValue(const QString &headerName, int index = -1) const
    {
        if (m_requests.isEmpty())
            return QByteArray();
        const int idx = index < 0 ? m_requests.size() - 1 : index;
        if (idx < 0 || idx >= m_requests.size())
            return QByteArray();
        const QList<QByteArray> lines = m_requests.at(idx).headerBlock.split('\n');
        const QByteArray wanted = headerName.trimmed().toLower().toLatin1();
        for (int i = 1; i < lines.size(); ++i)
        {
            const QByteArray line = lines.at(i).trimmed();
            const int colon = line.indexOf(':');
            if (colon <= 0)
                continue;
            if (line.left(colon).trimmed().toLower() == wanted)
                return line.mid(colon + 1).trimmed();
        }
        return QByteArray();
    }

protected:
    struct RequestRecord
    {
        QString path;
        QString target;
        QByteArray headerBlock;
    };

    void incomingConnection(qintptr handle) override
    {
        auto *socket = new QTcpSocket(this);
        socket->setSocketDescriptor(handle);
        connect(socket, &QTcpSocket::readyRead, socket, [this, socket]() {
            if (socket->property("kfHandled").toBool())
                return;
            QByteArray buffer = socket->property("kfBuffer").toByteArray();
            buffer += socket->readAll();
            socket->setProperty("kfBuffer", buffer);
            const int headerEnd = buffer.indexOf("\r\n\r\n");
            if (headerEnd < 0)
                return;
            socket->setProperty("kfHandled", true);
            const QByteArray headerBlock = buffer.left(headerEnd);
            const QList<QByteArray> lines = headerBlock.split('\n');
            if (lines.isEmpty())
            {
                socket->disconnectFromHost();
                return;
            }
            const QList<QByteArray> firstLine = lines.first().trimmed().split(' ');
            const QByteArray target = firstLine.size() >= 2 ? firstLine.at(1) : QByteArray("/");
            const int qpos = target.indexOf('?');
            const QByteArray rawPath = qpos < 0 ? target : target.left(qpos);
            const QString path = QUrl::fromPercentEncoding(rawPath);

            RequestRecord record;
            record.path = path;
            record.target = QString::fromUtf8(target);
            record.headerBlock = headerBlock;
            m_requests.append(record);

            if (m_silent)
                return; // 接受连接但不响应，用于超时测试

            Response response;
            auto it = m_routes.find(path);
            if (it == m_routes.end() || it.value().isEmpty())
            {
                response.status = 404;
                response.body = QByteArray("not found");
                response.contentType = "text/plain; charset=utf-8";
            }
            else if (it.value().size() > 1)
            {
                response = it.value().takeFirst();
            }
            else
            {
                response = it.value().first();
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
    QHash<QString, QList<Response>> m_routes;
    QList<RequestRecord> m_requests;
    bool m_silent = false;
};

domain::AcquisitionOptions fastOptions()
{
    domain::AcquisitionOptions options;
    options.retry.maxRetries = 0;
    options.retry.retryDelayMs = 0;
    options.retry.minIntervalMs = 0;
    options.http.timeoutMs = 3000;
    return options;
}

QString baseUrl(const FixtureServer &server)
{
    return QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());
}

/// 可编程假来源：用于注册表与多来源服务逻辑测试（不联网）。
class FakeProvider : public domain::ISearchProvider
{
public:
    FakeProvider(const QString &id, const QString &displayName = QString(),
                 const QString &sourceType = QStringLiteral("other"), double credibility = 0.5,
                 const QStringList &languages = {}, bool keywordSearch = true)
    {
        m_info.id = id;
        m_info.displayName = displayName.isEmpty() ? id : displayName;
        m_info.sourceType = sourceType;
        m_info.baseUrl = QStringLiteral("https://fake.test/%1").arg(id);
        m_info.termsUrl = QStringLiteral("https://fake.test/terms");
        m_info.credibility = credibility;
        m_caps.keywordSearch = keywordSearch;
        m_caps.fullText = true;
        m_caps.languages = languages;
    }

    QString name() const override { return m_info.id; }
    domain::ProviderInfo providerInfo() const override { return m_info; }
    domain::ProviderCapabilities capabilities() const override { return m_caps; }

    domain::AppError healthCheck(domain::CancellationToken, QString *detail) const override
    {
        ++m_healthCalls;
        if (detail)
        {
            detail->clear();
            if (m_healthError.isOk())
                *detail = m_healthDetail;
        }
        return m_healthError;
    }

    domain::AppError search(const domain::SearchRequest &,
                            domain::CancellationToken token,
                            QList<domain::SearchResultItem> *out) const override
    {
        ++m_searchCalls;
        if (!out)
            return domain::AppError(domain::ErrorCode::InvalidArgument, QStringLiteral("null out"));
        out->clear();
        if (token.isCancelled())
            return domain::AppError(domain::ErrorCode::UserCancelled, QStringLiteral("cancelled"));
        if (!m_error.isOk())
            return m_error;
        *out = m_results;
        return domain::AppError::ok();
    }

    domain::AppError suggest(const domain::SearchRequest &, domain::CancellationToken,
                             QList<domain::KeywordSuggestion> *out) const override
    {
        ++m_suggestCalls;
        if (!out)
            return domain::AppError(domain::ErrorCode::InvalidArgument, QStringLiteral("null out"));
        out->clear();
        if (!m_error.isOk())
            return m_error;
        *out = m_suggestions;
        return domain::AppError::ok();
    }

    domain::AppError expand(const domain::SearchRequest &, domain::CancellationToken,
                            domain::KnowledgeExpansion *out) const override
    {
        ++m_expandCalls;
        if (!out)
            return domain::AppError(domain::ErrorCode::InvalidArgument, QStringLiteral("null out"));
        *out = domain::KnowledgeExpansion();
        if (!m_error.isOk())
            return m_error;
        *out = m_expansion;
        return domain::AppError::ok();
    }

    domain::ProviderInfo m_info;
    domain::ProviderCapabilities m_caps;
    domain::AppError m_error;
    domain::AppError m_healthError;
    QString m_healthDetail;
    QList<domain::SearchResultItem> m_results;
    QList<domain::KeywordSuggestion> m_suggestions;
    domain::KnowledgeExpansion m_expansion;
    mutable int m_searchCalls = 0;
    mutable int m_suggestCalls = 0;
    mutable int m_expandCalls = 0;
    mutable int m_healthCalls = 0;
};

domain::SearchResultItem makeItem(const QString &title, const QString &url)
{
    domain::SearchResultItem item;
    item.title = title;
    item.url = QUrl(url);
    return item;
}

domain::FusionInput makeFusionInput(const QString &provider, const QString &sourceName,
                                    const QString &sourceType, double credibility,
                                    const QString &title, const QString &url,
                                    const QString &snippet = QString(),
                                    const QString &contentText = QString(),
                                    const QString &language = QString())
{
    domain::FusionInput input;
    input.provider = provider;
    input.sourceName = sourceName;
    input.sourceType = sourceType;
    input.credibility = credibility;
    input.title = title;
    input.url = url;
    input.snippet = snippet;
    input.contentText = contentText;
    input.language = language;
    return input;
}

QString writeFile(const QTemporaryDir &dir, const QString &name, const QByteArray &content)
{
    const QString path = dir.path() + QLatin1Char('/') + name;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return QString();
    file.write(content);
    file.close();
    return path;
}

QByteArray catalogJson(const QString &displayName, const QString &language,
                       const QString &title, const QString &url, const QStringList &keywords)
{
    Q_UNUSED(displayName);
    QByteArray json = "{";
    json += "\"schema\":\"kf.discovery.official-docs\",\"version\":\"1\",";
    json += "\"sources\":[{\"id\":\"s1\",\"name\":\"测试站点\",\"language\":\"" +
            language.toUtf8() + "\",\"credibility\":0.9,\"entries\":[";
    json += "{\"title\":\"" + title.toUtf8() + "\",\"url\":\"" + url.toUtf8() +
            "\",\"summary\":\"测试摘要\",\"keywords\":[";
    for (int i = 0; i < keywords.size(); ++i)
    {
        if (i > 0)
            json += ",";
        json += "\"" + keywords.at(i).toUtf8() + "\"";
    }
    json += "]}]}]}";
    return json;
}

const char *const kStackExchangeJson =
    "{\"items\":["
    "{\"title\":\"How to use std::shared_ptr &amp; weak_ptr?\","
    "\"link\":\"http://example.test/q/1\","
    "\"excerpt\":\"Use shared_ptr &lt;memory&gt; safely\","
    "\"owner\":{\"display_name\":\"Alice\"},\"creation_date\":1700000000,"
    "\"tags\":[\"c++\",\"shared-ptr\"]},"
    "{\"title\":\"Thread safety\",\"link\":\"http://example.test/q/2\","
    "\"body\":\"<p>Use mutex</p>\",\"owner\":{\"display_name\":\"Bob\"},"
    "\"creation_date\":1700003600,\"tags\":[\"c++\",\"thread\"]}],"
    "\"quota_remaining\":299}";

const char *const kArxivXml =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
    "<feed xmlns=\"http://www.w3.org/2005/Atom\">"
    "<title>ArXiv Query</title>"
    "<entry>"
    "<id>http://arxiv.org/abs/2401.00001v1</id>"
    "<published>2024-01-01T00:00:00Z</published>"
    "<title>Attention &amp; Memory</title>"
    "<summary>  A   study of\n memory. </summary>"
    "<author><name>Ada Lovelace</name></author>"
    "<author><name>Alan Turing</name></author>"
    "</entry>"
    "<entry>"
    "<id>http://arxiv.org/abs/2401.00002v1</id>"
    "<published>2024-01-02T00:00:00Z</published>"
    "<title>Second Paper</title>"
    "<summary>Second summary</summary>"
    "</entry>"
    "</feed>";

const char *const kCrossrefJson =
    "{\"message\":{\"items\":["
    "{\"title\":[\"Deep Learning for Knowledge Graphs\"],\"DOI\":\"10.1000/abc\","
    "\"URL\":\"https://doi.org/10.1000/abc\","
    "\"author\":[{\"given\":\"Ada\",\"family\":\"Lovelace\"},{\"name\":\"Alan Turing\"}],"
    "\"issued\":{\"date-parts\":[[2023,5,1]]},"
    "\"abstract\":\"<jats:p>Graphs &amp; learning.</jats:p>\","
    "\"container-title\":[\"Journal of Tests\"],\"type\":\"journal-article\"},"
    "{\"title\":[],\"DOI\":\"10.1000/def\",\"issued\":{\"date-parts\":[[2022]]}}"
    "]}}";

const char *const kGitHubJson =
    "{\"total_count\":2,\"items\":["
    "{\"full_name\":\"qt/qtbase\",\"html_url\":\"http://example.test/qt/qtbase\","
    "\"description\":\"Qt base &amp; tools\",\"owner\":{\"login\":\"qt\"},"
    "\"pushed_at\":\"2026-01-02T03:04:05Z\",\"language\":\"C++\",\"stargazers_count\":123},"
    "{\"name\":\"repo2\",\"html_url\":\"http://example.test/r2\",\"description\":\"\","
    "\"owner\":{\"login\":\"bob\"},\"updated_at\":\"2026-02-03T00:00:00Z\","
    "\"language\":\"\",\"stargazers_count\":7}]}";

const char *const kBraveJson =
    "{\"type\":\"search\",\"web\":{\"results\":["
    "{\"title\":\"Result <strong>One</strong>\",\"url\":\"http://example.test/page\","
    "\"description\":\"Desc &amp; more\",\"age\":\"2 days ago\"},"
    "{\"title\":\"Second\",\"url\":\"https://example.test/page2\",\"description\":\"Second desc\"}"
    "]}}";

bool fusionCounterInvariant(const domain::FusionStats &stats)
{
    return stats.uniqueCount + stats.duplicateUrlCount + stats.duplicateHashCount +
               stats.duplicateSimilarCount + stats.skippedCount ==
           stats.inputCount;
}

} // namespace

/**
 * @brief E11-C 多来源 Provider 架构（L2）：各来源解析/错误/重试/超时/取消/配额、
 *        注册表能力与健康检查、robots.txt 缓存与官方文档目录展开、多来源隔离。
 *
 * 全部使用本地 fixture HTTP 服务与本地测试数据，不访问真实外网。
 */
class TestDiscoverySources : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    // ---- 共享 HTTP 与 robots ----
    void httpFetcherAcceptsXmlMimeAndCustomHeaders();
    void robotsTxtCacheParsesRulesCachesAndFailsClosed();

    // ---- 各来源 Provider ----
    void stackExchangeProviderParsesResultsAndMetadata();
    void arxivProviderParsesAtomFeedAndRejectsNonXml();
    void crossrefProviderParsesWorksAndMetadata();
    void gitHubProviderParsesReposTokenAndQuotaErrors();
    void officialDocsProviderSearchesEmbeddedCatalog();
    void officialDocsProviderUsesCustomCatalogData();
    void officialDocsProviderReportsBrokenCatalogs();
    void officialDocsExpandFetchesTocAndRespectsRobots();
    void braveProviderRequiresKeyAndParsesResults();

    // ---- 重试/超时/取消与健康检查 ----
    void providersRetry429WithBoundAndReportTimeoutCancellation();
    void healthChecksReportReachabilityAndFailure();

    // ---- 注册表 ----
    void providerRegistryQueriesCapabilitiesAndHealth();
    void defaultProviderRegistrationHonorsOptionalBraveKey();

    // ---- 多来源搜索服务 ----
    void acquisitionServiceMultiSourceIsolatesProviderFailures();
    void acquisitionServiceMultiSourceAutoSelectsByLanguageAndCapability();
    void acquisitionServiceMultiSourceHandlesExplicitProvidersAndErrors();
    void acquisitionServiceMultiSourceValidatesInputsCancellationAndArchive();
    void acquisitionServiceUsesConfiguredDefaultProvider();

    // ---- E11-D 结果融合与内容分析 ----
    void searchFusionNormalizesUrlVariants();
    void searchFusionNormalizesTitlesAndHashesContent();
    void searchFusionDeduplicatesUrlVariantsAndMergesMultiSourceEvidence();
    void searchFusionDeduplicatesContentHashTitleSimilarityAndSynonyms();
    void searchFusionSimilarityThresholdAndOptionsControlMerging();
    void searchFusionMarksExistingDuplicatesAndSkipsInvalidUrls();
    void searchFusionPersistsResultsAndRepositoryEnforcesStateMachine();
    void htmlLinkExtractorExtractsResolvedUniqueHttpLinks();

private:
    qint64 newSubject(const QString &name);
    std::unique_ptr<application::AcquisitionService> makeService(
        const application::ProviderRegistry &registry,
        const QString &defaultProviderId = QStringLiteral("wikipedia")) const;

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::SubjectService> m_subjects;
    int m_seq = 0;
};

void TestDiscoverySources::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>(QStringLiteral("kf-discovery-sources-test"));
    QVERIFY2(m_db->open(m_dir.path() + QStringLiteral("/discovery-sources-test.db")).isOk(),
             "test database must open");
    m_subjects = std::make_unique<application::SubjectService>(*m_db);
}

qint64 TestDiscoverySources::newSubject(const QString &name)
{
    qint64 id = 0;
    const domain::AppError err = m_subjects->create(name, QString(), QString(), &id);
    return err.isOk() ? id : 0;
}

std::unique_ptr<application::AcquisitionService> TestDiscoverySources::makeService(
    const application::ProviderRegistry &registry, const QString &defaultProviderId) const
{
    return std::make_unique<application::AcquisitionService>(*m_db, registry, defaultProviderId,
                                                            fastOptions());
}

void TestDiscoverySources::httpFetcherAcceptsXmlMimeAndCustomHeaders()
{
    FixtureServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    const QByteArray xml("<feed xmlns=\"http://www.w3.org/2005/Atom\"></feed>");
    server.addRoute(QStringLiteral("/atom"), 200, xml, "application/atom+xml; charset=utf-8");
    server.addRoute(QStringLiteral("/binary"), 200, QByteArray::fromHex("00010203"),
                    "application/octet-stream");

    domain::AcquisitionOptions options = fastOptions();
    options.http.headers.insert(QStringLiteral("X-KF-Test"), QStringLiteral("yes"));
    infra::HttpFetcher fetcher(options.http);

    infra::FetchedContent fetched;
    domain::AppError err = fetcher.fetch(QUrl(baseUrl(server) + QStringLiteral("/atom")),
                                         domain::CancellationToken(), &fetched);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(fetched.mimeType, QStringLiteral("application/atom+xml"));
    QVERIFY(fetched.text.contains(QStringLiteral("feed")));
    QCOMPARE(QString::fromLatin1(server.headerValue(QStringLiteral("X-KF-Test"))),
             QStringLiteral("yes"));

    err = fetcher.fetch(QUrl(baseUrl(server) + QStringLiteral("/binary")),
                        domain::CancellationToken(), &fetched);
    QCOMPARE(err.code(), domain::ErrorCode::ParseError);
    QVERIFY2(err.message().contains(QStringLiteral("unsupported content type")),
             qPrintable(err.message()));

    // 默认白名单包含 XML/Atom 三种类型；二进制/未知类型仍被拒绝。
    const domain::HttpFetchOptions defaults;
    QVERIFY(defaults.allowedMimeTypes.contains(QStringLiteral("application/atom+xml")));
    QVERIFY(defaults.allowedMimeTypes.contains(QStringLiteral("application/xml")));
    QVERIFY(defaults.allowedMimeTypes.contains(QStringLiteral("text/xml")));
}

void TestDiscoverySources::robotsTxtCacheParsesRulesCachesAndFailsClosed()
{
    const QByteArray robots =
        "# comment\n"
        "User-agent: BadBot\n"
        "Disallow: /\n"
        "\n"
        "User-agent: *\n"
        "Disallow: /private\n"
        "Allow: /private/public\n"
        "Disallow: /temp\n";

    {
        FixtureServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        server.addRoute(QStringLiteral("/robots.txt"), 200, robots, "text/plain; charset=utf-8");

        infra::RobotsTxtCache cache(fastOptions());
        const QString base = baseUrl(server);
        bool allowed = true;
        QString reason;

        QVERIFY(cache.check(QUrl(base + QStringLiteral("/private/secret")),
                            domain::CancellationToken(), &allowed, &reason).isOk());
        QVERIFY(!allowed);
        QVERIFY2(reason.contains(QStringLiteral("Disallow /private")), qPrintable(reason));

        // 最长匹配：Allow /private/public 比 Disallow /private 更长。
        QVERIFY(cache.check(QUrl(base + QStringLiteral("/private/public/page")),
                            domain::CancellationToken(), &allowed, &reason).isOk());
        QVERIFY(allowed);
        QVERIFY2(reason.contains(QStringLiteral("Allow /private/public")), qPrintable(reason));

        QVERIFY(cache.check(QUrl(base + QStringLiteral("/public/docs")),
                            domain::CancellationToken(), &allowed, &reason).isOk());
        QVERIFY(allowed);

        QVERIFY(cache.check(QUrl(base + QStringLiteral("/temp/x")),
                            domain::CancellationToken(), &allowed, &reason).isOk());
        QVERIFY(!allowed);

        // 同一 host 只抓取一次 robots.txt。
        QCOMPARE(server.requestCount(QStringLiteral("/robots.txt")), 1);

        QVERIFY(cache.check(QUrl(QStringLiteral("ftp://127.0.0.1/private")),
                            domain::CancellationToken(), &allowed, &reason).code() ==
                domain::ErrorCode::InvalidArgument);
    }

    {
        // robots.txt 404 → 无声明允许。
        FixtureServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        infra::RobotsTxtCache cache(fastOptions());
        bool allowed = false;
        QString reason;
        QVERIFY(cache.check(QUrl(baseUrl(server) + QStringLiteral("/anything")),
                            domain::CancellationToken(), &allowed, &reason).isOk());
        QVERIFY(allowed);
        QVERIFY2(reason.contains(QStringLiteral("不存在")), qPrintable(reason));
        QCOMPARE(server.requestCount(QStringLiteral("/robots.txt")), 1);
    }

    {
        // robots.txt 500 → 保守拒绝并缓存，不再重复请求不可达站点。
        FixtureServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        server.addRoute(QStringLiteral("/robots.txt"), 500, QByteArray("error"),
                        "text/plain; charset=utf-8");
        infra::RobotsTxtCache cache(fastOptions());
        bool allowed = true;
        QString reason;
        QVERIFY(cache.check(QUrl(baseUrl(server) + QStringLiteral("/page")),
                            domain::CancellationToken(), &allowed, &reason).isOk());
        QVERIFY(!allowed);
        QVERIFY2(reason.contains(QStringLiteral("不可达")), qPrintable(reason));
        QVERIFY(cache.check(QUrl(baseUrl(server) + QStringLiteral("/page2")),
                            domain::CancellationToken(), &allowed, &reason).isOk());
        QVERIFY(!allowed);
        QCOMPARE(server.requestCount(QStringLiteral("/robots.txt")), 1);
    }
}

void TestDiscoverySources::stackExchangeProviderParsesResultsAndMetadata()
{
    FixtureServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    server.addRoute(QStringLiteral("/2.3/search/advanced"), 200, QByteArray(kStackExchangeJson));
    server.addRoute(QStringLiteral("/2.3/info"), 200,
                    QByteArray("{\"items\":[{\"total_questions\":1}]}"));

    infra::StackExchangeSearchProvider provider(
        fastOptions(), baseUrl(server) + QStringLiteral("/2.3"), QStringLiteral("stackoverflow"));
    QCOMPARE(provider.name(), QStringLiteral("StackExchange"));
    const domain::ProviderInfo info = provider.providerInfo();
    QCOMPARE(info.id, QStringLiteral("stackexchange"));
    QCOMPARE(info.sourceType, QStringLiteral("community"));
    QVERIFY(!info.termsUrl.isEmpty());
    QVERIFY(info.credibility > 0.0 && info.credibility <= 1.0);
    const domain::ProviderCapabilities caps = provider.capabilities();
    QVERIFY(caps.keywordSearch);
    QVERIFY(!caps.suggest);
    QCOMPARE(caps.languages, QStringList{QStringLiteral("en")});
    QVERIFY(!caps.requiresKey);

    domain::SearchRequest request;
    request.keyword = QStringLiteral("shared_ptr");
    request.maxResults = 5;
    QList<domain::SearchResultItem> hits;
    const domain::AppError err = provider.search(request, domain::CancellationToken(), &hits);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(hits.size(), 2);
    QCOMPARE(hits.at(0).title, QStringLiteral("How to use std::shared_ptr & weak_ptr?"));
    QCOMPARE(hits.at(0).url, QUrl(QStringLiteral("http://example.test/q/1")));
    QVERIFY(hits.at(0).snippet.contains(QStringLiteral("Use shared_ptr <memory> safely")));
    QCOMPARE(hits.at(0).author, QStringLiteral("Alice"));
    QVERIFY(hits.at(0).publishedAt.startsWith(QStringLiteral("2023-11-14")));
    QCOMPARE(hits.at(0).providerId, QStringLiteral("stackexchange"));
    QCOMPARE(hits.at(0).sourceType, QStringLiteral("community"));
    QCOMPARE(hits.at(0).credibility, info.credibility);
    QCOMPARE(hits.at(1).title, QStringLiteral("Thread safety"));
    QVERIFY(hits.at(1).snippet.contains(QStringLiteral("Use mutex")));
    QVERIFY(server.targets().first().contains(QStringLiteral("q=shared_ptr")));
    QVERIFY(server.targets().first().contains(QStringLiteral("site=stackoverflow")));

    QString detail;
    QVERIFY2(provider.healthCheck(domain::CancellationToken(), &detail).isOk(),
             qPrintable(detail));
    QVERIFY(detail.contains(QStringLiteral("Stack Exchange")));

    // 无效 JSON / 空关键词 / 空结果如实返回。
    QCOMPARE(provider.search(domain::SearchRequest(), domain::CancellationToken(), &hits).code(),
             domain::ErrorCode::InvalidArgument);
    server.setRoute(QStringLiteral("/2.3/search/advanced"), 200, QByteArray("{\"items\":\"bad\"}"));
    QCOMPARE(provider.search(request, domain::CancellationToken(), &hits).code(),
             domain::ErrorCode::ParseError);
    server.setRoute(QStringLiteral("/2.3/search/advanced"), 200, QByteArray("{\"items\":[]}"));
    QCOMPARE(provider.search(request, domain::CancellationToken(), &hits).code(),
             domain::ErrorCode::NotFound);
}

void TestDiscoverySources::arxivProviderParsesAtomFeedAndRejectsNonXml()
{
    FixtureServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    server.addRoute(QStringLiteral("/api/query"), 200, QByteArray(kArxivXml),
                    "application/atom+xml; charset=utf-8");

    infra::ArxivSearchProvider provider(fastOptions(),
                                        baseUrl(server) + QStringLiteral("/api/query"));
    QCOMPARE(provider.name(), QStringLiteral("arXiv"));
    const domain::ProviderInfo info = provider.providerInfo();
    QCOMPARE(info.id, QStringLiteral("arxiv"));
    QCOMPARE(info.sourceType, QStringLiteral("academic"));
    QVERIFY(info.credibility > 0.0 && info.credibility <= 1.0);
    QVERIFY(!info.termsUrl.isEmpty());
    const domain::ProviderCapabilities caps = provider.capabilities();
    QVERIFY(caps.keywordSearch);
    QVERIFY(!caps.requiresKey);
    QCOMPARE(caps.languages, QStringList{QStringLiteral("en")});

    domain::SearchRequest request;
    request.keyword = QStringLiteral("memory");
    request.maxResults = 5;
    QList<domain::SearchResultItem> hits;
    const domain::AppError err = provider.search(request, domain::CancellationToken(), &hits);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(hits.size(), 2);
    QCOMPARE(hits.at(0).title, QStringLiteral("Attention & Memory"));
    QCOMPARE(hits.at(0).url, QUrl(QStringLiteral("http://arxiv.org/abs/2401.00001v1")));
    QCOMPARE(hits.at(0).snippet, QStringLiteral("A study of memory."));
    QCOMPARE(hits.at(0).author, QStringLiteral("Ada Lovelace, Alan Turing"));
    QCOMPARE(hits.at(0).publishedAt, QStringLiteral("2024-01-01T00:00:00Z"));
    QCOMPARE(hits.at(0).providerId, QStringLiteral("arxiv"));
    QCOMPARE(hits.at(0).sourceType, QStringLiteral("academic"));
    QCOMPARE(hits.at(0).credibility, info.credibility);
    QCOMPARE(hits.at(1).title, QStringLiteral("Second Paper"));
    QVERIFY(hits.at(1).author.isEmpty());
    QVERIFY(server.targets().first().contains(QStringLiteral("search_query=all")));

    // 非 XML 内容类型 → ParseError（不猜内容）。
    server.setRoute(QStringLiteral("/api/query"), 200, QByteArray("<html>not xml</html>"),
                    "text/html; charset=utf-8");
    domain::AppError bad = provider.search(request, domain::CancellationToken(), &hits);
    QCOMPARE(bad.code(), domain::ErrorCode::ParseError);
    QVERIFY2(bad.message().contains(QStringLiteral("did not return XML")), qPrintable(bad.message()));

    // XML 内容类型但结构损坏 → ParseError。
    server.setRoute(QStringLiteral("/api/query"), 200, QByteArray("<feed><entry>"),
                    "application/atom+xml; charset=utf-8");
    bad = provider.search(request, domain::CancellationToken(), &hits);
    QCOMPARE(bad.code(), domain::ErrorCode::ParseError);
}

void TestDiscoverySources::crossrefProviderParsesWorksAndMetadata()
{
    FixtureServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    server.addRoute(QStringLiteral("/works"), 200, QByteArray(kCrossrefJson));

    infra::CrossrefSearchProvider provider(fastOptions(),
                                           baseUrl(server) + QStringLiteral("/works"),
                                           QStringLiteral("tester@example.test"));
    QCOMPARE(provider.name(), QStringLiteral("Crossref"));
    const domain::ProviderInfo info = provider.providerInfo();
    QCOMPARE(info.id, QStringLiteral("crossref"));
    QCOMPARE(info.sourceType, QStringLiteral("academic"));
    QVERIFY(info.credibility > 0.0 && info.credibility <= 1.0);
    QVERIFY(!info.termsUrl.isEmpty());
    const domain::ProviderCapabilities caps = provider.capabilities();
    QVERIFY(caps.keywordSearch);
    QVERIFY(!caps.requiresKey);
    QCOMPARE(caps.languages, QStringList{QStringLiteral("en")});

    domain::SearchRequest request;
    request.keyword = QStringLiteral("knowledge graph");
    request.maxResults = 5;
    QList<domain::SearchResultItem> hits;
    const domain::AppError err = provider.search(request, domain::CancellationToken(), &hits);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(hits.size(), 2);
    QCOMPARE(hits.at(0).title, QStringLiteral("Deep Learning for Knowledge Graphs"));
    QCOMPARE(hits.at(0).url, QUrl(QStringLiteral("https://doi.org/10.1000/abc")));
    QCOMPARE(hits.at(0).author, QStringLiteral("Ada Lovelace, Alan Turing"));
    QCOMPARE(hits.at(0).publishedAt, QStringLiteral("2023-05-01"));
    QCOMPARE(hits.at(0).snippet, QStringLiteral("Graphs & learning."));
    QCOMPARE(hits.at(0).providerId, QStringLiteral("crossref"));
    QCOMPARE(hits.at(0).sourceType, QStringLiteral("academic"));
    QCOMPARE(hits.at(0).credibility, info.credibility);
    // 缺标题回退 DOI，缺 URL 回退 doi.org 链接。
    QCOMPARE(hits.at(1).title, QStringLiteral("10.1000/def"));
    QCOMPARE(hits.at(1).url, QUrl(QStringLiteral("https://doi.org/10.1000/def")));
    QCOMPARE(hits.at(1).publishedAt, QStringLiteral("2022"));
    QVERIFY(QUrl::fromPercentEncoding(server.targets().first().toUtf8())
                .contains(QStringLiteral("mailto=tester@example.test")));

    server.setRoute(QStringLiteral("/works"), 200, QByteArray("{\"message\":"));
    const domain::AppError bad = provider.search(request, domain::CancellationToken(), &hits);
    QCOMPARE(bad.code(), domain::ErrorCode::ParseError);

    server.setRoute(QStringLiteral("/works"), 200, QByteArray("{\"message\":{\"items\":[]}}"));
    QCOMPARE(provider.search(request, domain::CancellationToken(), &hits).code(),
             domain::ErrorCode::NotFound);
}

void TestDiscoverySources::gitHubProviderParsesReposTokenAndQuotaErrors()
{
    FixtureServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    server.addRoute(QStringLiteral("/search/repositories"), 200, QByteArray(kGitHubJson));
    server.addRoute(QStringLiteral("/rate_limit"), 200,
                    QByteArray("{\"resources\":{\"core\":{\"limit\":60,\"remaining\":55}}}"));

    infra::GitHubSearchProvider provider(fastOptions(), baseUrl(server),
                                         QStringLiteral("secret-token"));
    QCOMPARE(provider.name(), QStringLiteral("GitHub"));
    const domain::ProviderInfo info = provider.providerInfo();
    QCOMPARE(info.id, QStringLiteral("github"));
    QCOMPARE(info.sourceType, QStringLiteral("code_host"));
    QVERIFY(info.credibility > 0.0 && info.credibility <= 1.0);
    QVERIFY(!info.termsUrl.isEmpty());
    const domain::ProviderCapabilities caps = provider.capabilities();
    QVERIFY(caps.keywordSearch);
    QVERIFY(!caps.requiresKey);
    QCOMPARE(caps.languages, QStringList{QStringLiteral("en")});

    domain::SearchRequest request;
    request.keyword = QStringLiteral("qt");
    request.maxResults = 5;
    QList<domain::SearchResultItem> hits;
    const domain::AppError err = provider.search(request, domain::CancellationToken(), &hits);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(hits.size(), 2);
    QCOMPARE(hits.at(0).title, QStringLiteral("qt/qtbase"));
    QCOMPARE(hits.at(0).url, QUrl(QStringLiteral("http://example.test/qt/qtbase")));
    QCOMPARE(hits.at(0).snippet, QStringLiteral("Qt base & tools"));
    QCOMPARE(hits.at(0).author, QStringLiteral("qt"));
    QCOMPARE(hits.at(0).publishedAt, QStringLiteral("2026-01-02T03:04:05Z"));
    QCOMPARE(hits.at(0).providerId, QStringLiteral("github"));
    QCOMPARE(hits.at(0).sourceType, QStringLiteral("code_host"));
    QCOMPARE(hits.at(0).credibility, info.credibility);
    QCOMPARE(hits.at(1).title, QStringLiteral("repo2"));
    QVERIFY(hits.at(1).snippet.contains(QStringLiteral("★ 7")));
    // Token 只放请求头，不带入 URL。
    QCOMPARE(QString::fromLatin1(server.headerValue(QStringLiteral("Authorization"))),
             QStringLiteral("Bearer secret-token"));
    QVERIFY(server.headerValue(QStringLiteral("Accept")).contains("github+json"));
    QVERIFY(!server.targets().first().contains(QStringLiteral("secret-token")));

    // 无 Token 时不发送 Authorization 头。
    FixtureServer noTokenServer;
    QVERIFY(noTokenServer.listen(QHostAddress::LocalHost, 0));
    noTokenServer.addRoute(QStringLiteral("/search/repositories"), 200, QByteArray(kGitHubJson));
    infra::GitHubSearchProvider noTokenProvider(fastOptions(), baseUrl(noTokenServer));
    QVERIFY(noTokenProvider.search(request, domain::CancellationToken(), &hits).isOk());
    QVERIFY(noTokenServer.headerValue(QStringLiteral("Authorization")).isEmpty());

    // 健康检查读取 /rate_limit 并返回剩余配额。
    QString detail;
    QVERIFY2(provider.healthCheck(domain::CancellationToken(), &detail).isOk(),
             qPrintable(detail));
    QVERIFY2(detail.contains(QStringLiteral("55")), qPrintable(detail));

    // 配额/限流错误：如实返回错误且不泄露 Token。
    server.setRoute(QStringLiteral("/search/repositories"), 403,
                    QByteArray("{\"message\":\"API rate limit exceeded\"}"));
    const domain::AppError limited =
        provider.search(request, domain::CancellationToken(), &hits);
    QCOMPARE(limited.code(), domain::ErrorCode::HttpStatusError);
    QCOMPARE(limited.statusCode(), 403);
    QVERIFY2(!limited.message().contains(QStringLiteral("secret-token")),
             qPrintable(limited.message()));

    // 200 + error message（限流/权限错误 JSON）→ NetworkError。
    server.setRoute(QStringLiteral("/search/repositories"), 200,
                    QByteArray("{\"message\":\"API rate limit exceeded\"}"));
    const domain::AppError limitedJson =
        provider.search(request, domain::CancellationToken(), &hits);
    QCOMPARE(limitedJson.code(), domain::ErrorCode::NetworkError);
    QVERIFY2(limitedJson.message().contains(QStringLiteral("rate limit")),
             qPrintable(limitedJson.message()));
    QVERIFY(!limitedJson.message().contains(QStringLiteral("secret-token")));
}

void TestDiscoverySources::officialDocsProviderSearchesEmbeddedCatalog()
{
    infra::OfficialDocsSearchProvider provider(fastOptions());
    const domain::ProviderInfo info = provider.providerInfo();
    QCOMPARE(info.id, QStringLiteral("official-docs"));
    QCOMPARE(info.sourceType, QStringLiteral("official_docs"));
    QVERIFY(!info.termsUrl.isEmpty());
    QVERIFY(info.credibility > 0.0 && info.credibility <= 1.0);
    const domain::ProviderCapabilities caps = provider.capabilities();
    QVERIFY(caps.keywordSearch);
    QVERIFY(caps.outline);
    QVERIFY(caps.fullText);
    QVERIFY(!caps.requiresKey);
    QVERIFY(caps.languages.contains(QStringLiteral("en")));
    QVERIFY(caps.languages.contains(QStringLiteral("zh")));

    QString detail;
    QVERIFY2(provider.healthCheck(domain::CancellationToken(), &detail).isOk(),
             qPrintable(detail));
    QVERIFY2(detail.contains(QStringLiteral("条文档")), qPrintable(detail));

    domain::SearchRequest request;
    request.keyword = QStringLiteral("shared_ptr");
    request.maxResults = 5;
    QList<domain::SearchResultItem> hits;
    const domain::AppError err = provider.search(request, domain::CancellationToken(), &hits);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QVERIFY(!hits.isEmpty());
    QCOMPARE(hits.first().title, QStringLiteral("std::shared_ptr"));
    QCOMPARE(hits.first().sourceName, QStringLiteral("cppreference"));
    QCOMPARE(hits.first().providerId, QStringLiteral("official-docs"));
    QCOMPARE(hits.first().sourceType, QStringLiteral("official_docs"));
    QCOMPARE(hits.first().credibility, 0.9);
    QVERIFY(!hits.first().snippet.isEmpty());
    QVERIFY(hits.first().url.toString().startsWith(QStringLiteral("https://")));

    // 中文关键词命中中文/中文关键词条目。
    request.keyword = QStringLiteral("互斥锁");
    QVERIFY(provider.search(request, domain::CancellationToken(), &hits).isOk());
    QVERIFY(!hits.isEmpty());
    QVERIFY(hits.first().title.contains(QStringLiteral("互斥锁")) ||
            hits.first().title.contains(QStringLiteral("mutex")));

    // 语言过滤：zh 只返回中文站点条目。
    request.keyword = QStringLiteral("shared_ptr");
    request.language = QStringLiteral("zh");
    QVERIFY(provider.search(request, domain::CancellationToken(), &hits).isOk());
    for (const domain::SearchResultItem &hit : hits)
        QCOMPARE(hit.sourceName, QStringLiteral("Microsoft Learn"));
    // 无匹配语言 → NotFound。
    request.language = QStringLiteral("fr");
    QCOMPARE(provider.search(request, domain::CancellationToken(), &hits).code(),
             domain::ErrorCode::NotFound);

    // 默认目录中不放通用网页搜索来源。
    QVERIFY(provider.providerInfo().sourceType != QStringLiteral("general_web"));
}

void TestDiscoverySources::officialDocsProviderUsesCustomCatalogData()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString url = QStringLiteral("http://example.test/doc/mutex");
    const QString path = writeFile(dir, QStringLiteral("official_docs.json"),
                                   catalogJson(QStringLiteral("测试文档"), QStringLiteral("zh"),
                                               QStringLiteral("互斥锁指南"), url,
                                               QStringList{QStringLiteral("互斥锁"), QStringLiteral("mutex")}));
    QVERIFY(!path.isEmpty());

    infra::OfficialDocsSearchProvider provider(fastOptions(), path);
    QCOMPARE(provider.providerInfo().displayName, QStringLiteral("官方技术文档"));
    QCOMPARE(provider.capabilities().languages, QStringList{QStringLiteral("zh")});

    domain::SearchRequest request;
    request.keyword = QStringLiteral("互斥锁");
    request.maxResults = 3;
    QList<domain::SearchResultItem> hits;
    const domain::AppError err = provider.search(request, domain::CancellationToken(), &hits);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(hits.size(), 1);
    QCOMPARE(hits.first().title, QStringLiteral("互斥锁指南"));
    QCOMPARE(hits.first().url, QUrl(url));
    QCOMPARE(hits.first().sourceName, QStringLiteral("测试站点"));
    QCOMPARE(hits.first().snippet, QStringLiteral("测试摘要"));
    QCOMPARE(hits.first().credibility, 0.9);

    request.language = QStringLiteral("en");
    QCOMPARE(provider.search(request, domain::CancellationToken(), &hits).code(),
             domain::ErrorCode::NotFound);
}

void TestDiscoverySources::officialDocsProviderReportsBrokenCatalogs()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    infra::OfficialDocsSearchProvider missing(
        fastOptions(), dir.path() + QStringLiteral("/does-not-exist.json"));
    QCOMPARE(missing.healthCheck(domain::CancellationToken(), nullptr).code(),
             domain::ErrorCode::FileSystemError);
    QList<domain::SearchResultItem> hits;
    domain::SearchRequest request;
    request.keyword = QStringLiteral("mutex");
    QCOMPARE(missing.search(request, domain::CancellationToken(), &hits).code(),
             domain::ErrorCode::FileSystemError);
    QVERIFY(missing.capabilities().keywordSearch);

    const QString malformedPath =
        writeFile(dir, QStringLiteral("malformed.json"), QByteArray("{not json"));
    infra::OfficialDocsSearchProvider malformed(fastOptions(), malformedPath);
    QCOMPARE(malformed.healthCheck(domain::CancellationToken(), nullptr).code(),
             domain::ErrorCode::ParseError);

    const QString badSchemaPath = writeFile(
        dir, QStringLiteral("bad-schema.json"),
        QByteArray("{\"schema\":\"other\",\"version\":\"1\",\"sources\":[]}"));
    infra::OfficialDocsSearchProvider badSchema(fastOptions(), badSchemaPath);
    QCOMPARE(badSchema.healthCheck(domain::CancellationToken(), nullptr).code(),
             domain::ErrorCode::ParseError);

    const QString emptyEntriesPath = writeFile(
        dir, QStringLiteral("empty-entries.json"),
        QByteArray("{\"schema\":\"kf.discovery.official-docs\",\"version\":\"1\","
                   "\"sources\":[{\"id\":\"s\",\"entries\":[]}]}"));
    infra::OfficialDocsSearchProvider emptyEntries(fastOptions(), emptyEntriesPath);
    QCOMPARE(emptyEntries.healthCheck(domain::CancellationToken(), nullptr).code(),
             domain::ErrorCode::ParseError);
}

void TestDiscoverySources::officialDocsExpandFetchesTocAndRespectsRobots()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    FixtureServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    const QString pageUrl = baseUrl(server) + QStringLiteral("/docs/guide.html");
    const QString blockedUrl = baseUrl(server) + QStringLiteral("/private/secret.html");
    const QString robots = "User-agent: *\nDisallow: /private\n";
    server.addRoute(QStringLiteral("/robots.txt"), 200, robots.toUtf8(),
                    "text/plain; charset=utf-8");
    const QByteArray guideHtml =
        "<html><head><title>Guide</title></head><body>"
        "<h1>Guide</h1><p>Intro text for the guide.</p>"
        "<h2>Setup</h2><p>Setup details.</p>"
        "<h3>Install</h3><p>Install steps.</p>"
        "<h2>Usage</h2><p>Usage examples.</p>"
        "</body></html>";
    server.addRoute(QStringLiteral("/docs/guide.html"), 200, guideHtml,
                    "text/html; charset=utf-8");
    server.addRoute(QStringLiteral("/private/secret.html"), 200, guideHtml,
                    "text/html; charset=utf-8");

    // 自定义目录同时包含允许与 robots 禁止的条目。
    QByteArray catalog =
        "{\"schema\":\"kf.discovery.official-docs\",\"version\":\"1\",\"sources\":[{\"id\":\"s1\","
        "\"name\":\"测试站点\",\"language\":\"en\",\"credibility\":0.9,\"entries\":["
        "{\"title\":\"Guide\",\"url\":\"" + pageUrl.toUtf8() +
        "\",\"summary\":\"Guide doc\",\"keywords\":[\"guide\"]},"
        "{\"title\":\"Secret Guide\",\"url\":\"" + blockedUrl.toUtf8() +
        "\",\"summary\":\"Blocked\",\"keywords\":[\"secret guide\"]}]}]}";
    const QString catalogPath = writeFile(dir, QStringLiteral("expand_docs.json"), catalog);
    QVERIFY(!catalogPath.isEmpty());

    infra::OfficialDocsSearchProvider provider(fastOptions(), catalogPath);
    domain::SearchRequest request;
    request.keyword = QStringLiteral("Guide");
    request.maxResults = 5;
    domain::KnowledgeExpansion expansion;
    const domain::AppError err = provider.expand(request, domain::CancellationToken(), &expansion);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(expansion.entryTitle, QStringLiteral("Guide"));
    QCOMPARE(expansion.entryUrl, QUrl(pageUrl));
    QVERIFY(expansion.points.size() >= 4);
    auto findPoint = [&expansion](const QString &title) -> domain::KnowledgePointNode {
        for (const domain::KnowledgePointNode &point : expansion.points)
        {
            if (point.title == title)
                return point;
        }
        return domain::KnowledgePointNode();
    };
    const domain::KnowledgePointNode setup = findPoint(QStringLiteral("Setup"));
    const domain::KnowledgePointNode install = findPoint(QStringLiteral("Install"));
    const domain::KnowledgePointNode usage = findPoint(QStringLiteral("Usage"));
    QVERIFY(!setup.title.isEmpty() && !install.title.isEmpty() && !usage.title.isEmpty());
    QCOMPARE(setup.kind, QStringLiteral("section"));
    QCOMPARE(setup.level, 2);
    QCOMPARE(setup.parentTitle, QStringLiteral("Guide"));
    QCOMPARE(install.level, 3);
    QCOMPARE(install.parentTitle, QStringLiteral("Setup"));
    QCOMPARE(usage.level, 2);
    QCOMPARE(usage.parentTitle, QStringLiteral("Guide"));
    QCOMPARE(setup.url, QUrl(pageUrl));

    // robots 禁止路径：拒绝抓取且不发出页面请求。
    const int pageFetchesBefore = server.requestCount(QStringLiteral("/private/secret.html"));
    request.keyword = QStringLiteral("Secret Guide");
    expansion = domain::KnowledgeExpansion();
    const domain::AppError blocked =
        provider.expand(request, domain::CancellationToken(), &expansion);
    QCOMPARE(blocked.code(), domain::ErrorCode::PermissionDenied);
    QVERIFY2(blocked.message().contains(QStringLiteral("robots.txt")),
             qPrintable(blocked.message()));
    QVERIFY(expansion.points.isEmpty());
    QCOMPARE(server.requestCount(QStringLiteral("/private/secret.html")), pageFetchesBefore);

    // robots 不可达 → 保守拒绝（不抓取页面）。
    FixtureServer errorServer;
    QVERIFY(errorServer.listen(QHostAddress::LocalHost, 0));
    errorServer.addRoute(QStringLiteral("/robots.txt"), 500, QByteArray("error"),
                         "text/plain; charset=utf-8");
    const QString errorPage = baseUrl(errorServer) + QStringLiteral("/docs/guide.html");
    errorServer.addRoute(QStringLiteral("/docs/guide.html"), 200, guideHtml,
                         "text/html; charset=utf-8");
    const QString errorCatalog = writeFile(
        dir, QStringLiteral("error_robots.json"),
        catalogJson(QStringLiteral("t"), QStringLiteral("en"), QStringLiteral("Guide"),
                    errorPage, QStringList{QStringLiteral("guide")}));
    infra::OfficialDocsSearchProvider blockedProvider(fastOptions(), errorCatalog);
    request.keyword = QStringLiteral("Guide");
    expansion = domain::KnowledgeExpansion();
    const domain::AppError unavailable =
        blockedProvider.expand(request, domain::CancellationToken(), &expansion);
    QCOMPARE(unavailable.code(), domain::ErrorCode::PermissionDenied);
    QVERIFY2(unavailable.message().contains(QStringLiteral("不可达")),
             qPrintable(unavailable.message()));
    QCOMPARE(errorServer.requestCount(QStringLiteral("/docs/guide.html")), 0);

    // 目录中不存在匹配条目 → NotFound。
    request.keyword = QStringLiteral("unknown-entry-xyz");
    QCOMPARE(provider.expand(request, domain::CancellationToken(), &expansion).code(),
             domain::ErrorCode::NotFound);
}

void TestDiscoverySources::braveProviderRequiresKeyAndParsesResults()
{
    infra::BraveSearchProvider noKey(fastOptions());
    QVERIFY(!noKey.configured());
    const domain::ProviderInfo info = noKey.providerInfo();
    QCOMPARE(info.id, QStringLiteral("brave"));
    QCOMPARE(info.sourceType, QStringLiteral("general_web"));
    QVERIFY(info.credibility > 0.0 && info.credibility <= 1.0);
    QVERIFY(!info.termsUrl.isEmpty());
    const domain::ProviderCapabilities caps = noKey.capabilities();
    QVERIFY(caps.keywordSearch);
    QVERIFY(caps.requiresKey);
    QVERIFY(caps.languages.contains(QStringLiteral("zh")));
    QVERIFY(caps.languages.contains(QStringLiteral("en")));

    domain::SearchRequest request;
    request.keyword = QStringLiteral("mutex");
    request.maxResults = 5;
    QList<domain::SearchResultItem> hits;
    domain::AppError err = noKey.search(request, domain::CancellationToken(), &hits);
    QCOMPARE(err.code(), domain::ErrorCode::InvalidArgument);
    QVERIFY2(err.message().contains(QStringLiteral("KF_BRAVE_API_KEY")), qPrintable(err.message()));
    err = noKey.healthCheck(domain::CancellationToken(), nullptr);
    QCOMPARE(err.code(), domain::ErrorCode::InvalidArgument);
    QVERIFY(err.message().contains(QStringLiteral("KF_BRAVE_API_KEY")));

    FixtureServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    server.addRoute(QStringLiteral("/res/v1/web/search"), 200, QByteArray(kBraveJson));
    const QString key = QStringLiteral("brave-test-key");
    infra::BraveSearchProvider provider(
        fastOptions(), baseUrl(server) + QStringLiteral("/res/v1/web/search"), key);
    QVERIFY(provider.configured());

    err = provider.search(request, domain::CancellationToken(), &hits);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(hits.size(), 2);
    QCOMPARE(hits.at(0).title, QStringLiteral("Result One"));
    QCOMPARE(hits.at(0).url, QUrl(QStringLiteral("http://example.test/page")));
    QCOMPARE(hits.at(0).snippet, QStringLiteral("Desc & more"));
    QCOMPARE(hits.at(0).publishedAt, QStringLiteral("2 days ago"));
    QCOMPARE(hits.at(0).providerId, QStringLiteral("brave"));
    QCOMPARE(hits.at(0).sourceType, QStringLiteral("general_web"));
    QCOMPARE(hits.at(0).credibility, info.credibility);
    QCOMPARE(QString::fromLatin1(server.headerValue(QStringLiteral("X-Subscription-Token"))), key);
    QVERIFY(!server.targets().first().contains(key));

    // 401 → HttpStatusError 且错误消息不包含 Key。
    server.setRoute(QStringLiteral("/res/v1/web/search"), 401, QByteArray("{\"error\":{}}"));
    const domain::AppError unauthorized =
        provider.search(request, domain::CancellationToken(), &hits);
    QCOMPARE(unauthorized.code(), domain::ErrorCode::HttpStatusError);
    QCOMPARE(unauthorized.statusCode(), 401);
    QVERIFY2(!unauthorized.message().contains(key), qPrintable(unauthorized.message()));

    // 健康检查成功（fixture 返回 web 对象）。
    server.setRoute(QStringLiteral("/res/v1/web/search"), 200, QByteArray(kBraveJson));
    QString detail;
    QVERIFY2(provider.healthCheck(domain::CancellationToken(), &detail).isOk(),
             qPrintable(detail));
    QVERIFY(detail.contains(QStringLiteral("Brave")));
}

void TestDiscoverySources::providersRetry429WithBoundAndReportTimeoutCancellation()
{
    // 429 后成功：重试一次并返回正常结果。
    {
        FixtureServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        server.addRoute(QStringLiteral("/2.3/search/advanced"), 429, QByteArray("slow down"),
                        "text/plain; charset=utf-8");
        server.addRoute(QStringLiteral("/2.3/search/advanced"), 200, QByteArray(kStackExchangeJson));
        domain::AcquisitionOptions options = fastOptions();
        options.retry.maxRetries = 2;
        options.retry.retryDelayMs = 0;
        infra::StackExchangeSearchProvider provider(options, baseUrl(server) + QStringLiteral("/2.3"));
        domain::SearchRequest request;
        request.keyword = QStringLiteral("shared_ptr");
        request.maxResults = 5;
        QList<domain::SearchResultItem> hits;
        const domain::AppError err = provider.search(request, domain::CancellationToken(), &hits);
        QVERIFY2(err.isOk(), qPrintable(err.message()));
        QCOMPARE(hits.size(), 2);
        QCOMPARE(server.requestCount(QStringLiteral("/2.3/search/advanced")), 2);
    }

    // 持续 429：重试有上界（总尝试 = maxRetries + 1），最终返回 429。
    {
        FixtureServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        server.addRoute(QStringLiteral("/works"), 429, QByteArray("slow down"),
                        "text/plain; charset=utf-8");
        domain::AcquisitionOptions options = fastOptions();
        options.retry.maxRetries = 2;
        options.retry.retryDelayMs = 0;
        infra::CrossrefSearchProvider provider(
            options, baseUrl(server) + QStringLiteral("/works"));
        domain::SearchRequest request;
        request.keyword = QStringLiteral("graph");
        QList<domain::SearchResultItem> hits;
        const domain::AppError err = provider.search(request, domain::CancellationToken(), &hits);
        QCOMPARE(err.code(), domain::ErrorCode::HttpStatusError);
        QCOMPARE(err.statusCode(), 429);
        QCOMPARE(server.requestCount(QStringLiteral("/works")), 3);
    }

    // 超时：不伪装成功，如实返回 NetworkError（且不重试非 HTTP 错误）。
    {
        FixtureServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        server.setSilent(true);
        domain::AcquisitionOptions options = fastOptions();
        options.http.timeoutMs = 120;
        options.retry.maxRetries = 2;
        infra::ArxivSearchProvider provider(options,
                                            baseUrl(server) + QStringLiteral("/api/query"));
        domain::SearchRequest request;
        request.keyword = QStringLiteral("memory");
        QList<domain::SearchResultItem> hits;
        QElapsedTimer timer;
        timer.start();
        const domain::AppError err = provider.search(request, domain::CancellationToken(), &hits);
        QCOMPARE(err.code(), domain::ErrorCode::NetworkError);
        QVERIFY2(err.message().contains(QStringLiteral("timeout")), qPrintable(err.message()));
        QVERIFY2(timer.elapsed() < 3000, "timeout must be honored");
        QCOMPARE(server.requestCount(QStringLiteral("/api/query")), 1);
    }

    // 取消：已取消令牌在发出请求前即返回 UserCancelled，不发起网络请求。
    {
        FixtureServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        server.addRoute(QStringLiteral("/works"), 200, QByteArray(kCrossrefJson));
        infra::CrossrefSearchProvider provider(fastOptions(),
                                               baseUrl(server) + QStringLiteral("/works"));
        domain::CancellationToken token;
        token.cancel();
        domain::SearchRequest request;
        request.keyword = QStringLiteral("graph");
        QList<domain::SearchResultItem> hits;
        const domain::AppError err = provider.search(request, token, &hits);
        QCOMPARE(err.code(), domain::ErrorCode::UserCancelled);
        QCOMPARE(server.requestCount(), 0);
    }

    // 420/4xx 不重试：403 只请求一次。
    {
        FixtureServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        server.addRoute(QStringLiteral("/res/v1/web/search"), 403, QByteArray("denied"),
                        "text/plain; charset=utf-8");
        domain::AcquisitionOptions options = fastOptions();
        options.retry.maxRetries = 3;
        options.retry.retryDelayMs = 0;
        infra::BraveSearchProvider provider(
            options, baseUrl(server) + QStringLiteral("/res/v1/web/search"),
            QStringLiteral("key"));
        domain::SearchRequest request;
        request.keyword = QStringLiteral("mutex");
        QList<domain::SearchResultItem> hits;
        const domain::AppError err = provider.search(request, domain::CancellationToken(), &hits);
        QCOMPARE(err.code(), domain::ErrorCode::HttpStatusError);
        QCOMPARE(err.statusCode(), 403);
        QCOMPARE(server.requestCount(QStringLiteral("/res/v1/web/search")), 1);
    }
}

void TestDiscoverySources::healthChecksReportReachabilityAndFailure()
{
    // Wikipedia：siteinfo 成功 / 500 失败。
    {
        FixtureServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        server.addRoute(QStringLiteral("/w/api.php"), 200,
                        QByteArray("{\"query\":{\"general\":{\"sitename\":\"Fixture Wiki\"}}}"));
        infra::WikipediaSearchProvider provider(
            fastOptions(), baseUrl(server) + QStringLiteral("/w/api.php"),
            baseUrl(server) + QStringLiteral("/wiki"));
        QString detail;
        const domain::AppError ok = provider.healthCheck(domain::CancellationToken(), &detail);
        QVERIFY2(ok.isOk(), qPrintable(ok.message()));
        QVERIFY2(detail.contains(QStringLiteral("Fixture Wiki")), qPrintable(detail));

        server.setRoute(QStringLiteral("/w/api.php"), 500, QByteArray("error"),
                        "text/plain; charset=utf-8");
        detail.clear();
        const domain::AppError failed = provider.healthCheck(domain::CancellationToken(), &detail);
        QCOMPARE(failed.code(), domain::ErrorCode::HttpStatusError);
        QCOMPARE(failed.statusCode(), 500);
        QVERIFY(detail.isEmpty());
    }

    // StackExchange、arXiv、Crossref、GitHub 健康检查。
    {
        FixtureServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        server.addRoute(QStringLiteral("/2.3/info"), 200,
                        QByteArray("{\"items\":[{\"total_questions\":1}]}"));
        server.addRoute(QStringLiteral("/api/query"), 200, QByteArray(kArxivXml),
                        "application/atom+xml; charset=utf-8");
        server.addRoute(QStringLiteral("/works"), 200,
                        QByteArray("{\"message\":{\"items\":[]}}"));
        server.addRoute(QStringLiteral("/rate_limit"), 200,
                        QByteArray("{\"resources\":{\"core\":{\"remaining\":42}}}"));
        QString detail;

        infra::StackExchangeSearchProvider se(fastOptions(), baseUrl(server) + QStringLiteral("/2.3"));
        QVERIFY2(se.healthCheck(domain::CancellationToken(), &detail).isOk(), qPrintable(detail));
        QVERIFY(detail.contains(QStringLiteral("Stack Exchange")));

        infra::ArxivSearchProvider arxiv(fastOptions(), baseUrl(server) + QStringLiteral("/api/query"));
        detail.clear();
        QVERIFY2(arxiv.healthCheck(domain::CancellationToken(), &detail).isOk(), qPrintable(detail));
        QVERIFY(detail.contains(QStringLiteral("arXiv")));

        infra::CrossrefSearchProvider crossref(fastOptions(), baseUrl(server) + QStringLiteral("/works"));
        detail.clear();
        QVERIFY2(crossref.healthCheck(domain::CancellationToken(), &detail).isOk(), qPrintable(detail));
        QVERIFY(detail.contains(QStringLiteral("Crossref")));

        infra::GitHubSearchProvider github(fastOptions(), baseUrl(server));
        detail.clear();
        QVERIFY2(github.healthCheck(domain::CancellationToken(), &detail).isOk(), qPrintable(detail));
        QVERIFY(detail.contains(QStringLiteral("42")));
    }

    // OfficialDocs：本地目录健康检查；Brave：未配置报错 / 配置后成功。
    {
        infra::OfficialDocsSearchProvider docs(fastOptions());
        QString detail;
        QVERIFY2(docs.healthCheck(domain::CancellationToken(), &detail).isOk(), qPrintable(detail));
        QVERIFY(detail.contains(QStringLiteral("官方文档目录")));

        FixtureServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        server.addRoute(QStringLiteral("/res/v1/web/search"), 200, QByteArray(kBraveJson));
        infra::BraveSearchProvider brave(
            fastOptions(), baseUrl(server) + QStringLiteral("/res/v1/web/search"),
            QStringLiteral("key"));
        detail.clear();
        QVERIFY2(brave.healthCheck(domain::CancellationToken(), &detail).isOk(), qPrintable(detail));
        QVERIFY(detail.contains(QStringLiteral("Brave")));
    }
}

void TestDiscoverySources::providerRegistryQueriesCapabilitiesAndHealth()
{
    application::ProviderRegistry registry;
    QVERIFY(registry.all().isEmpty());
    QVERIFY(registry.keywordSearchProviders().isEmpty());
    QVERIFY(registry.healthCheck().isEmpty());

    QCOMPARE(registry.addProvider(nullptr).code(), domain::ErrorCode::InvalidArgument);

    auto zhProvider = std::make_shared<FakeProvider>(
        QStringLiteral("zh-only"), QStringLiteral("中文来源"), QStringLiteral("community"), 0.6,
        QStringList{QStringLiteral("zh")});
    zhProvider->m_healthDetail = QStringLiteral("zh ok");
    auto bothProvider = std::make_shared<FakeProvider>(
        QStringLiteral("both"), QStringLiteral("双语来源"), QStringLiteral("official_docs"), 0.9,
        QStringList{QStringLiteral("zh"), QStringLiteral("en")});
    bothProvider->m_healthError =
        domain::AppError(domain::ErrorCode::NotFound, QStringLiteral("down"));
    auto anyLanguage = std::make_shared<FakeProvider>(
        QStringLiteral("any"), QStringLiteral("任意语言"), QStringLiteral("academic"), 0.8, QStringList());
    anyLanguage->m_healthDetail = QStringLiteral("any ok");
    auto noKeyword = std::make_shared<FakeProvider>(
        QStringLiteral("nokw"), QStringLiteral("非搜索来源"), QStringLiteral("other"), 0.5,
        QStringList{QStringLiteral("zh")}, false);

    QVERIFY(registry.addProvider(zhProvider).isOk());
    QVERIFY(registry.addProvider(bothProvider).isOk());
    QVERIFY(registry.addProvider(anyLanguage).isOk());
    QVERIFY(registry.addProvider(noKeyword).isOk());
    QCOMPARE(registry.addProvider(zhProvider).code(), domain::ErrorCode::AlreadyExists);

    QVERIFY(registry.contains(QStringLiteral("zh-only")));
    QVERIFY(!registry.contains(QStringLiteral("missing")));
    QCOMPARE(registry.find(QStringLiteral("both")).get(), bothProvider.get());
    QCOMPARE(registry.all().size(), 4);
    QCOMPARE(registry.available().size(), 4);
    QCOMPARE(registry.infos().size(), 4);
    QCOMPARE(registry.infos().at(0).id, QStringLiteral("zh-only"));

    // 能力 + 语言筛选：未声明语言的来源（any）接受任意语言；nokw 不支持关键词搜索被排除。
    auto allKeyword = registry.keywordSearchProviders();
    QCOMPARE(allKeyword.size(), 3);
    auto zhProviders = registry.keywordSearchProviders(QStringLiteral("zh"));
    QCOMPARE(zhProviders.size(), 3);
    QVERIFY(zhProviders.contains(zhProvider));
    QVERIFY(zhProviders.contains(bothProvider));
    QVERIFY(zhProviders.contains(anyLanguage));
    QVERIFY(!zhProviders.contains(noKeyword));
    auto enProviders = registry.keywordSearchProviders(QStringLiteral("en"));
    QCOMPARE(enProviders.size(), 2);
    QVERIFY(enProviders.contains(bothProvider));
    QVERIFY(enProviders.contains(anyLanguage));
    QVERIFY(!enProviders.contains(zhProvider));

    // 健康检查逐个调用且不因单个失败中断。
    const QList<application::ProviderHealth> health = registry.healthCheck();
    QCOMPARE(health.size(), 4);
    QCOMPARE(health.at(0).providerId, QStringLiteral("zh-only"));
    QCOMPARE(health.at(0).displayName, QStringLiteral("中文来源"));
    QVERIFY(health.at(0).error.isOk());
    QCOMPARE(health.at(0).detail, QStringLiteral("zh ok"));
    QCOMPARE(health.at(1).providerId, QStringLiteral("both"));
    QCOMPARE(health.at(1).error.code(), domain::ErrorCode::NotFound);
    QVERIFY(!health.at(1).error.isOk());
    QVERIFY(health.at(2).error.isOk());
    QCOMPARE(health.at(2).detail, QStringLiteral("any ok"));
    QVERIFY(health.at(3).error.isOk());
    QCOMPARE(zhProvider->m_healthCalls, 1);
    QCOMPARE(bothProvider->m_healthCalls, 1);

    registry.addNote(QStringLiteral("提示 A"));
    registry.addNote(QStringLiteral("提示 A"));
    registry.addNote(QStringLiteral("提示 B"));
    QCOMPARE(registry.notes().size(), 2);

    QVERIFY(registry.removeProvider(QStringLiteral("zh-only")));
    QVERIFY(!registry.removeProvider(QStringLiteral("zh-only")));
    QCOMPARE(registry.all().size(), 3);
}

void TestDiscoverySources::defaultProviderRegistrationHonorsOptionalBraveKey()
{
    application::ProviderRegistry registry;
    application::DefaultProviderOptions options;
    options.acquisition = fastOptions();
    const domain::AppError err = application::registerDefaultProviders(&registry, options);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(registry.addProvider(nullptr).code(), domain::ErrorCode::InvalidArgument);

    const QStringList ids = [&registry]() {
        QStringList list;
        for (const domain::ProviderInfo &info : registry.infos())
            list.append(info.id);
        return list;
    }();
    QCOMPARE(ids, (QStringList{QStringLiteral("wikipedia"), QStringLiteral("stackexchange"),
                               QStringLiteral("arxiv"), QStringLiteral("crossref"),
                               QStringLiteral("github"), QStringLiteral("official-docs")}));
    QVERIFY(!registry.contains(QStringLiteral("brave")));
    QVERIFY(registry.notes().size() == 1);
    QVERIFY2(registry.notes().first().contains(QStringLiteral("KF_BRAVE_API_KEY")),
             qPrintable(registry.notes().join(QStringLiteral("; "))));

    for (const auto &provider : registry.all())
    {
        const domain::ProviderInfo info = provider->providerInfo();
        QVERIFY(!info.displayName.isEmpty());
        QVERIFY(!info.sourceType.isEmpty());
        QVERIFY(info.sourceType != QStringLiteral("other"));
        QVERIFY(info.baseUrl.startsWith(QStringLiteral("http")));
        QVERIFY(info.termsUrl.startsWith(QStringLiteral("http")));
        QVERIFY(info.credibility > 0.0 && info.credibility <= 1.0);
        const domain::ProviderCapabilities caps = provider->capabilities();
        QVERIFY(caps.keywordSearch);
        QVERIFY(!caps.requiresKey);
    }

    // OfficialDocs 声明 zh/en；默认维基保持应用既有中文端点，应为 zh。
    QVERIFY(registry.find(QStringLiteral("official-docs"))->capabilities().languages.contains(
        QStringLiteral("zh")));
    QCOMPARE(registry.find(QStringLiteral("wikipedia"))->capabilities().languages,
             QStringList{QStringLiteral("zh")});
    QVERIFY(registry.keywordSearchProviders(QStringLiteral("en")).size() >= 5);

    // 需要 Token 的 GitHub 不注册但也不阻塞默认集合；提供 Brave Key 时才注册该可选来源。
    application::ProviderRegistry withBrave;
    application::DefaultProviderOptions braveOptions;
    braveOptions.acquisition = fastOptions();
    braveOptions.braveApiKey = QStringLiteral("test-key");
    braveOptions.githubToken = QStringLiteral("gh-token");
    braveOptions.crossrefMailto = QStringLiteral("tester@example.test");
    QVERIFY2(application::registerDefaultProviders(&withBrave, braveOptions).isOk(),
             "register default providers with brave key failed");
    QVERIFY(withBrave.contains(QStringLiteral("brave")));
    QCOMPARE(withBrave.all().size(), 7);
    QVERIFY(withBrave.notes().isEmpty());
    const domain::ProviderCapabilities braveCaps =
        withBrave.find(QStringLiteral("brave"))->capabilities();
    QVERIFY(braveCaps.requiresKey);
    QCOMPARE(withBrave.find(QStringLiteral("brave"))->providerInfo().sourceType,
             QStringLiteral("general_web"));
    QCOMPARE(application::registerDefaultProviders(nullptr, options).code(),
             domain::ErrorCode::InvalidArgument);
}

void TestDiscoverySources::acquisitionServiceMultiSourceIsolatesProviderFailures()
{
    const qint64 subjectId = newSubject(QStringLiteral("E11-C 多源隔离 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);

    auto okProvider = std::make_shared<FakeProvider>(
        QStringLiteral("ok"), QStringLiteral("正常来源"), QStringLiteral("community"), 0.7,
        QStringList{QStringLiteral("zh")});
    domain::SearchResultItem good = makeItem(QStringLiteral("Good result"),
                                             QStringLiteral("http://example.test/good"));
    domain::SearchResultItem other = makeItem(QStringLiteral("Good 2"),
                                              QStringLiteral("https://example.test/good2"));
    domain::SearchResultItem badScheme = makeItem(QStringLiteral("FTP"), QStringLiteral("ftp://example.test/file"));
    okProvider->m_results = {good, badScheme, other};

    auto failing = std::make_shared<FakeProvider>(QStringLiteral("failing"),
                                                  QStringLiteral("500 来源"));
    failing->m_error = domain::AppError(domain::ErrorCode::HttpStatusError,
                                        QStringLiteral("http 500 from fixture"), 500);

    auto timeout = std::make_shared<FakeProvider>(QStringLiteral("timeout"),
                                                  QStringLiteral("超时来源"));
    timeout->m_error = domain::AppError(domain::ErrorCode::NetworkError,
                                        QStringLiteral("fetch timeout"));

    auto noKeyword = std::make_shared<FakeProvider>(
        QStringLiteral("nokw"), QStringLiteral("非搜索来源"), QStringLiteral("other"), 0.5,
        QStringList{QStringLiteral("zh")}, false);

    application::ProviderRegistry registry;
    QVERIFY(registry.addProvider(okProvider).isOk());
    QVERIFY(registry.addProvider(failing).isOk());
    QVERIFY(registry.addProvider(timeout).isOk());
    QVERIFY(registry.addProvider(noKeyword).isOk());
    auto service = makeService(registry);

    application::AcquisitionService::MultiSearchResult result;
    const domain::AppError err = service->searchMulti(
        subjectId, QStringLiteral("mutex"), QString(), 5, QStringList(),
        domain::CancellationToken(), &result);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(result.successProviders, 1);
    QCOMPARE(result.failedProviders, 2);
    QCOMPARE(result.outcomes.size(), 3);
    QCOMPARE(result.items.size(), 2); // ftp 被过滤，仅保留 http/https
    QCOMPARE(result.items.at(0).title, QStringLiteral("Good result"));
    QCOMPARE(result.items.at(0).providerId, QStringLiteral("ok"));
    QCOMPARE(result.items.at(0).sourceType, QStringLiteral("community"));
    QCOMPARE(result.items.at(0).sourceName, QStringLiteral("正常来源"));
    QCOMPARE(result.items.at(0).credibility, 0.7);
    QCOMPARE(result.items.at(1).title, QStringLiteral("Good 2"));

    QCOMPARE(result.outcomes.at(0).providerId, QStringLiteral("ok"));
    QVERIFY(result.outcomes.at(0).error.isOk());
    QCOMPARE(result.outcomes.at(0).resultCount, 2);
    QCOMPARE(result.outcomes.at(1).providerId, QStringLiteral("failing"));
    QCOMPARE(result.outcomes.at(1).error.code(), domain::ErrorCode::HttpStatusError);
    QCOMPARE(result.outcomes.at(1).error.statusCode(), 500);
    QCOMPARE(result.outcomes.at(2).providerId, QStringLiteral("timeout"));
    QCOMPARE(result.outcomes.at(2).error.code(), domain::ErrorCode::NetworkError);
    QCOMPARE(okProvider->m_searchCalls, 1);
    QCOMPARE(failing->m_searchCalls, 1);
    QCOMPARE(timeout->m_searchCalls, 1);
    QCOMPARE(noKeyword->m_searchCalls, 0);

    // 全部来源失败：返回首个错误并保留全部失败原因，items 为空。
    application::ProviderRegistry failingRegistry;
    QVERIFY(failingRegistry.addProvider(failing).isOk());
    QVERIFY(failingRegistry.addProvider(timeout).isOk());
    auto failingService = makeService(failingRegistry);
    application::AcquisitionService::MultiSearchResult failedResult;
    const domain::AppError allFailed = failingService->searchMulti(
        subjectId, QStringLiteral("mutex"), QString(), 5, QStringList(),
        domain::CancellationToken(), &failedResult);
    QCOMPARE(allFailed.code(), domain::ErrorCode::HttpStatusError);
    QCOMPARE(allFailed.statusCode(), 500);
    QCOMPARE(failedResult.successProviders, 0);
    QCOMPARE(failedResult.failedProviders, 2);
    QVERIFY(failedResult.items.isEmpty());
    QCOMPARE(failedResult.outcomes.size(), 2);
}

void TestDiscoverySources::acquisitionServiceMultiSourceAutoSelectsByLanguageAndCapability()
{
    const qint64 subjectId = newSubject(QStringLiteral("E11-C 语言筛选 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);

    auto zhOnly = std::make_shared<FakeProvider>(
        QStringLiteral("zh-only"), QStringLiteral("中文"), QStringLiteral("community"), 0.6,
        QStringList{QStringLiteral("zh")});
    zhOnly->m_results = {makeItem(QStringLiteral("zh item"), QStringLiteral("http://example.test/zh"))};
    auto enOnly = std::make_shared<FakeProvider>(
        QStringLiteral("en-only"), QStringLiteral("英文"), QStringLiteral("academic"), 0.8,
        QStringList{QStringLiteral("en")});
    enOnly->m_results = {makeItem(QStringLiteral("en item"), QStringLiteral("http://example.test/en"))};
    auto anyLang = std::make_shared<FakeProvider>(
        QStringLiteral("any"), QStringLiteral("任意"), QStringLiteral("official_docs"), 0.9,
        QStringList());
    anyLang->m_results = {makeItem(QStringLiteral("any item"), QStringLiteral("http://example.test/any"))};
    auto noKeyword = std::make_shared<FakeProvider>(
        QStringLiteral("nokw"), QStringLiteral("非搜索"), QStringLiteral("other"), 0.5,
        QStringList{QStringLiteral("zh")}, false);

    application::ProviderRegistry registry;
    QVERIFY(registry.addProvider(zhOnly).isOk());
    QVERIFY(registry.addProvider(enOnly).isOk());
    QVERIFY(registry.addProvider(anyLang).isOk());
    QVERIFY(registry.addProvider(noKeyword).isOk());
    auto service = makeService(registry);

    application::AcquisitionService::MultiSearchResult result;
    domain::AppError err = service->searchMulti(subjectId, QStringLiteral("kw"),
                                                QStringLiteral("zh"), 5, QStringList(),
                                                domain::CancellationToken(), &result);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(result.outcomes.size(), 2);
    QCOMPARE(result.successProviders, 2);
    QCOMPARE(result.items.size(), 2);
    QCOMPARE(zhOnly->m_searchCalls, 1);
    QCOMPARE(anyLang->m_searchCalls, 1);
    QCOMPARE(enOnly->m_searchCalls, 0);
    QCOMPARE(noKeyword->m_searchCalls, 0);

    result = application::AcquisitionService::MultiSearchResult();
    err = service->searchMulti(subjectId, QStringLiteral("kw"), QStringLiteral("EN"), 5,
                               QStringList(), domain::CancellationToken(), &result);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(result.outcomes.size(), 2);
    QCOMPARE(result.items.size(), 2);
    QCOMPARE(enOnly->m_searchCalls, 1);
    QCOMPARE(zhOnly->m_searchCalls, 1); // 未再次调用
    QCOMPARE(anyLang->m_searchCalls, 2);

    // 空语言 = 不筛选语言（仍排除不支持关键词搜索的来源）。
    result = application::AcquisitionService::MultiSearchResult();
    err = service->searchMulti(subjectId, QStringLiteral("kw"), QString(), 5, QStringList(),
                               domain::CancellationToken(), &result);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(result.outcomes.size(), 3);
    QCOMPARE(result.items.size(), 3);
    QCOMPARE(noKeyword->m_searchCalls, 0);
}

void TestDiscoverySources::acquisitionServiceMultiSourceHandlesExplicitProvidersAndErrors()
{
    const qint64 subjectId = newSubject(QStringLiteral("E11-C 显式来源 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);

    auto okProvider = std::make_shared<FakeProvider>(
        QStringLiteral("ok"), QStringLiteral("正常"), QStringLiteral("community"), 0.7);
    okProvider->m_results = {makeItem(QStringLiteral("A"), QStringLiteral("http://example.test/a")),
                             makeItem(QStringLiteral("B"), QStringLiteral("http://example.test/b")),
                             makeItem(QStringLiteral("C"), QStringLiteral("http://example.test/c"))};
    auto failing = std::make_shared<FakeProvider>(QStringLiteral("failing"), QStringLiteral("失败"));
    failing->m_error = domain::AppError(domain::ErrorCode::HttpStatusError,
                                        QStringLiteral("http 500"), 500);
    auto noKeyword = std::make_shared<FakeProvider>(
        QStringLiteral("nokw"), QStringLiteral("非搜索"), QStringLiteral("other"), 0.5,
        QStringList(), false);
    auto zhOnly = std::make_shared<FakeProvider>(
        QStringLiteral("zh-only"), QStringLiteral("中文"), QStringLiteral("community"), 0.6,
        QStringList{QStringLiteral("zh")});

    application::ProviderRegistry registry;
    QVERIFY(registry.addProvider(okProvider).isOk());
    QVERIFY(registry.addProvider(failing).isOk());
    QVERIFY(registry.addProvider(noKeyword).isOk());
    QVERIFY(registry.addProvider(zhOnly).isOk());
    auto service = makeService(registry);

    // 显式来源：未知/不支持/失败均记为 outcome，成功来源仍返回结果；显式来源不做语言过滤。
    application::AcquisitionService::MultiSearchResult result;
    const QStringList wanted{QStringLiteral("failing"), QStringLiteral("missing"),
                             QStringLiteral("nokw"), QStringLiteral("ok")};
    const domain::AppError err = service->searchMulti(
        subjectId, QStringLiteral("kw"), QStringLiteral("zh"), 2, wanted,
        domain::CancellationToken(), &result);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(result.outcomes.size(), 4);
    QCOMPARE(result.successProviders, 1);
    QCOMPARE(result.failedProviders, 3);
    QCOMPARE(result.items.size(), 2); // per-provider 上限 2 生效
    QCOMPARE(result.items.at(0).title, QStringLiteral("A"));
    QCOMPARE(result.items.at(1).title, QStringLiteral("B"));
    QVERIFY(!result.outcomes.at(0).error.isOk());
    QCOMPARE(result.outcomes.at(0).providerId, QStringLiteral("failing"));
    QCOMPARE(result.outcomes.at(1).providerId, QStringLiteral("missing"));
    QCOMPARE(result.outcomes.at(1).error.code(), domain::ErrorCode::NotFound);
    QCOMPARE(result.outcomes.at(2).providerId, QStringLiteral("nokw"));
    QCOMPARE(result.outcomes.at(2).error.code(), domain::ErrorCode::NotFound);
    QCOMPARE(result.outcomes.at(3).providerId, QStringLiteral("ok"));
    QVERIFY(result.outcomes.at(3).error.isOk());
    QCOMPARE(result.outcomes.at(3).resultCount, 2);
    QCOMPARE(noKeyword->m_searchCalls, 0);

    // 显式请求 zh-only 但 language=en：显式来源不被语言过滤跳过。
    result = application::AcquisitionService::MultiSearchResult();
    QVERIFY(service->searchMulti(subjectId, QStringLiteral("kw"), QStringLiteral("en"), 5,
                                 QStringList{QStringLiteral("zh-only")},
                                 domain::CancellationToken(), &result).isOk());
    QCOMPARE(zhOnly->m_searchCalls, 1);
    QCOMPARE(result.outcomes.size(), 1);

    // 显式来源全部失败/不存在 → 返回对应错误。
    result = application::AcquisitionService::MultiSearchResult();
    const domain::AppError onlyFail = service->searchMulti(
        subjectId, QStringLiteral("kw"), QString(), 5, QStringList{QStringLiteral("failing")},
        domain::CancellationToken(), &result);
    QCOMPARE(onlyFail.code(), domain::ErrorCode::HttpStatusError);
    QCOMPARE(onlyFail.statusCode(), 500);
    QCOMPARE(result.outcomes.size(), 1);
    QCOMPARE(result.failedProviders, 1);
    QVERIFY(result.items.isEmpty());

    result = application::AcquisitionService::MultiSearchResult();
    const domain::AppError onlyMissing = service->searchMulti(
        subjectId, QStringLiteral("kw"), QString(), 5, QStringList{QStringLiteral("missing")},
        domain::CancellationToken(), &result);
    QCOMPARE(onlyMissing.code(), domain::ErrorCode::NotFound);

    // 空注册表 + 自动选择 → 无可用来提示。
    application::ProviderRegistry emptyRegistry;
    auto emptyService = makeService(emptyRegistry);
    result = application::AcquisitionService::MultiSearchResult();
    const domain::AppError noProviders = emptyService->searchMulti(
        subjectId, QStringLiteral("kw"), QString(), 5, QStringList(),
        domain::CancellationToken(), &result);
    QCOMPARE(noProviders.code(), domain::ErrorCode::NotFound);
    QVERIFY(result.outcomes.isEmpty());
}

void TestDiscoverySources::acquisitionServiceMultiSourceValidatesInputsCancellationAndArchive()
{
    const qint64 subjectId = newSubject(QStringLiteral("E11-C 校验 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);
    auto provider = std::make_shared<FakeProvider>(QStringLiteral("ok"), QStringLiteral("正常"));
    provider->m_results = {makeItem(QStringLiteral("A"), QStringLiteral("http://example.test/a"))};
    application::ProviderRegistry registry;
    QVERIFY(registry.addProvider(provider).isOk());
    auto service = makeService(registry);

    application::AcquisitionService::MultiSearchResult result;
    QCOMPARE(service->searchMulti(subjectId, QStringLiteral("kw"), QString(), 5, QStringList(),
                                  domain::CancellationToken(), nullptr).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(service->searchMulti(0, QStringLiteral("kw"), QString(), 5, QStringList(),
                                  domain::CancellationToken(), &result).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(service->searchMulti(subjectId, QStringLiteral("  "), QString(), 5, QStringList(),
                                  domain::CancellationToken(), &result).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(service->searchMulti(subjectId, QStringLiteral("kw"), QString(), 0, QStringList(),
                                  domain::CancellationToken(), &result).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(service->searchMulti(subjectId, QStringLiteral("kw"), QString(), 51, QStringList(),
                                  domain::CancellationToken(), &result).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(provider->m_searchCalls, 0);

    // 预先取消：不调用任何来源。
    domain::CancellationToken cancelled;
    cancelled.cancel();
    QCOMPARE(service->searchMulti(subjectId, QStringLiteral("kw"), QString(), 5, QStringList(),
                                  cancelled, &result).code(),
             domain::ErrorCode::UserCancelled);
    QCOMPARE(provider->m_searchCalls, 0);

    // 归档主题只读：不调用来源。
    const qint64 archived = newSubject(QStringLiteral("E11-C 归档 %1").arg(++m_seq));
    QVERIFY(archived > 0);
    QVERIFY(m_subjects->archive(archived).isOk());
    QCOMPARE(service->searchMulti(archived, QStringLiteral("kw"), QString(), 5, QStringList(),
                                  domain::CancellationToken(), &result).code(),
             domain::ErrorCode::PermissionDenied);
    QCOMPARE(provider->m_searchCalls, 0);

    // 来源在列表中途取消：保留已完成来源结果并返回 UserCancelled。
    auto cancelledProvider = std::make_shared<FakeProvider>(QStringLiteral("cancel"));
    cancelledProvider->m_error = domain::AppError(domain::ErrorCode::UserCancelled,
                                                  QStringLiteral("cancelled"));
    application::ProviderRegistry cancelRegistry;
    QVERIFY(cancelRegistry.addProvider(provider).isOk());
    QVERIFY(cancelRegistry.addProvider(cancelledProvider).isOk());
    auto cancelService = makeService(cancelRegistry);
    result = application::AcquisitionService::MultiSearchResult();
    const domain::AppError err = cancelService->searchMulti(
        subjectId, QStringLiteral("kw"), QString(), 5, QStringList(), domain::CancellationToken(),
        &result);
    QCOMPARE(err.code(), domain::ErrorCode::UserCancelled);
    QCOMPARE(result.outcomes.size(), 2);
    QCOMPARE(result.successProviders, 1);
    QCOMPARE(result.items.size(), 1);
    QCOMPARE(result.items.at(0).title, QStringLiteral("A"));
}

void TestDiscoverySources::acquisitionServiceUsesConfiguredDefaultProvider()
{
    const qint64 subjectId = newSubject(QStringLiteral("E11-C 默认来源 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);

    auto fake = std::make_shared<FakeProvider>(QStringLiteral("fake-default"),
                                               QStringLiteral("默认来源"));
    fake->m_results = {makeItem(QStringLiteral("Default hit"),
                                QStringLiteral("http://example.test/default"))};
    domain::KeywordSuggestion suggestion;
    suggestion.keyword = QStringLiteral("refined keyword");
    suggestion.description = QStringLiteral("desc");
    fake->m_suggestions.append(suggestion);
    fake->m_expansion.entryTitle = QStringLiteral("Entry");
    fake->m_expansion.entryUrl = QUrl(QStringLiteral("http://example.test/entry"));
    domain::KnowledgePointNode point;
    point.title = QStringLiteral("Section");
    point.kind = QStringLiteral("section");
    point.level = 1;
    point.url = fake->m_expansion.entryUrl;
    fake->m_expansion.points.append(point);

    application::ProviderRegistry registry;
    QVERIFY(registry.addProvider(fake).isOk());
    auto service = makeService(registry, QStringLiteral("fake-default"));

    QList<domain::SearchResultItem> hits;
    QVERIFY2(service->search(subjectId, QStringLiteral("kw"), 5, &hits).isOk(),
             "default provider search must succeed");
    QCOMPARE(fake->m_searchCalls, 1);
    QCOMPARE(hits.size(), 1);
    QCOMPARE(hits.first().title, QStringLiteral("Default hit"));

    QList<domain::KeywordSuggestion> suggestions;
    QVERIFY2(service->suggestKeywords(subjectId, QStringLiteral("kw"), 5, &suggestions).isOk(),
             "default provider suggest must succeed");
    QCOMPARE(fake->m_suggestCalls, 1);
    QCOMPARE(suggestions.size(), 1);
    QCOMPARE(suggestions.first().keyword, QStringLiteral("refined keyword"));

    domain::KnowledgeExpansion expansion;
    QVERIFY2(service->expandKnowledgePoints(subjectId, QStringLiteral("Entry"), &expansion).isOk(),
             "default provider expand must succeed");
    QCOMPARE(fake->m_expandCalls, 1);
    QCOMPARE(expansion.entryTitle, QStringLiteral("Entry"));
    QCOMPARE(expansion.points.size(), 1);

    // 默认来源未注册：如实报 NotFound，而不是偷偷回落到维基。
    application::ProviderRegistry otherRegistry;
    QVERIFY(otherRegistry.addProvider(std::make_shared<FakeProvider>(QStringLiteral("other"))).isOk());
    auto missingDefaultService = makeService(otherRegistry, QStringLiteral("does-not-exist"));
    QCOMPARE(missingDefaultService->search(subjectId, QStringLiteral("kw"), 5, &hits).code(),
             domain::ErrorCode::NotFound);
    QCOMPARE(missingDefaultService->suggestKeywords(subjectId, QStringLiteral("kw"), 5,
                                                    &suggestions).code(),
             domain::ErrorCode::NotFound);
    QCOMPARE(missingDefaultService->expandKnowledgePoints(subjectId, QStringLiteral("kw"),
                                                          &expansion).code(),
             domain::ErrorCode::NotFound);

    // 注册表只读访问：服务暴露的来源集合与注入一致。
    QCOMPARE(service->providerRegistry().all().size(), 1);
    QCOMPARE(service->providerRegistry().infos().first().id, QStringLiteral("fake-default"));
}

void TestDiscoverySources::searchFusionNormalizesUrlVariants()
{
    using application::SearchFusion;

    QCOMPARE(SearchFusion::normalizeUrl(QStringLiteral(
                 "HTTPS://Example.TEST:443/a/b/?utm_source=x&utm_medium=y&gclid=1#frag")),
             QStringLiteral("https://example.test/a/b"));
    QCOMPARE(SearchFusion::normalizeUrl(QStringLiteral("HTTP://Example.test:80/Path/")),
             QStringLiteral("http://example.test/Path"));
    QCOMPARE(SearchFusion::normalizeUrl(QStringLiteral("https://example.test:8443/a/")),
             QStringLiteral("https://example.test:8443/a"));
    QCOMPARE(SearchFusion::normalizeUrl(QStringLiteral("https://example.test/p?b=2&a=1&utm_campaign=z#x")),
             QStringLiteral("https://example.test/p?a=1&b=2"));
    QCOMPARE(SearchFusion::normalizeUrl(QStringLiteral("https://example.test/page?q=c%2B%2B&utm_source=1")),
             QStringLiteral("https://example.test/page?q=c++"));
    QCOMPARE(SearchFusion::normalizeUrl(QStringLiteral("https://example.test")),
             QStringLiteral("https://example.test/"));
    QCOMPARE(SearchFusion::normalizeUrl(QStringLiteral("https://example.test/?fbclid=abc&ref=home")),
             QStringLiteral("https://example.test/"));
    QCOMPARE(SearchFusion::normalizeUrl(QStringLiteral("https://example.test/x?keep=1&mc_cid=9#top")),
             QStringLiteral("https://example.test/x?keep=1"));

    QCOMPARE(SearchFusion::normalizeUrl(QStringLiteral("ftp://example.test/a")), QString());
    QCOMPARE(SearchFusion::normalizeUrl(QStringLiteral("mailto:a@example.test")), QString());
    QCOMPARE(SearchFusion::normalizeUrl(QStringLiteral("not a url")), QString());
    QCOMPARE(SearchFusion::normalizeUrl(QStringLiteral("http:///only-path")), QString());
    QCOMPARE(SearchFusion::normalizeUrl(QStringLiteral("   ")), QString());
}

void TestDiscoverySources::searchFusionNormalizesTitlesAndHashesContent()
{
    using application::SearchFusion;

    QCOMPARE(SearchFusion::normalizeTitle(QStringLiteral("  互斥锁  ")), QStringLiteral("互斥锁"));
    QCOMPARE(SearchFusion::normalizeTitle(QStringLiteral("  互斥锁  "), true), QStringLiteral("mutex"));
    QCOMPARE(SearchFusion::normalizeTitle(QStringLiteral("Mutex"), true), QStringLiteral("mutex"));
    QCOMPARE(SearchFusion::normalizeTitle(QStringLiteral("C++  Smart-Pointer!")),
             QStringLiteral("c++ smart pointer"));
    QCOMPARE(SearchFusion::normalizeTitle(QStringLiteral("C++"), true), QStringLiteral("c++"));
    QCOMPARE(SearchFusion::normalizeTitle(QStringLiteral("C"), true), QStringLiteral("c"));
    QCOMPARE(SearchFusion::normalizeTitle(QString()), QString());

    QVERIFY(SearchFusion::contentHash(QString()).isEmpty());
    QVERIFY(SearchFusion::contentHash(QStringLiteral(" \n\t ")).isEmpty());
    const QString hash1 =
        SearchFusion::contentHash(QStringLiteral("Graph & Learning\r\npage"));
    const QString hash2 =
        SearchFusion::contentHash(QStringLiteral("Graph   &  Learning\n page "));
    QCOMPARE(hash1.size(), 64);
    QCOMPARE(hash1, hash2);
    QVERIFY(hash1 != SearchFusion::contentHash(QStringLiteral("different text")));
}

void TestDiscoverySources::searchFusionDeduplicatesUrlVariantsAndMergesMultiSourceEvidence()
{
    domain::SearchResultItem wikiItem =
        makeItem(QStringLiteral("Mutex"),
                 QStringLiteral("https://example.test/wiki/Mutex?utm_source=feed#History"));
    wikiItem.providerId = QStringLiteral("wikipedia");
    wikiItem.sourceName = QStringLiteral("维基百科");
    wikiItem.sourceType = QStringLiteral("encyclopedia");
    wikiItem.credibility = 0.7;
    wikiItem.snippet = QStringLiteral("Overview of mutual exclusion.");

    domain::FusionInput wikiInput = application::SearchFusion::makeInput(
        wikiItem, 0, 0, 0, QStringLiteral("en"), QStringLiteral("mutex"),
        QStringLiteral("definition"));
    QCOMPARE(wikiInput.provider, QStringLiteral("wikipedia"));
    QCOMPARE(wikiInput.sourceName, QStringLiteral("维基百科"));
    QCOMPARE(wikiInput.sourceType, QStringLiteral("encyclopedia"));
    QCOMPARE(wikiInput.credibility, 0.7);
    QCOMPARE(wikiInput.url, QStringLiteral("https://example.test/wiki/Mutex?utm_source=feed#History"));
    QCOMPARE(wikiInput.queryKeyword, QStringLiteral("mutex"));
    QCOMPARE(wikiInput.dimension, QStringLiteral("definition"));

    QList<domain::FusionInput> inputs;
    inputs.append(wikiInput);
    inputs.append(makeFusionInput(QStringLiteral("stackexchange"), QStringLiteral("Stack Exchange"),
                                  QStringLiteral("community"), 0.6,
                                  QStringLiteral("How does mutex work?"),
                                  QStringLiteral("HTTPS://Example.TEST:443/wiki/Mutex/"),
                                  QStringLiteral("Q&A about locks."), QString(), QStringLiteral("en")));
    inputs.append(makeFusionInput(QStringLiteral("arxiv"), QStringLiteral("arXiv"),
                                  QStringLiteral("academic"), 0.8,
                                  QStringLiteral("Mutex formal model"),
                                  QStringLiteral("https://example.test/wiki/Mutex#top"),
                                  QStringLiteral("Formal analysis."), QString(), QStringLiteral("en")));

    domain::FusionOutcome out;
    domain::AppError err = application::SearchFusion::fuse(inputs, &out);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QVERIFY(fusionCounterInvariant(out.stats));
    QCOMPARE(out.stats.inputCount, 3);
    QCOMPARE(out.stats.uniqueCount, 1);
    QCOMPARE(out.stats.duplicateUrlCount, 2);
    QCOMPARE(out.stats.duplicateHashCount, 0);
    QCOMPARE(out.stats.duplicateSimilarCount, 0);
    QCOMPARE(out.stats.skippedCount, 0);
    QCOMPARE(out.stats.existingDuplicateCount, 0);
    QCOMPARE(out.stats.multiSourceGroupCount, 1);

    QCOMPARE(out.records.size(), 3);
    QCOMPARE(out.records.at(0).collectionStatus, domain::DiscoveryResultStatus::New);
    QCOMPARE(out.records.at(1).collectionStatus, domain::DiscoveryResultStatus::DuplicateUrl);
    QCOMPARE(out.records.at(2).collectionStatus, domain::DiscoveryResultStatus::DuplicateUrl);
    for (const domain::DiscoveryResultRecord &record : out.records)
    {
        QCOMPARE(record.normalizedUrl, QStringLiteral("https://example.test/wiki/Mutex"));
        QCOMPARE(record.dedupGroupKey, QStringLiteral("url:https://example.test/wiki/Mutex"));
    }
    // 来源追溯字段完整保留（不同来源各自保留自己的元数据）。
    QCOMPARE(out.records.at(0).provider, QStringLiteral("wikipedia"));
    QCOMPARE(out.records.at(0).sourceName, QStringLiteral("维基百科"));
    QCOMPARE(out.records.at(0).sourceType, domain::SourceType::Encyclopedia);
    QCOMPARE(out.records.at(0).credibility, 0.7);
    QCOMPARE(out.records.at(1).provider, QStringLiteral("stackexchange"));
    QCOMPARE(out.records.at(1).sourceName, QStringLiteral("Stack Exchange"));
    QCOMPARE(out.records.at(1).sourceType, domain::SourceType::Community);
    QCOMPARE(out.records.at(1).credibility, 0.6);
    QCOMPARE(out.records.at(2).provider, QStringLiteral("arxiv"));
    QCOMPARE(out.records.at(2).sourceType, domain::SourceType::Academic);
    QCOMPARE(out.records.at(2).credibility, 0.8);

    QCOMPARE(out.groups.size(), 1);
    const domain::FusedResult &group = out.groups.first();
    QCOMPARE(group.dedupGroupKey, QStringLiteral("url:https://example.test/wiki/Mutex"));
    QCOMPARE(group.normalizedUrl, QStringLiteral("https://example.test/wiki/Mutex"));
    QCOMPARE(group.title, QStringLiteral("Mutex"));
    QCOMPARE(group.normalizedTitle, QStringLiteral("mutex"));
    QCOMPARE(group.primaryIndex, 0);
    QCOMPARE(group.credibility, 0.8);
    QCOMPARE(group.sourceType, QStringLiteral("academic"));
    QVERIFY(!group.duplicateOfExisting);
    QCOMPARE(group.duplicateStatus, domain::DiscoveryResultStatus::New);
    QCOMPARE(group.evidences.size(), 3);
    QCOMPARE(group.evidences.at(0).status, domain::DiscoveryResultStatus::New);
    QCOMPARE(group.evidences.at(1).status, domain::DiscoveryResultStatus::DuplicateUrl);
    QCOMPARE(group.evidences.at(2).status, domain::DiscoveryResultStatus::DuplicateUrl);
    QCOMPARE(group.evidences.at(1).provider, QStringLiteral("stackexchange"));
    QCOMPARE(group.evidences.at(1).sourceType, QStringLiteral("community"));
    QCOMPARE(group.evidences.at(1).credibility, 0.6);
    QCOMPARE(group.evidences.at(2).provider, QStringLiteral("arxiv"));
    QCOMPARE(group.evidences.at(2).sourceType, QStringLiteral("academic"));
    QCOMPARE(group.evidences.at(2).credibility, 0.8);
}

void TestDiscoverySources::searchFusionDeduplicatesContentHashTitleSimilarityAndSynonyms()
{
    QList<domain::FusionInput> inputs;
    // 1/2：不同 URL、不同标题，但正文归一后内容哈希相同 → duplicate_hash。
    inputs.append(makeFusionInput(QStringLiteral("wikipedia"), QStringLiteral("维基百科"),
                                  QStringLiteral("encyclopedia"), 0.7, QStringLiteral("Mutex Notes"),
                                  QStringLiteral("https://example.test/a/mutex-notes"),
                                  QStringLiteral("Locks guard shared state."),
                                  QStringLiteral("Locks guard shared state across threads.")));
    inputs.append(makeFusionInput(QStringLiteral("crossref"), QStringLiteral("Crossref"),
                                  QStringLiteral("academic"), 0.85,
                                  QStringLiteral("Mutex Notes Copy"),
                                  QStringLiteral("https://mirror.test/mutex-copy"),
                                  QStringLiteral("Locks guard shared state."),
                                  QStringLiteral("  Locks guard shared state\n across threads.  ")));
    // 3/4：标题同义（Mutex ↔ 互斥锁）→ duplicate_similar + synonymMergedCount。
    inputs.append(makeFusionInput(QStringLiteral("stackexchange"), QStringLiteral("Stack Exchange"),
                                  QStringLiteral("community"), 0.6, QStringLiteral("Mutex"),
                                  QStringLiteral("https://example.test/b/mutex")));
    inputs.append(makeFusionInput(QStringLiteral("brave"), QStringLiteral("Brave"),
                                  QStringLiteral("general_web"), 0.8, QStringLiteral("互斥锁"),
                                  QStringLiteral("https://example.test/b/other")));
    // 5/6：标题高度相似 → duplicate_similar。
    inputs.append(makeFusionInput(QStringLiteral("wikipedia"), QStringLiteral("维基百科"),
                                  QStringLiteral("encyclopedia"), 0.7,
                                  QStringLiteral("C++ Smart Pointer Guide"),
                                  QStringLiteral("https://example.test/c/smart-pointer")));
    inputs.append(makeFusionInput(QStringLiteral("brave"), QStringLiteral("Brave"),
                                  QStringLiteral("general_web"), 0.55,
                                  QStringLiteral("C++ Smart Pointers Guide"),
                                  QStringLiteral("https://example.test/c/smart-pointers")));
    // 7/8：主题不同，不应被归并。
    inputs.append(makeFusionInput(QStringLiteral("wikipedia"), QStringLiteral("维基百科"),
                                  QStringLiteral("encyclopedia"), 0.5,
                                  QStringLiteral("Python Asyncio Tutorial"),
                                  QStringLiteral("https://example.test/d/python"),
                                  QStringLiteral("Event loop basics.")));
    inputs.append(makeFusionInput(QStringLiteral("wikipedia"), QStringLiteral("维基百科"),
                                  QStringLiteral("encyclopedia"), 0.5,
                                  QStringLiteral("C++ Memory Management Guide"),
                                  QStringLiteral("https://example.test/d/memory"),
                                  QStringLiteral("Allocators and lifetimes.")));

    domain::FusionOutcome out;
    domain::AppError err = application::SearchFusion::fuse(inputs, &out);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QVERIFY(fusionCounterInvariant(out.stats));
    QCOMPARE(out.stats.inputCount, 8);
    QCOMPARE(out.stats.uniqueCount, 5);
    QCOMPARE(out.stats.duplicateUrlCount, 0);
    QCOMPARE(out.stats.duplicateHashCount, 1);
    QCOMPARE(out.stats.duplicateSimilarCount, 2);
    QCOMPARE(out.stats.synonymMergedCount, 1);
    QCOMPARE(out.stats.skippedCount, 0);
    QCOMPARE(out.stats.multiSourceGroupCount, 3);
    QCOMPARE(out.groups.size(), 5);
    QCOMPARE(out.records.size(), 8);

    QCOMPARE(out.records.at(0).collectionStatus, domain::DiscoveryResultStatus::New);
    QCOMPARE(out.records.at(1).collectionStatus, domain::DiscoveryResultStatus::DuplicateHash);
    QCOMPARE(out.records.at(2).collectionStatus, domain::DiscoveryResultStatus::New);
    QCOMPARE(out.records.at(3).collectionStatus, domain::DiscoveryResultStatus::DuplicateSimilar);
    QCOMPARE(out.records.at(4).collectionStatus, domain::DiscoveryResultStatus::New);
    QCOMPARE(out.records.at(5).collectionStatus, domain::DiscoveryResultStatus::DuplicateSimilar);
    QCOMPARE(out.records.at(6).collectionStatus, domain::DiscoveryResultStatus::New);
    QCOMPARE(out.records.at(7).collectionStatus, domain::DiscoveryResultStatus::New);

    // 重复项 dedupGroupKey 指向代表组，不新建组。
    QCOMPARE(out.records.at(1).dedupGroupKey, out.records.at(0).dedupGroupKey);
    QCOMPARE(out.records.at(3).dedupGroupKey, out.records.at(2).dedupGroupKey);
    QCOMPARE(out.records.at(5).dedupGroupKey, out.records.at(4).dedupGroupKey);
    QCOMPARE(out.records.at(1).dedupGroupKey, QStringLiteral("url:https://example.test/a/mutex-notes"));
    QCOMPARE(out.records.at(3).dedupGroupKey, QStringLiteral("url:https://example.test/b/mutex"));
    QCOMPARE(out.records.at(5).dedupGroupKey,
             QStringLiteral("url:https://example.test/c/smart-pointer"));

    // 同义归并后的组证据保留两条来源，组可信度取最大、来源类型取最高可信度证据。
    bool foundSynonymGroup = false;
    bool foundHashGroup = false;
    for (const domain::FusedResult &group : out.groups)
    {
        if (group.dedupGroupKey == QStringLiteral("url:https://example.test/b/mutex"))
        {
            foundSynonymGroup = true;
            QCOMPARE(group.evidences.size(), 2);
            QCOMPARE(group.evidences.at(1).title, QStringLiteral("互斥锁"));
            QCOMPARE(group.evidences.at(1).status, domain::DiscoveryResultStatus::DuplicateSimilar);
            QCOMPARE(group.credibility, 0.8);
            QCOMPARE(group.sourceType, QStringLiteral("general_web"));
        }
        if (group.dedupGroupKey == QStringLiteral("url:https://example.test/a/mutex-notes"))
        {
            foundHashGroup = true;
            QCOMPARE(group.evidences.size(), 2);
            QCOMPARE(group.evidences.at(1).provider, QStringLiteral("crossref"));
            QCOMPARE(group.evidences.at(1).status, domain::DiscoveryResultStatus::DuplicateHash);
            QCOMPARE(group.credibility, 0.85);
            QCOMPARE(group.sourceType, QStringLiteral("academic"));
            QVERIFY(!group.contentHash.isEmpty());
        }
    }
    QVERIFY(foundSynonymGroup);
    QVERIFY(foundHashGroup);
}

void TestDiscoverySources::searchFusionSimilarityThresholdAndOptionsControlMerging()
{
    // 1) 内容（摘要）相似归并：标题不同、URL 不同，摘要仅差一个复数 s。
    QList<domain::FusionInput> contentInputs;
    contentInputs.append(makeFusionInput(QStringLiteral("wikipedia"), QStringLiteral("维基百科"),
                                         QStringLiteral("encyclopedia"), 0.7,
                                         QStringLiteral("Memory Management Notes"),
                                         QStringLiteral("https://example.test/x1"),
                                         QStringLiteral("C++ smart pointers manage dynamic memory "
                                                        "automatically with reference counting.")));
    contentInputs.append(makeFusionInput(QStringLiteral("stackexchange"),
                                         QStringLiteral("Stack Exchange"),
                                         QStringLiteral("community"), 0.6,
                                         QStringLiteral("Ownership Overview"),
                                         QStringLiteral("https://example.test/x2"),
                                         QStringLiteral("C++ smart pointer manages dynamic memory "
                                                        "automatically with reference counting.")));
    domain::FusionOutcome contentOut;
    QVERIFY(application::SearchFusion::fuse(contentInputs, &contentOut).isOk());
    QVERIFY(fusionCounterInvariant(contentOut.stats));
    QCOMPARE(contentOut.stats.uniqueCount, 1);
    QCOMPARE(contentOut.stats.duplicateSimilarCount, 1);
    QCOMPARE(contentOut.stats.multiSourceGroupCount, 1);
    QCOMPARE(contentOut.groups.size(), 1);
    QCOMPARE(contentOut.groups.first().evidences.size(), 2);
    QCOMPARE(contentOut.groups.first().evidences.at(1).provider, QStringLiteral("stackexchange"));

    domain::FusionOptions noText;
    noText.matchSimilarTitles = false;
    noText.matchSimilarContent = false;
    domain::FusionOutcome noTextOut;
    QVERIFY(application::SearchFusion::fuse(contentInputs, QList<domain::DiscoveryResultRecord>(),
                                            noText, &noTextOut)
                .isOk());
    QCOMPARE(noTextOut.stats.uniqueCount, 2);
    QCOMPARE(noTextOut.stats.duplicateSimilarCount, 0);
    QCOMPARE(noTextOut.groups.size(), 2);

    // 2) 标题相似度阈值：默认 0.82 归并；“C++ Smart Pointers Guide”约 0.88。
    QList<domain::FusionInput> titleInputs;
    titleInputs.append(makeFusionInput(QStringLiteral("wikipedia"), QStringLiteral("维基百科"),
                                       QStringLiteral("encyclopedia"), 0.7,
                                       QStringLiteral("C++ Smart Pointer Guide"),
                                       QStringLiteral("https://example.test/y1")));
    titleInputs.append(makeFusionInput(QStringLiteral("brave"), QStringLiteral("Brave"),
                                       QStringLiteral("general_web"), 0.55,
                                       QStringLiteral("C++ Smart Pointers Guide"),
                                       QStringLiteral("https://example.test/y2")));
    domain::FusionOutcome titleOut;
    QVERIFY(application::SearchFusion::fuse(titleInputs, &titleOut).isOk());
    QCOMPARE(titleOut.stats.uniqueCount, 1);
    QCOMPARE(titleOut.stats.duplicateSimilarCount, 1);

    domain::FusionOptions strict;
    strict.similarThreshold = 0.99;
    domain::FusionOutcome strictOut;
    QVERIFY(application::SearchFusion::fuse(titleInputs, QList<domain::DiscoveryResultRecord>(),
                                            strict, &strictOut)
                .isOk());
    QCOMPARE(strictOut.stats.uniqueCount, 2);
    QCOMPARE(strictOut.stats.duplicateSimilarCount, 0);

    // 3) 别名开关：关闭后 Mutex 与 互斥锁 不再归并。
    QList<domain::FusionInput> aliasInputs;
    aliasInputs.append(makeFusionInput(QStringLiteral("stackexchange"),
                                       QStringLiteral("Stack Exchange"),
                                       QStringLiteral("community"), 0.6,
                                       QStringLiteral("Mutex"),
                                       QStringLiteral("https://example.test/m1")));
    aliasInputs.append(makeFusionInput(QStringLiteral("wikipedia"), QStringLiteral("维基百科"),
                                       QStringLiteral("encyclopedia"), 0.7,
                                       QStringLiteral("互斥锁"),
                                       QStringLiteral("https://example.test/m2")));
    domain::FusionOutcome aliasOut;
    QVERIFY(application::SearchFusion::fuse(aliasInputs, &aliasOut).isOk());
    QCOMPARE(aliasOut.stats.uniqueCount, 1);
    QCOMPARE(aliasOut.stats.duplicateSimilarCount, 1);
    QCOMPARE(aliasOut.stats.synonymMergedCount, 1);

    domain::FusionOptions noAlias;
    noAlias.aliasesEnabled = false;
    domain::FusionOutcome noAliasOut;
    QVERIFY(application::SearchFusion::fuse(aliasInputs, QList<domain::DiscoveryResultRecord>(),
                                            noAlias, &noAliasOut)
                .isOk());
    QCOMPARE(noAliasOut.stats.uniqueCount, 2);
    QCOMPARE(noAliasOut.stats.duplicateSimilarCount, 0);
    QCOMPARE(noAliasOut.stats.synonymMergedCount, 0);
}

void TestDiscoverySources::searchFusionMarksExistingDuplicatesAndSkipsInvalidUrls()
{
    domain::DiscoveryResultRecord existing;
    existing.taskId = 7;
    existing.provider = QStringLiteral("wikipedia");
    existing.sourceName = QStringLiteral("维基百科");
    existing.sourceType = domain::SourceType::Encyclopedia;
    existing.credibility = 0.7;
    existing.title = QStringLiteral("Existing Page");
    existing.normalizedTitle =
        application::SearchFusion::normalizeTitle(existing.title, true);
    existing.url = QStringLiteral("https://example.test/existing/page");
    existing.normalizedUrl = QStringLiteral("https://example.test/existing/page");
    existing.snippet = QStringLiteral("existing snippet");
    existing.contentHash =
        application::SearchFusion::contentHash(QStringLiteral("existing unique body text"));
    existing.collectionStatus = domain::DiscoveryResultStatus::New;
    existing.dedupGroupKey = QStringLiteral("url:https://example.test/existing/page");

    QList<domain::FusionInput> inputs;
    inputs.append(makeFusionInput(QStringLiteral("brave"), QStringLiteral("Brave"),
                                  QStringLiteral("general_web"), 0.55,
                                  QStringLiteral("Existing Page Variant"),
                                  QStringLiteral("https://example.test/existing/page/?utm_source=news#top"),
                                  QStringLiteral("other snippet")));
    inputs.append(makeFusionInput(QStringLiteral("crossref"), QStringLiteral("Crossref"),
                                  QStringLiteral("academic"), 0.82,
                                  QStringLiteral("Mirror Copy"),
                                  QStringLiteral("https://mirror.test/copy"),
                                  QStringLiteral("whatever"),
                                  QStringLiteral("existing unique body text")));
    inputs.append(makeFusionInput(QStringLiteral("stackexchange"),
                                  QStringLiteral("Stack Exchange"),
                                  QStringLiteral("community"), 0.6,
                                  QStringLiteral("Existing Page"),
                                  QStringLiteral("https://example.test/other-existing-title"),
                                  QStringLiteral("different")));
    inputs.append(makeFusionInput(QStringLiteral("brave"), QStringLiteral("Brave"),
                                  QStringLiteral("general_web"), 0.5,
                                  QStringLiteral("No URL"), QString()));
    inputs.append(makeFusionInput(QStringLiteral("brave"), QStringLiteral("Brave"),
                                  QStringLiteral("general_web"), 0.5,
                                  QStringLiteral("Ftp Link"),
                                  QStringLiteral("ftp://example.test/file")));
    inputs.append(makeFusionInput(QStringLiteral("wikipedia"), QStringLiteral("维基百科"),
                                  QStringLiteral("encyclopedia"), 0.7,
                                  QStringLiteral("Brand New Topic"),
                                  QStringLiteral("https://example.test/brand-new"),
                                  QStringLiteral("fresh")));
    inputs.append(makeFusionInput(QStringLiteral("wikipedia"), QStringLiteral("维基百科"),
                                  QStringLiteral("encyclopedia"), 0.7,
                                  QStringLiteral("Another Fresh Topic"),
                                  QStringLiteral("https://example.test/brand-new-2"),
                                  QStringLiteral("fresh 2")));

    QList<domain::DiscoveryResultRecord> existingList;
    existingList.append(existing);
    domain::FusionOutcome out;
    domain::AppError err =
        application::SearchFusion::fuse(inputs, existingList, domain::FusionOptions(), &out);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QVERIFY(fusionCounterInvariant(out.stats));
    QCOMPARE(out.stats.inputCount, 7);
    QCOMPARE(out.stats.uniqueCount, 2);
    QCOMPARE(out.stats.duplicateUrlCount, 1);
    QCOMPARE(out.stats.duplicateHashCount, 1);
    QCOMPARE(out.stats.duplicateSimilarCount, 1);
    QCOMPARE(out.stats.skippedCount, 2);
    QCOMPARE(out.stats.existingDuplicateCount, 3);
    QCOMPARE(out.stats.multiSourceGroupCount, 0);

    QCOMPARE(out.groups.size(), 2);
    QCOMPARE(out.groups.at(0).dedupGroupKey, QStringLiteral("url:https://example.test/brand-new"));
    QCOMPARE(out.groups.at(1).dedupGroupKey, QStringLiteral("url:https://example.test/brand-new-2"));

    QCOMPARE(out.records.size(), 7);
    QCOMPARE(out.records.at(0).collectionStatus, domain::DiscoveryResultStatus::DuplicateUrl);
    QCOMPARE(out.records.at(1).collectionStatus, domain::DiscoveryResultStatus::DuplicateHash);
    QCOMPARE(out.records.at(2).collectionStatus, domain::DiscoveryResultStatus::DuplicateSimilar);
    QCOMPARE(out.records.at(3).collectionStatus, domain::DiscoveryResultStatus::Skipped);
    QCOMPARE(out.records.at(4).collectionStatus, domain::DiscoveryResultStatus::Skipped);
    QCOMPARE(out.records.at(5).collectionStatus, domain::DiscoveryResultStatus::New);
    QCOMPARE(out.records.at(6).collectionStatus, domain::DiscoveryResultStatus::New);
    for (int i = 0; i < 3; ++i)
    {
        QCOMPARE(out.records.at(i).dedupGroupKey, existing.dedupGroupKey);
    }
    QCOMPARE(out.records.at(0).normalizedUrl, existing.normalizedUrl);
    QVERIFY(!out.records.at(0).contentHash.isEmpty());
    QVERIFY(out.records.at(3).dedupGroupKey.isEmpty());
    QVERIFY(!out.records.at(3).errorMessage.isEmpty());
    QVERIFY(!out.records.at(4).errorMessage.isEmpty());

    // 参数校验与空输入。
    QCOMPARE(application::SearchFusion::fuse(inputs, existingList, domain::FusionOptions(), nullptr).code(),
             domain::ErrorCode::InvalidArgument);
    domain::FusionOptions badThreshold;
    badThreshold.similarThreshold = 0.0;
    domain::FusionOutcome tmp;
    QCOMPARE(application::SearchFusion::fuse(inputs, existingList, badThreshold, &tmp).code(),
             domain::ErrorCode::InvalidArgument);
    domain::FusionOptions badMinChars;
    badMinChars.minContentSimilarChars = -1;
    QCOMPARE(application::SearchFusion::fuse(inputs, existingList, badMinChars, &tmp).code(),
             domain::ErrorCode::InvalidArgument);
    domain::FusionOutcome emptyOut;
    QVERIFY(application::SearchFusion::fuse(QList<domain::FusionInput>(), &emptyOut).isOk());
    QCOMPARE(emptyOut.stats.inputCount, 0);
    QVERIFY(emptyOut.records.isEmpty());
    QVERIFY(emptyOut.groups.isEmpty());
}

void TestDiscoverySources::searchFusionPersistsResultsAndRepositoryEnforcesStateMachine()
{
    const qint64 subjectId = newSubject(QStringLiteral("E11-D 融合落库 %1").arg(++m_seq));
    QVERIFY(subjectId > 0);
    infra::DiscoveryRepository repo(*m_db);
    domain::DiscoveryTaskRecord task;
    task.subjectId = subjectId;
    task.rootTopic = QStringLiteral("C++");
    qint64 taskId = 0;
    QVERIFY2(repo.createTask(task, &taskId).isOk(), "discovery task must be created");

    QList<domain::FusionInput> inputs;
    inputs.append(makeFusionInput(QStringLiteral("wikipedia"), QStringLiteral("维基百科"),
                                  QStringLiteral("encyclopedia"), 0.7, QStringLiteral("Mutex"),
                                  QStringLiteral("https://example.test/lock?utm_source=a"),
                                  QStringLiteral("Lock snippet"),
                                  QStringLiteral("Shared state guarded by a mutex.")));
    inputs.append(makeFusionInput(QStringLiteral("stackexchange"),
                                  QStringLiteral("Stack Exchange"),
                                  QStringLiteral("community"), 0.6,
                                  QStringLiteral("Mutex duplication"),
                                  QStringLiteral("https://example.test/lock/"),
                                  QStringLiteral("mirror snippet")));
    inputs.append(makeFusionInput(QStringLiteral("crossref"), QStringLiteral("Crossref"),
                                  QStringLiteral("academic"), 0.82,
                                  QStringLiteral("Lock Copy"),
                                  QStringLiteral("https://mirror.test/lock-copy"),
                                  QStringLiteral("copy"),
                                  QStringLiteral("Shared state guarded by a mutex.")));
    inputs.append(makeFusionInput(QStringLiteral("brave"), QStringLiteral("Brave"),
                                  QStringLiteral("general_web"), 0.5,
                                  QStringLiteral("Bad"), QStringLiteral("not a url")));
    inputs.append(makeFusionInput(QStringLiteral("arxiv"), QStringLiteral("arXiv"),
                                  QStringLiteral("academic"), 0.8, QStringLiteral("Atomic"),
                                  QStringLiteral("https://example.test/atomic"),
                                  QStringLiteral("Atomic ops")));
    for (domain::FusionInput &input : inputs)
        input.taskId = taskId;

    domain::FusionOutcome outcome;
    QVERIFY2(application::SearchFusion::fuse(inputs, &outcome).isOk(), "fusion must succeed");
    QVERIFY(fusionCounterInvariant(outcome.stats));
    QCOMPARE(outcome.stats.uniqueCount, 2);
    QCOMPARE(outcome.stats.duplicateUrlCount, 1);
    QCOMPARE(outcome.stats.duplicateHashCount, 1);
    QCOMPARE(outcome.stats.skippedCount, 1);
    QCOMPARE(outcome.records.size(), 5);

    QList<qint64> ids = {12345, 67890}; // addResultsBatch 必须先清空 outIds
    domain::AppError err = repo.addResultsBatch(outcome.records, &ids);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(ids.size(), 5);
    for (qint64 id : ids)
        QVERIFY(id > 0);

    QList<domain::DiscoveryResultRecord> stored;
    QVERIFY2(repo.listResults(taskId, &stored).isOk(), "results must be listed");
    QCOMPARE(stored.size(), 5);
    QCOMPARE(stored.at(0).collectionStatus, domain::DiscoveryResultStatus::New);
    QCOMPARE(stored.at(1).collectionStatus, domain::DiscoveryResultStatus::DuplicateUrl);
    QCOMPARE(stored.at(2).collectionStatus, domain::DiscoveryResultStatus::DuplicateHash);
    QCOMPARE(stored.at(3).collectionStatus, domain::DiscoveryResultStatus::Skipped);
    QCOMPARE(stored.at(4).collectionStatus, domain::DiscoveryResultStatus::New);

    // 规范化字段、来源追溯字段与去重分组键完整落库。
    QCOMPARE(stored.at(0).normalizedUrl, QStringLiteral("https://example.test/lock"));
    QCOMPARE(stored.at(0).normalizedTitle, QStringLiteral("mutex"));
    QCOMPARE(stored.at(0).dedupGroupKey, QStringLiteral("url:https://example.test/lock"));
    QCOMPARE(stored.at(0).provider, QStringLiteral("wikipedia"));
    QCOMPARE(stored.at(0).sourceName, QStringLiteral("维基百科"));
    QCOMPARE(stored.at(0).sourceType, domain::SourceType::Encyclopedia);
    QCOMPARE(stored.at(0).credibility, 0.7);
    QVERIFY(!stored.at(0).contentHash.isEmpty());
    QCOMPARE(stored.at(1).normalizedUrl, QStringLiteral("https://example.test/lock"));
    QCOMPARE(stored.at(1).dedupGroupKey, stored.at(0).dedupGroupKey);
    QCOMPARE(stored.at(1).provider, QStringLiteral("stackexchange"));
    QCOMPARE(stored.at(1).sourceType, domain::SourceType::Community);
    QCOMPARE(stored.at(1).credibility, 0.6);
    QCOMPARE(stored.at(2).normalizedUrl, QStringLiteral("https://mirror.test/lock-copy"));
    QCOMPARE(stored.at(2).dedupGroupKey, stored.at(0).dedupGroupKey);
    QCOMPARE(stored.at(2).contentHash, stored.at(0).contentHash);
    QCOMPARE(stored.at(2).sourceType, domain::SourceType::Academic);
    QCOMPARE(stored.at(2).credibility, 0.82);
    QVERIFY(stored.at(3).dedupGroupKey.isEmpty());
    QVERIFY(!stored.at(3).errorMessage.isEmpty());
    QCOMPARE(stored.at(4).dedupGroupKey, QStringLiteral("url:https://example.test/atomic"));

    // 查询辅助：代表记录优先（New 优先于重复类），缺失/非法参数语义。
    domain::DiscoveryResultRecord found;
    QVERIFY2(repo.findResultByNormalizedUrl(taskId, QStringLiteral("https://example.test/lock"), &found).isOk(),
             "result by url must be found");
    QCOMPARE(found.id, ids.at(0));
    QCOMPARE(found.collectionStatus, domain::DiscoveryResultStatus::New);
    QVERIFY(repo.findResultByNormalizedUrl(taskId, QStringLiteral("https://example.test/atomic"), &found).isOk());
    QCOMPARE(found.id, ids.at(4));
    QCOMPARE(repo.findResultByNormalizedUrl(taskId, QStringLiteral("https://example.test/missing"), &found).code(),
             domain::ErrorCode::NotFound);
    QCOMPARE(repo.findResultByNormalizedUrl(0, QStringLiteral("https://example.test/lock"), &found).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(repo.findResultByNormalizedUrl(taskId, QStringLiteral("  "), &found).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(repo.findResultByNormalizedUrl(taskId, QStringLiteral("https://example.test/lock"), nullptr).code(),
             domain::ErrorCode::InvalidArgument);

    QVERIFY2(repo.findResultByContentHash(taskId, stored.at(0).contentHash, &found).isOk(),
             "result by content hash must be found");
    QCOMPARE(found.id, ids.at(0)); // 同哈希的 duplicate_hash 行不优先于代表行
    QCOMPARE(repo.findResultByContentHash(taskId, QStringLiteral("no-such-hash"), &found).code(),
             domain::ErrorCode::NotFound);
    QCOMPARE(repo.findResultByContentHash(taskId, QString(), &found).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(repo.findResultByContentHash(0, stored.at(0).contentHash, &found).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(repo.findResultByContentHash(taskId, stored.at(0).contentHash, nullptr).code(),
             domain::ErrorCode::InvalidArgument);

    // 采集状态机：合法迁移通过，非法迁移拒绝；终态不可回退。
    QVERIFY(repo.updateResultStatus(ids.at(0), domain::DiscoveryResultStatus::Fetched).isOk());
    QVERIFY(repo.findResult(ids.at(0), &found).isOk());
    QCOMPARE(found.collectionStatus, domain::DiscoveryResultStatus::Fetched);
    QCOMPARE(repo.updateResultStatus(ids.at(0), domain::DiscoveryResultStatus::FetchFailed,
                                     QStringLiteral("HTTP 500"))
                 .code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(repo.updateResultStatus(ids.at(0), domain::DiscoveryResultStatus::DuplicateUrl).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(repo.updateResultStatus(ids.at(1), domain::DiscoveryResultStatus::Fetched).code(),
             domain::ErrorCode::InvalidArgument);
    QVERIFY(repo.updateResultStatus(ids.at(1), domain::DiscoveryResultStatus::Skipped).isOk());
    QCOMPARE(repo.updateResultStatus(ids.at(1), domain::DiscoveryResultStatus::New).code(),
             domain::ErrorCode::InvalidArgument);

    QVERIFY(repo.updateResultStatus(ids.at(4), domain::DiscoveryResultStatus::FetchFailed,
                                    QStringLiteral("timeout"))
                .isOk());
    QVERIFY(repo.findResult(ids.at(4), &found).isOk());
    QCOMPARE(found.collectionStatus, domain::DiscoveryResultStatus::FetchFailed);
    QCOMPARE(found.errorMessage, QStringLiteral("timeout"));
    QVERIFY(repo.updateResultStatus(ids.at(4), domain::DiscoveryResultStatus::Fetched).isOk());
    QVERIFY(repo.updateResultStatus(ids.at(4), domain::DiscoveryResultStatus::ParseFailed,
                                    QStringLiteral("bad html"))
                .isOk());
    QVERIFY(repo.updateResultStatus(ids.at(4), domain::DiscoveryResultStatus::Skipped).isOk());
    QCOMPARE(repo.updateResultStatus(999999, domain::DiscoveryResultStatus::Skipped).code(),
             domain::ErrorCode::NotFound);
    QCOMPARE(repo.updateResultStatus(0, domain::DiscoveryResultStatus::Skipped).code(),
             domain::ErrorCode::InvalidArgument);

    // markResultCollection 同样遵守状态机（Fetched 幂等可更新 hash；非法迁移拒绝）。
    QCOMPARE(repo.markResultCollection(ids.at(0), domain::DiscoveryResultStatus::FetchFailed, 0,
                                       QString(), QStringLiteral("x"))
                 .code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(repo.markResultCollection(ids.at(2), domain::DiscoveryResultStatus::Fetched, 0,
                                       QStringLiteral("hash2"), QString())
                 .code(),
             domain::ErrorCode::InvalidArgument);
    QVERIFY2(repo.markResultCollection(ids.at(0), domain::DiscoveryResultStatus::Fetched, 0,
                                       QStringLiteral("hash-updated"), QString())
                 .isOk(),
             "same-status update must be allowed");
    QVERIFY(repo.findResult(ids.at(0), &found).isOk());
    QCOMPARE(found.contentHash, QStringLiteral("hash-updated"));

    // 批量落库事务：任一条失败整体回滚，不留下半截数据。
    QList<domain::DiscoveryResultRecord> batch;
    domain::DiscoveryResultRecord good;
    good.taskId = taskId;
    good.provider = QStringLiteral("wikipedia");
    good.title = QStringLiteral("Rollback candidate");
    good.url = QStringLiteral("https://example.test/rollback");
    good.normalizedUrl = QStringLiteral("https://example.test/rollback");
    batch.append(good);
    domain::DiscoveryResultRecord bad = good;
    bad.url = QStringLiteral("https://example.test/fk-missing");
    bad.normalizedUrl = QStringLiteral("https://example.test/fk-missing");
    bad.taskId = 999999; // 外键失败
    batch.append(bad);
    QList<qint64> rollbackIds;
    QCOMPARE(repo.addResultsBatch(batch, &rollbackIds).code(), domain::ErrorCode::DatabaseError);
    QVERIFY(rollbackIds.isEmpty());
    QVERIFY(repo.listResults(taskId, &stored).isOk());
    QCOMPARE(stored.size(), 5);
    QCOMPARE(repo.findResultByNormalizedUrl(taskId, QStringLiteral("https://example.test/rollback"),
                                            &found)
                 .code(),
             domain::ErrorCode::NotFound);

    QList<qint64> emptyIds = {1};
    QVERIFY(repo.addResultsBatch(QList<domain::DiscoveryResultRecord>(), &emptyIds).isOk());
    QVERIFY(emptyIds.isEmpty());
}

void TestDiscoverySources::htmlLinkExtractorExtractsResolvedUniqueHttpLinks()
{
    const QString html = QStringLiteral(
        "<html><body>"
        "<!-- <a href=\"https://example.test/commented\">c</a> -->"
        "<script>var a = '<a href=\"https://example.test/script\">s</a>';</script>"
        "<style>a { color: red; }</style>"
        "<a href=\"/docs/intro?x=1#part\">Intro <span class=\"t\">Guide</span></a>"
        "<a href='../guide.html'>Guide &amp; More</a>"
        "<a href=\"https://other.test/page#frag\">Other</a>"
        "<a href=\"//cdn.example.test/asset.txt\">CDN</a>"
        "<a href=\"HTTPS://EXAMPLE.TEST/docs/intro?x=1\">dup</a>"
        "<a href=\"#local\">anchor</a>"
        "<a href=\"mailto:a@example.test\">mail</a>"
        "<a href=\"javascript:void(0)\">js</a>"
        "<a href=\"data:text/plain,hi\">data</a>"
        "<a href='https://example.test/q?a=1&amp;b=2'>Q</a>"
        "<a name=\"nohref\">no</a>"
        "</body></html>");
    const QUrl base(QStringLiteral("https://example.test/docs/page.html"));

    const QList<infra::HtmlLink> links = infra::HtmlLinkExtractor::extract(html, base);
    QCOMPARE(links.size(), 5);
    QCOMPARE(links.at(0).url, QStringLiteral("https://example.test/docs/intro?x=1"));
    QCOMPARE(links.at(0).rawHref, QStringLiteral("/docs/intro?x=1#part"));
    QCOMPARE(links.at(0).text, QStringLiteral("Intro Guide"));
    QVERIFY(links.at(0).internal);
    QCOMPARE(links.at(1).url, QStringLiteral("https://example.test/guide.html"));
    QCOMPARE(links.at(1).text, QStringLiteral("Guide & More"));
    QVERIFY(links.at(1).internal);
    QCOMPARE(links.at(2).url, QStringLiteral("https://other.test/page"));
    QCOMPARE(links.at(2).text, QStringLiteral("Other"));
    QVERIFY(!links.at(2).internal);
    QCOMPARE(links.at(3).url, QStringLiteral("https://cdn.example.test/asset.txt"));
    QCOMPARE(links.at(3).text, QStringLiteral("CDN"));
    QVERIFY(!links.at(3).internal);
    QCOMPARE(links.at(4).url, QStringLiteral("https://example.test/q?a=1&b=2"));
    QCOMPARE(links.at(4).text, QStringLiteral("Q"));
    QVERIFY(links.at(4).internal);

    for (const infra::HtmlLink &link : links)
    {
        QVERIFY(!link.url.contains(QStringLiteral("commented")));
        QVERIFY(!link.url.contains(QStringLiteral("script")));
        QVERIFY(!link.url.contains(QLatin1Char('#')));
        QVERIFY(link.url.startsWith(QStringLiteral("http")));
    }

    // 上限截断与默认上限。
    const QList<infra::HtmlLink> capped = infra::HtmlLinkExtractor::extract(html, base, 2);
    QCOMPARE(capped.size(), 2);
    QCOMPARE(capped.at(0).url, links.at(0).url);
    QCOMPARE(capped.at(1).url, links.at(1).url);
    const QList<infra::HtmlLink> defaultLimit = infra::HtmlLinkExtractor::extract(html, base, 0);
    QCOMPARE(defaultLimit.size(), links.size());

    // 无 baseUrl 时只保留绝对链接；纯文本清洗。
    const QList<infra::HtmlLink> noBase = infra::HtmlLinkExtractor::extract(
        QStringLiteral("<a href=\"/rel\">rel</a><a href=\"https://abs.test/x\">abs</a>"), QUrl());
    QCOMPARE(noBase.size(), 1);
    QCOMPARE(noBase.first().url, QStringLiteral("https://abs.test/x"));
    QVERIFY(!noBase.first().internal);
    QCOMPARE(infra::HtmlLinkExtractor::cleanLinkText(
                 QStringLiteral("<b>Hello</b> &amp; <i>world</i>")),
             QStringLiteral("Hello & world"));
    QVERIFY(infra::HtmlLinkExtractor::extract(QString(), base).isEmpty());
}

QTEST_GUILESS_MAIN(TestDiscoverySources)
#include "test_discovery_sources.moc"
