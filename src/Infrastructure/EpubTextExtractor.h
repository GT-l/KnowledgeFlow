#pragma once

#include "Domain/AppError.h"
#include "Infrastructure/MarkupDocumentParser.h"
#include "Infrastructure/ZipArchive.h"

namespace kf
{
namespace infra
{

/**
 * @brief C03 零依赖 EPUB 正文抽取器。
 *
 * EPUB 是 ZIP 容器 + XML 清单。解析链：META-INF/container.xml 找到 OPF 路径
 * → OPF 的 manifest(id→href) 与 spine(itemref 顺序) 决定阅读顺序
 * → 按序读每个 XHTML/HTML 的正文。全程 Qt Core 的 QXmlStreamReader，零第三方依赖。
 *
 * 口径：
 *  - 阅读顺序严格按 spine，不按 ZIP 条目顺序（ZIP 顺序不等于阅读顺序）；
 *  - 每个 spine 文档作为一个「章」：文档的 <title> 或首个 h1..h3 作为该章标题锚点
 *    （层级 1），文档内其它 h1..h6 按层级登记；标题必须能在正文定位到才登记；
 *  - 图片（<img> / <svg>）不做 OCR，计数如实标注；
 *  - 加密 / 损坏 / 无 OPF / 无 spine 文档 / 无文本一律明确失败。
 */
class EpubTextExtractor
{
public:
    static domain::AppError extract(const QByteArray &zipBytes,
                                    MarkupExtractResult *out,
                                    ZipArchive::Failure *outFailure = nullptr);
};

} // namespace infra
} // namespace kf
