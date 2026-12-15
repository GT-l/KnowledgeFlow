#pragma once

#include <QList>
#include <QStringList>

#include <functional>

#include "Domain/Acquisition.h"
#include "Domain/AppError.h"
#include "Infrastructure/AcquisitionQueue.h"
#include "Infrastructure/ResourceRepository.h"

namespace kf
{
namespace application
{

/**
 * @brief A05 采集用例：搜索 → 抓取 → 去重 → 落库 → 进度/失败原因。
 *
 * 同步执行、可取消；调用方必须放到工作线程（后续 UI 批次接入 AcquisitionJob）。
 * 本类只保存原始资料与来源元数据，不做正文解析/知识点提取（A06/A07 范围）。
 */
class CollectResourcesUseCase
{
public:
    struct Result
    {
        QString taskId;
        int saved = 0;
        int skipped = 0;
        int failed = 0;
        QList<qint64> resourceIds;
        QStringList errors;
    };

    using Progress = std::function<void(const domain::AcquisitionProgress &)>;

    CollectResourcesUseCase(const domain::ISearchProvider &provider,
                            infra::ResourceRepository &repository,
                            domain::AcquisitionOptions options);

    domain::AppError collect(const domain::SearchRequest &request,
                             domain::CancellationToken token,
                             const Progress &onProgress,
                             Result *out);

    /**
     * @brief E04：只抓取调用方已选定的搜索结果，不再重新搜索。
     *
     * 与 collect 共用同一套 URL/内容哈希去重、限流、重试、失败落库逻辑；
     * 供联网采集界面「先预览搜索结果、再抓取勾选条目」使用。
     */
    domain::AppError collectItems(qint64 subjectId,
                                  const QString &language,
                                  const QList<domain::SearchResultItem> &items,
                                  domain::CancellationToken token,
                                  const Progress &onProgress,
                                  Result *out);

private:
    domain::AppError collectHits(qint64 subjectId,
                                 const QString &language,
                                 const QString &taskId,
                                 const QList<domain::SearchResultItem> &hits,
                                 domain::CancellationToken token,
                                 const Progress &onProgress,
                                 Result *out);

    const domain::ISearchProvider &m_provider;
    infra::ResourceRepository &m_repository;
    domain::AcquisitionOptions m_options;
};

} // namespace application
} // namespace kf
