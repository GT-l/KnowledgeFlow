#include "KnowledgeRepository.h"

#include <QPair>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace kf
{
namespace infra
{

namespace
{

AppError sqlError(const QString &stage, const QSqlError &error)
{
    return AppError(ErrorCode::DatabaseError,
                    QStringLiteral("%1 failed: %2").arg(stage, error.text()));
}

int clampedDifficulty(const domain::KnowledgeCandidate &candidate)
{
    return qBound(1, candidate.difficulty, 5);
}

int clampedImportance(const domain::KnowledgeCandidate &candidate)
{
    return qBound(1, candidate.importance, 3);
}

int clampedMinutes(const domain::KnowledgeCandidate &candidate)
{
    return qBound(1, candidate.estimatedMinutes, 1440);
}

QVariant nonNullText(const QString &text)
{
    return QVariant(text.isEmpty() ? QStringLiteral("") : text);
}

/// 统计与某知识点相关的关系行数（合并前后核对用；查询失败返回 -1）。
int countRelations(QSqlDatabase db, qint64 nodeId)
{
    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "SELECT count(*) FROM knowledge_relations "
            "WHERE source_knowledge_id=:n OR target_knowledge_id=:n")))
        return -1;
    q.bindValue(QStringLiteral(":n"), nodeId);
    if (!q.exec() || !q.next())
        return -1;
    return q.value(0).toInt();
}

/// 来源标记优先级：人工 > 规则 > 算法（关系冲突合并时保留更强的来源）。
int sourceTypePriority(const QString &sourceType)
{
    if (sourceType == QLatin1String("user"))
        return 3;
    if (sourceType == QLatin1String("rule"))
        return 2;
    if (sourceType == QLatin1String("auto"))
        return 1;
    return 0;
}

/// 审核状态优先级：已确认 > 待复核 > 已排除。
int reviewStatusPriority(const QString &status)
{
    if (status == QLatin1String("confirmed"))
        return 3;
    if (status == QLatin1String("pending"))
        return 2;
    if (status == QLatin1String("rejected"))
        return 1;
    return 0;
}

/// FIX-02 F-09：关系迁到目标后的审核状态。
/// 算法来源（auto / rule）迁为 pending 待复核；人工来源保持原审核结论。
QString migratedReviewStatus(const QString &sourceType, const QString &reviewStatus)
{
    if (sourceType == QLatin1String("user"))
        return reviewStatus.isEmpty() ? QStringLiteral("pending") : reviewStatus;
    return QStringLiteral("pending");
}

} // namespace

KnowledgeRepository::KnowledgeRepository(Database &db)
    : m_db(db)
{
}

AppError KnowledgeRepository::findCandidateByName(qint64 subjectId,
                                                   const QString &name,
                                                   const QString &sourceType,
                                                   qint64 *outId,
                                                   QString *outReviewStatus,
                                                   QString *outSourceType)
{
    if (outId)
        *outId = 0;
    if (outReviewStatus)
        outReviewStatus->clear();
    if (outSourceType)
        outSourceType->clear();

    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for knowledge"));
    }

    QString sql = QStringLiteral(
        "SELECT id,review_status,source_type FROM knowledge_points "
        "WHERE subject_id=:s AND name=:n");
    if (!sourceType.isEmpty())
        sql += QStringLiteral(" AND source_type=:st");
    sql += QStringLiteral(" ORDER BY id LIMIT 1");

    QSqlQuery q(db);
    if (!q.prepare(sql))
        return sqlError(QStringLiteral("prepare find candidate by name"), q.lastError());
    q.bindValue(QStringLiteral(":s"), subjectId);
    q.bindValue(QStringLiteral(":n"), name);
    if (!sourceType.isEmpty())
        q.bindValue(QStringLiteral(":st"), sourceType);
    if (!q.exec())
        return sqlError(QStringLiteral("find candidate by name"), q.lastError());
    if (q.next())
    {
        if (outId)
            *outId = q.value(QStringLiteral("id")).toLongLong();
        if (outReviewStatus)
            *outReviewStatus = q.value(QStringLiteral("review_status")).toString();
        if (outSourceType)
            *outSourceType = q.value(QStringLiteral("source_type")).toString();
    }
    return AppError::ok();
}

AppError KnowledgeRepository::replaceEvidence(
    qint64 knowledgeId, const QString &algorithm,
    const QList<domain::CandidateEvidence> &evidence)
{
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for knowledge"));
    }

    DbTransaction tx(db);
    if (!tx.isActive())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("replace evidence BEGIN failed: %1").arg(tx.errorText()));
    const AppError err = replaceEvidenceInTransaction(db, knowledgeId, algorithm, evidence);
    if (!err.isOk())
        return err;
    if (!tx.commit())
        return sqlError(QStringLiteral("commit evidence"), QSqlError(tx.errorText()));
    return AppError::ok();
}

AppError KnowledgeRepository::replaceEvidenceInTransaction(
    const QSqlDatabase &db, qint64 knowledgeId, const QString &algorithm,
    const QList<domain::CandidateEvidence> &evidence)
{
    QSqlQuery q(db);
    // 只删除同一算法生成的证据，避免将来误删用户手工添加的证据。
    if (!q.prepare(QStringLiteral(
            "DELETE FROM knowledge_sources WHERE knowledge_id=:k AND algorithm=:a")))
    {
        return sqlError(QStringLiteral("prepare delete evidence"), q.lastError());
    }
    q.bindValue(QStringLiteral(":k"), knowledgeId);
    q.bindValue(QStringLiteral(":a"), nonNullText(algorithm));
    if (!q.exec())
        return sqlError(QStringLiteral("delete evidence"), q.lastError());

    for (const domain::CandidateEvidence &item : evidence)
    {
        if (!q.prepare(QStringLiteral(
                "INSERT INTO knowledge_sources "
                "(knowledge_id,resource_id,segment_id,evidence_text,evidence_start,"
                "evidence_end,relation_type,origin_type,weight,algorithm) "
                "VALUES (:k,:r,:s,:t,:st,:en,:rel,:ot,:w,:alg)")))
        {
            return sqlError(QStringLiteral("prepare insert evidence"), q.lastError());
        }
        q.bindValue(QStringLiteral(":k"), knowledgeId);
        // E11-E：无资料 id（0）的发现证据写 NULL，避免外键指向不存在的 resource 0。
        q.bindValue(QStringLiteral(":r"),
                    item.resourceId > 0 ? QVariant(item.resourceId) : QVariant());
        q.bindValue(QStringLiteral(":s"), item.segmentId > 0 ? QVariant(item.segmentId) : QVariant());
        q.bindValue(QStringLiteral(":t"), nonNullText(item.evidenceText));
        q.bindValue(QStringLiteral(":st"), item.evidenceStart);
        q.bindValue(QStringLiteral(":en"), item.evidenceEnd);
        q.bindValue(QStringLiteral(":rel"), nonNullText(item.relationType));
        q.bindValue(QStringLiteral(":ot"),
                    item.originType.isEmpty() ? QStringLiteral("source_quote") : item.originType);
        q.bindValue(QStringLiteral(":w"), item.weight);
        q.bindValue(QStringLiteral(":alg"), nonNullText(algorithm));
        if (!q.exec())
            return sqlError(QStringLiteral("insert evidence"), q.lastError());
    }

    // 事务边界由调用方控制（replaceEvidence 或 upsertCandidate）。
    return AppError::ok();
}

AppError KnowledgeRepository::upsertCandidate(qint64 subjectId,
                                              const domain::KnowledgeCandidate &candidate,
                                              UpsertOutcome *outOutcome, qint64 *outId)
{
    if (outOutcome)
        *outOutcome = UpsertOutcome::Created;
    if (outId)
        *outId = 0;

    if (subjectId <= 0 || candidate.name.isEmpty())
    {
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("candidate requires subjectId and name"));
    }

    // 先找同名**自动**候选；找不到再找同名**人工**知识点（保护，不得覆盖或重复创建）。
    qint64 existingId = 0;
    QString reviewStatus;
    QString sourceType;
    const AppError findError = findCandidateByName(subjectId, candidate.name,
                                                   QStringLiteral("auto"), &existingId,
                                                   &reviewStatus, &sourceType);
    if (!findError.isOk())
        return findError;

    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for knowledge"));
    }

    const QString now = Database::nowIsoUtc();

    if (existingId > 0 && reviewStatus != QStringLiteral("candidate"))
    {
        // 用户已确认 / 已合并 / 已归档：算法不得覆盖。
        if (outOutcome)
            *outOutcome = UpsertOutcome::Protected;
        if (outId)
            *outId = existingId;
        return AppError::ok();
    }

    if (existingId <= 0)
    {
        // 同名人工知识点（用户自建或已确认）→ 受保护，不重复创建自动候选。
        qint64 manualId = 0;
        QString manualStatus;
        QString manualSource;
        const AppError manualError = findCandidateByName(subjectId, candidate.name,
                                                         QString(), &manualId,
                                                         &manualStatus, &manualSource);
        if (!manualError.isOk())
            return manualError;
        if (manualId > 0)
        {
            if (outOutcome)
                *outOutcome = UpsertOutcome::Protected;
            if (outId)
                *outId = manualId;
            return AppError::ok();
        }
    }

    if (existingId > 0)
    {
        // FIX-04 F-24：知识点写入与全部证据必须同一事务，避免出现「零证据候选」。
        DbTransaction tx(db);
        if (!tx.isActive())
        {
            return AppError(ErrorCode::DatabaseError,
                            QStringLiteral("upsert candidate BEGIN failed: %1").arg(tx.errorText()));
        }
        QSqlQuery q(db);
        // E10：带父节点的候选（条目结构展开的知识点树）只在当前无父节点时补挂，
        // 不覆盖用户通过界面手工调整过的层级。
        const bool bindParent = candidate.parentId > 0;
        const QString updateSql =
            bindParent
                ? QStringLiteral(
                      "UPDATE knowledge_points SET description=:d, "
                      "content=CASE WHEN :c1<>'' THEN :c2 ELSE content END, "
                      "keywords=:kw, algorithm=:alg, "
                      "algorithm_version=:av, score=:sc, confidence=:cf, difficulty=:diff, "
                      "estimated_minutes=:mins, importance=:imp, content_origin=:co, "
                      "parent_id=COALESCE(parent_id,:p), updated_at=:ts WHERE id=:id")
                : QStringLiteral(
                      "UPDATE knowledge_points SET description=:d, "
                      "content=CASE WHEN :c1<>'' THEN :c2 ELSE content END, "
                      "keywords=:kw, algorithm=:alg, "
                      "algorithm_version=:av, score=:sc, confidence=:cf, difficulty=:diff, "
                      "estimated_minutes=:mins, importance=:imp, content_origin=:co, "
                      "updated_at=:ts WHERE id=:id");
        if (!q.prepare(updateSql))
        {
            return sqlError(QStringLiteral("prepare update candidate"), q.lastError());
        }
        q.bindValue(QStringLiteral(":d"), nonNullText(candidate.summary));
        q.bindValue(QStringLiteral(":c1"), nonNullText(candidate.content));
        q.bindValue(QStringLiteral(":c2"), nonNullText(candidate.content));
        q.bindValue(QStringLiteral(":kw"), nonNullText(candidate.keywords.join(QLatin1Char(','))));
        q.bindValue(QStringLiteral(":alg"), nonNullText(candidate.algorithm));
        q.bindValue(QStringLiteral(":av"), nonNullText(candidate.algorithmVersion));
        q.bindValue(QStringLiteral(":sc"), candidate.score);
        q.bindValue(QStringLiteral(":cf"), candidate.confidence);
        q.bindValue(QStringLiteral(":diff"), clampedDifficulty(candidate));
        q.bindValue(QStringLiteral(":mins"), clampedMinutes(candidate));
        q.bindValue(QStringLiteral(":imp"), clampedImportance(candidate));
        q.bindValue(QStringLiteral(":co"), nonNullText(candidate.contentOrigin));
        q.bindValue(QStringLiteral(":ts"), now);
        q.bindValue(QStringLiteral(":id"), existingId);
        if (bindParent)
            q.bindValue(QStringLiteral(":p"),
                        candidate.parentId > 0 ? QVariant(candidate.parentId) : QVariant());
        if (!q.exec())
            return sqlError(QStringLiteral("update candidate"), q.lastError());

        const AppError evidenceError =
            replaceEvidenceInTransaction(db, existingId, candidate.algorithm, candidate.evidence);
        if (!evidenceError.isOk())
            return evidenceError;
        if (!tx.commit())
            return sqlError(QStringLiteral("commit upsert candidate"), QSqlError(tx.errorText()));

        if (outOutcome)
            *outOutcome = UpsertOutcome::Updated;
        if (outId)
            *outId = existingId;
        return AppError::ok();
    }

    // FIX-04 F-24：新建候选也把「知识点写入 + 全部证据」纳入一个事务；
    // 证据写失败时知识点不得落库（不产生零证据候选）。
    DbTransaction tx(db);
    if (!tx.isActive())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("insert candidate BEGIN failed: %1").arg(tx.errorText()));
    }
    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "INSERT INTO knowledge_points "
            "(subject_id,parent_id,name,description,content,difficulty,estimated_minutes,"
            "importance,review_status,keywords,algorithm,algorithm_version,score,confidence,"
            "source_type,content_origin,created_at,updated_at) "
            "VALUES (:s,:p,:n,:d,:c,:diff,:mins,:imp,'candidate',:kw,:alg,:av,:sc,:cf,'auto',"
            ":co,:ts,:ts)")))
    {
        return sqlError(QStringLiteral("prepare insert candidate"), q.lastError());
    }
    q.bindValue(QStringLiteral(":s"), subjectId);
    q.bindValue(QStringLiteral(":p"),
                candidate.parentId > 0 ? QVariant(candidate.parentId) : QVariant());
    q.bindValue(QStringLiteral(":n"), nonNullText(candidate.name));
    q.bindValue(QStringLiteral(":d"), nonNullText(candidate.summary));
    q.bindValue(QStringLiteral(":c"), nonNullText(candidate.content));
    q.bindValue(QStringLiteral(":kw"), nonNullText(candidate.keywords.join(QLatin1Char(','))));
    q.bindValue(QStringLiteral(":alg"), nonNullText(candidate.algorithm));
    q.bindValue(QStringLiteral(":av"), nonNullText(candidate.algorithmVersion));
    q.bindValue(QStringLiteral(":sc"), candidate.score);
    q.bindValue(QStringLiteral(":cf"), candidate.confidence);
    q.bindValue(QStringLiteral(":diff"), clampedDifficulty(candidate));
    q.bindValue(QStringLiteral(":mins"), clampedMinutes(candidate));
    q.bindValue(QStringLiteral(":imp"), clampedImportance(candidate));
    q.bindValue(QStringLiteral(":co"), nonNullText(candidate.contentOrigin));
    q.bindValue(QStringLiteral(":ts"), now);
    if (!q.exec())
        return sqlError(QStringLiteral("insert candidate"), q.lastError());

    const qint64 knowledgeId = q.lastInsertId().toLongLong();
    const AppError evidenceError =
        replaceEvidenceInTransaction(db, knowledgeId, candidate.algorithm, candidate.evidence);
    if (!evidenceError.isOk())
        return evidenceError;
    if (!tx.commit())
        return sqlError(QStringLiteral("commit insert candidate"), QSqlError(tx.errorText()));

    if (outOutcome)
        *outOutcome = UpsertOutcome::Created;
    if (outId)
        *outId = knowledgeId;
    return AppError::ok();
}

AppError KnowledgeRepository::removeEmptyDiscoveryNodes(qint64 subjectId, int *removed)
{
    if (removed)
        *removed = 0;
    if (subjectId <= 0)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("subjectId must be positive"));
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for knowledge"));
    }
    // 旧版知识发现只留下「知识发现候选（任务主题：…）」这类空壳标题（无正文），
    // 重新生成时清掉它们，避免旧碎片污染新的知识体系；有正文/用户编辑过的点一律保留。
    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "DELETE FROM knowledge_points WHERE subject_id=:s AND content='' "
            "AND review_status='candidate' AND source_type='auto' "
            "AND (description LIKE '知识发现候选%' OR description LIKE '来自知识发现任务%') "
            "AND (algorithm LIKE 'e11-%' OR algorithm LIKE 'e10-%')")))
    {
        return sqlError(QStringLiteral("prepare remove empty discovery nodes"), q.lastError());
    }
    q.bindValue(QStringLiteral(":s"), subjectId);
    if (!q.exec())
        return sqlError(QStringLiteral("remove empty discovery nodes"), q.lastError());
    if (removed)
        *removed = q.numRowsAffected();
    return AppError::ok();
}

AppError KnowledgeRepository::listCandidates(qint64 subjectId,
                                             QList<domain::KnowledgeCandidate> *out)
{
    if (out)
        out->clear();
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for knowledge"));
    }

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "SELECT id,name,description,keywords,algorithm,algorithm_version,score,confidence "
            "FROM knowledge_points WHERE subject_id=:s AND source_type='auto' "
            "ORDER BY score DESC, name ASC")))
    {
        return sqlError(QStringLiteral("prepare list candidates"), q.lastError());
    }
    q.bindValue(QStringLiteral(":s"), subjectId);
    if (!q.exec())
        return sqlError(QStringLiteral("list candidates"), q.lastError());

    QList<qint64> ids;
    while (q.next())
    {
        if (!out)
            continue;
        domain::KnowledgeCandidate candidate;
        candidate.name = q.value(QStringLiteral("name")).toString();
        candidate.summary = q.value(QStringLiteral("description")).toString();
        const QString keywords = q.value(QStringLiteral("keywords")).toString();
        if (!keywords.isEmpty())
            candidate.keywords = keywords.split(QLatin1Char(','), Qt::SkipEmptyParts);
        candidate.algorithm = q.value(QStringLiteral("algorithm")).toString();
        candidate.algorithmVersion = q.value(QStringLiteral("algorithm_version")).toString();
        candidate.score = q.value(QStringLiteral("score")).toDouble();
        candidate.confidence = q.value(QStringLiteral("confidence")).toDouble();
        out->append(candidate);
        ids.append(q.value(QStringLiteral("id")).toLongLong());
    }

    // FIX-05 F-38：证据改为一次 `IN (...)` 批量取回后按 knowledge_id 分组回填，
    // 不再「每个候选查一次」（旧实现 N 个候选 → N 次查询）。
    if (out && !ids.isEmpty())
    {
        QStringList placeholders;
        placeholders.reserve(ids.size());
        for (int i = 0; i < ids.size(); ++i)
            placeholders << QStringLiteral(":k%1").arg(i);

        QSqlQuery evidenceQuery(db);
        if (!evidenceQuery.prepare(QStringLiteral(
                "SELECT knowledge_id,resource_id,segment_id,evidence_text,evidence_start,"
                "evidence_end,weight FROM knowledge_sources WHERE knowledge_id IN (%1) "
                "ORDER BY knowledge_id, weight DESC, id")
                .arg(placeholders.join(QLatin1Char(',')))))
        {
            return sqlError(QStringLiteral("prepare list evidence batch"), evidenceQuery.lastError());
        }
        for (int i = 0; i < ids.size(); ++i)
            evidenceQuery.bindValue(QStringLiteral(":k%1").arg(i), ids.at(i));
        if (!evidenceQuery.exec())
            return sqlError(QStringLiteral("list evidence batch"), evidenceQuery.lastError());

        QHash<qint64, int> rowOf;
        rowOf.reserve(ids.size());
        for (int i = 0; i < ids.size(); ++i)
            rowOf.insert(ids.at(i), i);

        while (evidenceQuery.next())
        {
            const qint64 knowledgeId = evidenceQuery.value(QStringLiteral("knowledge_id")).toLongLong();
            const auto row = rowOf.constFind(knowledgeId);
            if (row == rowOf.constEnd())
                continue;
            domain::CandidateEvidence item;
            item.resourceId = evidenceQuery.value(QStringLiteral("resource_id")).toLongLong();
            item.segmentId = evidenceQuery.value(QStringLiteral("segment_id")).toLongLong();
            item.evidenceText = evidenceQuery.value(QStringLiteral("evidence_text")).toString();
            item.evidenceStart = evidenceQuery.value(QStringLiteral("evidence_start")).toInt();
            item.evidenceEnd = evidenceQuery.value(QStringLiteral("evidence_end")).toInt();
            item.weight = evidenceQuery.value(QStringLiteral("weight")).toDouble();
            (*out)[row.value()].evidence.append(item);
        }
    }

    return AppError::ok();
}

AppError KnowledgeRepository::countBySubject(qint64 subjectId, int *out)
{
    if (out)
        *out = 0;
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for knowledge"));
    }

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral("SELECT COUNT(*) FROM knowledge_points WHERE subject_id=:s")))
        return sqlError(QStringLiteral("prepare count knowledge"), q.lastError());
    q.bindValue(QStringLiteral(":s"), subjectId);
    if (!q.exec())
        return sqlError(QStringLiteral("count knowledge"), q.lastError());
    if (q.next() && out)
        *out = q.value(0).toInt();
    return AppError::ok();
}

AppError KnowledgeRepository::countByReviewStatus(qint64 subjectId, const QString &status,
                                                  int *out)
{
    if (out)
        *out = 0;
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for knowledge"));
    }

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "SELECT COUNT(*) FROM knowledge_points WHERE subject_id=:s AND review_status=:st")))
    {
        return sqlError(QStringLiteral("prepare count knowledge by status"), q.lastError());
    }
    q.bindValue(QStringLiteral(":s"), subjectId);
    q.bindValue(QStringLiteral(":st"), status);
    if (!q.exec())
        return sqlError(QStringLiteral("count knowledge by status"), q.lastError());
    if (q.next() && out)
        *out = q.value(0).toInt();
    return AppError::ok();
}

namespace
{

void fillNode(const QSqlQuery &q, domain::KnowledgeNode *node)
{
    node->id = q.value(QStringLiteral("id")).toLongLong();
    node->subjectId = q.value(QStringLiteral("subject_id")).toLongLong();
    node->parentId = q.value(QStringLiteral("parent_id")).toLongLong(); // NULL → 0
    node->name = q.value(QStringLiteral("name")).toString();
    node->description = q.value(QStringLiteral("description")).toString();
    node->content = q.value(QStringLiteral("content")).toString();
    node->difficulty = q.value(QStringLiteral("difficulty")).toInt();
    node->estimatedMinutes = q.value(QStringLiteral("estimated_minutes")).toInt();
    node->importance = q.value(QStringLiteral("importance")).toInt();
    node->reviewStatus = domain::knowledgeReviewStatusFromString(
        q.value(QStringLiteral("review_status")).toString());
    const QString keywords = q.value(QStringLiteral("keywords")).toString();
    node->keywords = keywords.isEmpty()
                         ? QStringList()
                         : keywords.split(QLatin1Char(','), Qt::SkipEmptyParts);
    node->algorithm = q.value(QStringLiteral("algorithm")).toString();
    node->algorithmVersion = q.value(QStringLiteral("algorithm_version")).toString();
    node->score = q.value(QStringLiteral("score")).toDouble();
    node->confidence = q.value(QStringLiteral("confidence")).toDouble();
    node->sourceType = q.value(QStringLiteral("source_type")).toString();
    node->sortOrder = q.value(QStringLiteral("sort_order")).toInt();
    node->mergedIntoId = q.value(QStringLiteral("merged_into_id")).toLongLong();
    node->createdAt = q.value(QStringLiteral("created_at")).toString();
    node->updatedAt = q.value(QStringLiteral("updated_at")).toString();
    node->reviewedAt = q.value(QStringLiteral("reviewed_at")).toString();
    node->reviewedBy = q.value(QStringLiteral("reviewed_by")).toString();
    node->contentOrigin = q.value(QStringLiteral("content_origin")).toString();
}

QVariant parentValue(qint64 parentId)
{
    return parentId > 0 ? QVariant(parentId) : QVariant();
}

} // namespace

AppError KnowledgeRepository::listNodes(qint64 subjectId, QList<domain::KnowledgeNode> *out)
{
    if (out)
        out->clear();
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for knowledge tree"));

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "SELECT * FROM knowledge_points WHERE subject_id=:s "
            "AND review_status<>'merged' "
            "ORDER BY COALESCE(parent_id,0), sort_order, id")))
    {
        return sqlError(QStringLiteral("prepare list knowledge nodes"), q.lastError());
    }
    q.bindValue(QStringLiteral(":s"), subjectId);
    if (!q.exec())
        return sqlError(QStringLiteral("list knowledge nodes"), q.lastError());
    while (q.next())
    {
        if (!out)
            continue;
        domain::KnowledgeNode node;
        fillNode(q, &node);
        out->append(node);
    }
    return AppError::ok();
}

AppError KnowledgeRepository::findNode(qint64 id, domain::KnowledgeNode *out)
{
    if (!out)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("findNode requires output node"));
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for knowledge node"));

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral("SELECT * FROM knowledge_points WHERE id=:id")))
        return sqlError(QStringLiteral("prepare find knowledge node"), q.lastError());
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("find knowledge node"), q.lastError());
    if (!q.next())
        return AppError(ErrorCode::NotFound,
                        QStringLiteral("knowledge node %1 not found").arg(id));
    fillNode(q, out);
    return AppError::ok();
}

AppError KnowledgeRepository::createManual(const domain::KnowledgeDraft &draft, qint64 *outId)
{
    if (outId)
        *outId = 0;
    if (draft.subjectId <= 0 || draft.name.trimmed().isEmpty())
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("manual knowledge requires subjectId and name"));
    if (!draft.hasValidMetrics())
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("knowledge difficulty/minutes/importance out of range"));

    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for knowledge"));
    const QString now = Database::nowIsoUtc();

    QSqlQuery q(db);
    // FIX-04 F-30：难度/预计时长/重要性/父节点取用户输入，不再写死 2/20/2/NULL；
    // sort_order 在「同一父节点」范围内取下一个序号。
    if (!q.prepare(QStringLiteral(
            "INSERT INTO knowledge_points "
            "(subject_id,parent_id,name,description,content,difficulty,estimated_minutes,"
            "importance,review_status,keywords,algorithm,algorithm_version,score,confidence,"
            "source_type,sort_order,merged_into_id,created_at,updated_at) "
            "VALUES (:s,NULLIF(:p,0),:n,:d,:c,:diff,:mins,:imp,'confirmed','', '', '',0,1,'user',"
            "(SELECT COALESCE(MAX(sort_order),-1)+1 FROM knowledge_points "
            " WHERE subject_id=:s AND COALESCE(parent_id,0)=:p),NULL,:ts,:ts)")))
    {
        return sqlError(QStringLiteral("prepare create manual knowledge"), q.lastError());
    }
    q.bindValue(QStringLiteral(":s"), draft.subjectId);
    q.bindValue(QStringLiteral(":p"), draft.parentId);
    q.bindValue(QStringLiteral(":n"), draft.name.trimmed());
    q.bindValue(QStringLiteral(":d"), nonNullText(draft.description));
    q.bindValue(QStringLiteral(":c"), nonNullText(draft.content));
    q.bindValue(QStringLiteral(":diff"), draft.difficulty);
    q.bindValue(QStringLiteral(":mins"), draft.estimatedMinutes);
    q.bindValue(QStringLiteral(":imp"), draft.importance);
    q.bindValue(QStringLiteral(":ts"), now);
    if (!q.exec())
        return sqlError(QStringLiteral("create manual knowledge"), q.lastError());
    if (outId)
        *outId = q.lastInsertId().toLongLong();
    return AppError::ok();
}

AppError KnowledgeRepository::createManual(qint64 subjectId, const QString &name,
                                           const QString &description,
                                           const QString &content, qint64 *outId)
{
    domain::KnowledgeDraft draft;
    draft.subjectId = subjectId;
    draft.name = name;
    draft.description = description;
    draft.content = content;
    return createManual(draft, outId);
}

AppError KnowledgeRepository::updateNode(qint64 id, const QString &name,
                                         const QString &description,
                                         const QString &content, int difficulty,
                                         int estimatedMinutes, int importance)
{
    if (id <= 0 || name.trimmed().isEmpty() || difficulty < 1 || difficulty > 5 ||
        estimatedMinutes <= 0 || importance < 1 || importance > 3)
    {
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("invalid knowledge edit arguments"));
    }
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for knowledge"));

    QSqlQuery q(db);
    // 编辑只改用户字段（名称/描述/内容/难度/时长/重要性）。
    // **不得**在这里改写 review_status / source_type：
    // 状态迁移只能由显式的确认 / 恢复动作触发，否则「编辑一次」就会把
    // archived 静默改回 confirmed（FIX-05）。
    if (!q.prepare(QStringLiteral(
            "UPDATE knowledge_points SET name=:n,description=:d,content=:c,"
            "difficulty=:dif,estimated_minutes=:m,importance=:imp,"
            "updated_at=:ts WHERE id=:id")))
    {
        return sqlError(QStringLiteral("prepare update knowledge node"), q.lastError());
    }
    q.bindValue(QStringLiteral(":n"), name.trimmed());
    q.bindValue(QStringLiteral(":d"), nonNullText(description));
    q.bindValue(QStringLiteral(":c"), nonNullText(content));
    q.bindValue(QStringLiteral(":dif"), difficulty);
    q.bindValue(QStringLiteral(":m"), estimatedMinutes);
    q.bindValue(QStringLiteral(":imp"), importance);
    q.bindValue(QStringLiteral(":ts"), Database::nowIsoUtc());
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("update knowledge node"), q.lastError());
    if (q.numRowsAffected() != 1)
        return AppError(ErrorCode::NotFound,
                        QStringLiteral("knowledge node %1 not found").arg(id));
    return AppError::ok();
}

AppError KnowledgeRepository::applyGeneratedLesson(qint64 id, const QString &summary,
                                                   const QString &content)
{
    const QString body = content.trimmed();
    if (id <= 0 || body.isEmpty())
    {
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("invalid generated lesson arguments"));
    }
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for knowledge"));
    }

    QSqlQuery q(db);
    // 只补全内容与占位简介；不改 review_status / source_type / 用户已填简介。
    if (!q.prepare(QStringLiteral(
            "UPDATE knowledge_points SET content=:c,content_origin='model_generated',"
            "description=CASE WHEN description='' OR description LIKE '知识发现候选%' "
            "OR description LIKE '来自知识发现任务%' THEN :d ELSE description END,"
            "updated_at=:ts WHERE id=:id")))
    {
        return sqlError(QStringLiteral("prepare apply generated lesson"), q.lastError());
    }
    q.bindValue(QStringLiteral(":c"), body);
    q.bindValue(QStringLiteral(":d"), summary.trimmed());
    q.bindValue(QStringLiteral(":ts"), Database::nowIsoUtc());
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("apply generated lesson"), q.lastError());
    if (q.numRowsAffected() != 1)
    {
        return AppError(ErrorCode::NotFound,
                        QStringLiteral("knowledge node %1 not found").arg(id));
    }
    return AppError::ok();
}

AppError KnowledgeRepository::confirm(qint64 id)
{
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for knowledge"));

    QSqlQuery q(db);
    // 人工确认只改审核状态与来源标记，并记录审核痕迹（reviewed_at / reviewed_by）。
    // **不得**改写 score / confidence：那两项是算法输出，ARCHITECTURE §9 要求如实呈现，
    // 人工确认不能被伪装成「算法置信度 1.00」（FIX-06）。
    if (!q.prepare(QStringLiteral(
            "UPDATE knowledge_points SET review_status='confirmed',source_type='user',"
            "reviewed_at=:ts,reviewed_by='user',updated_at=:ts "
            "WHERE id=:id AND review_status='candidate'")))
    {
        return sqlError(QStringLiteral("prepare confirm knowledge"), q.lastError());
    }
    q.bindValue(QStringLiteral(":ts"), Database::nowIsoUtc());
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("confirm knowledge"), q.lastError());
    if (q.numRowsAffected() != 1)
        return AppError(ErrorCode::NotFound,
                        QStringLiteral("candidate %1 not found or already reviewed").arg(id));
    return AppError::ok();
}

AppError KnowledgeRepository::archive(qint64 id)
{
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for knowledge"));

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "UPDATE knowledge_points SET review_status='archived',source_type='user',"
            "updated_at=:ts WHERE id=:id AND review_status<>'merged'")))
    {
        return sqlError(QStringLiteral("prepare archive knowledge"), q.lastError());
    }
    q.bindValue(QStringLiteral(":ts"), Database::nowIsoUtc());
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("archive knowledge"), q.lastError());
    if (q.numRowsAffected() != 1)
        return AppError(ErrorCode::NotFound,
                        QStringLiteral("knowledge node %1 not found or merged").arg(id));
    return AppError::ok();
}

AppError KnowledgeRepository::merge(qint64 sourceId, qint64 targetId)
{
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for knowledge"));
    DbTransaction tx(db);
    if (!tx.isActive())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("merge BEGIN failed: %1").arg(tx.errorText()));
    const AppError err = mergeInTransaction(db, sourceId, targetId);
    if (!err.isOk())
        return err; // 析构自动 ROLLBACK
    if (!tx.commit())
        return sqlError(QStringLiteral("commit merge"), QSqlError(tx.errorText()));
    return AppError::ok();
}

AppError KnowledgeRepository::mergeInTransaction(const QSqlDatabase &db,
                                                 qint64 sourceId, qint64 targetId)
{
    domain::KnowledgeNode source;
    domain::KnowledgeNode target;
    const AppError se = findNode(sourceId, &source);
    if (!se.isOk())
        return se;
    const AppError te = findNode(targetId, &target);
    if (!te.isOk())
        return te;
    if (sourceId == targetId || source.subjectId != target.subjectId)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("merge requires two different nodes of one subject"));
    if (source.reviewStatus == domain::KnowledgeReviewStatus::Merged ||
        target.reviewStatus == domain::KnowledgeReviewStatus::Merged ||
        target.reviewStatus == domain::KnowledgeReviewStatus::Archived)
    {
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("merged/archived target or merged source cannot merge"));
    }

    if (!db.isValid() || !db.isOpen())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for knowledge"));
    const QString now = Database::nowIsoUtc();
    QSqlQuery q(db);

    // 1) 证据迁到目标（保留原证据文本与偏移，合并来自多个来源的全部引用）。
    if (!q.prepare(QStringLiteral(
            "UPDATE knowledge_sources SET knowledge_id=:t WHERE knowledge_id=:s")))
        return sqlError(QStringLiteral("prepare merge evidence"), q.lastError());
    q.bindValue(QStringLiteral(":t"), targetId);
    q.bindValue(QStringLiteral(":s"), sourceId);
    if (!q.exec())
        return sqlError(QStringLiteral("merge evidence"), q.lastError());

    // 2) 子知识点改挂到目标（目标本身不能成为自己的父节点）。
    if (!q.prepare(QStringLiteral(
            "UPDATE knowledge_points SET parent_id=:t WHERE parent_id=:s")))
        return sqlError(QStringLiteral("prepare reparent children"), q.lastError());
    q.bindValue(QStringLiteral(":t"), targetId);
    q.bindValue(QStringLiteral(":s"), sourceId);
    if (!q.exec())
        return sqlError(QStringLiteral("reparent children"), q.lastError());

    // 3) 关系迁到目标；先收集，避免与既有 (t,x,type) 三元组撞唯一索引，也不产生自环。
    //    FIX-02 F-09：连同 confidence / source_type / review_status 一起迁移——
    //    算法推断出来的关系元数据不能在合并时被静默清零（旧实现硬编码 confidence=0、
    //    source_type='user'、review_status='pending'，置信度与来源不可恢复）。
    struct MigratedRelation
    {
        qint64 otherId = 0;    // 关系的另一端（迁移后与 target 组成三元组）
        bool outgoing = false; // true = 来源是起点，false = 来源是终点
        QString relationType;
        double confidence = 0.0;
        QString sourceType;
        QString reviewStatus;
    };
    QList<MigratedRelation> relations;
    int droppedWithTarget = 0; // 源与目标之间的关系：迁移后成自环，丢弃
    if (!q.prepare(QStringLiteral(
            "SELECT source_knowledge_id,target_knowledge_id,relation_type,"
            "confidence,source_type,review_status "
            "FROM knowledge_relations WHERE source_knowledge_id=:s OR target_knowledge_id=:s")))
        return sqlError(QStringLiteral("prepare select merge relations"), q.lastError());
    q.bindValue(QStringLiteral(":s"), sourceId);
    if (!q.exec())
        return sqlError(QStringLiteral("select merge relations"), q.lastError());
    while (q.next())
    {
        const qint64 src = q.value(0).toLongLong();
        const qint64 dst = q.value(1).toLongLong();
        if (src == sourceId && dst == sourceId)
            continue; // 自环：丢弃，不能迁移
        if ((src == sourceId && dst == targetId) || (dst == sourceId && src == targetId))
        {
            ++droppedWithTarget; // 源↔目标：迁移后成自环，丢弃
            continue;
        }
        MigratedRelation rel;
        rel.outgoing = (src == sourceId);
        rel.otherId = rel.outgoing ? dst : src;
        rel.relationType = q.value(2).toString();
        rel.confidence = q.value(3).toDouble();
        rel.sourceType = q.value(4).toString();
        rel.reviewStatus = q.value(5).toString();
        relations.append(rel);
    }

    const int sourceRelationsBefore = countRelations(db, sourceId);
    const int targetRelationsBefore = countRelations(db, targetId);
    if (sourceRelationsBefore < 0 || targetRelationsBefore < 0)
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("cannot count relations before merge"));

    if (!q.prepare(QStringLiteral(
            "DELETE FROM knowledge_relations WHERE source_knowledge_id=:s "
            "OR target_knowledge_id=:s")))
        return sqlError(QStringLiteral("prepare delete old relations"), q.lastError());
    q.bindValue(QStringLiteral(":s"), sourceId);
    if (!q.exec())
        return sqlError(QStringLiteral("delete old relations"), q.lastError());

    int inserted = 0;
    for (const MigratedRelation &rel : relations)
    {
        const qint64 newSource = rel.outgoing ? targetId : rel.otherId;
        const qint64 newTarget = rel.outgoing ? rel.otherId : targetId;
        const QString newReview = migratedReviewStatus(rel.sourceType, rel.reviewStatus);

        // 目标上已有同一三元组：合并元数据（不丢行，也不撞唯一索引）。
        QSqlQuery existing(db);
        if (!existing.prepare(QStringLiteral(
                "SELECT id,confidence,source_type,review_status FROM knowledge_relations "
                "WHERE source_knowledge_id=:s AND target_knowledge_id=:t AND relation_type=:rt")))
            return sqlError(QStringLiteral("prepare select existing relation"), existing.lastError());
        existing.bindValue(QStringLiteral(":s"), newSource);
        existing.bindValue(QStringLiteral(":t"), newTarget);
        existing.bindValue(QStringLiteral(":rt"), nonNullText(rel.relationType));
        if (!existing.exec())
            return sqlError(QStringLiteral("select existing relation"), existing.lastError());
        if (existing.next())
        {
            const double oldConfidence = existing.value(1).toDouble();
            const QString oldSourceType = existing.value(2).toString();
            const QString oldReview = existing.value(3).toString();
            const QString mergedSourceType =
                sourceTypePriority(oldSourceType) >= sourceTypePriority(rel.sourceType)
                    ? oldSourceType : rel.sourceType;
            const QString mergedReview =
                reviewStatusPriority(oldReview) >= reviewStatusPriority(newReview)
                    ? oldReview : newReview;
            if (!q.prepare(QStringLiteral(
                    "UPDATE knowledge_relations SET confidence=:c,source_type=:st,"
                    "review_status=:rv WHERE id=:id")))
                return sqlError(QStringLiteral("prepare update merged relation"), q.lastError());
            q.bindValue(QStringLiteral(":c"), qMax(oldConfidence, rel.confidence));
            q.bindValue(QStringLiteral(":st"), mergedSourceType);
            q.bindValue(QStringLiteral(":rv"), mergedReview);
            q.bindValue(QStringLiteral(":id"), existing.value(0).toLongLong());
            if (!q.exec())
                return sqlError(QStringLiteral("update merged relation"), q.lastError());
            continue;
        }

        if (!q.prepare(QStringLiteral(
                "INSERT INTO knowledge_relations "
                "(source_knowledge_id,target_knowledge_id,relation_type,confidence,"
                "source_type,review_status) VALUES (:s,:t,:rt,:c,:st,:rv)")))
            return sqlError(QStringLiteral("prepare insert migrated relation"), q.lastError());
        q.bindValue(QStringLiteral(":s"), newSource);
        q.bindValue(QStringLiteral(":t"), newTarget);
        q.bindValue(QStringLiteral(":rt"), nonNullText(rel.relationType));
        q.bindValue(QStringLiteral(":c"), rel.confidence);
        q.bindValue(QStringLiteral(":st"), rel.sourceType);
        q.bindValue(QStringLiteral(":rv"), newReview);
        if (!q.exec())
            return sqlError(QStringLiteral("insert migrated relation"), q.lastError());
        ++inserted;
    }

    // 迁移前后行数核对：来源侧必须清零，目标侧必须恰好增加 inserted 行；
    // 数量不符直接报错回滚，不静默继续（FIX-02 F-09）。
    const int sourceRelationsAfter = countRelations(db, sourceId);
    const int targetRelationsAfter = countRelations(db, targetId);
    const int expectedTarget = targetRelationsBefore - droppedWithTarget + inserted;
    if (sourceRelationsAfter != 0 || targetRelationsAfter != expectedTarget)
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("relation migration count mismatch: source %1->%2, "
                                       "target %3->%4 (expected %5)")
                            .arg(sourceRelationsBefore).arg(sourceRelationsAfter)
                            .arg(targetRelationsBefore).arg(targetRelationsAfter)
                            .arg(expectedTarget));
    }

    // 4) 关键词并集，保留目标名称/内容（用户确认结果优先）。
    QStringList keywords = target.keywords;
    for (const QString &kw : source.keywords)
        if (!keywords.contains(kw))
            keywords.append(kw);

    if (!q.prepare(QStringLiteral(
            "UPDATE knowledge_points SET keywords=:kw,updated_at=:ts WHERE id=:t")))
        return sqlError(QStringLiteral("prepare update merged target"), q.lastError());
    q.bindValue(QStringLiteral(":kw"), nonNullText(keywords.join(QLatin1Char(','))));
    q.bindValue(QStringLiteral(":ts"), now);
    q.bindValue(QStringLiteral(":t"), targetId);
    if (!q.exec())
        return sqlError(QStringLiteral("update merged target"), q.lastError());

    if (!q.prepare(QStringLiteral(
            "UPDATE knowledge_points SET review_status='merged',merged_into_id=:t,"
            "source_type='user',updated_at=:ts WHERE id=:s")))
        return sqlError(QStringLiteral("prepare mark merged source"), q.lastError());
    q.bindValue(QStringLiteral(":t"), targetId);
    q.bindValue(QStringLiteral(":ts"), now);
    q.bindValue(QStringLiteral(":s"), sourceId);
    if (!q.exec())
        return sqlError(QStringLiteral("mark merged source"), q.lastError());

    // FIX-03 F-13：事务由调用方控制（merge() 外层或 DuplicateService::accept），
    // 本函数不再 commit —— 保证「合并 + 审核 + 历史」四步原子提交。
    return AppError::ok();
}

AppError KnowledgeRepository::setParent(qint64 id, qint64 parentId)
{
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for knowledge"));
    return setParentOnConnection(db, id, parentId);
}

AppError KnowledgeRepository::setParentInTransaction(const QSqlDatabase &db, qint64 id,
                                                     qint64 parentId)
{
    // B02：事务由调用方控制（ClassificationService::accept），本函数不 commit。
    return setParentOnConnection(db, id, parentId);
}

AppError KnowledgeRepository::setParentOnConnection(const QSqlDatabase &db, qint64 id,
                                                    qint64 parentId)
{
    if (!db.isValid() || !db.isOpen())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no sqlite connection for set parent"));

    domain::KnowledgeNode node;
    const AppError ne = findNode(id, &node);
    if (!ne.isOk())
        return ne;
    if (id == parentId)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("a knowledge node cannot be its own parent"));
    if (parentId > 0)
    {
        domain::KnowledgeNode parent;
        const AppError pe = findNode(parentId, &parent);
        if (!pe.isOk())
            return pe;
        if (parent.subjectId != node.subjectId)
            return AppError(ErrorCode::InvalidArgument,
                            QStringLiteral("parent must belong to the same subject"));
        if (parent.reviewStatus == domain::KnowledgeReviewStatus::Merged)
            return AppError(ErrorCode::InvalidArgument,
                            QStringLiteral("merged node cannot be a parent"));
    }

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "UPDATE knowledge_points SET parent_id=:p,updated_at=:ts WHERE id=:id")))
        return sqlError(QStringLiteral("prepare set parent"), q.lastError());
    q.bindValue(QStringLiteral(":p"), parentValue(parentId));
    q.bindValue(QStringLiteral(":ts"), Database::nowIsoUtc());
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("set parent"), q.lastError());
    return AppError::ok();
}

AppError KnowledgeRepository::moveSibling(qint64 id, int delta, bool *moved)
{
    if (moved)
        *moved = false;
    if (delta == 0)
        return AppError::ok();
    domain::KnowledgeNode node;
    const AppError ne = findNode(id, &node);
    if (!ne.isOk())
        return ne;

    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for knowledge"));

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "SELECT id FROM knowledge_points WHERE subject_id=:s "
            "AND COALESCE(parent_id,0)=:p AND review_status<>'merged' "
            "ORDER BY sort_order,id")))
        return sqlError(QStringLiteral("prepare sibling list"), q.lastError());
    q.bindValue(QStringLiteral(":s"), node.subjectId);
    q.bindValue(QStringLiteral(":p"), node.parentId);
    if (!q.exec())
        return sqlError(QStringLiteral("sibling list"), q.lastError());
    QList<qint64> ids;
    while (q.next())
        ids.append(q.value(0).toLongLong());
    const int index = ids.indexOf(id);
    const int target = index + (delta < 0 ? -1 : 1);
    if (index < 0 || target < 0 || target >= ids.size())
        return AppError::ok(); // 边界：不报错、不伪造移动

    DbTransaction tx(db);
    const qint64 otherId = ids.at(target);
    if (!q.prepare(QStringLiteral(
            "UPDATE knowledge_points SET sort_order=:o WHERE id=:id")))
        return sqlError(QStringLiteral("prepare reorder"), q.lastError());
    q.bindValue(QStringLiteral(":o"), target);
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("reorder"), q.lastError());
    if (!q.prepare(QStringLiteral(
            "UPDATE knowledge_points SET sort_order=:o WHERE id=:id")))
        return sqlError(QStringLiteral("prepare reorder sibling"), q.lastError());
    q.bindValue(QStringLiteral(":o"), index);
    q.bindValue(QStringLiteral(":id"), otherId);
    if (!q.exec())
        return sqlError(QStringLiteral("reorder sibling"), q.lastError());
    if (!tx.commit())
        return sqlError(QStringLiteral("commit reorder"), QSqlError());
    if (moved)
        *moved = true;
    return AppError::ok();
}

AppError KnowledgeRepository::listEvidence(qint64 knowledgeId,
                                           QList<domain::KnowledgeEvidence> *out)
{
    if (out)
        out->clear();
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for evidence"));

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "SELECT ks.id,ks.knowledge_id,ks.resource_id,ks.segment_id,"
            "r.title,r.url,sg.heading,ks.evidence_text,ks.evidence_start,ks.evidence_end,"
            "ks.relation_type,ks.weight,ks.algorithm "
            "FROM knowledge_sources ks "
            "LEFT JOIN resources r ON r.id=ks.resource_id "
            "LEFT JOIN resource_segments sg ON sg.id=ks.segment_id "
            "WHERE ks.knowledge_id=:k ORDER BY ks.weight DESC,ks.id")))
    {
        return sqlError(QStringLiteral("prepare list evidence"), q.lastError());
    }
    q.bindValue(QStringLiteral(":k"), knowledgeId);
    if (!q.exec())
        return sqlError(QStringLiteral("list evidence"), q.lastError());
    while (q.next())
    {
        if (!out)
            continue;
        domain::KnowledgeEvidence item;
        item.id = q.value(0).toLongLong();
        item.knowledgeId = q.value(1).toLongLong();
        item.resourceId = q.value(2).toLongLong();
        item.segmentId = q.value(3).toLongLong();
        item.resourceTitle = q.value(4).toString();
        item.resourceUrl = q.value(5).toString();
        item.segmentHeading = q.value(6).toString();
        item.evidenceText = q.value(7).toString();
        item.evidenceStart = q.value(8).toInt();
        item.evidenceEnd = q.value(9).toInt();
        item.relationType = q.value(10).toString();
        item.weight = q.value(11).toDouble();
        item.algorithm = q.value(12).toString();
        out->append(item);
    }
    return AppError::ok();
}

} // namespace infra
} // namespace kf
