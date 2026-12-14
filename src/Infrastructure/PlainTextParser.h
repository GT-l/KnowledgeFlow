#pragma once

#include <QString>

#include "Domain/AppError.h"
#include "Domain/Parsing.h"

namespace kf
{
namespace infra
{

/**
 * @brief C01 纯文本 / Markdown 解析器（实现 A06 的 IDocumentParser）。
 *
 * 规则：
 *  - 按空行切段，偏移回指**原文**（A07 的证据定位依赖偏移可切回原文）；
 *  - Markdown 的 `#` 标题行作为该段的 heading；普通文本 heading 为空；
 *  - 空正文一律 ParseError，绝不把空内容伪装成「解析成功」；
 *  - 不做编码猜测：调用方（ImportService）先完成解码。
 */
class PlainTextParser : public domain::IDocumentParser
{
public:
    QString name() const override;
    domain::AppError parse(const QString &text, domain::CleanDocument *out) const override;
};

} // namespace infra
} // namespace kf
