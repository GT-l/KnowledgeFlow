#pragma once

#include <QList>
#include <QString>

#include <memory>

#include "Domain/AppError.h"
#include "Domain/GenerationTask.h"
#include "Domain/Llm.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/GenerationTaskRepository.h"

namespace kf
{
namespace application
{

/**
 * @brief E12-R-B：课程内容生产的唯一编排层（Application 层）。
 *
 * 把「知识树 → 课程组织 → 内容生成 → 质量验证 → 持久化 → 每日计划」串成一条唯一生产链。
 * UI 只调用本服务；不允许 UI 直接调用底层 Repository 或同时启动旧 LessonGenerationJob。
 *
 * 幂等/防重复：
 *  - UNIQUE(subject_id, stage) + hasActive()：同主题不可并发重复入队；
 *  - 已有 ready 课时且非 force 时跳过课程重建与内容重生成；
 *  - 用户修改过的课时由 CurriculumRepository 保护，不覆盖；
 *  - 已有课程计划时不重复建计划（除非 force）。
 *
 * 状态机：enqueue(pending) → generating(按阶段推进进度) → completed | needs_retry | failed。
 * 失败保留已完成阶段，markFailed 按 retryCount 决定 NeedsRetry / Failed。
 *
 * 本服务为同步实现，供后台 Job 在工作线程调用；UI 线程零阻塞。
 */
class GenerationOrchestrator
{
public:
    explicit GenerationOrchestrator(infra::Database &db,
                                    std::shared_ptr<domain::ISemanticEnhancer> enhancer = nullptr);

    static QString algorithmVersion();

    /// 唯一入口：为某主题执行完整生产链（可重入，幂等）。
    /// 返回 ok 仅表示编排执行完成（可能部分阶段降级，详见 report.notes）；
    /// 任何致命错误返回 AppError 并由调用方 markFailed。
    domain::AppError generate(qint64 subjectId,
                              const domain::GenerationOptions &options,
                              domain::GenerationReport *report = nullptr);

    /// 入队 + 立即执行（供 UI 直接调用；实际应在 Job 工作线程中调用 generate）。
    domain::AppError enqueue(qint64 subjectId, const domain::GenerationOptions &options,
                             qint64 *outTaskId);

    /// 读取某主题编排任务状态（UI 显示真实状态/进度/失败原因）。
    domain::AppError statusFor(qint64 subjectId, infra::GenerationTaskRepository::TaskRow *out) const;

    /// 重启恢复：返回所有需要续跑的主题 id（pending/generating/needs_retry）。
    domain::AppError recoverableSubjects(QList<qint64> *out) const;

    /// 是否有未完成编排任务（防重复触发 UI 按钮）。
    domain::AppError hasActive(qint64 subjectId, bool *out) const;

private:
    /// 阶段 1：课程组织。已有 ready 课时则跳过；否则从知识树+DAG 规划并落库。
    domain::AppError ensureCurriculum(qint64 subjectId, const domain::GenerationOptions &options,
                                      domain::GenerationReport *report, bool *built);

    /// 阶段 2：内容生成（内部已含最低可学性门槛验证）。
    domain::AppError ensureContent(qint64 subjectId, const domain::GenerationOptions &options,
                                   domain::GenerationReport *report);

    /// 阶段 3：每日计划。已有计划则跳过（防重复）。
    domain::AppError ensurePlan(qint64 subjectId, const domain::GenerationOptions &options,
                                domain::GenerationReport *report);

    infra::Database &m_db;
    std::shared_ptr<domain::ISemanticEnhancer> m_enhancer;
};

} // namespace application
} // namespace kf
