#include "CrossrefSearchProvider.h"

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

QString firstString(const QJsonValue &value)
{
    if (value.isString())
        return value.toString().trimmed();
    if (value.isArray())
    {
        const QJsonArray array = value.toArray();
        for (const QJsonValue &item : array)
        {
            if (item.isString() && !item.toString().trimmed().isEmpty())
                return item.toString().trimmed();
        }
    }
    return QString();
}

QString formatDateParts(const QJsonValue &issued)
{
    const QJsonArray parts = issued.toObject().value(QStringLiteral("date-parts")).toArray();
    if (parts.isEmpty())
        return QString();
    const QJsonArray date = parts.first().toArray();
    if (date.isEmpty())
        return QString();
    const int year = date.at(0).toInt();
    if (year <= 0)
        return QString();
    if (date.size() >= 3)
    {
        return QStringLiteral("%1-%2-%3")
            .arg(year, 4, 10, QLatin1Char('0'))
            .arg(date.at(1).toInt(), 2, 10, QLatin1Char('0'))
            .arg(date.at(2).toInt(), 2, 10, QLatin1Char('0'));
    }
    if (date.size() == 2)
    {
        return QStringLiteral("%1-%2")
            .arg(year, 4, 10, QLatin1Char('0'))
            .arg(date.at(1).toInt(), 2, 10, QLatin1Char('0'));
    }
    return QString::number(year);
}

QString authorList(const QJsonValue &authorsValue)
{
    if (!authorsValue.isArray())
        return QString();
    QStringList names;
    for (const QJsonValue &value : authorsValue.toArray())
    {
        const QJsonObject author = value.toObject();
        QString name = QStringLiteral("%1 %2")
                           .arg(author.value(QStringLiteral("given")).toString().trimmed(),
                                author.value(QStringLiteral("family")).toString().trimmed())
                           .trimmed();
        if (name.isEmpty())
            name = author.value(QStringLiteral("name")).toString().trimmed();
        if (!name.isEmpty())
            names.append(name);
    }
    return names.join(QStringLiteral(", "));
}

} // namespace

CrossrefSearchProvider::CrossrefSearchProvider(domain::AcquisitionOptions options,
                                               QString endpoint, QString mailto)
    : m_options(std::move(options))
    , m_endpoint(std::move(endpoint))
    , m_mailto(std::move(mailto))
    , m_http(m_options)
{
}

QString CrossrefSearchProvider::name() const
{
    return QStringLiteral("Crossref");
}

domain::ProviderInfo CrossrefSearchProvider::providerInfo() const
{
    domain::ProviderInfo info;
    info.id = QStringLiteral("crossref");
    info.displayName = QStringLiteral("Crossref");
    info.sourceType = QStringLiteral("academic");
    info.baseUrl = QStringLiteral("https://api.crossref.org");
    info.termsUrl = QStringLiteral("https://www.crossref.org/documentation/retrieve-metadata/rest-api/");
    info.credibility = 0.82;
    return info;
}

domain::ProviderCapabilities CrossrefSearchProvider::capabilities() const
{
    domain::ProviderCapabilities caps;
    caps.keywordSearch = true;
    caps.fullText = true;
    caps.requiresKey = false;
    caps.languages = QStringList{QStringLiteral("en")};
    return caps;
}

domain::AppError CrossrefSearchProvider::healthCheck(domain::CancellationToken token,
                                                     QString *detail) const
{
    if (detail)
        detail->clear();
    QUrl url(m_endpoint);
    if (!url.isValid() || (url.scheme() != QStringLiteral("http") &&
                           url.scheme() != QStringLiteral("https")))
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("invalid crossref endpoint: %1").arg(m_endpoint));
    }
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("rows"), QStringLiteral("1"));
    if (!m_mailto.trimmed().isEmpty())
        query.addQueryItem(QStringLiteral("mailto"), m_mailto.trimmed());
    url.setQuery(query);

    QJsonDocument doc;
    const domain::AppError err = m_http.fetchJson(url, token, &doc);
    if (!err.isOk())
        return err;
    if (!doc.isObject() || !doc.object().value(QStringLiteral("message")).isObject())
    {
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("crossref health response missing message"));
    }
    if (detail)
        *detail = QStringLiteral("Crossref REST API reachable");
    return domain::AppError::ok();
}

domain::AppError CrossrefSearchProvider::search(const domain::SearchRequest &request,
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

    QUrl url(m_endpoint);
    if (!url.isValid() || (url.scheme() != QStringLiteral("http") &&
                           url.scheme() != QStringLiteral("https")))
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("invalid crossref endpoint: %1").arg(m_endpoint));
    }
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("query"), keyword);
    query.addQueryItem(QStringLiteral("rows"), QString::number(limit));
    if (!m_mailto.trimmed().isEmpty())
        query.addQueryItem(QStringLiteral("mailto"), m_mailto.trimmed());
    url.setQuery(query);

    QJsonDocument doc;
    const domain::AppError err = m_http.fetchJson(url, token, &doc);
    if (!err.isOk())
        return err;
    if (!doc.isObject())
    {
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("crossref response is not a JSON object"));
    }
    const QJsonObject message = doc.object().value(QStringLiteral("message")).toObject();
    if (!message.contains(QStringLiteral("items")) || !message.value(QStringLiteral("items")).isArray())
    {
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("crossref response missing message.items"));
    }

    const domain::ProviderInfo info = providerInfo();
    const QJsonArray items = message.value(QStringLiteral("items")).toArray();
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
        const QString doi = item.value(QStringLiteral("DOI")).toString().trimmed();
        QString title = cleanProviderText(firstString(item.value(QStringLiteral("title"))));
        if (title.isEmpty())
            title = doi;
        if (title.isEmpty())
            continue;

        QUrl link(item.value(QStringLiteral("URL")).toString().trimmed());
        if (!link.isValid() || (link.scheme() != QStringLiteral("http") &&
                                link.scheme() != QStringLiteral("https")))
        {
            if (doi.isEmpty())
                continue;
            link = QUrl(QStringLiteral("https://doi.org/") + doi);
        }

        domain::SearchResultItem result;
        result.title = title;
        result.url = link;
        result.sourceName = QStringLiteral("Crossref");
        result.providerId = info.id;
        result.sourceType = info.sourceType;
        result.credibility = info.credibility;
        result.author = authorList(item.value(QStringLiteral("author")));
        result.publishedAt = formatDateParts(item.value(QStringLiteral("issued")));
        QString snippet = cleanProviderText(item.value(QStringLiteral("abstract")).toString());
        if (snippet.isEmpty())
        {
            const QString venue = firstString(item.value(QStringLiteral("container-title")));
            const QString type = item.value(QStringLiteral("type")).toString().trimmed();
            if (!venue.isEmpty() && !type.isEmpty())
                snippet = QStringLiteral("%1 · %2").arg(venue, type);
            else if (!venue.isEmpty())
                snippet = venue;
            else if (!type.isEmpty())
                snippet = type;
        }
        result.snippet = snippet;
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
