#include "Application/RelationService.h"
#include "Application/SubjectGuard.h"

#include <QHash>

#include "Domain/Parsing.h"

namespace kf
{
namespace application
{

RelationService::RelationService(infra::Database &db)
    : m_db(db)
    , m_knowledge(db)
    , m_resources(db)
    , m_repo(db)
    , m_extractor()
{
}

domain::AppError RelationService::detect(
    qint64 subjectId, const domain::RelationOptions &options,
    domain::RelationResult *out, int *newCount)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableSubject(m_db, subjectId);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("output result must not be null"));
    *out = domain::RelationResult{};
    if (newCount)
        *newCount = 0;

    QList<domain::KnowledgeNode> nodes;
    domain::AppError err = m_knowledge.listNodes(subjectId, &nodes);
    if (!err.isOk())
        return err;

    // 证据来源：该主题全部已清洗资料的片段（一次 JOIN 查询，按资源归组）。
    QHash<qint64, QList<domain::StoredSegment>> segmentsByResource;
    err = m_resources.listCleanedSegmentsBySubject(subjectId, &segmentsByResource);
    if (!err.isOk())
        return err;

    QList<domain::StoredSegment> segments;
    for (auto it = segmentsByResource.cbegin(); it != segmentsByResource.cend(); ++it)
        segments.append(it.value());

    domain::RelationResult extracted = m_extractor.extract(nodes, segments, options);

    infra::RelationRepository::UpsertStat stat;
    err = m_repo.upsert(subjectId, extracted.relations, &stat);
    if (!err.isOk())
        return err;

    extracted.notes.append(QStringLiteral("知识点 %1 个、片段 %2 条；新增 %3 条、更新 %4 条、"
                                          "受保护未改写 %5 条")
                               .arg(extracted.consideredNodes)
                               .arg(extracted.examinedSegments)
                               .arg(stat.inserted)
                               .arg(stat.updated)
                               .arg(stat.protectedCount));
    if (stat.protectedCount > 0)
    {
        extracted.notes.append(QStringLiteral(
            "%1 条关系已被用户确认/排除，本次未改写其结论").arg(stat.protectedCount));
    }
    if (newCount)
        *newCount = stat.inserted;

    // 返回库中全部 pending（含此前批次未审核的），与 B01/B02 的口径一致。
    err = m_repo.list(subjectId,
                      static_cast<int>(domain::RelationReviewStatus::Pending),
                      &out->relations);
    if (!err.isOk())
        return err;
    out->consideredNodes = extracted.consideredNodes;
    out->examinedSegments = extracted.examinedSegments;
    out->droppedLowConfidence = extracted.droppedLowConfidence;
    out->droppedNoDependencyCue = extracted.droppedNoDependencyCue;
    out->droppedCrossSubject = extracted.droppedCrossSubject;
    out->notes = extracted.notes;
    return domain::AppError::ok();
}

domain::AppError RelationService::list(
    qint64 subjectId, int statusFilter, QList<domain::KnowledgeRelation> *out)
{
    return m_repo.list(subjectId, statusFilter, out);
}

domain::AppError RelationService::listEvidence(
    qint64 relationId, QList<domain::RelationEvidence> *out)
{
    return m_repo.listEvidence(relationId, out);
}

domain::AppError RelationService::accept(qint64 relationId)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableRelation(m_db, relationId);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    domain::KnowledgeRelation relation;
    const domain::AppError found = m_repo.find(relationId, &relation);
    if (!found.isOk())
        return found;
    if (relation.reviewStatus == domain::RelationReviewStatus::Confirmed)
        return domain::AppError::ok(); // 幂等
    if (relation.reviewStatus == domain::RelationReviewStatus::Rejected)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("rejected relation cannot be accepted"));
    }
    return m_repo.setReview(relationId, domain::RelationReviewStatus::Confirmed,
                            infra::Database::nowIsoUtc());
}

domain::AppError RelationService::reject(qint64 relationId)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableRelation(m_db, relationId);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    domain::KnowledgeRelation relation;
    const domain::AppError found = m_repo.find(relationId, &relation);
    if (!found.isOk())
        return found;
    if (relation.reviewStatus == domain::RelationReviewStatus::Confirmed)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("confirmed relation cannot be rejected"));
    }
    if (relation.reviewStatus == domain::RelationReviewStatus::Rejected)
        return domain::AppError::ok(); // 幂等
    return m_repo.setReview(relationId, domain::RelationReviewStatus::Rejected,
                            infra::Database::nowIsoUtc());
}

domain::AppError RelationService::withdraw(qint64 relationId)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableRelation(m_db, relationId);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    domain::KnowledgeRelation relation;
    const domain::AppError found = m_repo.find(relationId, &relation);
    if (!found.isOk())
        return found;
    if (relation.reviewStatus == domain::RelationReviewStatus::Pending)
        return domain::AppError::ok(); // 幂等：本来就是待审
    if (relation.reviewStatus == domain::RelationReviewStatus::Rejected)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("rejected relation cannot be withdrawn"));
    }
    int affected = 0;
    const domain::AppError err = m_repo.resetToPending(relationId, &affected);
    if (!err.isOk())
        return err;
    if (affected <= 0)
    {
        return domain::AppError(domain::ErrorCode::NotFound,
                                QStringLiteral("relation %1 is no longer confirmed").arg(relationId));
    }
    return domain::AppError::ok();
}

} // namespace application
} // namespace kf
