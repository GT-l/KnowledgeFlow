#pragma once

#include <QList>
#include <QString>

#include "Domain/AppError.h"
#include "Domain/GenerationTask.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace infra
{

/// E12-R-B：主题级课程内容生产编排任务仓储（v28 表 content_generation_tasks）。
/// 只负责持久化，不含生成业务判断。UNIQUE(subject_id, stage) 保证幂等。
class GenerationTaskRepository
{
public:
    explicit GenerationTaskRepository(Database &db);

    struct TaskRow
    {
        qint64 id = 0;
        qint64 subjectId = 0;
        QString stage;
        domain::GenerationStatus status = domain::GenerationStatus::Pending;
        int progressPct = 0;
        int retryCount = 0;
        int maxRetries = 2;
        QString errorMessage;
        QString payloadJson;
        QString createdAt;
        QString updatedAt;
        QString finishedAt;
    };

    /// 入队：已存在则重置为 pending（保留 retryCount），不存在则新建。
    domain::AppError enqueue(qint64 subjectId, const QString &stage,
                             const QString &payloadJson, qint64 *outId);

    domain::AppError updateState(qint64 taskId, domain::GenerationStatus status,
                                 int progressPct, const QString &errorMessage,
                                 const QString &payloadJson);

    /// 失败：可重试则置 needs_retry（retryCount+1），耗尽则 failed。
    domain::AppError markFailed(qint64 taskId, const QString &errorMessage,
                                const QString &payloadJson);

    domain::AppError find(qint64 subjectId, const QString &stage, TaskRow *out) const;
    domain::AppError listByStatus(domain::GenerationStatus status,
                                  QList<TaskRow> *out) const;
    domain::AppError listBySubject(qint64 subjectId, QList<TaskRow> *out) const;

    /// 该主题是否有正在运行/等待/可重试的编排任务（防重复触发）。
    domain::AppError hasActive(qint64 subjectId, bool *out) const;

private:
    Database &m_db;
};

} // namespace infra
} // namespace kf
