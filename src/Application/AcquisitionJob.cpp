#include "AcquisitionJob.h"

#include <QtConcurrent/QtConcurrentRun>

namespace kf
{
namespace application
{

AcquisitionJob::AcquisitionJob(CollectResourcesUseCase &useCase, QObject *parent)
    : QObject(parent), m_useCase(useCase)
{
    connect(&m_watcher, &QFutureWatcher<Outcome>::finished,
            this, &AcquisitionJob::onFinished);
}

AcquisitionJob::~AcquisitionJob()
{
    m_token.cancel();
    m_watcher.disconnect(this);
}

void AcquisitionJob::start(const domain::SearchRequest &request)
{
    if (m_started)
        return;
    m_started = true;

    CollectResourcesUseCase *useCase = &m_useCase;
    const domain::CancellationToken token = m_token;
    const QPointer<AcquisitionJob> self(this);

    const QFuture<Outcome> future = QtConcurrent::run([useCase, token, request, self]() {
        Outcome outcome;
        const CollectResourcesUseCase::Progress onProgress =
            [self](const domain::AcquisitionProgress &p) {
            if (self)
            {
                emit self->progress(p.taskId, p.subjectId, static_cast<int>(p.stage),
                                    p.current, p.total, p.url, p.message);
            }
        };
        outcome.error = useCase->collect(request, token, onProgress, &outcome.result);
        return outcome;
    });
    m_watcher.setFuture(future);
}

void AcquisitionJob::cancel()
{
    m_token.cancel();
}

void AcquisitionJob::onFinished()
{
    if (!m_watcher.isFinished())
        return;
    const Outcome outcome = m_watcher.result();
    emit finished(static_cast<int>(outcome.error.code()), outcome.error.message(),
                  outcome.result.taskId, outcome.result.saved,
                  outcome.result.skipped, outcome.result.failed);
}

} // namespace application
} // namespace kf
