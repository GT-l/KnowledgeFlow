#pragma once

#include <QString>

#include "Domain/Acquisition.h"
#include "Infrastructure/ProviderHttp.h"

namespace kf
{
namespace infra
{

/**
 * @brief E11-C 搜索来源：GitHub 仓库搜索（免 Key 公开 API；可选 Token 仅由上层从环境变量传入）。
 *
 * 只调用 `/search/repositories` 与轻量 `/rate_limit` 健康检查；不调用需要认证的代码搜索；
 * 配额/限流错误如实返回，不绕过；Token 只放请求头，不写入错误消息。
 */
class GitHubSearchProvider : public domain::ISearchProvider
{
public:
    explicit GitHubSearchProvider(
        domain::AcquisitionOptions options = {},
        QString baseEndpoint = QStringLiteral("https://api.github.com"),
        QString token = QString());

    QString name() const override;
    domain::ProviderInfo providerInfo() const override;
    domain::ProviderCapabilities capabilities() const override;
    domain::AppError healthCheck(domain::CancellationToken token, QString *detail) const override;
    domain::AppError search(const domain::SearchRequest &request, domain::CancellationToken token,
                            QList<domain::SearchResultItem> *out) const override;

private:
    QUrl endpointUrl(const QString &suffix) const;
    QHash<QString, QString> requestHeaders() const;

    domain::AcquisitionOptions m_options;
    QString m_baseEndpoint;
    QString m_token;
    mutable ProviderHttpClient m_http;
};

} // namespace infra
} // namespace kf
