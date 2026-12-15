#include "Infrastructure/PdfDocumentParser.h"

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

PdfDocumentParser::PdfDocumentParser(QList<PdfPageSpan> spans, QList<PdfOutlineAnchor> anchors)
    : m_spans(std::move(spans)), m_anchors(std::move(anchors))
{
    std::sort(m_spans.begin(), m_spans.end(),
              [](const PdfPageSpan &a, const PdfPageSpan &b) { return a.startOffset < b.startOffset; });
    std::sort(m_anchors.begin(), m_anchors.end(),
              [](const PdfOutlineAnchor &a, const PdfOutlineAnchor &b) {
                  return a.offset < b.offset;
              });
}

QString PdfDocumentParser::name() const
{
    return QStringLiteral("pdf-text-v1");
}

domain::AppError PdfDocumentParser::parse(const QString &text, domain::CleanDocument *out) const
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

    // 书签路径栈：按层级维护，生成 " > " 连接的 sectionPath。
    QList<QPair<int, QString>> stack;
    QList<QString> anchorPaths;
    anchorPaths.reserve(m_anchors.size());
    for (const PdfOutlineAnchor &anchor : m_anchors)
    {
        while (!stack.isEmpty() && stack.last().first >= anchor.level)
            stack.removeLast();
        stack.append(qMakePair(anchor.level, anchor.title));
        QStringList parts;
        for (const auto &entry : stack)
            parts.append(entry.second);
        anchorPaths.append(parts.join(QStringLiteral(" > ")));
    }

    const auto pageAt = [this](int offset) {
        for (const PdfPageSpan &span : m_spans)
        {
            if (offset >= span.startOffset && offset < span.endOffset)
                return span.pageNo;
        }
        if (!m_spans.isEmpty() && offset >= m_spans.last().endOffset)
            return m_spans.last().pageNo;
        return 0;
    };

    // C09：段落偏移单调递增 → 单指针推进替代每段线性回扫，
    // 复杂度 O(段数 × 锚点数) → O(段数 + 锚点数)（与 MarkupDocumentParser 同口径）。
    int anchorCursor = 0;
    const auto anchorAt = [this, &anchorCursor](int offset) -> int {
        while (anchorCursor < m_anchors.size() && m_anchors.at(anchorCursor).offset <= offset)
            ++anchorCursor;
        return anchorCursor > 0 ? anchorCursor - 1 : -1;
    };

    QStringList buffer;
    int segmentStart = -1;
    int index = 0;
    int offset = 0;
    int currentPage = 0;

    const auto flush = [&](int endOffset) {
        if (buffer.isEmpty())
            return;
        domain::DocumentSegment segment;
        segment.index = index++;
        segment.text = buffer.join(QStringLiteral("\n")).trimmed();
        segment.startOffset = segmentStart;
        segment.endOffset = endOffset;
        segment.pageNo = pageAt(segmentStart);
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

        const int linePage = pageAt(lineStart);
        if (currentPage != 0 && linePage != currentPage)
            flush(lineStart); // 段落不跨页
        currentPage = linePage;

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
    // 标题留空：ParseResourcesUseCase 会回落到资料标题（文件名），不编造文档名。
    return domain::AppError::ok();
}

} // namespace infra
} // namespace kf
