#pragma once

#include "Domain/AppError.h"
#include "Domain/StudyPlan.h"
#include "Domain/StudySession.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/PlanRepository.h"
#include "Infrastructure/StudyRecordRepository.h"

namespace kf
{
namespace application
{

/**
 * @brief A10 每日学习与学习记录用例编排。
 *
 * 产品规则（PRD §8 + A10 验收标准）：
 *  - 开始学习 → 创建 study_record；完成/放弃 → 更新/删除。
 *  - 任务状态 pending → in_progress → completed，由学习操作驱动。
 *  - 耗时不出现负值或重复累加（每次 complete 覆盖写入 duration_seconds）。
 *  - 重启后恢复任务状态（数据库持久化）。
 */
class LearningService
{
public:
    explicit LearningService(infra::Database &db);

    /// 开始学习某个任务（创建 study_record + 任务状态 → in_progress）。
    domain::AppError startTask(qint64 taskId, qint64 *outRecordId);

    /// 完成学习（设置耗时秒数 + 可选笔记 + 任务状态 → completed）。
    domain::AppError completeTask(qint64 taskId, int durationSeconds,
                                  const QString &note);

    /// 放弃/撤销学习：删除未完成 record + 任务状态回退 pending。
    /// 已完成任务拒绝放弃（不删记录、不改状态）；状态变更与记录删除在同一事务内完成。
    domain::AppError abandonTask(qint64 taskId);

    /// 今日任务列表。
    domain::AppError todayTasks(qint64 planId, QList<domain::DailyTask> *out);

    /// 学习记录查询。
    domain::AppError recordsByTask(qint64 taskId,
                                    QList<domain::StudyRecord> *out);
    domain::AppError recordsByPlan(qint64 planId,
                                    QList<domain::StudyRecord> *out);
    domain::AppError summary(qint64 subjectId, domain::LearningSummary *out);

private:
    infra::Database &m_db;   ///< 事务边界由 Service 统一控制（与仓储同一连接）
    infra::PlanRepository m_planRepo;
    infra::StudyRecordRepository m_recordRepo;
};

} // namespace application
} // namespace kf
