#pragma once

#include <QList>

#include "Domain/AppError.h"
#include "Domain/Knowledge.h"
#include "Domain/StudyPlan.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace infra
{

using domain::AppError;
using domain::ErrorCode;

/**
 * @brief study_plans / daily_tasks 仓储（A09 学习计划）。
 *
 * 约定：
 *  - 所有 SQL 参数绑定（ENGINEERING_RULES §3）。
 *  - 重新生成计划时：保留已完成任务的记录，只删除 pending/in_progress/skipped 任务
 *    （PRD §7 + A09 验收：重新生成计划不删除已完成记录）。
 *  - 日期统一存 ISO 8601 文本（yyyy-MM-dd），界面层负责本地时区展示。
 */
class PlanRepository
{
public:
    explicit PlanRepository(Database &db);

    // ---- study_plans ----
    AppError createPlan(const domain::PlanConfig &config, qint64 *outId);
    AppError findPlan(qint64 id, domain::StudyPlan *out);
    AppError listPlansBySubject(qint64 subjectId, QList<domain::StudyPlan> *out);
    AppError updatePlanStatus(qint64 id, domain::PlanStatus status);
    AppError deletePlan(qint64 id);

    // ---- daily_tasks ----
    /// 批量插入任务（单次事务）。
    AppError addTasks(qint64 planId, const QList<domain::DailyTask> &tasks);
    AppError listTasks(qint64 planId, QList<domain::DailyTask> *out);
    AppError listTasksByDate(qint64 planId, const QDate &date,
                             QList<domain::DailyTask> *out);
    /// 按 ID 查询单条任务。
    AppError findTask(qint64 taskId, domain::DailyTask *out);
    /// 更新任务状态（供 LearningService 驱动）。
    AppError updateTaskStatus(qint64 taskId, domain::TaskStatus status);
    AppError countByStatus(qint64 planId, domain::TaskStatus status, int *out);

    /// 删除计划下未完成的任务（保留 completed）；重新生成时调用。
    AppError deleteIncompleteTasks(qint64 planId);

    /// 取计划内**已完成**任务涉及的知识点 ID 集合（重新生成时用于计划内去重）。
    AppError listCompletedKnowledgeIds(qint64 planId, QList<qint64> *out);

    // ---- 辅助：为计划生成提供数据 ----
    /// 取主题下所有已确认且未合并未归档的知识点（按 importance DESC, score DESC 排序）。
    AppError listConfirmedKnowledge(qint64 subjectId,
                                     QList<domain::KnowledgeNode> *out);
    /// 统计主题下已确认知识点数量。
    AppError countConfirmedKnowledge(qint64 subjectId, int *out);

private:
    Database &m_db;
};

} // namespace infra
} // namespace kf
