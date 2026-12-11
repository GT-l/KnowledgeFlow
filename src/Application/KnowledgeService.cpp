#include "KnowledgeService.h"

#include <QHash>
#include <QSet>

namespace kf
{
namespace application
{

KnowledgeService::KnowledgeService(infra::Database &db)
    : m_repo(db)
{
}

domain::AppError KnowledgeService::list(qint64 subjectId, QList<domain::KnowledgeNode> *out)
{
    return m_repo.listNodes(subjectId, out);
}

domain::AppError KnowledgeService::find(qint64 id, domain::KnowledgeNode *out)
{
    return m_repo.findNode(id, out);
}

domain::AppError KnowledgeService::validateName(qint64 subjectId, const QString &name,
                                                qint64 excludeId)
{
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > 60)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("knowledge name must be 1-60 characters"));

    QList<domain::KnowledgeNode> nodes;
    const domain::AppError err = m_repo.listNodes(subjectId, &nodes);
    if (!err.isOk())
        return err;
    for (const domain::KnowledgeNode &node : nodes)
    {
        if (node.id != excludeId && node.name == trimmed)
            return domain::AppError(domain::ErrorCode::AlreadyExists,
                                    QStringLiteral("duplicate knowledge name: %1").arg(trimmed));
    }
    return domain::AppError::ok();
}

domain::AppError KnowledgeService::create(qint64 subjectId, const QString &name,
                                          const QString &description,
                                          const QString &content, qint64 *outId)
{
    const domain::AppError valid = validateName(subjectId, name, 0);
    if (!valid.isOk())
        return valid;
    return m_repo.createManual(subjectId, name.trimmed(), description, content, outId);
}

domain::AppError KnowledgeService::edit(qint64 id, const QString &name,
                                        const QString &description,
                                        const QString &content, int difficulty,
                                        int estimatedMinutes, int importance)
{
    domain::KnowledgeNode node;
    const domain::AppError found = m_repo.findNode(id, &node);
    if (!found.isOk())
        return found;
    if (node.reviewStatus == domain::KnowledgeReviewStatus::Merged)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("merged knowledge cannot be edited"));

    const domain::AppError valid = validateName(node.subjectId, name, id);
    if (!valid.isOk())
        return valid;
    return m_repo.updateNode(id, name.trimmed(), description, content, difficulty,
                             estimatedMinutes, importance);
}

domain::AppError KnowledgeService::confirm(qint64 id)
{
    return m_repo.confirm(id);
}

domain::AppError KnowledgeService::archive(qint64 id)
{
    return m_repo.archive(id);
}

domain::AppError KnowledgeService::merge(qint64 sourceId, qint64 targetId)
{
    return m_repo.merge(sourceId, targetId);
}

domain::AppError KnowledgeService::validateParent(qint64 id, qint64 parentId)
{
    domain::KnowledgeNode node;
    const domain::AppError found = m_repo.findNode(id, &node);
    if (!found.isOk())
        return found;
    if (parentId == 0)
        return domain::AppError::ok();
    if (parentId == id)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("self parent is not allowed"));

    // 先按 id 取父节点（不限主题），跨主题引用必须明确拒绝，而不是被当成"找不到"。
    domain::KnowledgeNode parentNode;
    const domain::AppError parentFound = m_repo.findNode(parentId, &parentNode);
    if (!parentFound.isOk())
        return parentFound;
    if (parentNode.subjectId != node.subjectId)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("cross-subject parent is not allowed"));
    if (parentNode.reviewStatus == domain::KnowledgeReviewStatus::Merged ||
        parentNode.reviewStatus == domain::KnowledgeReviewStatus::Archived)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("merged/archived node cannot be a parent"));
    }

    QList<domain::KnowledgeNode> nodes;
    const domain::AppError listed = m_repo.listNodes(node.subjectId, &nodes);
    if (!listed.isOk())
        return listed;

    QHash<qint64, domain::KnowledgeNode> byId;
    for (const domain::KnowledgeNode &item : nodes)
        byId.insert(item.id, item);

    QSet<qint64> visited;
    qint64 current = parentId;
    while (current > 0)
    {
        if (current == id)
            return domain::AppError(domain::ErrorCode::InvalidArgument,
                                    QStringLiteral("parent cycle is not allowed"));
        if (visited.contains(current))
            return domain::AppError(domain::ErrorCode::InvalidArgument,
                                    QStringLiteral("existing parent cycle detected"));
        visited.insert(current);
        if (!byId.contains(current))
            return domain::AppError(domain::ErrorCode::NotFound,
                                    QStringLiteral("parent node not found"));
        const domain::KnowledgeNode &parent = byId.value(current);
        if (parent.subjectId != node.subjectId)
            return domain::AppError(domain::ErrorCode::InvalidArgument,
                                    QStringLiteral("cross-subject parent is not allowed"));
        if (parent.reviewStatus == domain::KnowledgeReviewStatus::Merged ||
            parent.reviewStatus == domain::KnowledgeReviewStatus::Archived)
        {
            return domain::AppError(domain::ErrorCode::InvalidArgument,
                                    QStringLiteral("merged/archived node cannot be a parent"));
        }
        current = parent.parentId;
    }
    return domain::AppError::ok();
}

domain::AppError KnowledgeService::setParent(qint64 id, qint64 parentId)
{
    const domain::AppError valid = validateParent(id, parentId);
    if (!valid.isOk())
        return valid;
    return m_repo.setParent(id, parentId);
}

domain::AppError KnowledgeService::move(qint64 id, bool up)
{
    bool moved = false;
    const domain::AppError err = m_repo.moveSibling(id, up ? -1 : 1, &moved);
    if (!err.isOk())
        return err;
    if (!moved)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("already at the sibling boundary"));
    return domain::AppError::ok();
}

domain::AppError KnowledgeService::evidence(qint64 id,
                                            QList<domain::KnowledgeEvidence> *out)
{
    return m_repo.listEvidence(id, out);
}

} // namespace application
} // namespace kf
