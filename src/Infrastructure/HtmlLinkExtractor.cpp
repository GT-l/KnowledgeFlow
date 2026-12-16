#include "Infrastructure/HtmlLinkExtractor.h"

#include <QRegularExpression>
#include <QSet>

namespace kf
{
namespace infra
{

namespace
{

constexpr int kDefaultMaxLinks = 200;

const QRegularExpression::PatternOptions kAnchorFlags =
    QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption;

QString decodeBasicEntities(QString text)
{
    text.replace(QStringLiteral("&nbsp;"), QStringLiteral(" "));
    text.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    text.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    text.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
    text.replace(QStringLiteral("&#39;"), QStringLiteral("'"));
    text.replace(QStringLiteral("&apos;"), QStringLiteral("'"));
    text.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    return text;
}

void stripNoiseBlocks(QString *html)
{
    static const QRegularExpression kNoise(
        QStringLiteral("<!--.*?-->|<script\\b[^>]*>.*?</script\\s*>|<style\\b[^>]*>.*?</style\\s*>"),
        kAnchorFlags);
    html->remove(kNoise);
}

int effectivePort(const QUrl &url)
{
    if (url.port() > 0)
        return url.port();
    const QString scheme = url.scheme().toLower();
    if (scheme == QStringLiteral("http"))
        return 80;
    if (scheme == QStringLiteral("https"))
        return 443;
    return -1;
}

bool sameOrigin(const QUrl &a, const QUrl &b)
{
    if (!a.isValid() || !b.isValid())
        return false;
    return a.scheme().compare(b.scheme(), Qt::CaseInsensitive) == 0 &&
           a.host().compare(b.host(), Qt::CaseInsensitive) == 0 &&
           effectivePort(a) == effectivePort(b);
}

} // namespace

QString HtmlLinkExtractor::cleanLinkText(const QString &fragment)
{
    QString text = fragment;
    static const QRegularExpression kTag(QStringLiteral("<[^>]*>"), kAnchorFlags);
    text.remove(kTag);
    text = decodeBasicEntities(text);
    text.replace(QChar(QChar::Nbsp), QLatin1Char(' '));
    text.replace(QRegularExpression(QStringLiteral("\\s+")), QStringLiteral(" "));
    return text.trimmed();
}

QList<HtmlLink> HtmlLinkExtractor::extract(const QString &html, const QUrl &baseUrl, int maxLinks)
{
    QList<HtmlLink> links;
    if (html.trimmed().isEmpty())
        return links;
    const int limit = maxLinks > 0 ? maxLinks : kDefaultMaxLinks;

    QString cleaned = html;
    stripNoiseBlocks(&cleaned);

    static const QRegularExpression kAnchor(
        QStringLiteral("<a\\b([^>]*)>(.*?)</a\\s*>"), kAnchorFlags);
    static const QRegularExpression kHref(
        QStringLiteral("\\bhref\\s*=\\s*(?:\"([^\"]*)\"|'([^']*)'|([^\\s\"'>]+))"),
        QRegularExpression::CaseInsensitiveOption);

    QSet<QString> seen;
    QRegularExpressionMatchIterator it = kAnchor.globalMatch(cleaned);
    while (it.hasNext())
    {
        if (links.size() >= limit)
            break;
        const QRegularExpressionMatch anchor = it.next();
        const QRegularExpressionMatch hrefMatch = kHref.match(anchor.captured(1));
        if (!hrefMatch.hasMatch())
            continue;

        QString rawHref = !hrefMatch.captured(1).isNull()
                              ? hrefMatch.captured(1)
                              : (!hrefMatch.captured(2).isNull() ? hrefMatch.captured(2)
                                                                 : hrefMatch.captured(3));
        rawHref = decodeBasicEntities(rawHref).trimmed();
        if (rawHref.isEmpty() || rawHref.startsWith(QLatin1Char('#')))
            continue;

        const QString lower = rawHref.toLower();
        if (lower.startsWith(QStringLiteral("mailto:")) ||
            lower.startsWith(QStringLiteral("javascript:")) ||
            lower.startsWith(QStringLiteral("tel:")) || lower.startsWith(QStringLiteral("data:")) ||
            lower.startsWith(QStringLiteral("ftp:")))
        {
            continue;
        }

        QUrl resolved = QUrl(rawHref);
        if (resolved.isRelative())
        {
            if (!baseUrl.isValid())
                continue;
            resolved = baseUrl.resolved(resolved);
        }
        if (!resolved.isValid())
            continue;
        const QString scheme = resolved.scheme().toLower();
        if (scheme != QStringLiteral("http") && scheme != QStringLiteral("https"))
            continue;
        if (resolved.host().isEmpty())
            continue;

        resolved.setScheme(scheme);
        if (!resolved.host().isEmpty())
            resolved.setHost(resolved.host().toLower());
        resolved.setFragment(QString());
        const QString absolute = resolved.toString(QUrl::FullyEncoded);
        if (absolute.isEmpty() || seen.contains(absolute))
            continue;
        seen.insert(absolute);

        HtmlLink link;
        link.url = absolute;
        link.rawHref = rawHref;
        link.text = cleanLinkText(anchor.captured(2));
        link.internal = sameOrigin(resolved, baseUrl);
        links.append(link);
    }
    return links;
}

} // namespace infra
} // namespace kf
