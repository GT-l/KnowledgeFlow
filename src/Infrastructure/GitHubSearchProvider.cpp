#include "GitHubSearchProvider.h"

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

GitHubSearchProvider::GitHubSearchProvider(domain::AcquisitionOptions options,
                                           QString baseEndpoint, QString token)
    : m_options(std::move(options))
    , m_baseEndpoint(std::move(baseEndpoint))
    , m_token(std::move(token))
    , m_http(m_options)
{
}

QString GitHubSearchProvider::name() const
{
    return QStringLiteral("GitHub");
}

domain::ProviderInfo GitHubSearchProvider::providerInfo() const
{
    domain::ProviderInfo info;
    info.id = QStringLiteral("github");
    info.displayName = QStringLiteral("GitHub");
    info.sourceType = QStringLiteral("code_host");
    info.baseUrl = QStringLiteral("https://github.com");
    info.termsUrl = QStringLiteral("https://docs.github.com/en/site-policy/github-terms/github-terms-of-service");
    info.credibility = 0.65;
    return info;
}

domain::ProviderCapabilities GitHubSearchProvider::capabilities() const
{
    domain::ProviderCapabilities caps;
    caps.keywordSearch = true;
    caps.fullText = true;
    caps.requiresKey = false; // 无 Token 也可搜索仓库（更低配额）；可选 Token 不强制
    caps.languages = QStringList{QStringLiteral("en")};
    return caps;
}

QUrl GitHubSearchProvider::endpointUrl(const QString &suffix) const
{
    QUrl url(m_baseEndpoint);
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

QHash<QString, QString> GitHubSearchProvider::requestHeaders() const
{
    QHash<QString, QString> headers;
    headers.insert(QStringLiteral("Accept"), QStringLiteral("application/vnd.github+json"));
    if (!m_token.trimmed().isEmpty())
        headers.insert(QStringLiteral("Authorization"), QStringLiteral("Bearer %1").arg(m_token.trimmed()));
    return headers;
}

domain::AppError GitHubSearchProvider::healthCheck(domain::CancellationToken token,
                                                   QString *detail) const
{
    if (detail)
        detail->clear();
    const QUrl url = endpointUrl(QStringLiteral("/rate_limit"));
    if (!url.isValid())
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("invalid github endpoint: %1").arg(m_baseEndpoint));
    }

    QJsonDocument doc;
    const domain::AppError err = m_http.fetchJson(url, token, &doc, requestHeaders());
    if (!err.isOk())
        return err;
    if (!doc.isObject())
    {
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("github health response is not a JSON object"));
    }
    const QJsonObject root = doc.object();
    const QJsonObject resources = root.value(QStringLiteral("resources")).toObject();
    const QJsonObject core = resources.value(QStringLiteral("core")).toObject();
    const QJsonObject rate = root.value(QStringLiteral("rate")).toObject();
    const QJsonValue remainingValue = core.contains(QStringLiteral("remaining"))
                                          ? core.value(QStringLiteral("remaining"))
                                          : rate.value(QStringLiteral("remaining"));
    if (!core.isEmpty() || !rate.isEmpty())
    {
        if (detail)
        {
            if (remainingValue.isDouble())
                *detail = QStringLiteral("GitHub API reachable (core remaining=%1)")
                              .arg(remainingValue.toInt());
            else
                *detail = QStringLiteral("GitHub API reachable");
        }
        return domain::AppError::ok();
    }
    return domain::AppError(domain::ErrorCode::ParseError,
                            QStringLiteral("github health response missing rate info"));
}

domain::AppError GitHubSearchProvider::search(const domain::SearchRequest &request,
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

    const QUrl base = endpointUrl(QStringLiteral("/search/repositories"));
    if (!base.isValid())
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("invalid github endpoint: %1").arg(m_baseEndpoint));
    }
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("q"), keyword);
    query.addQueryItem(QStringLiteral("per_page"), QString::number(limit));
    QUrl url = base;
    url.setQuery(query);

    QJsonDocument doc;
    const domain::AppError err = m_http.fetchJson(url, token, &doc, requestHeaders());
    if (!err.isOk())
        return err;
    if (!doc.isObject())
    {
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("github response is not a JSON object"));
    }
    const QJsonObject root = doc.object();
    if (root.contains(QStringLiteral("message")) && !root.contains(QStringLiteral("items")))
    {
        // 限流/权限错误：只报告服务端给出的安全文案，不包含请求头或 Token。
        const QString message = root.value(QStringLiteral("message")).toString().trimmed();
        return domain::AppError(domain::ErrorCode::NetworkError,
                                QStringLiteral("github api error: %1")
                                    .arg(message.isEmpty() ? QStringLiteral("unknown") : message));
    }
    if (!root.value(QStringLiteral("items")).isArray())
    {
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("github response missing items"));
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
        QString title = item.value(QStringLiteral("full_name")).toString().trimmed();
        if (title.isEmpty())
            title = item.value(QStringLiteral("name")).toString().trimmed();
        if (title.isEmpty())
            continue;
        const QUrl link(item.value(QStringLiteral("html_url")).toString().trimmed());
        if (!link.isValid() || (link.scheme() != QStringLiteral("http") &&
                                link.scheme() != QStringLiteral("https")))
            continue;

        domain::SearchResultItem result;
        result.title = title;
        result.url = link;
        result.sourceName = QStringLiteral("GitHub");
        result.providerId = info.id;
        result.sourceType = info.sourceType;
        result.credibility = info.credibility;
        result.author = item.value(QStringLiteral("owner")).toObject()
                            .value(QStringLiteral("login")).toString().trimmed();
        QString published = item.value(QStringLiteral("pushed_at")).toString().trimmed();
        if (published.isEmpty())
            published = item.value(QStringLiteral("updated_at")).toString().trimmed();
        if (published.isEmpty())
            published = item.value(QStringLiteral("created_at")).toString().trimmed();
        result.publishedAt = published;

        QString snippet = cleanProviderText(item.value(QStringLiteral("description")).toString());
        if (snippet.isEmpty())
        {
            const QString language = item.value(QStringLiteral("language")).toString().trimmed();
            const int stars = item.value(QStringLiteral("stargazers_count")).toInt();
            if (!language.isEmpty())
                snippet = QStringLiteral("语言：%1 · ★ %2").arg(language).arg(stars);
            else
                snippet = QStringLiteral("GitHub 仓库 · ★ %1").arg(stars);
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
