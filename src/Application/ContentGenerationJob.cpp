#include "Application/ContentGenerationJob.h"

#include "Application/ContentGenerationService.h"

#include <QDeadlineTimer>
#include <QThread>

#include <QtConcurrent/QtConcurrentRun>

namespace kf
{
namespace application
{

ContentGenerationJob::ContentGenerationJob(infra::Database &db,
                                           std::shared_ptr<domain::ISemanticEnhancer> enhancer,
                                           QObject *parent)
    : QObject(parent), m_db(db), m_enhancer(std::move(enhancer))
{
    connect(&m_watcher, &QFutureWatcher<Outcome>::finished, this,
            &ContentGenerationJob::onFinished);
}

ContentGenerationJob::~ContentGenerationJob()
{
    m_watcher.disconnect(this);
    if (m_started)
    {
        QDeadlineTimer deadline(3000);
        while (!m_future.isFinished() && !deadline.hasExpired())
            QThread::msleep(10);
    }
}

void ContentGenerationJob::start(qint64 subjectId,
                                 const domain::ContentGenerationOptions &options)
{
    if (m_started)
        return;
    m_started = true;
    infra::Database *db = &m_db;
    const std::shared_ptr<domain::ISemanticEnhancer> enhancer = m_enhancer;
    m_future = QtConcurrent::run([db, enhancer, subjectId, options]() {
        struct ThreadConnectionGuard
        {
            ~ThreadConnectionGuard() { infra::Database::releaseCurrentThreadConnections(); }
        } guard;
        Outcome outcome;
        ContentGenerationService service(*db, enhancer);
        domain::ContentGenerationReport report;
        outcome.error = service.generateForSubject(subjectId, options, &report);
        if (!outcome.error.isOk())
            return outcome;
        outcome.status = QStringLiteral("lessons=%1 processed=%2 cached=%3 ready=%4 draft=%5 "
                                        "sections=%6 template=%7")
                             .arg(report.lessonTotal).arg(report.processed)
                             .arg(report.skippedCached).arg(report.lessonsReady)
                             .arg(report.lessonsDraft).arg(report.sectionsWritten)
                             .arg(report.domainTemplate);
        const int attempted = report.lessonsReady + report.lessonsDraft;
        outcome.sectionsWritten = report.sectionsWritten;
        outcome.readyRate = attempted > 0
                                ? static_cast<double>(report.lessonsReady) / attempted
                                : 0.0;
        return outcome;
    });
    m_watcher.setFuture(m_future);
}

bool ContentGenerationJob::isRunning() const
{
    return m_started && !m_future.isFinished();
}

void ContentGenerationJob::onFinished()
{
    if (!m_watcher.isFinished())
        return;
    const Outcome outcome = m_watcher.result();
    emit finished(static_cast<int>(outcome.error.code()), outcome.error.message(),
                  outcome.status, outcome.sectionsWritten, outcome.readyRate);
}

} // namespace application
} // namespace kf
