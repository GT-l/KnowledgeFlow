#include "Infrastructure/PlainTextParser.h"

#include <QCryptographicHash>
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

/// 标题层级（`#` 的个数）；不是标题行返回 0。
int headingLevelOf(const QString &line)
{
    if (!line.startsWith(QLatin1Char('#')))
        return 0;
    int level = 0;
    while (level < line.size() && line.at(level) == QLatin1Char('#'))
        ++level;
    return stripHeadingMarks(line).isEmpty() ? 0 : level;
}

QString hashOf(const QString &text)
{
    return QString::fromLatin1(
        QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256).toHex());
}

} // namespace

QString PlainTextParser::name() const
{
    // v2：补章节层级/sectionPath 与内容哈希（v1 只给最近标题文本，且不写 contentHash）。
    return QStringLiteral("plain-text-v2");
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
    int currentLevel = 0;
    QString currentPath;
    QList<QPair<int, QString>> stack; // 标题栈：生成 " > " 连接的章节路径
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
        segment.headingLevel = currentLevel;
        segment.sectionPath = currentPath;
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
        const int level = headingLevelOf(line);
        if (level > 0)
        {
            flush(lineStart);
            const QString heading = stripHeadingMarks(line);
            while (!stack.isEmpty() && stack.last().first >= level)
                stack.removeLast();
            stack.append(qMakePair(level, heading));
            QStringList parts;
            for (const auto &entry : stack)
                parts.append(entry.second);
            currentHeading = heading;
            currentLevel = level;
            currentPath = parts.join(QStringLiteral(" > "));
            if (title.isEmpty())
                title = heading;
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
    // C02 修正 C01 遗留：文本解析器也必须给出内容哈希，否则清洗后 content_hash 被清空，
    // 内容去重对导入资料失效（HTML 解析器一直是这么做的）。
    out->contentHash = hashOf(normalized);
    return domain::AppError::ok();
}

} // namespace infra
} // namespace kf
