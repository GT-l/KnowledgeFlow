#pragma once

#include <QList>
#include <QString>

#include "Domain/Parsing.h"

namespace kf
{
namespace infra
{

/**
 * @brief C03：结构化标记文档（DOCX/EPUB）抽取出的章节锚点。
 *
 * 语义与 C02 的 PdfOutlineAnchor 一致：标题文字在「拼接后正文」中的字符偏移，
 * 以及层级（1..6）。抽取器只在能定位到正文时才登记锚点，定位不到就丢弃，
 * 不按字号/样式猜章节。
 */
struct MarkupAnchor
{
    int offset = 0;
    int level = 1;
    QString title;
};

/**
 * @brief C03：DOCX/EPUB 抽取器的产出。
 *
 * text 是按阅读顺序拼接的正文；anchors 的 offset 指向 text 的字符位置；
 * skippedImages 记录跳过不抽取的图片数量（图片里的文字不做 OCR，如实标注）。
 */
struct MarkupExtractResult
{
    QString text;
    QList<MarkupAnchor> anchors;
    int skippedImages = 0;
    int skippedTables = 0;
};

/**
 * @brief C03 结构化标记文档解析器（实现 A06 的 IDocumentParser）。
 *
 * DOCX / EPUB 的正文由各自抽取器从 ZIP 里取出、按阅读顺序拼接成纯文本，
 * 同时给出标题锚点；本解析器按锚点切段并生成 headingLevel / sectionPath，
 * 页码概念不存在（pageNo 保持 0，不写 0 冒充「第 0 页」——0 表示无页码）。
 *
 * 实现复用 PdfDocumentParser 的口径：锚点按偏移排序、标题栈生成路径、
 * 偏移回指 resources.content。这里保留一个独立实现，避免把「无页码」的
 * 通用逻辑塞回 PDF 专用类。
 */
class MarkupDocumentParser : public domain::IDocumentParser
{
public:
    explicit MarkupDocumentParser(QList<MarkupAnchor> anchors);

    QString name() const override;
    domain::AppError parse(const QString &text, domain::CleanDocument *out) const override;

private:
    QList<MarkupAnchor> m_anchors;
};

} // namespace infra
} // namespace kf
