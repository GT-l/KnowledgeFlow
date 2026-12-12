#pragma once

#include <QList>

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
    domain::AppError regenerate(qint64 planId,
                                domain::PlanGenerationResult *out);

    domain::AppError find(qint64 planId, domain::StudyPlan *out);
    domain::AppError listBySubject(qint64 subjectId, QList<domain::StudyPlan> *out);
    domain::AppError listTasks(qint64 planId, QList<domain::DailyTask> *out);
    domain::AppError listTodayTasks(qint64 planId, QList<domain::DailyTask> *out);

    domain::AppError completeTask(qint64 taskId);
    domain::AppError cancelPlan(qint64 planId);

private:
    /// 内部生成逻辑（供 generate 与 regenerate 复用）。
    domain::AppError buildTasks(qint64 planId, const domain::PlanConfig &config,
                                int totalConfirmed,
                                const QList<domain::KnowledgeNode> &knowledge,
                                domain::PlanGenerationResult *out);

    infra::PlanRepository m_repo;
};

} // namespace application
} // namespace kf
