#include "OfficialDocsSearchProvider.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QResource>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
#include <utility>

#include "Domain/Parsing.h"
#include "Infrastructure/HtmlContentParser.h"
#include "Infrastructure/TermNormalizer.h"

static void kfInitOfficialDocsResources()
{
    Q_INIT_RESOURCE(kf_resources);
}

namespace kf
{
namespace infra
{

namespace
{

const char *const kSchema = "kf.discovery.official-docs";

double clampUnit(double value, double fallback)
{
    if (value < 0.0 || value > 1.0)
        return fallback;
    return value;
}

QStringList readStringArray(const QJsonValue &value)
{
    QStringList out;
    if (!value.isArray())
        return out;
    for (const QJsonValue &item : value.toArray())
    {
        const QString clean = item.toString().simplified().trimmed();
        if (!clean.isEmpty() && !out.contains(clean))
            out.append(clean);
    }
    return out;
}

} // namespace

OfficialDocsSearchProvider::OfficialDocsSearchProvider(domain::AcquisitionOptions options,
                                                       QString catalogPath)
    : m_options(std::move(options))
    , m_catalogPath(std::move(catalogPath))
    , m_http(m_options)
    , m_robots(m_options)
{
    loadCatalog();
}

void OfficialDocsSearchProvider::loadCatalog()
{
    m_entries.clear();
    m_sourceCount = 0;
    m_version.clear();
    m_loadError = domain::AppError::ok();

    m_info = domain::ProviderInfo();
    m_info.id = QStringLiteral("official-docs");
    m_info.displayName = QStringLiteral("官方技术文档");
    m_info.sourceType = QStringLiteral("official_docs");
    m_info.baseUrl = QStringLiteral("https://en.cppreference.com/");
    m_info.termsUrl = QStringLiteral("https://en.cppreference.com/w/Cppreference:Copyright/CC-BY-SA");
    m_info.credibility = 0.88;

    m_caps = domain::ProviderCapabilities();
    m_caps.keywordSearch = true;
    m_caps.outline = true;
    m_caps.fullText = true;
    m_caps.requiresKey = false;

    const bool embedded = m_catalogPath.trimmed().isEmpty();
    const QString path = embedded ? QStringLiteral(":/discovery/official_docs.json")
                                  : m_catalogPath.trimmed();
    if (embedded)
        kfInitOfficialDocsResources();

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        m_loadError = domain::AppError(domain::ErrorCode::FileSystemError,
                                       QStringLiteral("cannot open official docs catalog: %1")
                                           .arg(path));
        return;
    }
    const QByteArray data = file.readAll();
    file.close();

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
    {
        m_loadError = domain::AppError(domain::ErrorCode::ParseError,
                                       QStringLiteral("invalid official docs catalog JSON: %1")
                                           .arg(parseError.errorString()));
        return;
    }
    const QJsonObject root = doc.object();
    if (root.value(QStringLiteral("schema")).toString() != QLatin1String(kSchema))
    {
        m_loadError = domain::AppError(domain::ErrorCode::ParseError,
                                       QStringLiteral("unsupported official docs catalog schema: %1")
                                           .arg(root.value(QStringLiteral("schema")).toString()));
        return;
    }
    m_version = root.value(QStringLiteral("version")).toString().trimmed();

    const QJsonObject provider = root.value(QStringLiteral("provider")).toObject();
    if (!provider.isEmpty())
    {
        const QString id = provider.value(QStringLiteral("id")).toString().trimmed();
        if (!id.isEmpty())
            m_info.id = id;
        const QString displayName = provider.value(QStringLiteral("displayName")).toString().trimmed();
        if (!displayName.isEmpty())
            m_info.displayName = displayName;
        const QString baseUrl = provider.value(QStringLiteral("baseUrl")).toString().trimmed();
        if (!baseUrl.isEmpty())
            m_info.baseUrl = baseUrl;
        const QString termsUrl = provider.value(QStringLiteral("termsUrl")).toString().trimmed();
        if (!termsUrl.isEmpty())
            m_info.termsUrl = termsUrl;
        m_info.credibility = clampUnit(provider.value(QStringLiteral("credibility")).toDouble(0.88), 0.88);
    }

    const QJsonArray sources = root.value(QStringLiteral("sources")).toArray();
    if (sources.isEmpty())
    {
        m_loadError = domain::AppError(domain::ErrorCode::ParseError,
                                       QStringLiteral("official docs catalog has no sources"));
        return;
    }

    QStringList languages;
    for (const QJsonValue &sourceValue : sources)
    {
        if (!sourceValue.isObject())
            continue;
        const QJsonObject source = sourceValue.toObject();
        const QString sourceId = source.value(QStringLiteral("id")).toString().trimmed();
        QString sourceName = source.value(QStringLiteral("name")).toString().trimmed();
        if (sourceName.isEmpty())
            sourceName = sourceId;
        if (sourceName.isEmpty())
            sourceName = source.value(QStringLiteral("site")).toString().trimmed();
        const QString language = source.value(QStringLiteral("language")).toString().trimmed().toLower();
        if (!language.isEmpty() && !languages.contains(language))
            languages.append(language);
        const double credibility = clampUnit(source.value(QStringLiteral("credibility")).toDouble(0.88), 0.88);

        int sourceEntries = 0;
        const QJsonArray entries = source.value(QStringLiteral("entries")).toArray();
        for (const QJsonValue &entryValue : entries)
        {
            if (!entryValue.isObject())
                continue;
            const QJsonObject item = entryValue.toObject();
            const QString title = item.value(QStringLiteral("title")).toString().trimmed();
            const QUrl url(item.value(QStringLiteral("url")).toString().trimmed());
            if (title.isEmpty() || !url.isValid() ||
                (url.scheme() != QStringLiteral("http") && url.scheme() != QStringLiteral("https")))
            {
                continue;
            }
            Entry entry;
            entry.title = title;
            entry.url = url;
            entry.summary = item.value(QStringLiteral("summary")).toString().trimmed();
            entry.keywords = readStringArray(item.value(QStringLiteral("keywords")));
            entry.sourceName = sourceName;
            entry.language = language;
            entry.credibility = credibility;
            m_entries.append(std::move(entry));
            ++sourceEntries;
        }
        if (sourceEntries > 0)
            ++m_sourceCount;
    }

    if (m_entries.isEmpty())
    {
        m_loadError = domain::AppError(domain::ErrorCode::ParseError,
                                       QStringLiteral("official docs catalog has no usable entries"));
        return;
    }
    m_caps.languages = languages;
}

QString OfficialDocsSearchProvider::normalizeCatalogText(const QString &text)
{
    const QString normalized = TermNormalizer::normalize(text, false).normalized;
    return normalized.simplified();
}

int OfficialDocsSearchProvider::scoreEntry(const Entry &entry, const QString &queryNorm,
                                           const QStringList &tokens)
{
    int score = 0;
    const QString titleNorm = normalizeCatalogText(entry.title);
    if (!queryNorm.isEmpty())
    {
        if (titleNorm == queryNorm)
        {
            score = 400;
        }
        else if (queryNorm.size() >= 2 && !titleNorm.isEmpty() &&
                 (titleNorm.contains(queryNorm) || queryNorm.contains(titleNorm)))
        {
            score = 240 + queryNorm.size();
        }
    }
    for (const QString &keyword : entry.keywords)
    {
        const QString keyNorm = normalizeCatalogText(keyword);
        if (keyNorm.isEmpty())
            continue;
        if (keyNorm == queryNorm)
            score = qMax(score, 220);
        else if (queryNorm.size() >= 2 && keyNorm.contains(queryNorm))
            score = qMax(score, 140 + queryNorm.size());
    }
    if (score == 0 && !tokens.isEmpty())
    {
        QStringList keywordNorms;
        for (const QString &keyword : entry.keywords)
            keywordNorms.append(normalizeCatalogText(keyword));
        const QString corpus = titleNorm + QLatin1Char(' ') +
                               keywordNorms.join(QLatin1Char(' ')) + QLatin1Char(' ') +
                               normalizeCatalogText(entry.summary);
        bool allFound = true;
        for (const QString &token : tokens)
        {
            if (token.isEmpty())
                continue;
            if (!corpus.contains(token))
            {
                allFound = false;
                break;
            }
        }
        if (allFound && !tokens.isEmpty())
            score = 60 + qMin(tokens.size(), 6) * 5;
    }
    return score;
}

QString OfficialDocsSearchProvider::name() const
{
    return QStringLiteral("OfficialDocs");
}

domain::ProviderInfo OfficialDocsSearchProvider::providerInfo() const
{
    return m_info;
}

domain::ProviderCapabilities OfficialDocsSearchProvider::capabilities() const
{
    return m_caps;
}

domain::AppError OfficialDocsSearchProvider::healthCheck(domain::CancellationToken,
                                                         QString *detail) const
{
    if (detail)
        detail->clear();
    if (!m_loadError.isOk())
        return m_loadError;
    if (detail)
    {
        *detail = QStringLiteral("官方文档目录可用（%1 条文档 / %2 个来源）")
                      .arg(m_entries.size())
                      .arg(m_sourceCount);
    }
    return domain::AppError::ok();
}

domain::AppError OfficialDocsSearchProvider::search(const domain::SearchRequest &request,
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
    if (!m_loadError.isOk())
        return m_loadError;
    const int limit = qBound(1, request.maxResults > 0 ? request.maxResults : 10, 50);

    const QString queryNorm = normalizeCatalogText(keyword);
    const QStringList tokens = TermNormalizer::tokens(queryNorm);
    const QString languageFilter = request.language.trimmed().toLower();

    QList<QPair<int, int>> scored;
    for (int i = 0; i < m_entries.size(); ++i)
    {
        const Entry &entry = m_entries.at(i);
        if (!languageFilter.isEmpty() && entry.language.compare(languageFilter, Qt::CaseInsensitive) != 0)
            continue;
        const int score = scoreEntry(entry, queryNorm, tokens);
        if (score > 0)
            scored.append(qMakePair(i, score));
    }
    if (scored.isEmpty())
    {
        return domain::AppError(domain::ErrorCode::NotFound,
                                QStringLiteral("官方文档目录中没有匹配条目：%1").arg(keyword));
    }
    std::stable_sort(scored.begin(), scored.end(),
                     [](const QPair<int, int> &left, const QPair<int, int> &right) {
                         if (left.second != right.second)
                             return left.second > right.second;
                         return left.first < right.first;
                     });

    for (const QPair<int, int> &pair : scored)
    {
        if (token.isCancelled())
        {
            return domain::AppError(domain::ErrorCode::UserCancelled,
                                    QStringLiteral("search cancelled"));
        }
        const Entry &entry = m_entries.at(pair.first);
        domain::SearchResultItem result;
        result.title = entry.title;
        result.url = entry.url;
        result.sourceName = entry.sourceName;
        result.providerId = m_info.id;
        result.sourceType = QStringLiteral("official_docs");
        result.credibility = entry.credibility;
        result.snippet = entry.summary;
        out->append(std::move(result));
        if (out->size() >= limit)
            break;
    }
    return domain::AppError::ok();
}

domain::AppError OfficialDocsSearchProvider::expand(const domain::SearchRequest &request,
                                                    domain::CancellationToken token,
                                                    domain::KnowledgeExpansion *out) const
{
    if (out)
        *out = domain::KnowledgeExpansion();
    if (!out)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("null expansion output"));
    }
    const QString keyword = request.keyword.trimmed();
    if (keyword.isEmpty())
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("empty keyword for official docs expansion"));
    }
    if (!m_loadError.isOk())
        return m_loadError;

    Entry chosen;
    bool found = false;
    const QUrl direct(keyword);
    if (direct.isValid() && (direct.scheme() == QStringLiteral("http") ||
                             direct.scheme() == QStringLiteral("https")))
    {
        chosen.title = keyword;
        chosen.url = direct;
        chosen.credibility = m_info.credibility;
        found = true;
    }
    else
    {
        const QString queryNorm = normalizeCatalogText(keyword);
        const QStringList tokens = TermNormalizer::tokens(queryNorm);
        int bestScore = 0;
        for (const Entry &entry : m_entries)
        {
            const int score = scoreEntry(entry, queryNorm, tokens);
            if (score > bestScore)
            {
                bestScore = score;
                chosen = entry;
                found = true;
            }
        }
    }
    if (!found)
    {
        return domain::AppError(domain::ErrorCode::NotFound,
                                QStringLiteral("官方文档目录中没有匹配条目：%1").arg(keyword));
    }

    bool allowed = false;
    QString robotsReason;
    const domain::AppError robotsError =
        m_robots.check(chosen.url, token, &allowed, &robotsReason);
    if (!robotsError.isOk())
        return robotsError;
    if (!allowed)
    {
        return domain::AppError(domain::ErrorCode::PermissionDenied,
                                QStringLiteral("robots.txt 拒绝抓取该官方文档页面：%1")
                                    .arg(robotsReason));
    }

    FetchedContent fetched;
    const domain::AppError fetchError = m_http.fetch(chosen.url, token, &fetched);
    if (!fetchError.isOk())
        return fetchError;
    if (fetched.mimeType != QStringLiteral("text/html") &&
        fetched.mimeType != QStringLiteral("application/xhtml+xml"))
    {
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("official docs page is not HTML: %1")
                                    .arg(fetched.mimeType));
    }

    domain::CleanDocument document;
    const domain::AppError parseError = HtmlContentParser().parse(fetched.text, &document);
    if (!parseError.isOk())
        return parseError;

    domain::KnowledgeExpansion expansion;
    expansion.entryTitle = chosen.title;
    expansion.entryUrl = chosen.url;
    constexpr int kMaxSections = 100;
    for (const domain::DocumentSegment &segment : document.segments)
    {
        const QString heading = segment.heading.trimmed();
        if (heading.isEmpty())
            continue;
        domain::KnowledgePointNode point;
        point.title = heading;
        point.kind = QStringLiteral("section");
        point.level = segment.headingLevel > 0 ? segment.headingLevel : 1;
        const QStringList parts = segment.sectionPath.split(QStringLiteral(" > "));
        if (parts.size() >= 2)
            point.parentTitle = parts.at(parts.size() - 2).trimmed();
        point.url = chosen.url;
        point.description = QStringLiteral("章节");
        expansion.points.append(point);
        if (expansion.points.size() >= kMaxSections)
            break;
    }
    if (expansion.points.isEmpty())
    {
        return domain::AppError(domain::ErrorCode::NotFound,
                                QStringLiteral("官方文档页面没有可展开的章节：%1")
                                    .arg(chosen.title));
    }
    *out = expansion;
    return domain::AppError::ok();
}

} // namespace infra
} // namespace kf
