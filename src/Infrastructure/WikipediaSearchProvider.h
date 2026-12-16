#pragma once

#include <QString>

#include "Domain/Acquisition.h"
#include "Infrastructure/ProviderHttp.h"

namespace kf
{
namespace infra
{

/**
 * @brief 可插拔搜索来源之一：Wikimedia/Wikipedia 公开 API。
 *
 * 选择理由：无需 API Key、条款清晰、可设置合规 User-Agent、结果含标题与摘要。
 * 代码不含任何密钥；endpoint 可由测试注入本地 fixture 服务。
 */
class WikipediaSearchProvider : public domain::ISearchProvider
{
public:
    explicit WikipediaSearchProvider(domain::AcquisitionOptions options = {},
                                     QString endpoint = QStringLiteral(
                                         "https://en.wikipedia.org/w/api.php"),
                                     QString wikiBaseUrl = QStringLiteral(
                                         "https://en.wikipedia.org/wiki"));

    QString name() const override;

    /// E11：来源元数据与能力声明（纯数据，不发起任何网络请求）。
    domain::ProviderInfo providerInfo() const override;
    domain::ProviderCapabilities capabilities() const override;

    /// E11-C：轻量健康检查（请求 API siteinfo，只读、不影响搜索契约）。
    domain::AppError healthCheck(domain::CancellationToken token, QString *detail) const override;
    domain::AppError search(const domain::SearchRequest &request,
                            domain::CancellationToken token,
                            QList<domain::SearchResultItem> *out) const override;

    /// E08：调维基 opensearch 取「更详细的关键词」候选；只建议、不落库。
    domain::AppError suggest(const domain::SearchRequest &request,
                             domain::CancellationToken token,
                             QList<domain::KeywordSuggestion> *out) const override;

    /// E10：调维基 `action=parse&prop=sections|links` 取条目章节大纲与内链条目；
    /// 只读来源结构、不落库；页面不存在/非 JSON 如实报错。
    domain::AppError expand(const domain::SearchRequest &request,
                            domain::CancellationToken token,
                            domain::KnowledgeExpansion *out) const override;

private:
    domain::AcquisitionOptions m_options;
    QString m_endpoint;
    QString m_wikiBaseUrl;
    mutable ProviderHttpClient m_http;
};

} // namespace infra
} // namespace kf
