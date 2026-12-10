#pragma once

#include "Domain/Parsing.h"

namespace kf
{
namespace infra
{

/**
 * @brief A06 轻量 HTML 正文解析器。
 *
 * 不引入第三方 HTML 库；用可复现的规则剥离脚本/样式/导航，按标题/段落/
 * 列表/引用/代码块抽取片段，并保留原始 HTML 中的字符偏移作为证据定位。
 * 解析结果一律是候选内容，是否成为知识点由 A07/A08 与用户确认决定。
 */
class HtmlContentParser : public domain::IDocumentParser
{
public:
    QString name() const override;
    domain::AppError parse(const QString &html, domain::CleanDocument *out) const override;
};

} // namespace infra
} // namespace kf
