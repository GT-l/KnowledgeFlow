#pragma once

#include <QList>

#include "Domain/AppError.h"
#include "Domain/Relation.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace infra
{

/**
 * @brief B03 知识关系仓储（knowledge_relations + relation_evidence，schema v8）。
 *
 * 保护语义与 B01/B02 一致：
 *  - 用户手工建立（source_type='user'）或已审核（confirmed/rejected）的关系
 *    不被算法重跑改写；
 *  - 自动关系一律 source_type='auto' + review_status='pending'，
 *    只有用户确认后才可进入严格学习依赖（B04 的判定前提）；
 *  - 证据与关系写入在同一事务内，避免出现「有关系、无证据」的悬挂行。
 */
class RelationRepository
{
public:
    struct UpsertStat
    {
        int inserted = 0;
        int updated = 0;
        int protectedCount = 0;
    };

    explicit RelationRepository(Database &db);

    AppError upsert(qint64 subjectId, const QList<domain::KnowledgeRelation> &items,
                    UpsertStat *stat);
    /// statusFilter < 0 表示不过滤。
    AppError list(qint64 subjectId, int statusFilter,
                  QList<domain::KnowledgeRelation> *out);
    AppError find(qint64 id, domain::KnowledgeRelation *out);
    AppError listEvidence(qint64 relationId, QList<domain::RelationEvidence> *out);
    AppError countByStatus(qint64 subjectId, const QString &status, int *out);
    AppError setReview(qint64 id, domain::RelationReviewStatus status,
                       const QString &reviewedAt);
    /**
     * @brief B04 冲突修复：把已确认关系退回 pending（取消确认）。
     *
     * 只影响 `review_status='confirmed'` 的行；已排除（rejected）的关系不退，
     * 避免「确认 → 排除 → 又变回待审」的来回洗状态。
     */
    AppError resetToPending(qint64 id, int *affected);

private:
    AppError replaceEvidence(const QSqlDatabase &db, qint64 relationId,
                             const QList<domain::RelationEvidence> &evidence);

    Database &m_db;
};

} // namespace infra
} // namespace kf
