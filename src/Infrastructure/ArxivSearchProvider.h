#pragma once

#include <QString>

#include "Domain/Acquisition.h"
#include "Infrastructure/ProviderHttp.h"

namespace kf
{
namespace infra
{

/**
 * @brief E11-C 搜索来源：arXiv Atom API（免 Key，公开学术预印本 API）。
 *
 * 调用 `export.arxiv.org/api/query`（Atom XML），用 QXmlStreamReader 解析条目；
 * 仅限流/有限重试，不抓取站内搜索结果页；HTTP 内容类型必须是 XML/Atom。
 */
class ArxivSearchProvider : public domain::ISearchProvider
{
public:
    explicit ArxivSearchProvider(
        domain::AcquisitionOptions options = {},
        QString endpoint = QStringLiteral("https://export.arxiv.org/api/query"));

    QString name() const override;
    domain::ProviderInfo providerInfo() const override;
    domain::ProviderCapabilities capabilities() const override;
    domain::AppError healthCheck(domain::CancellationToken token, QString *detail) const override;
    domain::AppError search(const domain::SearchRequest &request, domain::CancellationToken token,
                            QList<domain::SearchResultItem> *out) const override;

private:
    domain::AcquisitionOptions m_options;
    QString m_endpoint;
    mutable ProviderHttpClient m_http;
};

} // namespace infra
} // namespace kf
