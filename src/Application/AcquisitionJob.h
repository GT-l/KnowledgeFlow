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

#include "Application/CollectResourcesUseCase.h"
#include "Domain/Acquisition.h"
#include "Domain/CancellationToken.h"

namespace kf
{
namespace application
{

/**
 * @brief 把同步采集用例包装为可取消的后台任务（A05）。
 *
 * FIX-04 F-31 的线程模型：
 * - 用例用 `std::shared_ptr` 持有并**按值捕获**进工作线程，工作线程因此永远不会
 *   读到已销毁的用例（旧实现捕获裸指针 + 在工作线程读 QPointer<Job>，两边都不安全）。
 * - 工作线程只与一个 `Mailbox`（互斥保护的进度队列 + 原子标志/计数）打交道，
 *   **不触碰任何 QObject**；进度由主线程定时抽取后再 emit，信号天然在主线程发出。
 * - 析构先取消、再带超时等待 future 结束（有界等待），不做无界阻塞。
 */
class AcquisitionJob : public QObject
{
    Q_OBJECT

public:
    /// 推荐入口：用例由 shared_ptr 管理，工作线程持有其一份引用。
    explicit AcquisitionJob(std::shared_ptr<CollectResourcesUseCase> useCase,
                            QObject *parent = nullptr);
    /// 便利入口：非拥有语义（调用方保证用例活得比任务久），内部转成非拥有 shared_ptr。
    explicit AcquisitionJob(CollectResourcesUseCase &useCase, QObject *parent = nullptr);
    ~AcquisitionJob() override;

    void start(const domain::SearchRequest &request);
    void cancel();

signals:
    void progress(const QString &taskId, qint64 subjectId, int stage,
                  int current, int total, const QString &url, const QString &message);
    void finished(int errorCode, const QString &errorMessage, const QString &taskId,
                  int saved, int skipped, int failed);

private slots:
    void onFinished();
    void drainProgress();

private:
    struct Outcome
    {
        domain::AppError error;
        CollectResourcesUseCase::Result result;
    };

    struct ProgressEvent
    {
        QString taskId;
        qint64 subjectId = 0;
        int stage = 0;
        int current = 0;
        int total = 0;
        QString url;
        QString message;
    };

    /// 工作线程与主线程之间唯一的共享状态（线程安全边界）。
    struct Mailbox
    {
        QMutex mutex;
        QVector<ProgressEvent> pending;
        std::atomic_bool cancelled{false};
        std::atomic_int lastCurrent{0};
        std::atomic_int lastTotal{0};
        std::atomic_int dropped{0};
    };

    std::shared_ptr<CollectResourcesUseCase> m_useCase;
    std::shared_ptr<Mailbox> m_mailbox;
    domain::CancellationToken m_token;
    QFuture<Outcome> m_future;
    QFutureWatcher<Outcome> m_watcher;
    QTimer m_pollTimer;
    bool m_started = false;
};

} // namespace application
} // namespace kf
