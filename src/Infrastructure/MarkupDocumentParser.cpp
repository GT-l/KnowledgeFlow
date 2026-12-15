#include "Infrastructure/MarkupDocumentParser.h"

#include <QCryptographicHash>
#include <QStringList>

#include <algorithm>

namespace kf
{
namespace infra
{

namespace
{

QString hashOf(const QString &text)
{
    return QString::fromLatin1(
        QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256).toHex());
}

} // namespace

MarkupDocumentParser::MarkupDocumentParser(QList<MarkupAnchor> anchors)
    : m_anchors(std::move(anchors))
{
    std::sort(m_anchors.begin(), m_anchors.end(),
              [](const MarkupAnchor &a, const MarkupAnchor &b) {
                  return a.offset < b.offset;
              });
}

QString MarkupDocumentParser::name() const
{
    return QStringLiteral("markup-structured-v1");
}

domain::AppError MarkupDocumentParser::parse(const QString &text, domain::CleanDocument *out) const
{
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("parse: out is null"));
    *out = domain::CleanDocument();
    if (text.trimmed().isEmpty())
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("正文为空，不能作为已清洗内容保存"));

    const QString normalized = QString(text).replace(QStringLiteral("\r\n"),
                                                     QStringLiteral("\n"));
    const QStringList lines = normalized.split(QLatin1Char('\n'));

    QList<QPair<int, QString>> stack; // 标题栈：生成 " > " 连接的 sectionPath
    QList<QString> anchorPaths;
    anchorPaths.reserve(m_anchors.size());
    for (const MarkupAnchor &anchor : m_anchors)
    {
        while (!stack.isEmpty() && stack.last().first >= anchor.level)
            stack.removeLast();
        stack.append(qMakePair(anchor.level, anchor.title));
        QStringList parts;
        for (const auto &entry : stack)
            parts.append(entry.second);
        anchorPaths.append(parts.join(QStringLiteral(" > ")));
    }

    const auto anchorAt = [this](int offset) -> int {
        int found = -1;
        for (int i = 0; i < m_anchors.size(); ++i)
        {
            if (m_anchors.at(i).offset <= offset)
                found = i;
            else
                break;
        }
        return found;
    };

    QStringList buffer;
    int segmentStart = -1;
    int index = 0;
    int offset = 0;

    const auto flush = [&](int endOffset) {
        if (buffer.isEmpty())
            return;
        domain::DocumentSegment segment;
        segment.index = index++;
        segment.text = buffer.join(QStringLiteral("\n")).trimmed();
        segment.startOffset = segmentStart;
        segment.endOffset = endOffset;
        const int anchorIndex = anchorAt(segmentStart);
        if (anchorIndex >= 0)
        {
            segment.heading = m_anchors.at(anchorIndex).title;
            segment.headingLevel = m_anchors.at(anchorIndex).level;
            segment.sectionPath = anchorPaths.at(anchorIndex);
        }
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
        if (segmentStart < 0)
            segmentStart = lineStart;
        buffer.append(line);
    }
    flush(normalized.size());

    if (out->segments.isEmpty())
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("没有可用的段落：内容只有空白"));

    out->fullText = normalized;
    out->contentHash = hashOf(normalized);
    // 标题留空：ParseResourcesUseCase 回落到资料标题（文件名），不编造文档名。
    return domain::AppError::ok();
}

} // namespace infra
} // namespace kf
