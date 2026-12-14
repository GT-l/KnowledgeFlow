#include "Infrastructure/ClassificationRepository.h"

#include <QSqlError>
#include <QSqlQuery>

namespace kf
{
namespace infra
{

namespace
{

domain::AppError sqlError(const QString &context, const QSqlError &error)
{
    return domain::AppError(domain::ErrorCode::DatabaseError,
                            QStringLiteral("%1: %2").arg(context, error.text()));
}

constexpr const char *kSelectColumns =
    "c.id, c.subject_id, c.knowledge_id, c.suggested_parent_id, c.cluster_key, "
    "c.confidence, c.reason, c.evidence, c.algorithm, c.algorithm_version, "
    "c.status, c.created_at, c.decided_at, "
    "k.name AS knowledge_name, p.name AS parent_name "
    "FROM knowledge_classifications c "
    "JOIN knowledge_points k ON k.id = c.knowledge_id "
    "JOIN knowledge_points p ON p.id = c.suggested_parent_id ";

void fillSuggestion(const QSqlQuery &q, domain::ClassificationSuggestion *out)
{
    out->id = q.value(QStringLiteral("id")).toLongLong();
    out->subjectId = q.value(QStringLiteral("subject_id")).toLongLong();
    out->knowledgeId = q.value(QStringLiteral("knowledge_id")).toLongLong();
    out->suggestedParentId = q.value(QStringLiteral("suggested_parent_id")).toLongLong();
    out->clusterKey = q.value(QStringLiteral("cluster_key")).toString();
    out->confidence = q.value(QStringLiteral("confidence")).toDouble();
    out->reason = q.value(QStringLiteral("reason")).toString();
    out->evidence = q.value(QStringLiteral("evidence")).toString();
    out->algorithm = q.value(QStringLiteral("algorithm")).toString();
    out->algorithmVersion = q.value(QStringLiteral("algorithm_version")).toString();
    out->status = domain::classificationStatusFromString(
        q.value(QStringLiteral("status")).toString());
    out->createdAt = q.value(QStringLiteral("created_at")).toString();
    out->decidedAt = q.value(QStringLiteral("decided_at")).toString();
    out->knowledgeName = q.value(QStringLiteral("knowledge_name")).toString();
    out->parentName = q.value(QStringLiteral("parent_name")).toString();
}

} // namespace

ClassificationRepository::ClassificationRepository(Database &db)
    : m_db(db)
{
}

domain::AppError ClassificationRepository::upsertSuggestions(
    qint64 subjectId, const QList<domain::ClassificationSuggestion> &items,
    UpsertStat *stat)
{
    if (stat)
        *stat = UpsertStat{};
    if (items.isEmpty())
        return domain::AppError::ok();

    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for classifications"));

    DbTransaction tx(db);
    if (!tx.isActive())
        return sqlError(QStringLiteral("BEGIN upsert classification"), QSqlError(tx.errorText()));

    QSqlQuery insert(db);
    if (!insert.prepare(QStringLiteral(
            "INSERT INTO knowledge_classifications "
            "(subject_id,knowledge_id,suggested_parent_id,cluster_key,confidence,reason,"
            "evidence,algorithm,algorithm_version,status,created_at,decided_at) "
            "VALUES (:s,:k,:p,:key,:conf,:reason,:evidence,:algo,:ver,'suggested',:ts,'') "
            "ON CONFLICT(subject_id,knowledge_id) DO NOTHING")))
        return sqlError(QStringLiteral("prepare insert classification"), insert.lastError());

    QSqlQuery update(db);
    if (!update.prepare(QStringLiteral(
            "UPDATE knowledge_classifications SET "
            "suggested_parent_id=:p, cluster_key=:key, confidence=:conf, reason=:reason, "
            "evidence=:evidence, algorithm=:algo, algorithm_version=:ver, created_at=:ts "
            "WHERE subject_id=:s AND knowledge_id=:k AND status='suggested'")))
        return sqlError(QStringLiteral("prepare update classification"), update.lastError());

    UpsertStat local;
    const QString timestamp = Database::nowIsoUtc();
    for (const domain::ClassificationSuggestion &item : items)
    {
        insert.bindValue(QStringLiteral(":s"), subjectId);
        insert.bindValue(QStringLiteral(":k"), item.knowledgeId);
        insert.bindValue(QStringLiteral(":p"), item.suggestedParentId);
        insert.bindValue(QStringLiteral(":key"), item.clusterKey);
        insert.bindValue(QStringLiteral(":conf"), item.confidence);
        insert.bindValue(QStringLiteral(":reason"), item.reason);
        insert.bindValue(QStringLiteral(":evidence"), item.evidence);
        insert.bindValue(QStringLiteral(":algo"), item.algorithm);
        insert.bindValue(QStringLiteral(":ver"), item.algorithmVersion);
        insert.bindValue(QStringLiteral(":ts"), timestamp);
        if (!insert.exec())
            return sqlError(QStringLiteral("insert classification"), insert.lastError());

        if (insert.numRowsAffected() > 0)
        {
            ++local.inserted;
            continue;
        }

        // 已存在同一知识点的建议：只有 suggested 允许更新。
        update.bindValue(QStringLiteral(":p"), item.suggestedParentId);
        update.bindValue(QStringLiteral(":key"), item.clusterKey);
        update.bindValue(QStringLiteral(":conf"), item.confidence);
        update.bindValue(QStringLiteral(":reason"), item.reason);
        update.bindValue(QStringLiteral(":evidence"), item.evidence);
        update.bindValue(QStringLiteral(":algo"), item.algorithm);
        update.bindValue(QStringLiteral(":ver"), item.algorithmVersion);
        update.bindValue(QStringLiteral(":ts"), timestamp);
        update.bindValue(QStringLiteral(":s"), subjectId);
        update.bindValue(QStringLiteral(":k"), item.knowledgeId);
        if (!update.exec())
            return sqlError(QStringLiteral("update classification"), update.lastError());
        if (update.numRowsAffected() > 0)
            ++local.updated;
        else
            ++local.protectedCount;
    }

    if (!tx.commit())
        return sqlError(QStringLiteral("commit classification upsert"), QSqlError());
    if (stat)
        *stat = local;
    return domain::AppError::ok();
}

domain::AppError ClassificationRepository::list(
    qint64 subjectId, int statusFilter,
    QList<domain::ClassificationSuggestion> *out)
{
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("output list must not be null"));
    out->clear();

    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for classifications"));

    QString sql = QStringLiteral("SELECT ") + QString::fromUtf8(kSelectColumns)
                  + QStringLiteral("WHERE c.subject_id=:s ");
    if (statusFilter >= 0)
        sql += QStringLiteral("AND c.status=:status ");
    sql += QStringLiteral("ORDER BY c.confidence DESC, c.id ASC");

    QSqlQuery q(db);
    // FIX-04 F-22：exec 与 next 分开判定，查询失败不得伪装成「空结果」。
    if (!q.prepare(sql))
        return sqlError(QStringLiteral("prepare list classifications"), q.lastError());
    q.bindValue(QStringLiteral(":s"), subjectId);
    if (statusFilter >= 0)
    {
        q.bindValue(QStringLiteral(":status"),
                    domain::classificationStatusToString(
                        static_cast<domain::ClassificationStatus>(statusFilter)));
    }
    if (!q.exec())
        return sqlError(QStringLiteral("list classifications"), q.lastError());

    while (q.next())
    {
        domain::ClassificationSuggestion item;
        fillSuggestion(q, &item);
        out->append(item);
    }
    return domain::AppError::ok();
}

domain::AppError ClassificationRepository::find(qint64 id,
                                                domain::ClassificationSuggestion *out)
{
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("output must not be null"));

    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for classifications"));

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral("SELECT ") + QString::fromUtf8(kSelectColumns)
                   + QStringLiteral("WHERE c.id=:id")))
        return sqlError(QStringLiteral("prepare find classification"), q.lastError());
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("find classification"), q.lastError());
    if (!q.next())
        return domain::AppError(domain::ErrorCode::NotFound,
                                QStringLiteral("classification suggestion %1 not found").arg(id));
    fillSuggestion(q, out);
    return domain::AppError::ok();
}

domain::AppError ClassificationRepository::countByStatus(qint64 subjectId,
                                                        const QString &status, int *out)
{
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("output must not be null"));
    *out = 0;

    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for classifications"));

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "SELECT COUNT(*) FROM knowledge_classifications "
            "WHERE subject_id=:s AND status=:status")))
        return sqlError(QStringLiteral("prepare count classification"), q.lastError());
    q.bindValue(QStringLiteral(":s"), subjectId);
    q.bindValue(QStringLiteral(":status"), status);
    if (!q.exec())
        return sqlError(QStringLiteral("count classification"), q.lastError());
    if (!q.next())
        return sqlError(QStringLiteral("count classification result"), q.lastError());
    *out = q.value(0).toInt();
    return domain::AppError::ok();
}

domain::AppError ClassificationRepository::setReview(
    qint64 id, domain::ClassificationStatus status, const QString &decidedAt)
{
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for classifications"));
    return setReviewInTransaction(db, id, status, decidedAt);
}

domain::AppError ClassificationRepository::setReviewInTransaction(
    const QSqlDatabase &db, qint64 id, domain::ClassificationStatus status,
    const QString &decidedAt)
{
    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "UPDATE knowledge_classifications SET status=:status, decided_at=:ts "
            "WHERE id=:id")))
        return sqlError(QStringLiteral("prepare review classification"), q.lastError());
    q.bindValue(QStringLiteral(":status"), domain::classificationStatusToString(status));
    q.bindValue(QStringLiteral(":ts"), decidedAt);
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("review classification"), q.lastError());
    // FIX-03 F-18：UPDATE 未命中必须报 NotFound，而不是静默成功。
    if (q.numRowsAffected() <= 0)
        return domain::AppError(domain::ErrorCode::NotFound,
                                QStringLiteral("classification suggestion %1 not found").arg(id));
    return domain::AppError::ok();
}

} // namespace infra
} // namespace kf
