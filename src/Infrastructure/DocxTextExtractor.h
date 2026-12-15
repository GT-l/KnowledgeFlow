#pragma once

#include "Domain/AppError.h"
#include "Infrastructure/MarkupDocumentParser.h"
#include "Infrastructure/ZipArchive.h"

namespace kf
{
namespace infra
{

/**
 * @brief C03 零依赖 DOCX 正文抽取器。
 *
 * 只处理 OOXML WordprocessingML 的 `word/document.xml`，用 Qt Core 自带的
 * QXmlStreamReader（不引入第三方 XML 库）。口径：
 *  - 段落取 `w:p` 内所有 `w:t` 文本，按阅读顺序拼接（表格单元格内的 `w:p` 同样抽取）；
 *  - 标题层级只来自 `w:pStyle`（Heading1–Heading6 / 标题 1–6）或 `w:outlineLvl`，
 *    且必须能在正文定位到标题文字；不按字号/加粗猜章节；
 *  - 图片（`w:drawing` / `w:pict`）不做 OCR，计数并在导入任务里如实标注跳过；
 *  - 加密 / 损坏 / 缺 document.xml / 无文本一律明确失败，不返回空正文冒充成功；
 *  - 不处理页眉页脚、脚注、文本框（内容不在主文档流），已知缺口写进文档。
 */
class DocxTextExtractor
{
public:
    /// 从 ZIP 字节抽取正文。失败原因可通过 archive.failure() 与返回错误了解。
    static domain::AppError extract(const QByteArray &zipBytes,
                                    MarkupExtractResult *out,
                                    ZipArchive::Failure *outFailure = nullptr);
};

} // namespace infra
} // namespace kf
