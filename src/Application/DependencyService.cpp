#include "Application/DependencyService.h"

namespace kf
{
namespace application
{

DependencyService::DependencyService(infra::Database &db)
    : m_subjects(db)
    , m_knowledge(db)
    , m_relations(db)
    , m_relationService(db)
{
}

domain::AppError DependencyService::build(
    qint64 subjectId, const domain::DependencyOptions &options,
    domain::DependencyGraph *out)
{
    if (!out)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("output dependency graph must not be null"));
    }
    *out = domain::DependencyGraph{};

    domain::Subject subject;
    const domain::AppError subjectError = m_subjects.findById(subjectId, &subject);
    if (!subjectError.isOk())
        return subjectError;

    QList<domain::KnowledgeNode> nodes;
    domain::AppError err = m_knowledge.listNodes(subjectId, &nodes);
    if (!err.isOk())
        return err;

    // 关系取全部状态：准入由构建器判定，待确认数量要如实回报给用户。
    QList<domain::KnowledgeRelation> relations;
    err = m_relations.list(subjectId, -1, &relations);
    if (!err.isOk())
        return err;

    infra::DependencyGraphBuilder builder(options);
    *out = builder.build(subjectId, nodes, relations);
    if (nodes.isEmpty())
    {
        out->notes.prepend(QStringLiteral(
            "该主题还没有知识点，先添加或抽取知识点才能排出学习顺序"));
    }
    return domain::AppError::ok();
}

domain::AppError DependencyService::excludeRelation(qint64 relationId, bool *withdrawnFirst)
{
    if (withdrawnFirst)
        *withdrawnFirst = false;
    if (relationId <= 0)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("relation id must be positive"));
    }

    domain::KnowledgeRelation relation;
    const domain::AppError found = m_relations.find(relationId, &relation);
    if (!found.isOk())
        return found;

    if (relation.reviewStatus == domain::RelationReviewStatus::Confirmed)
    {
        const domain::AppError withdrawn = m_relationService.withdraw(relationId);
        if (!withdrawn.isOk())
            return withdrawn;
        if (withdrawnFirst)
            *withdrawnFirst = true;
    }
    return m_relationService.reject(relationId);
}

} // namespace application
} // namespace kf
