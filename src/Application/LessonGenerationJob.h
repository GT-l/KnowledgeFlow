#pragma once

#include <QFutureWatcher>
#include <QObject>

#include "Domain/LearningContent.h"

namespace kf
{
namespace application
{

class LearningContentService;

/**
 * @brief 把「按需生成知识点微课」的联网大模型调用放到后台线程，避免阻塞界面。
 *
 * 同一时刻只跟踪一个请求：再次 start 会把 watcher 切换到新任务（旧请求仍在后台
 * 线程池跑完并自行回收线程局部数据库连接，但结果被忽略，不会触碰本对象）。
 * 工作线程只持有 LearningContentService* 与 knowledgeId；LearningContentService
 * 通过 Database::acquireForCurrentThread() 使用线程私有连接，可安全跨线程调用。
 */
class LessonGenerationJob : public QObject
{
    Q_OBJECT

public:
    explicit LessonGenerationJob(LearningContentService *content, QObject *parent = nullptr);
    ~LessonGenerationJob() override;

    /// 开始为指定知识点生成微课（已有实质内容/LLM 不可用时也会很快结束并返回结果）。
    void start(qint64 knowledgeId);
    bool isRunning() const;
    qint64 knowledgeId() const { return m_knowledgeId; }

signals:
    /// 主线程发出；ok=false 时 message 给出原因（不含 Key），调用方回落资料摘要展示。
    void finished(qint64 knowledgeId, bool ok, const QString &message);

private:
    struct Outcome
    {
        qint64 knowledgeId = 0;
        bool ok = false;
        QString message;
    };

    void onFinished();

    LearningContentService *m_content = nullptr;
    QFutureWatcher<Outcome> m_watcher;
    qint64 m_knowledgeId = 0;
    bool m_started = false;
};

} // namespace application
} // namespace kf
