#pragma once

#include <QFuture>
#include <QFutureWatcher>
#include <QObject>
#include <QString>

#include <memory>

#include "Domain/AppError.h"
#include "Domain/GenerationTask.h"
#include "Domain/Llm.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace application
{

/// E12-R-B：课程内容生产编排的后台 Job。
/// UI 线程只 start/收信号；LLM、网络、生成期写库全部在工作线程。
class GenerationOrchestratorJob : public QObject
{
    Q_OBJECT
public:
    explicit GenerationOrchestratorJob(infra::Database &db,
                                       std::shared_ptr<domain::ISemanticEnhancer> enhancer = nullptr,
                                       QObject *parent = nullptr);
    ~GenerationOrchestratorJob() override;

    /// 启动新主题生产链（内部先 enqueue 防重复）。
    void start(qint64 subjectId, const domain::GenerationOptions &options = {});

    /// 恢复/重试已有任务（不重新 enqueue，保留重试计数）。
    void resume(qint64 subjectId, const domain::GenerationOptions &options = {});

    bool isRunning() const;

signals:
    void progress(int percent, const QString &stage);
    void finished(qint64 subjectId, int errorCode, const QString &errorMessage,
                  int lessonsReady, int sectionsWritten, int planId);

private slots:
    void onFinished();

private:
    struct Outcome
    {
        domain::AppError error;
        domain::GenerationReport report;
    };
    infra::Database &m_db;
    std::shared_ptr<domain::ISemanticEnhancer> m_enhancer;
    QFuture<Outcome> m_future;
    QFutureWatcher<Outcome> m_watcher;
    bool m_started = false;
    qint64 m_subjectId = 0;
};

} // namespace application
} // namespace kf
