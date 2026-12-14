#pragma once

#include <QList>
#include <QString>

#include "Domain/AppError.h"
#include "Domain/StudySession.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace infra
{

using domain::AppError;
using domain::ErrorCode;

/**
 * @brief study_records 仓储（A10 学习记录）。
 */
class StudyRecordRepository
{
public:
    explicit StudyRecordRepository(Database &db);

    /// 新建一条"开始学习"记录，返回记录 ID。
    AppError startRecord(qint64 knowledgeId, qint64 taskId, qint64 *outId);

    /// 完成学习：设置 completed_at + duration_seconds + result。
    AppError completeRecord(qint64 recordId, int durationSeconds, const QString &result);

    /// 取消/放弃学习：删除未完成记录。
    AppError abandonRecord(qint64 recordId);

    /// 查询指定任务的学习记录。
    AppError listByTask(qint64 taskId, QList<domain::StudyRecord> *out);

    /// 查询指定知识点的所有学习记录。
    AppError listByKnowledge(qint64 knowledgeId, QList<domain::StudyRecord> *out);

    /// 查询指定计划内所有学习记录（通过 daily_tasks 关联）。
    AppError listByPlan(qint64 planId, QList<domain::StudyRecord> *out);

    /// 统计摘要。
    AppError summary(qint64 subjectId, domain::LearningSummary *out);

    /// FIX-05 F-37：主题下已完成学习的总时长（秒），供学习统计聚合。
    AppError totalCompletedSeconds(qint64 subjectId, qint64 *out);

private:
    AppError hydrate(const QSqlQuery &q, domain::StudyRecord *out);

    Database &m_db;
};

} // namespace infra
} // namespace kf
