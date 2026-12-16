#include "StackExchangeSearchProvider.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>
#include <QUrlQuery>

#include <utility>

namespace kf
{
namespace infra
{

namespace
{

QStringList tagNames(const QJsonValue &value)
{
    QStringList tags;
    if (!value.isArray())
        return tags;
    for (const QJsonValue &tag : value.toArray())
    {
        const QString clean = cleanProviderText(tag.toString());
        if (!clean.isEmpty())
            tags.append(clean);
    }
    return tags;
}

} // namespace

StackExchangeSearchProvider::StackExchangeSearchProvider(domain::AcquisitionOptions options,
                                                         QString endpoint, QString site)
    : m_options(std::move(options))
    , m_endpoint(std::move(endpoint))
    , m_site(std::move(site))
    , m_http(m_options)
{
}

QString StackExchangeSearchProvider::name() const
{
    return QStringLiteral("StackExchange");
}

domain::ProviderInfo StackExchangeSearchProvider::providerInfo() const
{
    domain::ProviderInfo info;
    info.id = QStringLiteral("stackexchange");
    info.displayName = QStringLiteral("Stack Exchange");
    info.sourceType = QStringLiteral("community");
    info.baseUrl = m_endpoint;
    info.termsUrl = QStringLiteral("https://stackoverflow.com/legal/terms-of-service/public");
    info.credibility = 0.6;
    return info;
}

domain::ProviderCapabilities StackExchangeSearchProvider::capabilities() const
{
    domain::ProviderCapabilities caps;
    caps.keywordSearch = true;
    caps.fullText = true;
    caps.requiresKey = false;
    caps.languages = QStringList{QStringLiteral("en")};
    return caps;
}

QUrl StackExchangeSearchProvider::endpointUrl(const QString &suffix) const
{
    QUrl url(m_endpoint);
    if (!url.isValid() || (url.scheme() != QStringLiteral("http") &&
                           url.scheme() != QStringLiteral("https")))
    {
        return QUrl();
    }
    QString path = url.path();
    while (path.endsWith(QLatin1Char('/')))
        path.chop(1);
    url.setPath(path + suffix);
    url.setQuery(QUrlQuery());
    return url;
}

domain::AppError StackExchangeSearchProvider::healthCheck(domain::CancellationToken token,
                                                          QString *detail) const
{
    if (detail)
        detail->clear();
    const QUrl url = endpointUrl(QStringLiteral("/info"));
    if (!url.isValid())
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("invalid stackexchange endpoint: %1").arg(m_endpoint));
    }
    QUrlQuery query(url);
    query.addQueryItem(QStringLiteral("site"), m_site);
    QUrl requestUrl = url;
    requestUrl.setQuery(query);

    QJsonDocument doc;
    const domain::AppError err = m_http.fetchJson(requestUrl, token, &doc);
    if (!err.isOk())
        return err;
    if (!doc.isObject() || !doc.object().value(QStringLiteral("items")).isArray())
    {
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("stackexchange health response missing items"));
    }
    if (detail)
        *detail = QStringLiteral("Stack Exchange API reachable (%1)").arg(m_site);
    return domain::AppError::ok();
}

domain::AppError StackExchangeSearchProvider::search(const domain::SearchRequest &request,
                                                     domain::CancellationToken token,
                                                     QList<domain::SearchResultItem> *out) const
{
    if (out)
        out->clear();
    if (!out)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("null search result output"));
    }
    const QString keyword = request.keyword.trimmed();
    if (keyword.isEmpty())
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("empty search keyword"));
    }
    const int limit = qBound(1, request.maxResults > 0 ? request.maxResults : 10, 50);

    const QUrl base = endpointUrl(QStringLiteral("/search/advanced"));
    if (!base.isValid())
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("invalid stackexchange endpoint: %1").arg(m_endpoint));
    }
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("order"), QStringLiteral("desc"));
    query.addQueryItem(QStringLiteral("sort"), QStringLiteral("relevance"));
    query.addQueryItem(QStringLiteral("q"), keyword);
    query.addQueryItem(QStringLiteral("site"), m_site);
    query.addQueryItem(QStringLiteral("pagesize"), QString::number(limit));
    query.addQueryItem(QStringLiteral("filter"), QStringLiteral("default"));
    QUrl url = base;
    url.setQuery(query);

    QJsonDocument doc;
    const domain::AppError err = m_http.fetchJson(url, token, &doc);
    if (!err.isOk())
        return err;
    if (!doc.isObject())
    {
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("stackexchange response is not a JSON object"));
    }
    const QJsonObject root = doc.object();
    if (root.contains(QStringLiteral("error_id")) && !root.contains(QStringLiteral("items")))
    {
        const QString name = root.value(QStringLiteral("error_name")).toString().trimmed();
        const QString message = root.value(QStringLiteral("error_message")).toString().trimmed();
        return domain::AppError(domain::ErrorCode::NetworkError,
                                QStringLiteral("stackexchange api error (%1): %2")
                                    .arg(name.isEmpty() ? QStringLiteral("unknown") : name,
                                         message.isEmpty() ? QStringLiteral("unknown error") : message));
    }
    if (!root.value(QStringLiteral("items")).isArray())
    {
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("stackexchange response missing items"));
    }

    const domain::ProviderInfo info = providerInfo();
    const QJsonArray items = root.value(QStringLiteral("items")).toArray();
    for (const QJsonValue &value : items)
    {
        if (token.isCancelled())
        {
            return domain::AppError(domain::ErrorCode::UserCancelled,
                                    QStringLiteral("search cancelled"));
        }
        if (!value.isObject())
            continue;
        const QJsonObject item = value.toObject();
        const QString title = cleanProviderText(item.value(QStringLiteral("title")).toString());
        const QUrl link(item.value(QStringLiteral("link")).toString().trimmed());
        if (title.isEmpty() || !link.isValid() ||
            (link.scheme() != QStringLiteral("http") && link.scheme() != QStringLiteral("https")))
        {
            continue;
        }
        domain::SearchResultItem result;
        result.title = title;
        result.url = link;
        result.sourceName = QStringLiteral("Stack Exchange");
        result.providerId = info.id;
        result.sourceType = info.sourceType;
        result.credibility = info.credibility;
        result.author = item.value(QStringLiteral("owner")).toObject()
                            .value(QStringLiteral("display_name")).toString().trimmed();

        QString snippet = cleanProviderText(item.value(QStringLiteral("excerpt")).toString());
        if (snippet.isEmpty())
            snippet = cleanProviderText(item.value(QStringLiteral("body")).toString());
        if (snippet.isEmpty())
        {
            const QStringList tags = tagNames(item.value(QStringLiteral("tags")));
            if (!tags.isEmpty())
                snippet = QStringLiteral("标签：%1").arg(tags.join(QStringLiteral("、")));
        }
        result.snippet = snippet;
        const qint64 created = item.value(QStringLiteral("creation_date")).toVariant().toLongLong();
        result.publishedAt = isoFromUnixSeconds(created);
        out->append(std::move(result));
        if (out->size() >= limit)
            break;
    }

    if (out->isEmpty())
    {
        return domain::AppError(domain::ErrorCode::NotFound,
                                QStringLiteral("no search results for: %1").arg(keyword));
    }
    return domain::AppError::ok();
}

} // namespace infra
} // namespace kf
