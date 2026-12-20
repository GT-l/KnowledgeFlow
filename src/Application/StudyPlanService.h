#pragma once

#include <QDate>
#include <QList>
#include <QSet>

#include "Application/ReviewService.h"
#include "Domain/AppError.h"
#include "Domain/StudyPlan.h"
#include "Infrastructure/CurriculumRepository.h"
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

    /// E12-E：简化入口——只需「主题 + 每日时长 + 周期天数」，从今天起每天学习。
    /// 有 ready 课时走课时级课程排课（new/practice/quiz/review），否则回落知识点排课。
    domain::AppError generateSimplified(qint64 subjectId, int dailyMinutes, int days,
                                        domain::PlanGenerationResult *out);

    /// E12-E：课程排课算法标识（写入 plan_revisions.algorithm / algorithm_version）。
    static QString curriculumAlgorithm();
    static QString curriculumAlgorithmVersion();

    domain::AppError find(qint64 planId, domain::StudyPlan *out);
    domain::AppError listBySubject(qint64 subjectId, QList<domain::StudyPlan> *out);
    domain::AppError listTasks(qint64 planId, QList<domain::DailyTask> *out);
    domain::AppError listTodayTasks(qint64 planId, QList<domain::DailyTask> *out);

    domain::AppError completeTask(qint64 taskId);
    domain::AppError cancelPlan(qint64 planId);

    /// E12-R-D：按课时 id 取课程标题（今日/计划任务列表展示具体课程用，而非知识点标题）。
    domain::AppError lessonTitleFor(qint64 lessonId, QString *outTitle) const;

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

    /**
     * E12-E：以课时为单位排课（读取 ready 课时，按课程顺序 = 依赖 DAG 拓扑序排入）。
     * 主题没有 ready 课时时 *used = false，调用方走旧知识点路径（兼容旧主题）。
     * 每日预算：dailyMinutes × reviewRatio 用于到期复习/练习/测试，其余用于新课时；
     * 学后第 1 个学习日 review、第 3 个学习日 practice、每学满 3 个课时下一学习日 quiz。
     */
    domain::AppError computeCurriculumTasks(const domain::PlanConfig &config,
                                            const QSet<qint64> &completedLessonIds,
                                            QList<domain::DailyTask> *scheduled,
                                            QList<domain::DailyTask> *unscheduled,
                                            QSet<QDate> *overloaded,
                                            domain::PlanGenerationResult *out,
                                            bool *used);

    /// 把任务按类型计数写进回执。
    static void fillTaskTypeCounts(const QList<domain::DailyTask> &tasks,
                                   domain::PlanGenerationResult *out);

    /// 回填回执字段（超载日期 / 未安排数 / 预计延长天数 / 所需每日分钟数）。
    void fillMetrics(const domain::PlanConfig &config, int preservedCount,
                     int totalConfirmed,
                     const QList<domain::DailyTask> &scheduled,
                     const QList<domain::DailyTask> &unscheduled,
                     const QSet<QDate> &overloaded,
                     domain::PlanGenerationResult *out);

    infra::PlanRepository m_repo;
    infra::CurriculumRepository m_curriculum;
    /// E12-R-F：SM-2 到期复习队列（已确认知识点）并入每日计划的复习预算。
    ReviewService m_reviews;
};

} // namespace application
} // namespace kf
