#pragma once

#include "Domain/SearchTypes.h"
#include "HttpFetcher.h"

namespace kf
{
namespace infra
{

/**
 * @brief 维基百科搜索 Provider（docs/decisions/0005 阶段一首选来源）。
 *
 * 端点：https://{lang}.wikipedia.org/w/api.php?action=query&list=search
 * 合规：官方 API、无 Key、UA 政策由 HttpFetcher 统一满足、maxlag=5 礼貌参数。
 * 版权：CC BY-SA —— 来源名固定 "Wikipedia"，展示层必须保留原文链接（PRD §4）。
 *
 * baseUrl 可注入（测试指向本地回环服务器，不依赖外网）。
 */
class WikipediaSearchProvider : public domain::ISearchProvider
{
public:
    explicit WikipediaSearchProvider(HttpFetcher &fetcher,
                                     QString baseUrl = QStringLiteral("https://%1.wikipedia.org"));

    domain::SearchResult search(const domain::SearchRequest &request,
                                const domain::CancelFlag &cancel) override;

    /// 离线可测：解析 MediaWiki list=search JSON 响应（暴露给单元测试）。
    static domain::SearchResult parseResponse(const QByteArray &json, const QString &language,
                                              const QString &baseUrl);

private:
    HttpFetcher &m_fetcher;
    QString m_baseUrl;
};

} // namespace infra
} // namespace kf
