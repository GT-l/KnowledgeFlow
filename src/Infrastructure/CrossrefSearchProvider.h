#pragma once

#include <QString>

#include "Domain/Acquisition.h"
#include "Infrastructure/ProviderHttp.h"

namespace kf
{
namespace infra
{

/**
 * @brief E11-C 搜索来源：Crossref REST API（免 Key，公开学术元数据 API）。
 *
 * 调用 `/works` 检索文献元数据；可选 `mailto` 进入礼貌池（由上层从环境变量读取传入）。
 * 结果给出标题/DOI 链接/作者/发表日期/摘要，不抓取出版商页面。
 */
class CrossrefSearchProvider : public domain::ISearchProvider
{
public:
    explicit CrossrefSearchProvider(
        domain::AcquisitionOptions options = {},
        QString endpoint = QStringLiteral("https://api.crossref.org/works"),
        QString mailto = QString());

    QString name() const override;
    domain::ProviderInfo providerInfo() const override;
    domain::ProviderCapabilities capabilities() const override;
    domain::AppError healthCheck(domain::CancellationToken token, QString *detail) const override;
    domain::AppError search(const domain::SearchRequest &request, domain::CancellationToken token,
                            QList<domain::SearchResultItem> *out) const override;

private:
    domain::AcquisitionOptions m_options;
    QString m_endpoint;
    QString m_mailto;
    mutable ProviderHttpClient m_http;
};

} // namespace infra
} // namespace kf
