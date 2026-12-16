#pragma once

#include <QString>

#include "Domain/Acquisition.h"
#include "Infrastructure/ProviderHttp.h"

namespace kf
{
namespace infra
{

/**
 * @brief E11-C 搜索来源：Stack Exchange API v2.3（免 Key，公开 API）。
 *
 * 只调用公开搜索接口 `search/advanced`（默认站点 stackoverflow），不抓取网页、不绕过
 * 配额；返回标题/链接/摘要/作者/发布时间；429 与 5xx 按配置有限重试。
 */
class StackExchangeSearchProvider : public domain::ISearchProvider
{
public:
    explicit StackExchangeSearchProvider(
        domain::AcquisitionOptions options = {},
        QString endpoint = QStringLiteral("https://api.stackexchange.com/2.3"),
        QString site = QStringLiteral("stackoverflow"));

    QString name() const override;
    domain::ProviderInfo providerInfo() const override;
    domain::ProviderCapabilities capabilities() const override;
    domain::AppError healthCheck(domain::CancellationToken token, QString *detail) const override;
    domain::AppError search(const domain::SearchRequest &request, domain::CancellationToken token,
                            QList<domain::SearchResultItem> *out) const override;

private:
    QUrl endpointUrl(const QString &suffix) const;

    domain::AcquisitionOptions m_options;
    QString m_endpoint;
    QString m_site;
    mutable ProviderHttpClient m_http;
};

} // namespace infra
} // namespace kf
