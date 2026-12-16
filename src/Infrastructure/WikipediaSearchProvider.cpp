#include "WikipediaSearchProvider.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>
#include <QUrlQuery>

#include <utility>

#include "Infrastructure/HttpFetcher.h"

namespace kf
{
namespace infra
{

namespace
{

QString cleanSnippet(const QString &raw)
{
    QString text(raw);
    text.remove(QRegularExpression(QStringLiteral("<[^>]*>")));
    text.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    text.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    text.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    text.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
    text.replace(QStringLiteral("&#39;"), QStringLiteral("'"));
    text.replace(QStringLiteral("&nbsp;"), QStringLiteral(" "));
    return text.trimmed();
}

QString wikiUrlForTitle(const QString &baseUrl, const QString &title)
{
    QString normalized = title;
    normalized.replace(QLatin1Char(' '), QLatin1Char('_'));
    const QByteArray encoded = QUrl::toPercentEncoding(normalized);
    QString base = baseUrl;
    while (base.endsWith(QLatin1Char('/')))
        base.chop(1);
    return QStringLiteral("%1/%2").arg(base, QString::fromUtf8(encoded));
}

} // namespace

WikipediaSearchProvider::WikipediaSearchProvider(domain::AcquisitionOptions options,
                                                 QString endpoint, QString wikiBaseUrl)
    : m_options(std::move(options))
    , m_endpoint(std::move(endpoint))
    , m_wikiBaseUrl(std::move(wikiBaseUrl))
    , m_http(m_options)
{
}

QString WikipediaSearchProvider::name() const
{
    return QStringLiteral("Wikipedia");
}

domain::ProviderInfo WikipediaSearchProvider::providerInfo() const
{
    domain::ProviderInfo info;
    info.id = QStringLiteral("wikipedia");
    info.displayName = QStringLiteral("维基百科");
    info.sourceType = QStringLiteral("encyclopedia");
    info.baseUrl = m_wikiBaseUrl;
    info.termsUrl = QStringLiteral("https://foundation.wikimedia.org/wiki/Policy:Terms_of_Use");
    info.credibility = 0.7;
    return info;
}

domain::ProviderCapabilities WikipediaSearchProvider::capabilities() const
{
    domain::ProviderCapabilities caps;
    caps.keywordSearch = true;
    caps.suggest = true;
    caps.outline = true;
    caps.fullText = true;
    caps.requiresKey = false;
    const QString host = QUrl(m_endpoint).host().toLower();
    if (host.startsWith(QStringLiteral("zh.")))
        caps.languages = QStringList{QStringLiteral("zh")};
    else if (host.startsWith(QStringLiteral("en.")))
        caps.languages = QStringList{QStringLiteral("en")};
    return caps;
}

domain::AppError WikipediaSearchProvider::healthCheck(domain::CancellationToken token,
                                                        QString *detail) const
{
    if (detail)
        detail->clear();
    QUrl url(m_endpoint);
    if (!url.isValid() || (url.scheme() != QStringLiteral("http") &&
                           url.scheme() != QStringLiteral("https")))
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("invalid search endpoint: %1").arg(m_endpoint));
    }
    QUrlQuery query(url.query());
    query.addQueryItem(QStringLiteral("action"), QStringLiteral("query"));
    query.addQueryItem(QStringLiteral("meta"), QStringLiteral("siteinfo"));
    query.addQueryItem(QStringLiteral("siprop"), QStringLiteral("general"));
    query.addQueryItem(QStringLiteral("format"), QStringLiteral("json"));
    url.setQuery(query);

    QJsonDocument doc;
    const domain::AppError err = m_http.fetchJson(url, token, &doc);
    if (!err.isOk())
        return err;
    const QJsonObject general =
        doc.object().value(QStringLiteral("query")).toObject().value(QStringLiteral("general")).toObject();
    if (general.isEmpty())
    {
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("wikipedia health check missing query.general"));
    }
    if (detail)
    {
        const QString site = general.value(QStringLiteral("sitename")).toString().trimmed();
        *detail = site.isEmpty() ? QStringLiteral("Wikipedia API reachable")
                                 : QStringLiteral("Wikipedia API reachable (%1)").arg(site);
    }
    return domain::AppError::ok();
}

domain::AppError WikipediaSearchProvider::search(const domain::SearchRequest &request,
                                                 domain::CancellationToken token,
                                                 QList<domain::SearchResultItem> *out) const
{
    if (out)
        out->clear();
    if (request.keyword.trimmed().isEmpty())
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("empty search keyword"));
    }
    if (!out)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("null search output"));
    }

    QUrl url(m_endpoint);
    if (!url.isValid() || (url.scheme() != QStringLiteral("http") &&
                           url.scheme() != QStringLiteral("https")))
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("invalid search endpoint: %1").arg(m_endpoint));
    }

    QUrlQuery query(url.query());
    query.addQueryItem(QStringLiteral("action"), QStringLiteral("query"));
    query.addQueryItem(QStringLiteral("list"), QStringLiteral("search"));
    query.addQueryItem(QStringLiteral("srsearch"), request.keyword.trimmed());
    query.addQueryItem(QStringLiteral("format"), QStringLiteral("json"));
    query.addQueryItem(QStringLiteral("utf8"), QStringLiteral("1"));
    const int limit = qBound(1, request.maxResults > 0 ? request.maxResults
                                                       : m_options.maxResults, 50);
    query.addQueryItem(QStringLiteral("srlimit"), QString::number(limit));
    url.setQuery(query);

    FetchedContent fetched;
    const domain::AppError fetchError = m_http.fetch(url, token, &fetched);
    if (!fetchError.isOk())
        return fetchError;

    if (fetched.mimeType != QStringLiteral("application/json"))
    {
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("search endpoint did not return JSON: %1")
                                    .arg(fetched.mimeType));
    }

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(fetched.raw, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
    {
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("invalid search JSON: %1")
                                    .arg(parseError.errorString()));
    }

    const QJsonObject result = doc.object().value(QStringLiteral("query")).toObject();
    const QJsonArray hits = result.value(QStringLiteral("search")).toArray();
    for (const QJsonValue &value : hits)
    {
        if (token.isCancelled())
            return domain::AppError(domain::ErrorCode::UserCancelled,
                                    QStringLiteral("search cancelled"));
        if (!value.isObject())
            continue;
        const QJsonObject hit = value.toObject();
        domain::SearchResultItem item;
        item.title = hit.value(QStringLiteral("title")).toString().trimmed();
        if (item.title.isEmpty())
            continue;
        item.url = QUrl(wikiUrlForTitle(m_wikiBaseUrl, item.title));
        item.sourceName = name();
        item.snippet = cleanSnippet(hit.value(QStringLiteral("snippet")).toString());
        out->append(std::move(item));
        if (out->size() >= limit)
            break;
    }

    if (out->isEmpty())
    {
        return domain::AppError(domain::ErrorCode::NotFound,
                                QStringLiteral("no search results for: %1")
                                    .arg(request.keyword.trimmed()));
    }
    return domain::AppError::ok();
}

domain::AppError WikipediaSearchProvider::suggest(const domain::SearchRequest &request,
                                                  domain::CancellationToken token,
                                                  QList<domain::KeywordSuggestion> *out) const
{
    if (!out)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("null keyword suggestion output"));
    }
    out->clear();
    if (request.keyword.trimmed().isEmpty())
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("empty keyword for suggestion"));
    }

    QUrl url(m_endpoint);
    if (!url.isValid() || (url.scheme() != QStringLiteral("http") &&
                           url.scheme() != QStringLiteral("https")))
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("invalid search endpoint: %1").arg(m_endpoint));
    }

    QUrlQuery query(url.query());
    query.addQueryItem(QStringLiteral("action"), QStringLiteral("opensearch"));
    query.addQueryItem(QStringLiteral("search"), request.keyword.trimmed());
    query.addQueryItem(QStringLiteral("limit"),
                       QString::number(qBound(1, request.maxResults > 0 ? request.maxResults
                                                                        : m_options.maxResults,
                                              50)));
    query.addQueryItem(QStringLiteral("namespace"), QStringLiteral("0"));
    query.addQueryItem(QStringLiteral("format"), QStringLiteral("json"));
    url.setQuery(query);

    FetchedContent fetched;
    const domain::AppError fetchError = m_http.fetch(url, token, &fetched);
    if (!fetchError.isOk())
        return fetchError;

    if (fetched.mimeType != QStringLiteral("application/json"))
    {
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("suggest endpoint did not return JSON: %1")
                                    .arg(fetched.mimeType));
    }

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(fetched.raw, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isArray()
        || doc.array().size() < 2)
    {
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("invalid opensearch JSON: %1")
                                    .arg(parseError.errorString()));
    }

    const QJsonArray root = doc.array();
    const QJsonArray suggestions = root.at(1).toArray();
    const QJsonArray descriptions = root.size() > 2 && root.at(2).isArray()
                                        ? root.at(2).toArray()
                                        : QJsonArray();
    for (int i = 0; i < suggestions.size(); ++i)
    {
        if (token.isCancelled())
        {
            return domain::AppError(domain::ErrorCode::UserCancelled,
                                    QStringLiteral("keyword suggestion cancelled"));
        }
        const QString word = suggestions.at(i).toString().trimmed();
        if (word.isEmpty())
            continue;
        domain::KeywordSuggestion item;
        item.keyword = word;
        if (i < descriptions.size())
            item.description = cleanSnippet(descriptions.at(i).toString());
        out->append(std::move(item));
        if (out->size() >= qBound(1, request.maxResults > 0 ? request.maxResults
                                                           : m_options.maxResults, 50))
            break;
    }

    if (out->isEmpty())
    {
        return domain::AppError(domain::ErrorCode::NotFound,
                                QStringLiteral("no keyword suggestions for: %1")
                                    .arg(request.keyword.trimmed()));
    }
    return domain::AppError::ok();
}

domain::AppError WikipediaSearchProvider::expand(const domain::SearchRequest &request,
                                                 domain::CancellationToken token,
                                                 domain::KnowledgeExpansion *out) const
{
    if (!out)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("null expansion output"));
    }
    *out = domain::KnowledgeExpansion();
    if (request.keyword.trimmed().isEmpty())
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("empty keyword for expansion"));
    }

    QUrl url(m_endpoint);
    if (!url.isValid() || (url.scheme() != QStringLiteral("http") &&
                           url.scheme() != QStringLiteral("https")))
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("invalid search endpoint: %1").arg(m_endpoint));
    }

    // 一次请求同时取章节大纲与条目内链：action=parse&prop=sections|links。
    // 均为维基公开只读信息，不需要登录/密钥，也不落库。
    QUrlQuery query(url.query());
    query.addQueryItem(QStringLiteral("action"), QStringLiteral("parse"));
    query.addQueryItem(QStringLiteral("page"), request.keyword.trimmed());
    query.addQueryItem(QStringLiteral("prop"), QStringLiteral("sections|links"));
    query.addQueryItem(QStringLiteral("format"), QStringLiteral("json"));
    query.addQueryItem(QStringLiteral("utf8"), QStringLiteral("1"));
    query.addQueryItem(QStringLiteral("redirects"), QStringLiteral("1"));
    url.setQuery(query);

    FetchedContent fetched;
    const domain::AppError fetchError = m_http.fetch(url, token, &fetched);
    if (!fetchError.isOk())
        return fetchError;

    if (fetched.mimeType != QStringLiteral("application/json"))
    {
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("expand endpoint did not return JSON: %1")
                                    .arg(fetched.mimeType));
    }

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(fetched.raw, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
    {
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("invalid expand JSON: %1")
                                    .arg(parseError.errorString()));
    }

    const QJsonObject root = doc.object();
    // MediaWiki 对「页面不存在」等业务错误返回 HTTP 200 + {"error":{code,info}}，必须如实暴露。
    if (root.value(QStringLiteral("error")).isObject())
    {
        const QJsonObject errorObject = root.value(QStringLiteral("error")).toObject();
        const QString info = errorObject.value(QStringLiteral("info")).toString().trimmed();
        const QString code = errorObject.value(QStringLiteral("code")).toString().trimmed();
        return domain::AppError(domain::ErrorCode::NotFound,
                                QStringLiteral("维基百科无法展开条目（%1）：%2")
                                    .arg(code.isEmpty() ? QStringLiteral("error") : code,
                                         info.isEmpty() ? QStringLiteral("unknown error") : info));
    }

    const QJsonObject parsed = root.value(QStringLiteral("parse")).toObject();
    if (parsed.isEmpty())
    {
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("expand JSON missing parse object"));
    }

    out->entryTitle = parsed.value(QStringLiteral("title")).toString().trimmed();
    if (out->entryTitle.isEmpty())
        out->entryTitle = request.keyword.trimmed();
    out->entryUrl = QUrl(wikiUrlForTitle(m_wikiBaseUrl, out->entryTitle));

    constexpr int kMaxSections = 100;
    constexpr int kMaxLinks = 100;

    // ---- 章节大纲：toclevel 决定层级，父标题为上一层最近标题 ----
    struct StackEntry
    {
        int level = 1;
        QString title;
    };
    QList<StackEntry> headingStack;
    QSet<QString> seenSections;
    const QJsonArray sections = parsed.value(QStringLiteral("sections")).toArray();
    int sectionCount = 0;
    for (const QJsonValue &value : sections)
    {
        if (token.isCancelled())
        {
            return domain::AppError(domain::ErrorCode::UserCancelled,
                                    QStringLiteral("knowledge expansion cancelled"));
        }
        if (!value.isObject())
            continue;
        const QJsonObject section = value.toObject();
        const QString line = section.value(QStringLiteral("line")).toString().trimmed();
        if (line.isEmpty() || seenSections.contains(line))
            continue;
        const QJsonValue levelValue = section.value(QStringLiteral("toclevel"));
        const int toclevel = qMax(1, levelValue.isString() ? levelValue.toString().toInt()
                                                           : levelValue.toInt(1));
        while (!headingStack.isEmpty() && headingStack.last().level >= toclevel)
            headingStack.removeLast();
        domain::KnowledgePointNode point;
        point.title = line;
        point.kind = QStringLiteral("section");
        point.level = toclevel;
        point.parentTitle = headingStack.isEmpty() ? QString() : headingStack.last().title;
        point.url = out->entryUrl;
        point.description = QStringLiteral("章节");
        out->points.append(point);
        headingStack.append({toclevel, line});
        seenSections.insert(line);
        if (++sectionCount >= kMaxSections)
            break;
    }

    // ---- 相关条目：只要主命名空间（ns=0）的条目，过滤自身与重复 ----
    QSet<QString> seenTitles;
    seenTitles.insert(out->entryTitle);
    int linkCount = 0;
    const QJsonArray links = parsed.value(QStringLiteral("links")).toArray();
    for (const QJsonValue &value : links)
    {
        if (token.isCancelled())
        {
            return domain::AppError(domain::ErrorCode::UserCancelled,
                                    QStringLiteral("knowledge expansion cancelled"));
        }
        if (!value.isObject())
            continue;
        const QJsonObject link = value.toObject();
        const QJsonValue nsValue = link.value(QStringLiteral("ns"));
        if (!nsValue.isUndefined() && nsValue.toInt(-1) != 0)
            continue;
        QString title = link.value(QStringLiteral("*")).toString().trimmed();
        if (title.isEmpty())
            title = link.value(QStringLiteral("title")).toString().trimmed();
        if (title.isEmpty() || seenTitles.contains(title))
            continue;
        domain::KnowledgePointNode point;
        point.title = title;
        point.kind = QStringLiteral("link");
        point.level = 1;
        point.parentTitle = QString();
        point.url = QUrl(wikiUrlForTitle(m_wikiBaseUrl, title));
        point.description = QStringLiteral("相关条目");
        out->points.append(point);
        seenTitles.insert(title);
        if (++linkCount >= kMaxLinks)
            break;
    }

    if (out->points.isEmpty())
    {
        return domain::AppError(domain::ErrorCode::NotFound,
                                QStringLiteral("条目没有可展开的章节或相关条目：%1")
                                    .arg(out->entryTitle));
    }
    return domain::AppError::ok();
}

} // namespace infra
} // namespace kf
