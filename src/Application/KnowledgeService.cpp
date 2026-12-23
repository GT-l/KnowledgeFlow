#include "KnowledgeService.h"
#include "Application/SubjectGuard.h"

#include <QHash>
#include <QSet>

namespace kf
{
namespace application
{

KnowledgeService::KnowledgeService(infra::Database &db)
    : m_db(db), m_repo(db)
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
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableSubject(m_db, subjectId);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    domain::KnowledgeDraft draft;
    draft.subjectId = subjectId;
    draft.name = name;
    draft.description = description;
    draft.content = content;
    return create(draft, outId);
}

domain::AppError KnowledgeService::create(const domain::KnowledgeDraft &draft, qint64 *outId)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableSubject(m_db, draft.subjectId);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    if (outId)
        *outId = 0;
    const domain::AppError valid = validateName(draft.subjectId, draft.name, 0);
    if (!valid.isOk())
        return valid;
    // FIX-04 F-30：参数必须落在 schema 约束内，越界在业务层就拒绝（不落库）。
    if (!draft.hasValidMetrics())
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("difficulty 1-5 / minutes 1-1440 / importance 1-3"));
    }
    if (draft.parentId > 0)
    {
        domain::KnowledgeNode parent;
        const domain::AppError found = m_repo.findNode(draft.parentId, &parent);
        if (!found.isOk())
            return found;
        if (parent.subjectId != draft.subjectId)
        {
            return domain::AppError(domain::ErrorCode::InvalidArgument,
                                    QStringLiteral("parent node belongs to another subject"));
        }
        if (parent.reviewStatus == domain::KnowledgeReviewStatus::Merged
            || parent.reviewStatus == domain::KnowledgeReviewStatus::Archived)
        {
            return domain::AppError(domain::ErrorCode::InvalidArgument,
                                    QStringLiteral("merged/archived node cannot be a parent"));
        }
    }
    return m_repo.createManual(draft, outId);
}

domain::AppError KnowledgeService::edit(qint64 id, const QString &name,
                                        const QString &description,
                                        const QString &content, int difficulty,
                                        int estimatedMinutes, int importance)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableKnowledge(m_db, id);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    domain::KnowledgeNode node;
    const domain::AppError found = m_repo.findNode(id, &node);
    if (!found.isOk())
        return found;
    // 已合并 / 已归档的知识点不得编辑：
    // 旧实现只拦 Merged，而仓储的 UPDATE 会把 review_status 写成 confirmed，
    // 于是「编辑一次」就把归档静默撤销（FIX-05）。
    if (node.reviewStatus == domain::KnowledgeReviewStatus::Merged)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("merged knowledge cannot be edited"));
    if (node.reviewStatus == domain::KnowledgeReviewStatus::Archived)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("archived knowledge cannot be edited"));

    const domain::AppError valid = validateName(node.subjectId, name, id);
    if (!valid.isOk())
        return valid;

    // 编辑只改用户字段（Repository::updateNode 不再改写 review_status / source_type）。
    const domain::AppError updated =
        m_repo.updateNode(id, name.trimmed(), description, content, difficulty,
                          estimatedMinutes, importance);
    if (!updated.isOk())
        return updated;

    // 人工整理候选 = 一次**显式确认**（状态迁移只由确认/恢复动作触发）。
    // 这样算法重跑仍不会覆盖用户整理结果，同时编辑本身不改状态机。
    if (node.reviewStatus == domain::KnowledgeReviewStatus::Candidate)
        return m_repo.confirm(id);
    return domain::AppError::ok();
}

domain::AppError KnowledgeService::confirm(qint64 id)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableKnowledge(m_db, id);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    return m_repo.confirm(id);
}

domain::AppError KnowledgeService::confirmSelection(qint64 subjectId, const QList<qint64> &ids)
{
    infra::DbTransaction tx(m_db.acquireForCurrentThread());
    if (!tx.isActive())
        return domain::AppError(domain::ErrorCode::DatabaseError, tx.errorText());
    domain::AppError err = guard::requireWritableSubject(m_db, subjectId);
    if (!err.isOk())
        return err;
    for (qint64 id : ids)
    {
        domain::KnowledgeNode node;
        err = m_repo.findNode(id, &node);
        if (!err.isOk())
            return err;
        if (node.subjectId != subjectId || node.reviewStatus != domain::KnowledgeReviewStatus::Candidate)
            return domain::AppError(domain::ErrorCode::InvalidArgument,
                                    QStringLiteral("知识点已变化，请刷新后重新确认。"));
        err = m_repo.confirm(id);
        if (!err.isOk())
            return err;
    }
    if (!tx.commit())
        return domain::AppError(domain::ErrorCode::DatabaseError, tx.errorText());
    return domain::AppError::ok();
}

domain::AppError KnowledgeService::archive(qint64 id)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableKnowledge(m_db, id);
        if (!kfGuard.isOk())
            return kfGuard;
    }
    return m_repo.archive(id);
}

domain::AppError KnowledgeService::merge(qint64 sourceId, qint64 targetId)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableKnowledge(m_db, sourceId);
        if (!kfGuard.isOk())
            return kfGuard;
        const domain::AppError kfGuard2 = guard::requireWritableKnowledge(m_db, targetId);
        if (!kfGuard.isOk())
            return kfGuard2;
    }
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no sqlite connection for knowledge merge"));
    infra::DbTransaction tx(db);
    if (!tx.isActive())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("merge BEGIN failed: %1").arg(tx.errorText()));
    const domain::AppError err = mergeInTransaction(db, sourceId, targetId);
    if (!err.isOk())
        return err; // 析构回滚
    if (!tx.commit())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("merge commit failed: %1").arg(tx.errorText()));
    return domain::AppError::ok();
}

domain::AppError KnowledgeService::mergeInTransaction(const QSqlDatabase &db,
                                                       qint64 sourceId, qint64 targetId)
{
    domain::KnowledgeNode source;
    domain::KnowledgeNode target;
    const domain::AppError sourceFound = m_repo.findNode(sourceId, &source);
    if (!sourceFound.isOk())
        return sourceFound;
    const domain::AppError targetFound = m_repo.findNode(targetId, &target);
    if (!targetFound.isOk())
        return targetFound;
    if (source.subjectId != target.subjectId)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("cross-subject merge is not allowed"));

    // 合并会把 source 的子节点改挂到 target。若 target 本身在 source 的子树下，
    // 这一步会把 target.parent_id 指向自己（或让 target 挂在即将隐藏的节点下），
    // 形成环/孤儿子树。祖先合并进后代一律拒绝；后代合并进祖先是合法的。
    QSet<qint64> visited;
    qint64 current = target.parentId;
    while (current > 0)
    {
        if (current == sourceId)
            return domain::AppError(domain::ErrorCode::InvalidArgument,
                                    QStringLiteral("cannot merge an ancestor into its descendant"));
        if (visited.contains(current))
            return domain::AppError(domain::ErrorCode::InvalidArgument,
                                    QStringLiteral("existing parent cycle detected"));
        visited.insert(current);
        domain::KnowledgeNode parent;
        const domain::AppError err = m_repo.findNode(current, &parent);
        if (!err.isOk())
            return err;
        current = parent.parentId;
    }

    // FIX-03 F-13：在调用方事务连接上合并，不再自带事务。
    return m_repo.mergeInTransaction(db, sourceId, targetId);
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
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableKnowledge(m_db, id);
        if (!kfGuard.isOk())
            return kfGuard;
        const domain::AppError kfGuard2 = guard::requireWritableKnowledge(m_db, parentId > 0 ? parentId : id);
        if (!kfGuard.isOk())
            return kfGuard2;
    }
    const domain::AppError valid = validateParent(id, parentId);
    if (!valid.isOk())
        return valid;
    return m_repo.setParent(id, parentId);
}

domain::AppError KnowledgeService::setParentInTransaction(const QSqlDatabase &db, qint64 id,
                                                          qint64 parentId)
{
    const domain::AppError valid = validateParent(id, parentId);
    if (!valid.isOk())
        return valid;
    return m_repo.setParentInTransaction(db, id, parentId);
}

domain::AppError KnowledgeService::move(qint64 id, bool up)
{
    // C00：归档主题只读——写入门禁统一在 Application 层判定。
    {
        const domain::AppError kfGuard = guard::requireWritableKnowledge(m_db, id);
        if (!kfGuard.isOk())
            return kfGuard;
    }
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
