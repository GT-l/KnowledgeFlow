#pragma once

#include <QDate>
#include <QList>

#include "Domain/AppError.h"
#include "Domain/LearningLoop.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace infra
{

/// E12-H：作答流水、每日总结与闭环统计查询（只做持久化与计数）。
class LearningLoopRepository
{
public:
    explicit LearningLoopRepository(Database &db);

    domain::AppError insertAttempt(const domain::AttemptRecord &attempt, qint64 *outId = nullptr);
    domain::AppError listAttempts(qint64 lessonId, QList<domain::AttemptRecord> *out) const;

    /// 当日作答次数与答对次数（按主题过滤）。
    domain::AppError countAttemptsOnDate(qint64 subjectId, const QString &dateIso,
                                         int *total, int *correct) const;
    /// 当日任务计划数 / 已完成数（按主题过滤）。
    domain::AppError countTasksOnDate(qint64 subjectId, const QDate &date,
                                      int *planned, int *completed) const;
    /// 当日完成学习的课时数（按 completed_at 的日期前缀统计）。
    domain::AppError countLessonsCompletedOnDate(qint64 subjectId, const QString &dateIso,
                                                 int *out) const;
    /// 主题累计 mastered / needs_review 课时数。
    domain::AppError countLessonStatuses(qint64 subjectId, int *mastered,
                                         int *needsReview) const;

    /// 每日总结落库（同主题同日期覆盖更新）与读取。
    domain::AppError saveSummary(qint64 subjectId, const QDate &date,
                                 const QString &payloadJson);
    domain::AppError findSummary(qint64 subjectId, const QDate &date,
                                 QString *payloadJson, bool *found) const;

    /// 已逾期复习状态：due_date < beforeDate（只取已确认未合并知识点）。
    domain::AppError listOverdueReviews(qint64 subjectId, const QDate &beforeDate,
                                        QList<domain::OverdueReview> *out) const;
    /// 知识点映射到的课时（用于逾期复习回落到课时进度）。
    domain::AppError lessonIdsForKnowledge(qint64 knowledgeId, QList<qint64> *out) const;

private:
    Database &m_db;
};

} // namespace infra
} // namespace kf
