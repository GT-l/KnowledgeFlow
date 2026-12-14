#include "DuplicateService.h"
#include "Application/SubjectGuard.h"

#include "Infrastructure/DuplicateDetector.h"

namespace kf
{
namespace application
{

DuplicateService::DuplicateService(infra::Database &db)
    : m_db(db)
    , m_knowledgeRepo(db)
    , m_duplicates(db)
    , m_knowledge(db)
{
}

domain::AppError DuplicateService::detect(qint64 subjectId,
                                          const domain::DedupOptions &options,
                                          QList<domain::DuplicateCandidate> *out,
                                          int *newCount)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableSubject(m_db, subjectId);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    QList<domain::KnowledgeNode> nodes;
    const domain::AppError listed = m_knowledgeRepo.listNodes(subjectId, &nodes);
    if (!listed.isOk())
        return listed;

    const QList<domain::DuplicateCandidate> found = infra::DuplicateDetector::detect(nodes, options);
    int inserted = 0;
    const domain::AppError stored = m_duplicates.upsertSuggestions(subjectId, found, &inserted);
    if (!stored.isOk())
        return stored;
    if (newCount)
        *newCount = inserted;

    return m_duplicates.list(subjectId,
                             static_cast<int>(domain::DuplicateStatus::Suggested), out);
}

domain::AppError DuplicateService::list(qint64 subjectId, int statusFilter,
                                        QList<domain::DuplicateCandidate> *out)
{
    return m_duplicates.list(subjectId, statusFilter, out);
}

domain::AppError DuplicateService::reject(qint64 candidateId)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableDuplicate(m_db, candidateId);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    domain::DuplicateCandidate item;
    const domain::AppError found = m_duplicates.find(candidateId, &item);
    if (!found.isOk())
        return found;
    if (item.status != domain::DuplicateStatus::Suggested)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("only suggested duplicates can be rejected"));
    return m_duplicates.setReview(candidateId, domain::DuplicateStatus::Rejected,
                                  infra::Database::nowIsoUtc());
}

domain::AppError DuplicateService::accept(qint64 candidateId, qint64 *mergedIntoId)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableDuplicate(m_db, candidateId);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    domain::DuplicateCandidate item;
    const domain::AppError found = m_duplicates.find(candidateId, &item);
    if (!found.isOk())
        return found;
    if (item.status != domain::DuplicateStatus::Suggested)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("only suggested duplicates can be accepted"));

    domain::KnowledgeNode source;
    domain::KnowledgeNode target;
    const domain::AppError sourceFound = m_knowledge.find(item.sourceId, &source);
    if (!sourceFound.isOk())
        return sourceFound;
    const domain::AppError targetFound = m_knowledge.find(item.targetId, &target);
    if (!targetFound.isOk())
        return targetFound;
    if (source.subjectId != target.subjectId)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("cross-subject duplicate pair is invalid"));

    // FIX-03 F-13：合并 + 审核 + 历史回填四步必须在**同一事务**（同一连接）完成。
    // 旧实现四步分属 4 个事务：merge 成功而 markMerged 失败会留下无法收敛的中间态
    // （重复记录仍是 suggested、却有知识点已被合并）。现在任一步失败整体回滚，
    // 候选回到 suggested，可再次 accept（状态可收敛）。
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for accept"));
    infra::DbTransaction tx(db);
    if (!tx.isActive())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("accept BEGIN failed: %1").arg(tx.errorText()));

    const domain::AppError merged = m_knowledge.mergeInTransaction(db, item.sourceId, item.targetId);
    if (!merged.isOk())
        return merged; // 析构回滚

    const QString now = infra::Database::nowIsoUtc();
    const domain::AppError confirmed = m_duplicates.setReviewInTransaction(
        db, candidateId, domain::DuplicateStatus::Confirmed, now);
    if (!confirmed.isOk())
        return confirmed;
    const domain::AppError history = m_duplicates.markMergedInTransaction(
        db, candidateId, item.targetId, now);
    if (!history.isOk())
        return history;
    const domain::AppError resolved = m_duplicates.resolveAfterMergeInTransaction(
        db, item.sourceId, item.targetId, now);
    if (!resolved.isOk())
        return resolved;

    if (!tx.commit())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("accept commit failed: %1").arg(tx.errorText()));

    if (mergedIntoId)
        *mergedIntoId = item.targetId;
    return domain::AppError::ok();
}

} // namespace application
} // namespace kf
