#include "Application/GenerationOrchestratorJob.h"

#include <QDeadlineTimer>
#include <QThread>

#include <QtConcurrent/QtConcurrentRun>

#include "Application/GenerationOrchestrator.h"
#include "Infrastructure/GenerationTaskRepository.h"

namespace kf
{
namespace application
{

using domain::ISemanticEnhancer;

GenerationOrchestratorJob::GenerationOrchestratorJob(infra::Database &db,
                                                     std::shared_ptr<ISemanticEnhancer> enhancer,
                                                     QObject *parent)
    : QObject(parent), m_db(db), m_enhancer(std::move(enhancer))
{
    connect(&m_watcher, &QFutureWatcher<Outcome>::finished, this,
            &GenerationOrchestratorJob::onFinished);
}

GenerationOrchestratorJob::~GenerationOrchestratorJob()
{
    m_watcher.disconnect(this);
    if (m_started)
    {
        QDeadlineTimer deadline(3000);
        while (!m_future.isFinished() && !deadline.hasExpired())
            QThread::msleep(10);
    }
}

void GenerationOrchestratorJob::start(qint64 subjectId, const domain::GenerationOptions &options)
{
    if (m_started || subjectId <= 0)
        return;
    m_started = true;
    m_subjectId = subjectId;
    infra::Database *db = &m_db;
    const std::shared_ptr<ISemanticEnhancer> enhancer = m_enhancer;
    m_future = QtConcurrent::run([db, enhancer, subjectId, options]() {
        struct ThreadConnectionGuard
        {
            ~ThreadConnectionGuard() { infra::Database::releaseCurrentThreadConnections(); }
        } guard;
        Outcome outcome;
        GenerationOrchestrator orchestrator(*db, enhancer);
        // 先入队（防重复）；已入队时仍直接执行现有任务，不新开一条。
        (void)orchestrator.enqueue(subjectId, options, nullptr);
        outcome.error = orchestrator.generate(subjectId, options, &outcome.report);
        return outcome;
    });
    m_watcher.setFuture(m_future);
}

void GenerationOrchestratorJob::resume(qint64 subjectId, const domain::GenerationOptions &options)
{
    if (m_started || subjectId <= 0)
        return;
    m_started = true;
    m_subjectId = subjectId;
    infra::Database *db = &m_db;
    const std::shared_ptr<ISemanticEnhancer> enhancer = m_enhancer;
    m_future = QtConcurrent::run([db, enhancer, subjectId, options]() {
        struct ThreadConnectionGuard
        {
            ~ThreadConnectionGuard() { infra::Database::releaseCurrentThreadConnections(); }
        } guard;
        Outcome outcome;
        GenerationOrchestrator orchestrator(*db, enhancer);
        // 不重新 enqueue：保留 needs_retry 的 retryCount 与历史原因。
        infra::GenerationTaskRepository tasks(*db);
        qint64 taskId = 0;
        (void)tasks.enqueue(subjectId, QStringLiteral("all"), QStringLiteral("{}"), &taskId);
        outcome.error = orchestrator.generate(subjectId, options, &outcome.report);
        return outcome;
    });
    m_watcher.setFuture(m_future);
}

bool GenerationOrchestratorJob::isRunning() const
{
    return m_started && !m_future.isFinished();
}

void GenerationOrchestratorJob::onFinished()
{
    if (!m_watcher.isFinished())
        return;
    const Outcome outcome = m_watcher.result();
    m_started = false;
    emit progress(100, outcome.report.stage);
    emit finished(m_subjectId, static_cast<int>(outcome.error.code()),
                  outcome.error.message(), outcome.report.lessonsReady,
                  outcome.report.sectionsWritten, outcome.report.planId);
}

} // namespace application
} // namespace kf
