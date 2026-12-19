#include "Application/CurriculumGenerationJob.h"

#include "Application/CurriculumService.h"

#include <QDeadlineTimer>
#include <QThread>

#include <QtConcurrent/QtConcurrentRun>

namespace kf
{
namespace application
{

CurriculumGenerationJob::CurriculumGenerationJob(infra::Database &db,
                                                 std::shared_ptr<domain::ISemanticEnhancer> enhancer,
                                                 QObject *parent)
    : QObject(parent), m_db(db), m_enhancer(std::move(enhancer))
{
    connect(&m_watcher, &QFutureWatcher<Outcome>::finished, this,
            &CurriculumGenerationJob::onFinished);
}

CurriculumGenerationJob::~CurriculumGenerationJob()
{
    m_watcher.disconnect(this);
    if (m_started)
    {
        QDeadlineTimer deadline(3000);
        while (!m_future.isFinished() && !deadline.hasExpired())
            QThread::msleep(10);
    }
}

void CurriculumGenerationJob::start(qint64 subjectId, const QString &topic,
                                    const QStringList &seedTexts,
                                    const QStringList &evidenceTexts)
{
    if (m_started)
        return;
    m_started = true;
    infra::Database *db = &m_db;
    const std::shared_ptr<domain::ISemanticEnhancer> enhancer = m_enhancer;
    m_future = QtConcurrent::run([db, enhancer, subjectId, topic, seedTexts, evidenceTexts]() {
        struct ThreadConnectionGuard
        {
            ~ThreadConnectionGuard() { infra::Database::releaseCurrentThreadConnections(); }
        } guard;
        Outcome outcome;
        infra::CurriculumRepository repository(*db);
        CurriculumPlanner planner(&repository, enhancer.get());
        outcome.error = planner.build(subjectId, topic, seedTexts, evidenceTexts,
                                      &outcome.status, &outcome.report);
        return outcome;
    });
    m_watcher.setFuture(m_future);
}

void CurriculumGenerationJob::startFromKnowledge(qint64 subjectId,
                                                 const domain::CurriculumBuildOptions &options)
{
    if (m_started)
        return;
    m_started = true;
    infra::Database *db = &m_db;
    m_future = QtConcurrent::run([db, subjectId, options]() {
        struct ThreadConnectionGuard
        {
            ~ThreadConnectionGuard() { infra::Database::releaseCurrentThreadConnections(); }
        } guard;
        Outcome outcome;
        infra::CurriculumRepository repository(*db);
        CurriculumService service(*db);
        QList<domain::ModuleDraft> modules;
        domain::CurriculumBuildReport report;
        outcome.error = service.preview(subjectId, options, &modules, &report);
        if (!outcome.error.isOk())
            return outcome;
        outcome.error = repository.rebuildFromKnowledge(
            subjectId, modules, CurriculumService::algorithmVersion());
        if (!outcome.error.isOk())
            return outcome;
        outcome.status = QStringLiteral("modules=%1 lessons=%2 cycles=%3 isolated=%4 orderFromDag=%5")
                             .arg(report.moduleCount).arg(report.scheduledCount)
                             .arg(report.cycleCount).arg(report.isolatedCount)
                             .arg(report.orderFromDag ? 1 : 0);
        for (const QString &note : report.notes)
            outcome.report.gaps.append({ QStringLiteral("G-DAG"), QStringLiteral("warning"),
                                         QStringLiteral("依赖顺序"), note,
                                         QStringLiteral("检查知识点前置关系") });
        outcome.report.qualityScore = report.cycleCount > 0 ? 0.5 : 1.0;
        outcome.report.evidenceCoverage = 1.0;
        return outcome;
    });
    m_watcher.setFuture(m_future);
}

bool CurriculumGenerationJob::isRunning() const
{
    return m_started && !m_future.isFinished();
}

void CurriculumGenerationJob::onFinished()
{
    if (!m_watcher.isFinished())
        return;
    const Outcome outcome = m_watcher.result();
    emit finished(static_cast<int>(outcome.error.code()), outcome.error.message(),
                  outcome.status, outcome.report.gaps.size(), outcome.report.qualityScore);
}

} // namespace application
} // namespace kf
