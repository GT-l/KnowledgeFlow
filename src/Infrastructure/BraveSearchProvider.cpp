#include "BraveSearchProvider.h"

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

BraveSearchProvider::BraveSearchProvider(domain::AcquisitionOptions options, QString endpoint,
                                         QString apiKey)
    : m_options(std::move(options))
    , m_endpoint(std::move(endpoint))
    , m_apiKey(std::move(apiKey))
    , m_http(m_options)
{
}

QString BraveSearchProvider::name() const
{
    return QStringLiteral("Brave");
}

domain::ProviderInfo BraveSearchProvider::providerInfo() const
{
    domain::ProviderInfo info;
    info.id = QStringLiteral("brave");
    info.displayName = QStringLiteral("Brave 通用网页搜索");
    info.sourceType = QStringLiteral("general_web");
    info.baseUrl = QStringLiteral("https://search.brave.com");
    info.termsUrl = QStringLiteral("https://brave.com/search/api/");
    info.credibility = 0.55;
    return info;
}

domain::ProviderCapabilities BraveSearchProvider::capabilities() const
{
    domain::ProviderCapabilities caps;
    caps.keywordSearch = true;
    caps.fullText = true;
    caps.requiresKey = true;
    caps.languages = QStringList{QStringLiteral("zh"), QStringLiteral("en")};
    return caps;
}

bool BraveSearchProvider::configured() const
{
    return !m_apiKey.trimmed().isEmpty();
}

domain::AppError BraveSearchProvider::healthCheck(domain::CancellationToken token,
                                                  QString *detail) const
{
    if (detail)
        detail->clear();
    if (!configured())
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("通用网页搜索未配置（需环境变量 KF_BRAVE_API_KEY）"));
    }
    QUrl url(m_endpoint);
    if (!url.isValid() || (url.scheme() != QStringLiteral("http") &&
                           url.scheme() != QStringLiteral("https")))
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("invalid brave endpoint: %1").arg(m_endpoint));
    }
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("q"), QStringLiteral("test"));
    query.addQueryItem(QStringLiteral("count"), QStringLiteral("1"));
    url.setQuery(query);

    QHash<QString, QString> headers;
    headers.insert(QStringLiteral("Accept"), QStringLiteral("application/json"));
    headers.insert(QStringLiteral("X-Subscription-Token"), m_apiKey.trimmed());

    QJsonDocument doc;
    const domain::AppError err = m_http.fetchJson(url, token, &doc, headers);
    if (!err.isOk())
        return err;
    if (!doc.isObject() || !doc.object().contains(QStringLiteral("web")))
    {
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("brave health response missing web object"));
    }
    if (detail)
        *detail = QStringLiteral("Brave Search API reachable");
    return domain::AppError::ok();
}

domain::AppError BraveSearchProvider::search(const domain::SearchRequest &request,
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
    if (!configured())
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("通用网页搜索未配置（需环境变量 KF_BRAVE_API_KEY）"));
    }
    const QString keyword = request.keyword.trimmed();
    if (keyword.isEmpty())
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("empty search keyword"));
    }
    const int limit = qBound(1, request.maxResults > 0 ? request.maxResults : 10, 20);

    QUrl url(m_endpoint);
    if (!url.isValid() || (url.scheme() != QStringLiteral("http") &&
                           url.scheme() != QStringLiteral("https")))
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("invalid brave endpoint: %1").arg(m_endpoint));
    }
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("q"), keyword);
    query.addQueryItem(QStringLiteral("count"), QString::number(limit));
    url.setQuery(query);

    QHash<QString, QString> headers;
    headers.insert(QStringLiteral("Accept"), QStringLiteral("application/json"));
    headers.insert(QStringLiteral("X-Subscription-Token"), m_apiKey.trimmed());

    QJsonDocument doc;
    const domain::AppError err = m_http.fetchJson(url, token, &doc, headers);
    if (!err.isOk())
        return err;
    if (!doc.isObject())
    {
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("brave response is not a JSON object"));
    }
    const QJsonObject root = doc.object();
    if (root.value(QStringLiteral("type")).toString() == QStringLiteral("ErrorResponse") ||
        root.contains(QStringLiteral("error")))
    {
        const QString message = root.value(QStringLiteral("error")).toObject()
                                    .value(QStringLiteral("detail")).toString().trimmed();
        return domain::AppError(domain::ErrorCode::NetworkError,
                                QStringLiteral("brave api error: %1")
                                    .arg(message.isEmpty() ? QStringLiteral("unknown") : message));
    }
    const QJsonObject web = root.value(QStringLiteral("web")).toObject();
    if (!web.value(QStringLiteral("results")).isArray())
    {
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("brave response missing web.results"));
    }

    const domain::ProviderInfo info = providerInfo();
    const QJsonArray results = web.value(QStringLiteral("results")).toArray();
    for (const QJsonValue &value : results)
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
        const QUrl link(item.value(QStringLiteral("url")).toString().trimmed());
        if (title.isEmpty() || !link.isValid() ||
            (link.scheme() != QStringLiteral("http") && link.scheme() != QStringLiteral("https")))
        {
            continue;
        }
        domain::SearchResultItem result;
        result.title = title;
        result.url = link;
        result.sourceName = QStringLiteral("Brave");
        result.providerId = info.id;
        result.sourceType = info.sourceType;
        result.credibility = info.credibility;
        result.snippet = cleanProviderText(item.value(QStringLiteral("description")).toString());
        result.publishedAt = item.value(QStringLiteral("age")).toString().trimmed();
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
