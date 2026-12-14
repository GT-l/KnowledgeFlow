#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

#include "Domain/AppError.h"

namespace kf
{
namespace infra
{

/// C02：一页抽取出的正文。pageNo 从 1 起，与 PDF 页序一致。
struct PdfPageText
{
    int pageNo = 0;
    QString text;
};

/// C02：书签（/Outlines）条目。level 从 1 起；pageNo 为 0 表示无法解析到页（不编造）。
struct PdfOutlineEntry
{
    QString title;
    int level = 1;
    int pageNo = 0;
};

/// 失败分类：导入服务据此落库不同的失败原因，界面才能说清「为什么没导进来」。
enum class PdfFailure
{
    None = 0,
    Malformed,          ///< 不是 PDF / 结构损坏 / 找不到页
    Encrypted,          ///< 加密（本项目不做解密，明确拒绝）
    NoTextLayer,        ///< 没有文本层（扫描件、纯图片）
    UnsupportedFeature  ///< 用到了本实现不支持的特性（过滤器、字体编码等）
};

struct PdfExtractResult
{
    QList<PdfPageText> pages;
    QList<PdfOutlineEntry> outline;
    int unmappedGlyphs = 0;      ///< 无法映射的字符数（以 U+FFFD 占位，不静默丢弃）
    PdfFailure failure = PdfFailure::None;
    QString message;             ///< 失败原因（人话），成功时为空
};

/**
 * @brief C02 零依赖 PDF 正文抽取器。
 *
 * 支持范围（刻意收窄，宁可明确失败也不产出垃圾）：
 *  - 未加密、带文本层的 PDF；
 *  - 内容流过滤器：`/FlateDecode`（zlib）与无过滤器；
 *  - 字体映射：`/ToUnicode` CMap（bfchar / bfrange）、`/WinAnsiEncoding`、`/MacRomanEncoding`，
 *    纯 ASCII 的 `/StandardEncoding`；
 *  - 文本算子：`Tj` / `TJ` / `'` / `"`，换行取自 `Td` / `TD` / `Tm` / `T*` / `ET`；
 *  - 章节：只取 `/Outlines` 书签（能解析到页才给），无书签就不编造章节。
 *
 * 明确失败（不猜、不返回空内容冒充成功）：
 *  - 加密（trailer 含 `/Encrypt`）；
 *  - 抽不出任何文本（扫描件/纯图片）；
 *  - 用到不支持的过滤器（`/LZWDecode`、`/ASCII85Decode`、`/DCTDecode`…）或
 *    `/DecodeParms` 预测器；
 *  - 复合字体（`/Type0`）没有 `/ToUnicode`；
 *  - 简单字体既无 `/ToUnicode`，`/Encoding` 又含 `/Differences` 或未知编码名。
 *
 * 偏移语义：抽取只产出「页文本」，段落偏移由 PdfDocumentParser 在拼接后的正文上计算。
 */
class PdfTextExtractor
{
public:
    /// 抽取正文与书签。返回 ParseError 时，`out->failure`/`out->message` 给出分类与原因。
    static domain::AppError extract(const QByteArray &bytes, PdfExtractResult *out);
};

} // namespace infra
} // namespace kf
