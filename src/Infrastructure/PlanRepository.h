#pragma once

#include <QList>

#include "Domain/AdaptivePlan.h"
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

    /// FIX-05 F-40：「创建计划 + 写入任务」必须原子。
    /// 旧实现分两步（createPlan → addTasks）且各自开事务，第二步失败会留下
    /// 一个 status='active' 但没有任何任务的空计划——界面上就是一个
    /// 永远学不完、也无法开始学计划。这里把两步放进同一个 DbTransaction，
    /// 任一步失败都整体回滚，不留半成品。
    AppError createPlanWithTasks(const domain::PlanConfig &config,
                                 const QList<domain::DailyTask> &tasks,
                                 qint64 *outId);
    AppError findPlan(qint64 id, domain::StudyPlan *out);
    AppError listPlansBySubject(qint64 subjectId, QList<domain::StudyPlan> *out);
    AppError updatePlanStatus(qint64 id, domain::PlanStatus status);

    /// 按新配置覆盖计划行上的用户设置（起止日期 / 每日分钟 / 复习比例 / 学习日 / 周末 / 每日新知识点上限）。
    /// 重新生成计划时必须调用，否则任务按新设置排好了，计划行却还是旧设置，
    /// 界面上「每日 45 分钟」会与实际排课对不上。
    AppError updatePlanSettings(qint64 planId, const domain::PlanConfig &config);

    /// B12：按学习状态建议调整每日分钟数（只改计划表，**不动**任何已完成任务与历史记录），
    /// 并写一条 plan_revisions 说明「为什么改」，可复查可撤销。
    AppError updateDailyMinutes(qint64 planId, int dailyMinutes, const QString &summary,
                                const QString &algorithm, const QString &version);
    AppError deletePlan(qint64 id);

    /// FIX-05 F-37：主题下计划总数与 active 计划数（供学习统计聚合）。
    AppError countPlans(qint64 subjectId, int *total, int *active);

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

    /// FIX-05 F-40：「删除未完成任务 + 写入新任务」同一事务。
    /// 重新生成时若只做 deleteIncompleteTasks 再 addTasks，第二步失败会让
    /// 用户的未完成任务凭空消失。
    AppError replaceIncompleteTasks(qint64 planId,
                                    const QList<domain::DailyTask> &tasks,
                                    const domain::PlanConfig *settings = nullptr);

    /// 取计划内**已完成**任务涉及的知识点 ID 集合（重新生成时用于计划内去重）。
    AppError listCompletedKnowledgeIds(qint64 planId, QList<qint64> *out);

    // ---- B08 自适应重排 ----
    /// 单事务：删除「未完成且未锁定」任务 → 写入新任务 → 写入 plan_revisions。
    /// 已完成与用户锁定任务**不删除**（保留历史与用户决定）。
    AppError applyAdaptive(qint64 planId, const QList<domain::DailyTask> &tasks,
                           const domain::PlanDiff &diff, const QString &algorithm,
                           const QString &version, qint64 *revisionId);
    AppError listRevisions(qint64 planId, QList<domain::PlanRevision> *out);

    /// E12-E：为课程排课写一条修改留痕（plan_revisions）。
    /// 让「这次重排新增/顺延了多少任务」可回看、可解释。
    AppError recordRevision(qint64 planId, int added, int removed, int moved,
                            int keptCompleted, int keptLocked, const QString &summary,
                            const QString &algorithm, const QString &version);

    /// E12-E：计划内已完成任务对应的课时 id（重新生成时跳过已完成课时）。
    AppError listCompletedLessonIds(qint64 planId, QList<qint64> *out);

    // ---- 辅助：为计划生成提供数据 ----
    /// 取主题下所有已确认且未合并未归档的知识点（按 importance DESC, score DESC 排序）。
    AppError listConfirmedKnowledge(qint64 subjectId,
                                     QList<domain::KnowledgeNode> *out);
    /// 统计主题下已确认知识点数量。
    AppError countConfirmedKnowledge(qint64 subjectId, int *out);

private:
    /// 仅更新 study_plans 的用户设置列（不开事务，供事务内调用）。
    AppError updatePlanSettingsRow(qint64 planId, const domain::PlanConfig &config);
    /// 仅插入 study_plans 单行（不开事务，供 createPlan / createPlanWithTasks 复用）。
    AppError insertPlanRow(const domain::PlanConfig &config, qint64 *outId);
    /// 仅批量插入 daily_tasks（不开事务，供 addTasks / createPlanWithTasks 复用）。
    AppError insertTaskRows(qint64 planId, const QList<domain::DailyTask> &tasks);
    /// 仅删除未完成任务（不开事务）。
    AppError deleteIncompleteTaskRows(qint64 planId);

    Database &m_db;
};

} // namespace infra
} // namespace kf
