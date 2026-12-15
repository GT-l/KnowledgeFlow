#include "WikipediaSearchProvider.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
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
{
}

QString WikipediaSearchProvider::name() const
{
    return QStringLiteral("Wikipedia");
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
    const domain::AppError fetchError = HttpFetcher(m_options.http).fetch(url, token, &fetched);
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
    const domain::AppError fetchError = HttpFetcher(m_options.http).fetch(url, token, &fetched);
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

} // namespace infra
} // namespace kf
