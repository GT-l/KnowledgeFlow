#pragma once

#include <QList>
#include <QString>

#include "Domain/Acquisition.h"
#include "Infrastructure/ProviderHttp.h"
#include "Infrastructure/RobotsTxtCache.h"

namespace kf
{
namespace infra
{

/**
 * @brief E11-C 搜索来源：数据驱动的官方技术文档目录（OfficialDocs）。
 *
 * 口径（D-E11-2 / D-E11-5）：
 *  - 目录数据来自 `resources/discovery/official_docs.json`（Qt 资源嵌入）或测试/用户指定路径，
 *    不在代码里写死任何站点/关键词分支；
 *  - `search` 只在目录数据里匹配（不抓站内搜索结果页）；
 *  - `expand` 抓取目录中的文档页面并解析章节大纲（TOC），抓取前必须通过 RobotsTxtCache 判定
 *    （robots.txt 禁止或不可达时拒绝抓取）；
 *  - 所有结果保留来源站点、来源类型与可信度，供上层来源追溯。
 */
class OfficialDocsSearchProvider : public domain::ISearchProvider
{
public:
    explicit OfficialDocsSearchProvider(domain::AcquisitionOptions options = {},
                                        QString catalogPath = QString());

    QString name() const override;
    domain::ProviderInfo providerInfo() const override;
    domain::ProviderCapabilities capabilities() const override;
    domain::AppError healthCheck(domain::CancellationToken token, QString *detail) const override;
    domain::AppError search(const domain::SearchRequest &request, domain::CancellationToken token,
                            QList<domain::SearchResultItem> *out) const override;
    domain::AppError expand(const domain::SearchRequest &request, domain::CancellationToken token,
                            domain::KnowledgeExpansion *out) const override;

private:
    struct Entry
    {
        QString title;
        QUrl url;
        QString summary;
        QStringList keywords;
        QString sourceName;
        QString language;
        double credibility = 0.88;
    };

    void loadCatalog();
    static int scoreEntry(const Entry &entry, const QString &queryNorm,
                          const QStringList &tokens);
    static QString normalizeCatalogText(const QString &text);

    domain::AcquisitionOptions m_options;
    QString m_catalogPath;
    QString m_version;
    domain::ProviderInfo m_info;
    domain::ProviderCapabilities m_caps;
    QList<Entry> m_entries;
    int m_sourceCount = 0;
    domain::AppError m_loadError;
    mutable ProviderHttpClient m_http;
    mutable RobotsTxtCache m_robots;
};

} // namespace infra
} // namespace kf
