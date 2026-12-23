#include "Application/GenerationOrchestratorJob.h"

#include <QDeadlineTimer>
#include <QJsonDocument>
#include <QJsonObject>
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
        outcome.error = orchestrator.enqueue(subjectId, options, nullptr);
        if (!outcome.error.isOk())
            return outcome;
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
        infra::GenerationTaskRepository::TaskRow task;
        outcome.error = orchestrator.statusFor(subjectId, &task);
        if (!outcome.error.isOk())
            return outcome;
        const auto payload = QJsonDocument::fromJson(task.payloadJson.toUtf8()).object();
        auto restored = options;
        restored.days = payload.value(QStringLiteral("days")).toInt(options.days);
        restored.dailyMinutes = payload.value(QStringLiteral("dailyMinutes")).toInt(options.dailyMinutes);
        restored.allowLlm = payload.value(QStringLiteral("allowLlm")).toBool(options.allowLlm);
        outcome.error = orchestrator.generate(subjectId, restored, &outcome.report);
        return outcome;
    });
    m_watcher.setFuture(m_future);
}

bool GenerationOrchestratorJob::isRunning() const
{
    return m_started;
}

void GenerationOrchestratorJob::onFinished()
{
    if (!m_watcher.isFinished())
        return;
    const Outcome outcome = m_watcher.result();
    m_started = false;
    emit progress(100, outcome.report.stage);
    QString message = outcome.error.message();
    if (outcome.error.isOk())
    {
        const auto &report = outcome.report;
        message = QStringLiteral("可学习 %1 / %2 节，已安排 %3 项任务。")
            .arg(report.lessonsReady).arg(report.lessonTotal).arg(report.taskCount);
        if (report.lessonsReady < report.lessonTotal)
            message += QStringLiteral("其余课时尚未就绪，请核对资料和时间预算。");
        for (const QString &note : report.notes)
            if (note.startsWith(QStringLiteral("容量不足")) || note.startsWith(QStringLiteral("超出每日预算")))
                message += note;
    }
    emit finished(m_subjectId, static_cast<int>(outcome.error.code()),
                  message, outcome.report.lessonsReady,
                  outcome.report.sectionsWritten, outcome.report.planId);
}

} // namespace application
} // namespace kf
