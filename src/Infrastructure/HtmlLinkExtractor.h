#pragma once

#include <QList>
#include <QString>
#include <QUrl>

namespace kf
{
namespace infra
{

/// E11-D 从 HTML 抽取出的链接。
struct HtmlLink
{
    QString url;         ///< 解析后的绝对 http/https URL（已去 fragment）
    QString rawHref;     ///< 原始 href 文本（已解码基础 HTML 实体，便于追溯）
    QString text;        ///< 链接可见文本（去标签、解码实体、折叠空白）
    bool internal = false; ///< 是否与 baseUrl 同源（scheme/host/有效端口一致）
};

/**
 * @brief E11-D HTML 链接抽取器（纯函数，无网络/无数据库）。
 *
 * 规则：
 *  - 仅抽取 `<a href="...">...</a>` 中的 http/https 链接（大小写不敏感）；
 *  - 相对地址基于 baseUrl 解析；协议相对地址（//host/path）按 baseUrl 的 scheme 解析；
 *  - 去掉 fragment（#...）；跳过 `#锚点`、`mailto:`、`javascript:`、`tel:`、`data:`、`ftp:`；
 *  - 按最终 URL 去重（保留首次出现）；结果顺序与文档一致；
 *  - 先移除注释、`<script>`、`<style>` 块，避免把脚本/样式中的字符串当成链接；
 *  - maxLinks <= 0 视为默认 200，超过上限即停止。
 *
 * 已知限制：正则解析而非完整 HTML5 解析器（不处理畸形嵌套、`<base>` 标签、
 * 属性中的 `>` 转义等极端情况）；仅用于发现阶段的内链候选，不作为安全边界。
 */
class HtmlLinkExtractor
{
public:
    static QList<HtmlLink> extract(const QString &html, const QUrl &baseUrl, int maxLinks = 200);

    /// 清洗链接内文本：去标签、解码常见实体、折叠空白。
    static QString cleanLinkText(const QString &fragment);

private:
    HtmlLinkExtractor() = delete;
};

} // namespace infra
} // namespace kf
