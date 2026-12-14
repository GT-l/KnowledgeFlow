#include "DuplicateService.h"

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

    const domain::AppError merged = m_knowledge.merge(item.sourceId, item.targetId);
    if (!merged.isOk())
        return merged;

    const QString now = infra::Database::nowIsoUtc();
    const domain::AppError confirmed = m_duplicates.setReview(
        candidateId, domain::DuplicateStatus::Confirmed, now);
    if (!confirmed.isOk())
        return confirmed;
    const domain::AppError history = m_duplicates.markMerged(candidateId, item.targetId, now);
    if (!history.isOk())
        return history;
    const domain::AppError resolved = m_duplicates.resolveAfterMerge(
        item.sourceId, item.targetId, now);
    if (!resolved.isOk())
        return resolved;

    if (mergedIntoId)
        *mergedIntoId = item.targetId;
    return domain::AppError::ok();
}

} // namespace application
} // namespace kf
