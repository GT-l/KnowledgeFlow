#pragma once

#include <QFuture>
#include <QFutureWatcher>
#include <QObject>
#include <QString>

#include <memory>

#include "Domain/AppError.h"
#include "Domain/Curriculum.h"
#include "Domain/Llm.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace application
{

/**
 * @brief E12-D 课程内容（16 项教学章节）后台生成 Job。
 *
 * 工作线程调用 ContentGenerationService::generateForSubject（预生成最近 days 天课程 +
 * 缓存跳过 + 断点续跑），LLM、写库全部在工作线程，UI 线程零阻塞。
 */
class ContentGenerationJob : public QObject
{
    Q_OBJECT
public:
    explicit ContentGenerationJob(infra::Database &db,
                                  std::shared_ptr<domain::ISemanticEnhancer> enhancer = nullptr,
                                  QObject *parent = nullptr);
    ~ContentGenerationJob() override;

    void start(qint64 subjectId,
               const domain::ContentGenerationOptions &options = domain::ContentGenerationOptions());
    bool isRunning() const;

signals:
    void finished(int errorCode, const QString &errorMessage, const QString &status,
                  int sectionsWritten, double readyRate);

private slots:
    void onFinished();

private:
    struct Outcome
    {
        domain::AppError error;
        QString status;
        int sectionsWritten = 0;
        double readyRate = 0.0;
    };
    infra::Database &m_db;
    std::shared_ptr<domain::ISemanticEnhancer> m_enhancer;
    QFuture<Outcome> m_future;
    QFutureWatcher<Outcome> m_watcher;
    bool m_started = false;
};

} // namespace application
} // namespace kf
