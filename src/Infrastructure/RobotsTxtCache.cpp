#include "RobotsTxtCache.h"

#include <QList>
#include <QMutexLocker>
#include <QUrl>

#include <utility>

#include "Infrastructure/HttpFetcher.h"

namespace kf
{
namespace infra
{

namespace
{

QString originKey(const QUrl &url)
{
    const QString scheme = url.scheme().toLower();
    const int defaultPort = scheme == QStringLiteral("https") ? 443 : 80;
    return QStringLiteral("%1://%2:%3")
        .arg(scheme, url.host().toLower())
        .arg(url.port(defaultPort));
}

} // namespace

RobotsTxtCache::RobotsTxtCache(domain::AcquisitionOptions options)
    : m_options(std::move(options))
{
}

QList<RobotsTxtCache::Rule> RobotsTxtCache::parseRules(const QString &text)
{
    QList<Rule> rules;
    bool groupIsWildcard = false;
    bool inRules = false;

    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString &rawLine : lines)
    {
        QString line = rawLine;
        const int comment = line.indexOf(QLatin1Char('#'));
        if (comment >= 0)
            line = line.left(comment);
        line = line.trimmed();
        if (line.isEmpty())
            continue;
        const int colon = line.indexOf(QLatin1Char(':'));
        if (colon <= 0)
            continue;
        const QString field = line.left(colon).trimmed().toLower();
        const QString value = line.mid(colon + 1).trimmed();

        if (field == QStringLiteral("user-agent"))
        {
            if (inRules)
            {
                groupIsWildcard = false;
                inRules = false;
            }
            if (value == QStringLiteral("*"))
                groupIsWildcard = true;
            continue;
        }
        if (field == QStringLiteral("allow") || field == QStringLiteral("disallow"))
        {
            if (!groupIsWildcard)
                continue;
            inRules = true;
            if (value.isEmpty())
                continue; // 空 Disallow 表示不限制任何路径
            Rule rule;
            rule.allow = field == QStringLiteral("allow");
            rule.prefix = value;
            rule.length = value.size();
            rules.append(rule);
            continue;
        }
        // 其他字段（Crawl-delay/Sitemap 等）忽略，不影响 Allow/Disallow 判定。
    }
    return rules;
}

domain::AppError RobotsTxtCache::check(const QUrl &url, domain::CancellationToken token,
                                       bool *allowed, QString *reason) const
{
    if (allowed)
        *allowed = false;
    if (reason)
        reason->clear();
    if (!allowed)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("null robots result"));
    }
    if (!url.isValid() || url.host().isEmpty() ||
        (url.scheme() != QStringLiteral("http") && url.scheme() != QStringLiteral("https")))
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("unsupported url for robots check: %1")
                                    .arg(url.toString()));
    }

    const QString origin = originKey(url);
    Entry entry;
    bool cached = false;
    {
        QMutexLocker locker(&m_mutex);
        const auto it = m_cache.constFind(origin);
        if (it != m_cache.constEnd())
        {
            entry = it.value();
            cached = true;
        }
    }

    if (!cached)
    {
        const QUrl robotsUrl(origin + QStringLiteral("/robots.txt"));
        FetchedContent fetched;
        const domain::AppError fetchError =
            HttpFetcher(m_options.http).fetch(robotsUrl, token, &fetched);
        if (fetchError.code() == domain::ErrorCode::UserCancelled)
            return fetchError;

        if (fetchError.isOk())
        {
            if (fetched.mimeType != QStringLiteral("text/plain"))
            {
                entry.conservativeBlock = true;
                entry.blockReason = QStringLiteral("robots.txt 返回非文本类型 %1，保守拒绝抓取")
                                        .arg(fetched.mimeType);
            }
            else
            {
                entry.rules = parseRules(fetched.text);
                entry.allowAll = entry.rules.isEmpty();
            }
        }
        else if (fetchError.code() == domain::ErrorCode::HttpStatusError &&
                 (fetchError.statusCode() == 404 || fetchError.statusCode() == 410))
        {
            entry.allowAll = true;
            QMutexLocker locker(&m_mutex);
            m_cache.insert(origin, entry);
            if (reason)
                *reason = QStringLiteral("robots.txt 不存在，按允许处理");
            *allowed = true;
            return domain::AppError::ok();
        }
        else
        {
            entry.conservativeBlock = true;
            entry.blockReason = QStringLiteral("robots.txt 不可达（%1），保守拒绝抓取")
                                    .arg(fetchError.message());
        }
        QMutexLocker locker(&m_mutex);
        m_cache.insert(origin, entry);
    }

    if (entry.conservativeBlock)
    {
        if (reason)
            *reason = entry.blockReason;
        *allowed = false;
        return domain::AppError::ok();
    }
    if (entry.allowAll)
    {
        if (reason)
            *reason = QStringLiteral("robots.txt 允许访问（无禁止规则）");
        *allowed = true;
        return domain::AppError::ok();
    }

    QString path = url.path();
    if (path.isEmpty())
        path = QStringLiteral("/");
    if (url.hasQuery())
        path += QLatin1Char('?') + url.query(QUrl::FullyEncoded);

    const Rule *best = nullptr;
    for (const Rule &rule : entry.rules)
    {
        if (!path.startsWith(rule.prefix))
            continue;
        if (!best || rule.length > best->length ||
            (rule.length == best->length && rule.allow && !best->allow))
        {
            best = &rule;
        }
    }
    if (!best)
    {
        if (reason)
            *reason = QStringLiteral("robots.txt 允许访问（无匹配禁止规则）");
        *allowed = true;
        return domain::AppError::ok();
    }
    if (best->allow)
    {
        if (reason)
            *reason = QStringLiteral("robots.txt 允许访问（Allow %1）").arg(best->prefix);
        *allowed = true;
        return domain::AppError::ok();
    }
    if (reason)
        *reason = QStringLiteral("robots.txt 禁止访问（Disallow %1）").arg(best->prefix);
    *allowed = false;
    return domain::AppError::ok();
}

void RobotsTxtCache::clearCache() const
{
    QMutexLocker locker(&m_mutex);
    m_cache.clear();
}

} // namespace infra
} // namespace kf
