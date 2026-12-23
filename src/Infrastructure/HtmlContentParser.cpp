#include "HtmlContentParser.h"

#include <QCryptographicHash>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>

#include <utility>

namespace kf
{
namespace infra
{

namespace
{

constexpr auto kRegexFlags = QRegularExpression::CaseInsensitiveOption |
                             QRegularExpression::DotMatchesEverythingOption;

void blankNoise(QString *html)
{
    const char *patterns[] = {
        "<head\\b[^>]*>.*?</head\\s*>",
        "<script\\b[^>]*>.*?</script\\s*>",
        "<style\\b[^>]*>.*?</style\\s*>",
        "<noscript\\b[^>]*>.*?</noscript\\s*>",
        "<nav\\b[^>]*>.*?</nav\\s*>",
        "<header\\b[^>]*>.*?</header\\s*>",
        "<footer\\b[^>]*>.*?</footer\\s*>",
        "<aside\\b[^>]*>.*?</aside\\s*>",
        "<!--.*?-->",
    };
    for (const char *pattern : patterns)
    {
        QRegularExpression re(QString::fromLatin1(pattern), kRegexFlags);
        QRegularExpressionMatchIterator it = re.globalMatch(*html);
        while (it.hasNext())
        {
            const QRegularExpressionMatch match = it.next();
            for (int i = match.capturedStart(); i < match.capturedEnd(); ++i)
                (*html)[i] = QLatin1Char(' ');
        }
    }
}

QString decodeEntities(QString text)
{
    text.replace(QStringLiteral("&nbsp;"), QStringLiteral(" "));
    text.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    text.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    text.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    text.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
    text.replace(QStringLiteral("&#39;"), QStringLiteral("'"));
    text.replace(QStringLiteral("&apos;"), QStringLiteral("'"));

    QRegularExpression numeric(QStringLiteral("&#(x[0-9A-Fa-f]+|[0-9]+);"));
    QRegularExpressionMatchIterator it = numeric.globalMatch(text);
    QList<QPair<int, int>> ranges;
    QList<QChar> values;
    while (it.hasNext())
    {
        const QRegularExpressionMatch m = it.next();
        const QString code = m.captured(1);
        const int value = code.startsWith(QLatin1Char('x'), Qt::CaseInsensitive)
                              ? code.mid(1).toInt(nullptr, 16)
                              : code.toInt();
        if (value > 0 && value <= 0xFFFF)
        {
            ranges.append(qMakePair(m.capturedStart(), m.capturedEnd()));
            values.append(QChar(static_cast<ushort>(value)));
        }
    }
    for (int i = ranges.size() - 1; i >= 0; --i)
        text.replace(ranges.at(i).first, ranges.at(i).second - ranges.at(i).first,
                     QString(values.at(i)));
    return text;
}

QString stripTags(QString fragment)
{
    fragment.remove(QRegularExpression(QStringLiteral("<[^>]*>"), kRegexFlags));
    return fragment;
}

QString normalize(QString text)
{
    text = decodeEntities(stripTags(std::move(text)));
    text.replace(QChar(QChar::Nbsp), QLatin1Char(' '));
    text.replace(QRegularExpression(QStringLiteral("[ \\t\\r\\f\\v]+")), QStringLiteral(" "));
    text.replace(QRegularExpression(QStringLiteral("\\n\\s*\\n\\s*")), QStringLiteral("\n"));
    return text.trimmed();
}

QString hashOf(const QString &text)
{
    return QString::fromLatin1(
        QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256).toHex());
}

} // namespace

QString HtmlContentParser::name() const
{
    // v2：补 headingLevel / sectionPath（章节层级与来源追溯）。
    return QStringLiteral("HtmlContentParser-v2");
}

domain::AppError HtmlContentParser::parse(const QString &html, domain::CleanDocument *out) const
{
    if (html.trimmed().isEmpty())
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("empty html input"));
    }
    if (!out)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("null parse output"));
    }

    *out = domain::CleanDocument();

    // 标题/语言先从未删 head 的原文取，随后再整体 blank head，避免空页面靠 title 冒充正文。
    const QRegularExpression titleRe(QStringLiteral("<title[^>]*>(.*?)</title\\s*>"), kRegexFlags);
    const QRegularExpressionMatch titleMatch = titleRe.match(html);
    if (titleMatch.hasMatch())
        out->title = normalize(titleMatch.captured(1));

    const QRegularExpression langRe(
        QStringLiteral("<html[^>]*\\blang\\s*=\\s*[\"']?([A-Za-z0-9_-]+)"), kRegexFlags);
    const QRegularExpressionMatch langMatch = langRe.match(html);

    QString source = html;
    blankNoise(&source);
    if (langMatch.hasMatch())
        out->language = langMatch.captured(1);

    const QRegularExpression blockRe(
        QStringLiteral("<(h[1-6]|p|li|pre|blockquote)(?:\\s[^>]*)?>(.*?)</\\1\\s*>"),
        kRegexFlags);
    QRegularExpressionMatchIterator it = blockRe.globalMatch(source);

    QSet<QString> seen;
    QList<QPair<int, QString>> headingStack; // C02：标题栈，生成 " > " 连接的章节路径
    while (it.hasNext())
    {
        const QRegularExpressionMatch match = it.next();
        const QString tag = match.captured(1).toLower();
        // pre 中的换行和缩进影响预处理指令与 Python 语义。
        const QString text = tag == QStringLiteral("pre")
                                 ? decodeEntities(stripTags(match.captured(2))).trimmed()
                                 : normalize(match.captured(2));
        if (text.isEmpty() || seen.contains(text))
            continue;
        seen.insert(text);

        const bool isHeading = tag.startsWith(QLatin1Char('h'));
        int level = 0;
        if (isHeading)
        {
            level = tag.size() >= 2 ? tag.at(1).digitValue() : 0;
            while (!headingStack.isEmpty() && headingStack.last().first >= level)
                headingStack.removeLast();
            headingStack.append(qMakePair(level, text));
        }
        QStringList pathParts;
        for (const auto &entry : headingStack)
            pathParts.append(entry.second);

        domain::DocumentSegment segment;
        segment.index = out->segments.size();
        // heading 语义保持不变：只有标题段自带标题文本（既有测试与来源展示依赖这一点）；
        // 章节上下文一律走 headingLevel / sectionPath。
        segment.heading = isHeading ? text : QString();
        segment.headingLevel = isHeading ? level
                                         : (headingStack.isEmpty() ? 0 : headingStack.last().first);
        segment.sectionPath = pathParts.join(QStringLiteral(" > "));
        segment.text = text;
        segment.startOffset = match.capturedStart(2);
        segment.endOffset = match.capturedEnd(2);
        out->segments.append(std::move(segment));
    }

    if (out->segments.isEmpty())
    {
        // 无结构页面：退回整页纯文本，但仍不允许空内容成为成功结果。
        const QString text = normalize(source);
        if (text.isEmpty())
        {
            return domain::AppError(domain::ErrorCode::ParseError,
                                    QStringLiteral("no readable content in html"));
        }
        domain::DocumentSegment segment;
        segment.index = 0;
        segment.text = text;
        segment.startOffset = 0;
        segment.endOffset = source.size();
        out->segments.append(std::move(segment));
    }

    QStringList parts;
    parts.reserve(out->segments.size());
    for (const domain::DocumentSegment &segment : out->segments)
        parts.append(segment.text);
    out->fullText = parts.join(QStringLiteral("\n\n")).trimmed();
    if (out->fullText.isEmpty())
    {
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("cleaned content is empty"));
    }
    out->contentHash = hashOf(out->fullText);
    return domain::AppError::ok();
}

} // namespace infra
} // namespace kf
