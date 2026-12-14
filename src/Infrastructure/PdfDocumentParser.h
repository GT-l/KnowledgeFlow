#pragma once

#include <QList>
#include <QString>

#include "Domain/Parsing.h"

namespace kf
{
namespace infra
{

/// C02：一页在「拼接后正文」中的字符区间（半开区间 [startOffset, endOffset)）。
struct PdfPageSpan
{
    int pageNo = 0;
    int startOffset = 0;
    int endOffset = 0;
};

/// C02：书签锚点——标题文字在拼接正文中的位置（找不到就丢弃，不猜）。
struct PdfOutlineAnchor
{
    int offset = 0;
    int level = 1;
    QString title;
};

/**
 * @brief C02 PDF 正文解析器（实现 A06 的 IDocumentParser）。
 *
 * 与 PlainTextParser 的差别只有两点：
 *  - 段落**不跨页**：页边界强制切段，每段带 `pageNo`（证据可定位到页）；
 *  - 章节只来自 `/Outlines` 书签：能定位到正文的书签才成为 heading/sectionPath，
 *    定位不到就不用——宁可少给结构，也不按字号或位置猜章节。
 *
 * 偏移语义与其它解析器一致：指向 `resources.content`（这里是抽取并拼接后的正文）。
 */
class PdfDocumentParser : public domain::IDocumentParser
{
public:
    PdfDocumentParser(QList<PdfPageSpan> spans, QList<PdfOutlineAnchor> anchors);

    QString name() const override;
    domain::AppError parse(const QString &text, domain::CleanDocument *out) const override;

private:
    QList<PdfPageSpan> m_spans;
    QList<PdfOutlineAnchor> m_anchors;
};

} // namespace infra
} // namespace kf
