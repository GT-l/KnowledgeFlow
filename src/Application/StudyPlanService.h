#pragma once

#include <QDate>
#include <QList>
#include <QSet>

#include "Domain/AppError.h"
#include "Domain/StudyPlan.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/PlanRepository.h"

namespace kf
{
namespace application
{

/**
 * @brief A09 学习计划生成与管理用例编排。
 *
 * 产品规则（PRD §7 + A09 验收标准）：
 *  - 先满足知识点的重要性顺序（importance DESC, score DESC）。
 *  - 每日新知识时长 = dailyMinutes * (1 - reviewRatio)。
 *  - 每日不超过预算，超载日期明确标记（hasOverload + overloadedDates）。
 *  - 无知识点时给出明确提示（errorMessage 非空）。
 *  - 重新生成时：保留已完成记录，只删除未完成任务（deleteIncompleteTasks）。
 *  - 日期区间边界：startDate 必须 <= endDate；days 与 endDate 二选一，endDate 优先。
 */
class StudyPlanService
{
public:
    explicit StudyPlanService(infra::Database &db);

    /// 生成新计划并持久化。返回的 PlanGenerationResult 包含计划 ID 和任务列表。
    domain::AppError generate(const domain::PlanConfig &config,
                              domain::PlanGenerationResult *out);

    /// 重新生成既有计划：清空未完成任务后重新分配。
    /// 沿用计划里已保存的设置（startDate/endDate/dailyMinutes/工作日…）。
    domain::AppError regenerate(qint64 planId,
                                domain::PlanGenerationResult *out);

    /// 重新生成既有计划，但用调用方给定的配置覆盖计划里已保存的设置。
    /// 界面上的「重新生成」必须走这个重载，否则用户改了每日时长/天数点重新生成
    /// 却毫无变化（旧实现只读回计划里的旧设置，屏幕上的旋钮形同虚设）。
    domain::AppError regenerate(qint64 planId,
                                const domain::PlanConfig &config,
                                domain::PlanGenerationResult *out);

    domain::AppError find(qint64 planId, domain::StudyPlan *out);
    domain::AppError listBySubject(qint64 subjectId, QList<domain::StudyPlan> *out);
    domain::AppError listTasks(qint64 planId, QList<domain::DailyTask> *out);
    domain::AppError listTodayTasks(qint64 planId, QList<domain::DailyTask> *out);

    domain::AppError completeTask(qint64 taskId);
    domain::AppError cancelPlan(qint64 planId);

    /// 物理删除单个计划（连带其未完成任务；已完成任务的学习记录保留）。
    /// 归档主题只读：由 requireWritablePlan 门禁判定。
    domain::AppError deletePlan(qint64 planId);

    /// 物理删除指定主题下的全部计划。返回实际删除数量到 *deletedCount。
    /// 归档主题只读：由 requireWritableSubject 门禁判定。
    domain::AppError deleteAllForSubject(qint64 subjectId, int *deletedCount = nullptr);

private:
    /// C00：仅用于归档主题只读门禁（见 SubjectGuard.h）。
    infra::Database &m_db;
    /// FIX-05 F-40：只做排课计算，不碰数据库。
    /// 先算后写，才有可能把「创建计划行 + 写任务」放进同一个事务。
    domain::AppError computeTasks(qint64 planId, const domain::PlanConfig &config,
                                  const QSet<qint64> &completedSet,
                                  const QList<domain::KnowledgeNode> &knowledge,
                                  QList<domain::DailyTask> *scheduled,
                                  QList<domain::DailyTask> *unscheduled,
                                  QSet<QDate> *overloaded);

    /// 回填回执字段（超载日期 / 未安排数 / 预计延长天数 / 所需每日分钟数）。
    void fillMetrics(const domain::PlanConfig &config, int preservedCount,
                     int totalConfirmed,
                     const QList<domain::DailyTask> &scheduled,
                     const QList<domain::DailyTask> &unscheduled,
                     const QSet<QDate> &overloaded,
                     domain::PlanGenerationResult *out);

    infra::PlanRepository m_repo;
};

} // namespace application
} // namespace kf
