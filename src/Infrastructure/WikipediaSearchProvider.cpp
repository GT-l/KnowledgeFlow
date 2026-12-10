#include "WikipediaSearchProvider.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUrlQuery>

namespace kf
{
namespace infra
{

using domain::AppError;
using domain::CancelFlag;
using domain::ErrorCode;
using domain::SearchRequest;
using domain::SearchResult;
using domain::SearchResultItem;

namespace
{
/// MediaWiki snippet 含 <span class="searchmatch"> 高亮标签，剥成纯文本存库。
QString stripHtml(const QString &html)
{
    static const QRegularExpression tagRe(QStringLiteral("<[^>]*>"));
    QString text = html;
    text.remove(tagRe);
    return text.trimmed();
}

/// 解析 baseUrl：生产为 "https://%1.wikipedia.org"（%1=语言子域）；
/// 测试注入本地固定地址（无 %1）时直接作为前缀。两种情况都不触发 QString::arg 警告。
QString resolveBase(const QString &baseUrl, const QString &language)
{
    return baseUrl.contains(QStringLiteral("%1")) ? baseUrl.arg(language) : baseUrl;
}
} // namespace

WikipediaSearchProvider::WikipediaSearchProvider(HttpFetcher &fetcher, QString baseUrl)
    : m_fetcher(fetcher), m_baseUrl(std::move(baseUrl))
{
}

SearchResult WikipediaSearchProvider::search(const SearchRequest &request,
                                             const CancelFlag &cancel)
{
    SearchResult out;

    const QString base = resolveBase(m_baseUrl, request.language);
    QUrl url(base + QStringLiteral("/w/api.php"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("action"), QStringLiteral("query"));
    query.addQueryItem(QStringLiteral("list"), QStringLiteral("search"));
    query.addQueryItem(QStringLiteral("srsearch"), request.keyword);
    query.addQueryItem(QStringLiteral("srlimit"), QString::number(qBound(1, request.maxResults, 10)));
    query.addQueryItem(QStringLiteral("format"), QStringLiteral("json"));
    query.addQueryItem(QStringLiteral("utf8"), QStringLiteral("1"));
    query.addQueryItem(QStringLiteral("maxlag"), QStringLiteral("5")); // 0005 礼貌参数
    url.setQuery(query);

    const HttpFetcher::Response resp = m_fetcher.fetch(url, /*timeoutMs*/ 15000, cancel);
    if (!resp.error.isOk())
    {
        out.error = resp.error;
        return out;
    }
    if (resp.statusCode != 200)
    {
        out.error = AppError(ErrorCode::NetworkError,
                             QStringLiteral("unexpected HTTP %1 from search API").arg(resp.statusCode));
        return out;
    }

    out = parseResponse(resp.body, request.language, m_baseUrl);
    if (!out.error.isOk())
        out.error = AppError(out.error.code(),
                             QStringLiteral("search response: %1").arg(out.error.message()));
    return out;
}

SearchResult WikipediaSearchProvider::parseResponse(const QByteArray &json,
                                                    const QString &language,
                                                    const QString &baseUrl)
{
    SearchResult out;

    QJsonParseError parseErr{};
    const QJsonDocument doc = QJsonDocument::fromJson(json, &parseErr);
    if (parseErr.error != QJsonParseError::NoError || !doc.isObject())
    {
        out.error = AppError(ErrorCode::InvalidArgument,
                             QStringLiteral("invalid JSON: %1").arg(parseErr.errorString()));
        return out;
    }

    const QJsonObject root = doc.object();
    if (root.contains(QStringLiteral("error")))
    {
        const QJsonObject err = root.value(QStringLiteral("error")).toObject();
        out.error = AppError(ErrorCode::NetworkError,
                             QStringLiteral("API error %1: %2")
                                 .arg(err.value(QStringLiteral("code")).toString(),
                                      err.value(QStringLiteral("info")).toString()));
        return out;
    }

    const QJsonArray hits = root.value(QStringLiteral("query")).toObject()
                                .value(QStringLiteral("search")).toArray();
    for (const QJsonValue &v : hits)
    {
        const QJsonObject o = v.toObject();
        SearchResultItem item;
        item.title = o.value(QStringLiteral("title")).toString();
        // 条目 URL：/{lang}.wikipedia.org/wiki/{URL 编码的标题}
        const QString base = resolveBase(baseUrl, language);
        QUrl url(base + QStringLiteral("/wiki/") +
                 QString::fromUtf8(QUrl::toPercentEncoding(item.title)));
        item.url = url.toString();
        item.snippet = stripHtml(o.value(QStringLiteral("snippet")).toString());
        out.items.append(item);
    }
    return out;
}

} // namespace infra
} // namespace kf
