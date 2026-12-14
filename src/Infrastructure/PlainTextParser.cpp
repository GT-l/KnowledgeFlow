#include "Infrastructure/PlainTextParser.h"

#include <QStringList>

namespace kf
{
namespace infra
{

namespace
{

/// 去掉 Markdown 标题前缀（`#`、`##`…），保留标题文字。
QString stripHeadingMarks(const QString &line)
{
    int level = 0;
    while (level < line.size() && line.at(level) == QLatin1Char('#'))
        ++level;
    return line.mid(level).trimmed();
}

bool isHeadingLine(const QString &line)
{
    return line.startsWith(QLatin1Char('#')) && !stripHeadingMarks(line).isEmpty();
}

} // namespace

QString PlainTextParser::name() const
{
    return QStringLiteral("plain-text-v1");
}

domain::AppError PlainTextParser::parse(const QString &text, domain::CleanDocument *out) const
{
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("parse: out is null"));
    *out = domain::CleanDocument();
    if (text.trimmed().isEmpty())
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("正文为空，不能作为已清洗内容保存"));

    // 统一换行，避免 \r\n 让偏移与段首对不上。
    const QString normalized = QString(text).replace(QStringLiteral("\r\n"),
                                                     QStringLiteral("\n"));
    const QStringList lines = normalized.split(QLatin1Char('\n'));

    QString title;
    QString currentHeading;
    QStringList buffer;
    int segmentStart = -1;
    int index = 0;
    int offset = 0;

    const auto flush = [&](int endOffset) {
        if (buffer.isEmpty())
            return;
        domain::DocumentSegment segment;
        segment.index = index++;
        segment.heading = currentHeading;
        segment.text = buffer.join(QStringLiteral("\n")).trimmed();
        segment.startOffset = segmentStart;
        segment.endOffset = endOffset;
        if (!segment.text.isEmpty())
            out->segments.append(segment);
        buffer.clear();
        segmentStart = -1;
    };

    for (const QString &line : lines)
    {
        const int lineStart = offset;
        offset += line.size() + 1; // +1 = '\n'

        if (line.trimmed().isEmpty())
        {
            flush(lineStart);
            continue;
        }
        if (isHeadingLine(line))
        {
            flush(lineStart);
            currentHeading = stripHeadingMarks(line);
            if (title.isEmpty())
                title = currentHeading;
            continue;
        }
        if (segmentStart < 0)
            segmentStart = lineStart;
        buffer.append(line);
    }
    flush(normalized.size());

    if (out->segments.isEmpty())
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("没有可用的段落：内容只有标题或空白"));

    out->title = title.isEmpty() ? QStringLiteral("未命名文本") : title;
    out->fullText = normalized;
    return domain::AppError::ok();
}

} // namespace infra
} // namespace kf
