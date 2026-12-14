#pragma once

#include <QList>

#include "Domain/AdaptivePlan.h"
#include "Domain/AppError.h"
#include "Domain/StudyPlan.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/MasteryRepository.h"
#include "Infrastructure/PlanRepository.h"
#include "Infrastructure/RelationRepository.h"
#include "Infrastructure/ReviewRepository.h"
#include "Infrastructure/SubjectRepository.h"

namespace kf
{
namespace application
{

/**
 * @brief B08 自适应计划 V2。
 *
 * 编排口径：
 *  - 输入来自真实库：B05 有效估时、B07 掌握度、B06 到期复习、B04 依赖图；
 *  - 预览只计算不落库；应用在单事务里删除未完成未锁定任务、写入新任务并留重排历史；
 *  - 已完成任务与用户锁定任务**永不删除**，历史记录（plan_revisions）只增不改；
 *  - 计划必须处于 active；已完成/已取消计划不重排。
 */
class AdaptivePlanService
{
public:
    explicit AdaptivePlanService(infra::Database &db);

    domain::AppError preview(qint64 planId, const domain::AdaptivePlanOptions &options,
                             domain::AdaptivePlanResult *out);
    domain::AppError apply(qint64 planId, const domain::AdaptivePlanOptions &options,
                           domain::AdaptivePlanResult *out, qint64 *revisionId = nullptr);
    domain::AppError listRevisions(qint64 planId, QList<domain::PlanRevision> *out);

private:
    /// C00：仅用于归档主题只读门禁（见 SubjectGuard.h）。
    infra::Database &m_db;
    domain::AppError buildInput(qint64 planId, domain::AdaptivePlanInput *out,
                                domain::StudyPlan *plan);

    infra::PlanRepository m_plans;
    infra::MasteryRepository m_mastery;
    infra::ReviewRepository m_reviews;
    infra::RelationRepository m_relations;
    infra::SubjectRepository m_subjects;
};

} // namespace application
} // namespace kf
