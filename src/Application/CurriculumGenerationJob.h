#pragma once

#include <QFuture>
#include <QFutureWatcher>
#include <QObject>
#include <QStringList>

#include <memory>

#include "Application/CurriculumPlanner.h"
#include "Domain/AppError.h"
#include "Domain/Curriculum.h"
#include "Domain/Llm.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace application
{

/// E12-B：课程大纲/内容生成后台 Job。LLM、网络与生成期写库全部在工作线程；UI 线程零阻塞。
class CurriculumGenerationJob : public QObject
{
    Q_OBJECT
public:
    explicit CurriculumGenerationJob(infra::Database &db,
                                     std::shared_ptr<domain::ISemanticEnhancer> enhancer,
                                     QObject *parent = nullptr);
    ~CurriculumGenerationJob() override;

    void start(qint64 subjectId, const QString &topic,
               const QStringList &seedTexts, const QStringList &evidenceTexts);

    /// E12-C：从知识树 + 依赖 DAG 批量预生成课程（后台线程，UI 零阻塞）。
    /// 顺序由 DAG 拓扑序派生；环/孤立如实写进 status，不静默裁剪。
    void startFromKnowledge(qint64 subjectId,
                            const domain::CurriculumBuildOptions &options = {});

    bool isRunning() const;

signals:
    void finished(int errorCode, const QString &errorMessage, const QString &status,
                  int gapCount, double qualityScore);

private slots:
    void onFinished();

private:
    struct Outcome
    {
        domain::AppError error;
        QString status;
        domain::ValidationReport report;
    };
    infra::Database &m_db;
    std::shared_ptr<domain::ISemanticEnhancer> m_enhancer;
    QFuture<Outcome> m_future;
    QFutureWatcher<Outcome> m_watcher;
    bool m_started = false;
};

} // namespace application
} // namespace kf
