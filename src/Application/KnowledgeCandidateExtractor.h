#pragma once

#include <QList>
#include <QString>

#include "Domain/AppError.h"
#include "Domain/Discovery.h"

namespace kf
{
namespace application
{

/// 候选知识点提取参数（确定性、可复现、全部显式记录）。
struct CandidateExtractionOptions
{
    int maxCandidates = 30;
    int minKeywordLength = 2;
    int maxKeywordLength = 40;
    bool includeHeadings = true;  ///< <h1>..<h6> / Markdown 标题 / 纯文本短行标题
    bool includeLinks = true;     ///< 同源内链文本（HtmlLinkExtractor）
    bool includeTerms = true;     ///< <strong>/<b> 强调术语
    int maxEvidenceLength = 120;
    QStringList excludedTitles;   ///< 额外排除的模板标题（小写比较）
};

/**
 * @brief E11-E 候选关键词提取器（纯函数，不访问网络/数据库）。
 *
 * 输入页面 HTML（或纯文本）与 baseUrl、父关键词，输出 `DiscoveredCandidate`：
 *  - 标题：`<h1>`–`<h6>`（Markdown `#`、纯文本短行），过滤模板/导航标题
 *    （概述/历史/参见/参考文献/外部链接/Overview/History/See also/...）；
 *  - 内链：复用 `HtmlLinkExtractor` 抽取同源链接的链接文本；
 *  - 强调术语：`<strong>/<b>` 文本（作为弱候选）。
 * 过滤：长度范围、空/纯数字/纯符号、与父关键词归一后相同、模板标题。
 * 优先级：h1/h2 > h3+ > 内链 > 强调术语；同归一关键词只保留优先级最高者。
 *
 * 已知限制：轻量正则实现，不解析 `<base>`；不做跨页术语共现统计（留 E11-F/基准扩展）；
 * 提取结果只是候选建议，需用户确认。
 */
class KnowledgeCandidateExtractor
{
public:
    static QString algorithmVersion();

    /// 归一化关键词（复用 TermNormalizer，不启用别名表）：小写/全角折叠/去首尾标点空白。
    static QString normalizeKeyword(const QString &keyword);

    /// 模板/导航类标题（小写/去空白后比较）。
    static bool isTemplateSectionTitle(const QString &title);

    static domain::AppError extract(const QString &content, const QString &baseUrl,
                                    const QString &parentKeyword,
                                    const CandidateExtractionOptions &options,
                                    QList<domain::DiscoveredCandidate> *out);

private:
    KnowledgeCandidateExtractor() = delete;
};

} // namespace application
} // namespace kf
