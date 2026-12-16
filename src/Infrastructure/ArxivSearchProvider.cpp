#include "ArxivSearchProvider.h"

#include <QUrl>
#include <QUrlQuery>
#include <QXmlStreamReader>

#include <utility>

namespace kf
{
namespace infra
{

namespace
{

struct ArxivEntry
{
    QString title;
    QString summary;
    QString idUrl;
    QString linkUrl;
    QString published;
    QStringList authors;
};

domain::AppError parseAtomFeed(const QString &xmlText, QList<ArxivEntry> *outEntries)
{
    if (outEntries)
        outEntries->clear();
    QXmlStreamReader xml(xmlText);
    bool sawFeed = false;
    while (!xml.atEnd())
    {
        xml.readNext();
        if (xml.isStartElement())
        {
            sawFeed = xml.name() == QLatin1String("feed");
            break;
        }
    }
    if (!sawFeed)
    {
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("arXiv response is not an Atom feed"));
    }

    bool inEntry = false;
    bool inAuthor = false;
    ArxivEntry current;
    while (!xml.atEnd())
    {
        xml.readNext();
        if (xml.isStartElement())
        {
            const auto name = xml.name();
            if (name == QLatin1String("entry"))
            {
                inEntry = true;
                current = ArxivEntry();
                continue;
            }
            if (!inEntry)
                continue;
            if (name == QLatin1String("title"))
            {
                current.title = cleanProviderText(xml.readElementText());
            }
            else if (name == QLatin1String("id"))
            {
                current.idUrl = xml.readElementText().trimmed();
            }
            else if (name == QLatin1String("summary"))
            {
                current.summary = cleanProviderText(xml.readElementText());
            }
            else if (name == QLatin1String("published"))
            {
                current.published = xml.readElementText().trimmed();
            }
            else if (name == QLatin1String("author"))
            {
                inAuthor = true;
            }
            else if (name == QLatin1String("name") && inAuthor)
            {
                const QString author = cleanProviderText(xml.readElementText());
                if (!author.isEmpty())
                    current.authors.append(author);
            }
            else if (name == QLatin1String("link"))
            {
                const QString href = xml.attributes().value(QLatin1String("href")).toString().trimmed();
                if (current.linkUrl.isEmpty() && !href.isEmpty())
                    current.linkUrl = href;
            }
        }
        else if (xml.isEndElement())
        {
            const auto name = xml.name();
            if (name == QLatin1String("author"))
            {
                inAuthor = false;
            }
            else if (name == QLatin1String("entry"))
            {
                inEntry = false;
                if (!current.title.isEmpty() && outEntries)
                    outEntries->append(current);
                current = ArxivEntry();
            }
        }
    }
    if (xml.hasError())
    {
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("invalid arXiv Atom XML: %1")
                                    .arg(xml.errorString()));
    }
    return domain::AppError::ok();
}

} // namespace

ArxivSearchProvider::ArxivSearchProvider(domain::AcquisitionOptions options, QString endpoint)
    : m_options(std::move(options))
    , m_endpoint(std::move(endpoint))
    , m_http(m_options)
{
}

QString ArxivSearchProvider::name() const
{
    return QStringLiteral("arXiv");
}

domain::ProviderInfo ArxivSearchProvider::providerInfo() const
{
    domain::ProviderInfo info;
    info.id = QStringLiteral("arxiv");
    info.displayName = QStringLiteral("arXiv");
    info.sourceType = QStringLiteral("academic");
    info.baseUrl = QStringLiteral("https://arxiv.org");
    info.termsUrl = QStringLiteral("https://info.arxiv.org/help/api/tou.html");
    info.credibility = 0.8;
    return info;
}

domain::ProviderCapabilities ArxivSearchProvider::capabilities() const
{
    domain::ProviderCapabilities caps;
    caps.keywordSearch = true;
    caps.fullText = true;
    caps.requiresKey = false;
    caps.languages = QStringList{QStringLiteral("en")};
    return caps;
}

domain::AppError ArxivSearchProvider::healthCheck(domain::CancellationToken token,
                                                  QString *detail) const
{
    if (detail)
        detail->clear();
    QUrl url(m_endpoint);
    if (!url.isValid() || (url.scheme() != QStringLiteral("http") &&
                           url.scheme() != QStringLiteral("https")))
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("invalid arxiv endpoint: %1").arg(m_endpoint));
    }
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("search_query"), QStringLiteral("all:test"));
    query.addQueryItem(QStringLiteral("start"), QStringLiteral("0"));
    query.addQueryItem(QStringLiteral("max_results"), QStringLiteral("1"));
    url.setQuery(query);

    QString xmlText;
    const domain::AppError fetchError =
        m_http.fetchXmlText(QStringLiteral("arXiv"), url, token, &xmlText);
    if (!fetchError.isOk())
        return fetchError;
    QList<ArxivEntry> entries;
    const domain::AppError parseError = parseAtomFeed(xmlText, &entries);
    if (!parseError.isOk())
        return parseError;
    if (detail)
        *detail = QStringLiteral("arXiv API reachable (%1 entries)").arg(entries.size());
    return domain::AppError::ok();
}

domain::AppError ArxivSearchProvider::search(const domain::SearchRequest &request,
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
                                QStringLiteral("invalid arxiv endpoint: %1").arg(m_endpoint));
    }
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("search_query"), QStringLiteral("all:") + keyword);
    query.addQueryItem(QStringLiteral("start"), QStringLiteral("0"));
    query.addQueryItem(QStringLiteral("max_results"), QString::number(limit));
    query.addQueryItem(QStringLiteral("sortBy"), QStringLiteral("relevance"));
    query.addQueryItem(QStringLiteral("sortOrder"), QStringLiteral("descending"));
    url.setQuery(query);

    QString xmlText;
    const domain::AppError fetchError =
        m_http.fetchXmlText(QStringLiteral("arXiv"), url, token, &xmlText);
    if (!fetchError.isOk())
        return fetchError;

    QList<ArxivEntry> entries;
    const domain::AppError parseError = parseAtomFeed(xmlText, &entries);
    if (!parseError.isOk())
        return parseError;

    const domain::ProviderInfo info = providerInfo();
    for (const ArxivEntry &entry : entries)
    {
        if (token.isCancelled())
        {
            return domain::AppError(domain::ErrorCode::UserCancelled,
                                    QStringLiteral("search cancelled"));
        }
        QUrl link(entry.idUrl);
        if (!link.isValid() || (link.scheme() != QStringLiteral("http") &&
                                link.scheme() != QStringLiteral("https")))
        {
            link = QUrl(entry.linkUrl);
        }
        if (!link.isValid() || (link.scheme() != QStringLiteral("http") &&
                                link.scheme() != QStringLiteral("https")))
        {
            continue;
        }
        domain::SearchResultItem result;
        result.title = entry.title;
        result.url = link;
        result.sourceName = QStringLiteral("arXiv");
        result.providerId = info.id;
        result.sourceType = info.sourceType;
        result.credibility = info.credibility;
        result.author = entry.authors.join(QStringLiteral(", "));
        result.publishedAt = entry.published;
        result.snippet = entry.summary;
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
