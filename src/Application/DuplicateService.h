#pragma once

#include <QList>

#include "Application/KnowledgeService.h"
#include "Domain/AppError.h"
#include "Domain/Dedup.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/DuplicateRepository.h"
#include "Infrastructure/KnowledgeRepository.h"

namespace kf
{
namespace application
{

/**
 * @brief B01 重复候选检测与人工审核编排。
 *
 * 产品纪律：算法只产生「可能重复」(suggested)；只有用户 accept 才执行合并，
 * 合并沿用 A08 的 KnowledgeService::merge（证据/子节点/关系迁移、来源标 merged），
 * 并在 knowledge_duplicates 留下 confirmed/merged 历史。reject 同一对不再被建议。
 */
class DuplicateService
{
public:
    explicit DuplicateService(infra::Database &db);

    /// 重新检测并落库；返回当前所有 suggested 候选（含此前未被审核的）。
    domain::AppError detect(qint64 subjectId, const domain::DedupOptions &options,
                            QList<domain::DuplicateCandidate> *out, int *newCount = nullptr);
    /// statusFilter < 0 表示全部状态。
    domain::AppError list(qint64 subjectId, int statusFilter,
                          QList<domain::DuplicateCandidate> *out);
    domain::AppError reject(qint64 candidateId);
    /// 用户确认重复：执行合并并回填 merged_into_id。
    domain::AppError accept(qint64 candidateId, qint64 *mergedIntoId = nullptr);

private:
    infra::Database &m_db;                  ///< FIX-03 F-13：accept 统一事务的连接来源
    infra::KnowledgeRepository m_knowledgeRepo;
    infra::DuplicateRepository m_duplicates;
    KnowledgeService m_knowledge;
};

} // namespace application
} // namespace kf
