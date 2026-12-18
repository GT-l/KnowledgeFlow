#include "Application/LessonGenerationJob.h"

#include <QtConcurrent/QtConcurrentRun>

#include "Application/LearningContentService.h"
#include "Domain/AppError.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace application
{

LessonGenerationJob::LessonGenerationJob(LearningContentService *content, QObject *parent)
    : QObject(parent)
    , m_content(content)
{
    connect(&m_watcher, &QFutureWatcher<Outcome>::finished, this,
            &LessonGenerationJob::onFinished);
}

LessonGenerationJob::~LessonGenerationJob()
{
    // 不等待后台网络请求：watcher 断开后旧任务结果被忽略，工作线程结束时自行
    // 回收线程局部数据库连接（见 lambda 内守卫）。
    m_watcher.disconnect(this);
}

void LessonGenerationJob::start(qint64 knowledgeId)
{
    if (!m_content || knowledgeId <= 0)
        return;
    m_knowledgeId = knowledgeId;
    m_started = true;
    LearningContentService *content = m_content;
    m_watcher.setFuture(QtConcurrent::run([content, knowledgeId]() {
        struct ThreadConnectionGuard
        {
            ~ThreadConnectionGuard() { infra::Database::releaseCurrentThreadConnections(); }
        } threadConnections;

        Outcome outcome;
        outcome.knowledgeId = knowledgeId;
        domain::LearningContent lesson;
        const domain::AppError err =
            content->generateLesson(knowledgeId, &lesson, nullptr);
        outcome.ok = err.isOk();
        if (!err.isOk())
            outcome.message = err.userMessage();
        return outcome;
    }));
}

bool LessonGenerationJob::isRunning() const
{
    return m_started && !m_watcher.isFinished();
}

void LessonGenerationJob::onFinished()
{
    if (!m_watcher.isFinished())
        return;
    const Outcome outcome = m_watcher.result();
    m_started = false;
    emit finished(outcome.knowledgeId, outcome.ok, outcome.message);
}

} // namespace application
} // namespace kf
