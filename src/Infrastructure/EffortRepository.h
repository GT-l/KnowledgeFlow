#pragma once

#include <QList>

#include "Domain/AppError.h"
#include "Domain/Effort.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace infra
{

/**
 * @brief B05 难度/工作量评估仓储。
 *
 * 规则：
 *  - 算法结果写 knowledge_effort_estimates，且**永不覆盖** user_difficulty / user_minutes；
 *  - 人工覆盖只写 user_* 两列，算法列保持原值（可随时对照「算法说多少、人改成了多少」）；
 *  - 所有 SQL 走绑定参数；表结构由 schema v9 迁移建立。
 */
class EffortRepository
{
public:
    explicit EffortRepository(Database &db);

    /// 一次查询某主题下全部已确认知识点的评估事实（6 个子查询，避免 N+1）。
    AppError listFacts(qint64 subjectId, QList<domain::EffortFacts> *out);

    AppError find(qint64 knowledgeId, domain::EffortEstimate *out, bool *found);
    AppError listBySubject(qint64 subjectId, QList<domain::EffortEstimate> *out);

    /// 写入/更新算法评估结果；已存在的人工值保持不变。
    AppError upsertAlgorithm(const domain::EffortEstimate &estimate);

    /// 人工覆盖：difficulty / minutes 传 0 表示清除对应字段。
    AppError setOverride(qint64 knowledgeId, int difficulty, int minutes);

private:
    Database &m_db;
};

} // namespace infra
} // namespace kf
