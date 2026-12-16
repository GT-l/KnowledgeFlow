#pragma once

#include <QFuture>
#include <QFutureWatcher>
#include <QMutex>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVector>

#include <atomic>
#include <memory>

#include "Application/DiscoveryControl.h"
#include "Application/KnowledgeDiscoveryEngine.h"
#include "Domain/Discovery.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace application
{

/**
 * @brief E11-I 把同步 `KnowledgeDiscoveryEngine::run` 包装为可暂停/继续/取消的后台任务。
 *
 * 线程模型（沿用 AcquisitionJob）：
 *  - 工作线程只持有 `Database*`、回调、`DiscoveryControl` 与一个互斥保护的 `Mailbox`
 *    （进度事件队列 + 原子标志），不触碰任何 QObject；进度由主线程定时抽取后 emit，
 *    信号天然在主线程发出。
 *  - 引用的 `Database` 必须比本 Job 活得久（通常由 AppServices 持有）。
 *  - 析构先取消、再带超时等待 future 结束（有界等待，3 秒），不无界阻塞。
 *  - 任务结束后回收工作线程的数据库连接（`Database::releaseCurrentThreadConnections`），
 *    避免线程池线程长期占用 -wal/-shm。
 *  - 检查点由引擎逐条落库；取消/中断后对同一 taskId 新建 Job 再次 start 即从 pending 节点续跑。
 */
class KnowledgeDiscoveryJob : public QObject
{
    Q_OBJECT

public:
    explicit KnowledgeDiscoveryJob(infra::Database &db,
                                   DiscoverySourceCallbacks source = DiscoverySourceCallbacks(),
                                   QObject *parent = nullptr);
    ~KnowledgeDiscoveryJob() override;

    /// 启动任务（同名任务只允许启动一次；再次调用忽略）。taskId 必须已存在于库中。
    void start(qint64 taskId);
    /// 暂停：引擎在安全点等待（循环/抓取检查点）；暂停中不再发起新查询/抓取。
    void pause();
    /// 继续暂停中的任务。
    void resume();
    /// 取消：唤醒暂停等待，保留已落库结果与 pending 节点，任务状态 cancelled。
    void cancel();

    bool isRunning() const;
    bool isPaused() const;
    qint64 taskId() const { return m_taskId; }

signals:
    /// 主线程发出；阶段：understanding/searching/fetching/extracting/failed/cancelled/done。
    void progress(qint64 taskId, const QString &stage, const QString &currentKeyword, int depth,
                  int nodesTotal, int nodesExpanded, int nodesPending, int nodesDiscovered,
                  int nodesDuplicate, int pagesFetched, int pagesFailed, int queriesExecuted);
    void paused();
    void resumed();
    /// 任务结束（成功停止/取消/失败均发出；errorCode 为 0 表示引擎正常返回）。
    void finished(int errorCode, const QString &errorMessage, const QString &stopReason,
                  int nodesAdded, int nodesDuplicate, int pagesFetched, int pagesFailed,
                  int queriesExecuted, int candidatesCreated);

private slots:
    void onFinished();
    void drainProgress();

private:
    struct Outcome
    {
        domain::AppError error;
        domain::DiscoveryRunSummary summary;
    };
    struct ProgressEvent
    {
        qint64 taskId = 0;
        domain::DiscoveryProgress progress;
    };
    struct Mailbox
    {
        QMutex mutex;
        QVector<ProgressEvent> pending;
        std::atomic_int dropped{0};
        std::atomic_bool cancelled{false};
    };

    infra::Database &m_db;
    DiscoverySourceCallbacks m_source;

    std::shared_ptr<DiscoveryControl> m_control;
    std::shared_ptr<Mailbox> m_mailbox;
    QFuture<Outcome> m_future;
    QFutureWatcher<Outcome> m_watcher;
    QTimer m_pollTimer;
    qint64 m_taskId = 0;
    bool m_started = false;
    bool m_pauseEmitted = false;
};

} // namespace application
} // namespace kf
