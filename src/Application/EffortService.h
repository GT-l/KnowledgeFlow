#pragma once

#include <QList>

#include "Domain/AppError.h"
#include "Domain/Effort.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/EffortRepository.h"
#include "Infrastructure/SubjectRepository.h"

namespace kf
{
namespace application
{

/**
 * @brief B05 难度与工作量评估用例编排。
 *
 * 产品口径：
 *  - 只评估**已确认**且未合并未归档的知识点（候选点还没定稿，估时没有意义）；
 *  - 算法结果与人工覆盖**分开存**，人工覆盖不改写算法值，也不改 confidence；
 *  - 重跑评估只刷新算法列，用户改过的 user_* 原样保留（可对照两者的差异）；
 *  - 空主题返回明确说明，不返回「0 条」让调用方误以为是算法失败。
 */
class EffortService
{
public:
    explicit EffortService(infra::Database &db);

    domain::AppError recompute(qint64 subjectId, const domain::EffortOptions &options,
                               domain::EffortResult *out);
    domain::AppError list(qint64 subjectId, QList<domain::EffortEstimate> *out);
    domain::AppError find(qint64 knowledgeId, domain::EffortEstimate *out, bool *found);

    /// 人工覆盖（difficulty 必须 1–5、minutes 必须 1–1440；撤销覆盖用 clearOverride）。
    /// 必须先 recompute（评估行不存在时返回 NotFound，避免凭空改覆盖值）。
    domain::AppError override(qint64 knowledgeId, int difficulty, int minutes,
                              domain::EffortEstimate *out = nullptr);
    domain::AppError clearOverride(qint64 knowledgeId, domain::EffortEstimate *out = nullptr);

private:
    /// C00：仅用于归档主题只读门禁（见 SubjectGuard.h）。
    infra::Database &m_db;
    infra::EffortRepository m_repo;
    infra::SubjectRepository m_subjects;
};

} // namespace application
} // namespace kf
