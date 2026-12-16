#pragma once

#include <QString>

#include "Domain/Acquisition.h"
#include "Infrastructure/ProviderHttp.h"

namespace kf
{
namespace infra
{

/**
 * @brief E11-C 可选通用网页搜索来源：Brave Search API。
 *
 * 需要 API Key（仅由上层从环境变量 `KF_BRAVE_API_KEY` 读取后传入；本类不读环境变量、
 * 不把 Key 写入错误/日志）。未配置时 Registry 不注册该来源，并如实提示不可用。
 */
class BraveSearchProvider : public domain::ISearchProvider
{
public:
    explicit BraveSearchProvider(
        domain::AcquisitionOptions options = {},
        QString endpoint = QStringLiteral("https://api.search.brave.com/res/v1/web/search"),
        QString apiKey = QString());

    QString name() const override;
    domain::ProviderInfo providerInfo() const override;
    domain::ProviderCapabilities capabilities() const override;
    bool configured() const;
    domain::AppError healthCheck(domain::CancellationToken token, QString *detail) const override;
    domain::AppError search(const domain::SearchRequest &request, domain::CancellationToken token,
                            QList<domain::SearchResultItem> *out) const override;

private:
    domain::AcquisitionOptions m_options;
    QString m_endpoint;
    QString m_apiKey;
    mutable ProviderHttpClient m_http;
};

} // namespace infra
} // namespace kf
