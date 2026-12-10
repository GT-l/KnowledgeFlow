#pragma once

#include <QFutureWatcher>
#include <QObject>
#include <QPointer>
#include <QString>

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
 * 不阻塞 UI 线程；进度信号自动排队到 Job 所在线程。析构只发出取消请求，
 * 不等待网络任务，避免析构期间阻塞；调用方需保证 UseCase 比 Job 活得更久。
 */
class AcquisitionJob : public QObject
{
    Q_OBJECT

public:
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

private:
    struct Outcome
    {
        domain::AppError error;
        CollectResourcesUseCase::Result result;
    };

    CollectResourcesUseCase &m_useCase;
    domain::CancellationToken m_token;
    QFutureWatcher<Outcome> m_watcher;
    bool m_started = false;
};

} // namespace application
} // namespace kf
