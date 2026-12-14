#include "AcquisitionJob.h"

#include <QDeadlineTimer>
#include <QThread>

#include <QtConcurrent/QtConcurrentRun>

#include "Infrastructure/Database.h"

namespace kf
{
namespace application
{

namespace
{

/// 进度抽取周期：够快看不出延迟，又不至于让 UI 线程被高频事件淹没。
constexpr int kPollIntervalMs = 80;
/// 析构等待上限：采集用例响应取消令牌，正常远低于此值。
constexpr int kShutdownWaitMs = 3000;
/// 未抽取的进度事件上限：工作线程不得因 UI 卡顿而无限增长内存。
constexpr int kMaxPendingEvents = 256;

} // namespace

AcquisitionJob::AcquisitionJob(std::shared_ptr<CollectResourcesUseCase> useCase,
                               QObject *parent)
    : QObject(parent)
    , m_useCase(std::move(useCase))
    , m_mailbox(std::make_shared<Mailbox>())
{
    connect(&m_watcher, &QFutureWatcher<Outcome>::finished,
            this, &AcquisitionJob::onFinished);
    m_pollTimer.setInterval(kPollIntervalMs);
    m_pollTimer.setTimerType(Qt::CoarseTimer);
    connect(&m_pollTimer, &QTimer::timeout, this, &AcquisitionJob::drainProgress);
}

AcquisitionJob::AcquisitionJob(CollectResourcesUseCase &useCase, QObject *parent)
    : AcquisitionJob(std::shared_ptr<CollectResourcesUseCase>(
                         &useCase, [](CollectResourcesUseCase *) {}),
                     parent)
{
}

AcquisitionJob::~AcquisitionJob()
{
    // FIX-04 F-31：先发取消，再带超时等待后台任务结束。
    // 工作线程只持有 shared_ptr 拷贝与 Mailbox，不再读本对象，即使等待超时也不会悬挂。
    m_token.cancel();
    if (m_mailbox)
        m_mailbox->cancelled.store(true);
    m_pollTimer.stop();
    m_watcher.disconnect(this);
    QDeadlineTimer deadline(kShutdownWaitMs);
    while (!m_future.isFinished() && !deadline.hasExpired())
        QThread::msleep(10);
}

void AcquisitionJob::start(const domain::SearchRequest &request)
{
    if (m_started)
        return;
    m_started = true;
    m_mailbox->cancelled.store(false);

    // 按值捕获 shared_ptr：用例与邮箱的生命周期与工作线程绑定，不再捕获 this。
    const std::shared_ptr<CollectResourcesUseCase> useCase = m_useCase;
    const std::shared_ptr<Mailbox> mailbox = m_mailbox;
    const domain::CancellationToken token = m_token;

    m_future = QtConcurrent::run([useCase, mailbox, token, request]() {
        // FIX-05 F-45：任务结束时回收本线程的数据库连接。线程池线程会长期存活，
        // 不回收会把 -wal/-shm 一直占住（Windows 上表现为库文件删不掉）。
        struct ThreadConnectionGuard
        {
            ~ThreadConnectionGuard() { infra::Database::releaseCurrentThreadConnections(); }
        } threadConnections;

        Outcome outcome;
        if (!useCase)
        {
            outcome.error = domain::AppError(domain::ErrorCode::InvalidArgument,
                                             QStringLiteral("acquisition use case unavailable"));
            return outcome;
        }
        const CollectResourcesUseCase::Progress onProgress =
            [mailbox](const domain::AcquisitionProgress &p) {
                if (!mailbox || mailbox->cancelled.load())
                    return;
                mailbox->lastCurrent.store(p.current);
                mailbox->lastTotal.store(p.total);
                QMutexLocker lock(&mailbox->mutex);
                if (mailbox->pending.size() >= kMaxPendingEvents)
                {
                    mailbox->dropped.fetch_add(1);
                    return; // 丢弃新事件，保留早期进度，避免无界增长
                }
                ProgressEvent ev;
                ev.taskId = p.taskId;
                ev.subjectId = p.subjectId;
                ev.stage = static_cast<int>(p.stage);
                ev.current = p.current;
                ev.total = p.total;
                ev.url = p.url;
                ev.message = p.message;
                mailbox->pending.append(ev);
            };
        outcome.error = useCase->collect(request, token, onProgress, &outcome.result);
        return outcome;
    });
    m_watcher.setFuture(m_future);
    m_pollTimer.start();
}

void AcquisitionJob::cancel()
{
    m_token.cancel();
    if (m_mailbox)
        m_mailbox->cancelled.store(true);
}

void AcquisitionJob::drainProgress()
{
    if (!m_mailbox)
        return;
    QVector<ProgressEvent> batch;
    {
        QMutexLocker lock(&m_mailbox->mutex);
        batch.swap(m_mailbox->pending);
    }
    for (const ProgressEvent &ev : batch)
    {
        emit progress(ev.taskId, ev.subjectId, ev.stage, ev.current, ev.total,
                      ev.url, ev.message);
    }
    if (m_future.isFinished())
        m_pollTimer.stop();
}

void AcquisitionJob::onFinished()
{
    // 结束时把剩余进度全部补齐，保证 progress 序列先于 finished 到达。
    drainProgress();
    m_pollTimer.stop();
    if (!m_watcher.isFinished())
        return;
    const Outcome outcome = m_watcher.result();
    emit finished(static_cast<int>(outcome.error.code()), outcome.error.message(),
                  outcome.result.taskId, outcome.result.saved,
                  outcome.result.skipped, outcome.result.failed);
}

} // namespace application
} // namespace kf
