#include "Application/KnowledgeDiscoveryJob.h"

#include <QDeadlineTimer>
#include <QThread>

#include <utility>

#include <QtConcurrent/QtConcurrentRun>

namespace kf
{
namespace application
{

using domain::AppError;
using domain::DiscoveryProgress;
using domain::DiscoveryRunSummary;

namespace
{

constexpr int kPollIntervalMs = 40;
constexpr int kShutdownWaitMs = 3000;
constexpr int kMaxPendingEvents = 256;

} // namespace

KnowledgeDiscoveryJob::KnowledgeDiscoveryJob(infra::Database &db, DiscoverySourceCallbacks source,
                                             QObject *parent)
    : QObject(parent)
    , m_db(db)
    , m_source(std::move(source))
    , m_mailbox(std::make_shared<Mailbox>())
{
    connect(&m_watcher, &QFutureWatcher<Outcome>::finished, this,
            &KnowledgeDiscoveryJob::onFinished);
    m_pollTimer.setInterval(kPollIntervalMs);
    m_pollTimer.setTimerType(Qt::CoarseTimer);
    connect(&m_pollTimer, &QTimer::timeout, this, &KnowledgeDiscoveryJob::drainProgress);
}

KnowledgeDiscoveryJob::~KnowledgeDiscoveryJob()
{
    // 有界等待：先取消（会唤醒暂停等待），再最多等待 3 秒；工作线程只持有 shared_ptr
    // 与 Database*，不读本对象，超时也不会悬挂。
    if (m_control)
        m_control->cancel();
    if (m_mailbox)
        m_mailbox->cancelled.store(true);
    m_pollTimer.stop();
    m_watcher.disconnect(this);
    if (m_started)
    {
        QDeadlineTimer deadline(kShutdownWaitMs);
        while (!m_future.isFinished() && !deadline.hasExpired())
            QThread::msleep(10);
    }
}

void KnowledgeDiscoveryJob::start(qint64 taskId)
{
    if (m_started)
        return;
    m_started = true;
    m_taskId = taskId;
    m_control = std::make_shared<DiscoveryControl>();
    m_mailbox->cancelled.store(false);
    m_mailbox->dropped.store(0);

    infra::Database *db = &m_db;
    const DiscoverySourceCallbacks source = m_source;
    const std::shared_ptr<DiscoveryControl> control = m_control;
    const std::shared_ptr<Mailbox> mailbox = m_mailbox;

    m_future = QtConcurrent::run([db, source, control, mailbox, taskId]() {
        struct ThreadConnectionGuard
        {
            ~ThreadConnectionGuard() { infra::Database::releaseCurrentThreadConnections(); }
        } threadConnections;

        Outcome outcome;
        KnowledgeDiscoveryEngine engine(*db, source);
        const KnowledgeDiscoveryEngine::ProgressCallback onProgress =
            [mailbox, taskId](const DiscoveryProgress &p) {
                if (!mailbox || mailbox->cancelled.load())
                    return;
                QMutexLocker lock(&mailbox->mutex);
                if (mailbox->pending.size() >= kMaxPendingEvents)
                {
                    mailbox->dropped.fetch_add(1);
                    return;
                }
                ProgressEvent ev;
                ev.taskId = taskId;
                ev.progress = p;
                mailbox->pending.append(ev);
            };
        outcome.error = engine.run(taskId, control, onProgress, &outcome.summary);
        return outcome;
    });
    m_watcher.setFuture(m_future);
    m_pollTimer.start();
}

void KnowledgeDiscoveryJob::pause()
{
    if (!m_started || !m_control || m_future.isFinished())
        return;
    m_control->pause();
    if (!m_pauseEmitted)
    {
        m_pauseEmitted = true;
        emit paused();
    }
}

void KnowledgeDiscoveryJob::resume()
{
    if (!m_started || !m_control)
        return;
    m_control->resume();
    if (m_pauseEmitted)
    {
        m_pauseEmitted = false;
        emit resumed();
    }
}

void KnowledgeDiscoveryJob::cancel()
{
    if (m_control)
        m_control->cancel();
}

bool KnowledgeDiscoveryJob::isRunning() const
{
    return m_started && !m_future.isFinished();
}

bool KnowledgeDiscoveryJob::isPaused() const
{
    return m_control && m_control->isPaused();
}

void KnowledgeDiscoveryJob::drainProgress()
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
        const DiscoveryProgress &p = ev.progress;
        emit progress(ev.taskId, p.stage, p.currentKeyword, p.depth, p.nodesTotal, p.nodesExpanded,
                      p.nodesPending, p.nodesDiscovered, p.nodesDuplicate, p.pagesFetched,
                      p.pagesFailed, p.queriesExecuted);
    }
    if (m_started && m_future.isFinished())
        m_pollTimer.stop();
}

void KnowledgeDiscoveryJob::onFinished()
{
    // 先把剩余进度补齐，保证 progress 序列先于 finished 到达。
    drainProgress();
    m_pollTimer.stop();
    if (!m_watcher.isFinished())
        return;
    const Outcome outcome = m_watcher.result();
    const AppError err = outcome.error;
    const DiscoveryRunSummary &sum = outcome.summary;
    const QString stopText = domain::discoveryStopReasonToString(sum.stopReason);
    emit finished(static_cast<int>(err.code()), err.message(), stopText, sum.nodesAdded,
                  sum.nodesDuplicate, sum.pagesFetched, sum.pagesFailed, sum.queriesExecuted,
                  sum.candidatesCreated);
}

} // namespace application
} // namespace kf
