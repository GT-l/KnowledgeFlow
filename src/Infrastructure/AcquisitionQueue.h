#pragma once

#include <QList>

#include <functional>

#include "Domain/Acquisition.h"
#include "Domain/AppError.h"

namespace kf
{
namespace infra
{

using domain::AppError;
using domain::AcquisitionProgress;
using domain::CancellationToken;
using domain::SearchResultItem;

/**
 * @brief A05 采集队列：限流、有上限重试、取消与进度事件。
 *
 * 队列只负责调度；实际网络与落库由 Task 完成。Task 在终止失败前必须自行
 * 保存真实失败原因，队列不会把失败包装成成功。
 */
class AcquisitionQueue
{
public:
    using Task = std::function<AppError(const SearchResultItem &, CancellationToken,
                                        bool *retryable, QString *detail)>;
    using Progress = std::function<void(const AcquisitionProgress &)>;
    using Failure = std::function<void(const SearchResultItem &, const AppError &)>;

    explicit AcquisitionQueue(domain::RetryOptions options = {});

    AppError run(const QString &taskId,
                 qint64 subjectId,
                 const QList<SearchResultItem> &items,
                 CancellationToken token,
                 const Task &task,
                 const Progress &onProgress,
                 const Failure &onTerminalFailure,
                 int *succeeded,
                 int *failed);

private:
    domain::RetryOptions m_options;
};

} // namespace infra
} // namespace kf
