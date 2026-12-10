#include "AcquisitionQueue.h"

#include <QElapsedTimer>
#include <QThread>

#include <utility>

namespace kf
{
namespace infra
{

namespace
{

/// 可被取消打断的等待；只在后台线程使用。
bool interruptibleWait(int milliseconds, CancellationToken token)
{
    if (milliseconds <= 0)
        return !token.isCancelled();
    QElapsedTimer timer;
    timer.start();
    while (!token.isCancelled() && timer.elapsed() < milliseconds)
    {
        const qint64 remaining = milliseconds - timer.elapsed();
        QThread::msleep(static_cast<unsigned long>(qMin<qint64>(20, remaining)));
    }
    return !token.isCancelled();
}

AcquisitionProgress makeProgress(const QString &taskId, qint64 subjectId,
                                 domain::AcquisitionStage stage,
                                 int current, int total,
                                 const QString &url, const QString &message)
{
    AcquisitionProgress p;
    p.taskId = taskId;
    p.subjectId = subjectId;
    p.stage = stage;
    p.current = current;
    p.total = total;
    p.url = url;
    p.message = message;
    return p;
}

} // namespace

AcquisitionQueue::AcquisitionQueue(domain::RetryOptions options)
    : m_options(std::move(options))
{
}

AppError AcquisitionQueue::run(const QString &taskId,
                               qint64 subjectId,
                               const QList<SearchResultItem> &items,
                               CancellationToken token,
                               const Task &task,
                               const Progress &onProgress,
                               const Failure &onTerminalFailure,
                               int *succeeded,
                               int *failed)
{
    if (succeeded)
        *succeeded = 0;
    if (failed)
        *failed = 0;
    if (!task)
    {
        return AppError(domain::ErrorCode::InvalidArgument,
                        QStringLiteral("acquisition task is empty"));
    }

    if (onProgress)
    {
        onProgress(makeProgress(taskId, subjectId, domain::AcquisitionStage::Running,
                                0, items.size(), QString(),
                                QStringLiteral("collection started")));
    }

    QElapsedTimer sinceLastStart;
    sinceLastStart.start();
    bool first = true;

    for (int i = 0; i < items.size(); ++i)
    {
        if (token.isCancelled())
        {
            if (onProgress)
            {
                onProgress(makeProgress(taskId, subjectId, domain::AcquisitionStage::Cancelled,
                                        i, items.size(), QString(),
                                        QStringLiteral("collection cancelled")));
            }
            return AppError(domain::ErrorCode::UserCancelled,
                            QStringLiteral("collection cancelled"));
        }

        const SearchResultItem &item = items.at(i);
        const int current = i + 1;
        if (!first && m_options.minIntervalMs > 0)
        {
            const qint64 waited = sinceLastStart.elapsed();
            if (waited < m_options.minIntervalMs &&
                !interruptibleWait(static_cast<int>(m_options.minIntervalMs - waited), token))
            {
                if (onProgress)
                {
                    onProgress(makeProgress(taskId, subjectId,
                                            domain::AcquisitionStage::Cancelled,
                                            i, items.size(), item.url.toString(),
                                            QStringLiteral("collection cancelled during rate limit")));
                }
                return AppError(domain::ErrorCode::UserCancelled,
                                QStringLiteral("collection cancelled"));
            }
        }
        sinceLastStart.restart();
        first = false;

        if (onProgress)
        {
            onProgress(makeProgress(taskId, subjectId, domain::AcquisitionStage::Progress,
                                    current, items.size(), item.url.toString(),
                                    QStringLiteral("fetching")));
        }

        AppError lastError;
        bool terminal = false;
        const int maxAttempts = qMax(1, m_options.maxRetries + 1);
        for (int attempt = 0; attempt < maxAttempts; ++attempt)
        {
            if (token.isCancelled())
            {
                if (onProgress)
                {
                    onProgress(makeProgress(taskId, subjectId,
                                            domain::AcquisitionStage::Cancelled,
                                            current, items.size(), item.url.toString(),
                                            QStringLiteral("collection cancelled")));
                }
                return AppError(domain::ErrorCode::UserCancelled,
                                QStringLiteral("collection cancelled"));
            }

            bool retryable = false;
            QString detail;
            lastError = task(item, token, &retryable, &detail);
            if (lastError.isOk())
                break;

            if (lastError.code() == domain::ErrorCode::UserCancelled)
            {
                if (onProgress)
                {
                    onProgress(makeProgress(taskId, subjectId,
                                            domain::AcquisitionStage::Cancelled,
                                            current, items.size(), item.url.toString(), detail));
                }
                return lastError;
            }

            const bool canRetry = retryable && attempt + 1 < maxAttempts;
            if (!canRetry)
            {
                terminal = true;
                break;
            }

            if (!interruptibleWait(m_options.retryDelayMs, token))
            {
                if (onProgress)
                {
                    onProgress(makeProgress(taskId, subjectId,
                                            domain::AcquisitionStage::Cancelled,
                                            current, items.size(), item.url.toString(),
                                            QStringLiteral("collection cancelled during retry")));
                }
                return AppError(domain::ErrorCode::UserCancelled,
                                QStringLiteral("collection cancelled"));
            }
        }

        if (lastError.isOk())
        {
            if (succeeded)
                ++(*succeeded);
            continue;
        }

        if (terminal)
        {
            if (onTerminalFailure)
                onTerminalFailure(item, lastError);
            if (failed)
                ++(*failed);
        }

        if (onProgress)
        {
            onProgress(makeProgress(taskId, subjectId, domain::AcquisitionStage::Failed,
                                    current, items.size(), item.url.toString(),
                                    lastError.message()));
        }
    }

    if (onProgress)
    {
        const int done = succeeded ? *succeeded : 0;
        const int bad = failed ? *failed : 0;
        onProgress(makeProgress(taskId, subjectId, domain::AcquisitionStage::Completed,
                                items.size(), items.size(), QString(),
                                QStringLiteral("collection finished: %1 saved, %2 failed")
                                    .arg(done).arg(bad)));
    }
    return AppError::ok();
}

} // namespace infra
} // namespace kf
