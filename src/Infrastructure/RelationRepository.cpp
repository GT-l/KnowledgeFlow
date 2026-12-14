#include "Infrastructure/RelationRepository.h"

#include <QHash>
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
    "r.id, r.source_knowledge_id, r.target_knowledge_id, r.relation_type, "
    "r.confidence, r.reason, r.algorithm, r.algorithm_version, r.source_type, "
    "r.review_status, r.created_at, r.reviewed_at, "
    "ks.subject_id AS subject_id, ks.name AS source_name, kt.name AS target_name "
    "FROM knowledge_relations r "
    "JOIN knowledge_points ks ON ks.id = r.source_knowledge_id "
    "JOIN knowledge_points kt ON kt.id = r.target_knowledge_id ";

void fillRelation(const QSqlQuery &q, domain::KnowledgeRelation *out)
{
    out->id = q.value(QStringLiteral("id")).toLongLong();
    out->subjectId = q.value(QStringLiteral("subject_id")).toLongLong();
    out->sourceId = q.value(QStringLiteral("source_knowledge_id")).toLongLong();
    out->targetId = q.value(QStringLiteral("target_knowledge_id")).toLongLong();
    out->type = domain::relationTypeFromString(
        q.value(QStringLiteral("relation_type")).toString());
    out->confidence = q.value(QStringLiteral("confidence")).toDouble();
    out->reason = q.value(QStringLiteral("reason")).toString();
    out->algorithm = q.value(QStringLiteral("algorithm")).toString();
    out->algorithmVersion = q.value(QStringLiteral("algorithm_version")).toString();
    out->sourceType = q.value(QStringLiteral("source_type")).toString();
    out->reviewStatus = domain::relationReviewStatusFromString(
        q.value(QStringLiteral("review_status")).toString());
    out->createdAt = q.value(QStringLiteral("created_at")).toString();
    out->reviewedAt = q.value(QStringLiteral("reviewed_at")).toString();
    out->sourceName = q.value(QStringLiteral("source_name")).toString();
    out->targetName = q.value(QStringLiteral("target_name")).toString();
}

} // namespace

RelationRepository::RelationRepository(Database &db)
    : m_db(db)
{
}

domain::AppError RelationRepository::upsert(
    qint64 subjectId, const QList<domain::KnowledgeRelation> &items, UpsertStat *stat)
{
    if (stat)
        *stat = UpsertStat{};
    if (items.isEmpty())
        return domain::AppError::ok();

    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for relations"));

    DbTransaction tx(db);
    if (!tx.isActive())
        return sqlError(QStringLiteral("BEGIN upsert relation"), QSqlError(tx.errorText()));

    // 现有行索引：同一 (source,target,type) 只有一行（唯一索引保证）。
    QHash<QString, QPair<qint64, QString>> existing; // key → (id, "source_type|review_status")
    {
        QSqlQuery q(db);
        q.prepare(QStringLiteral(
            "SELECT id, source_knowledge_id, target_knowledge_id, relation_type, "
            "source_type, review_status FROM knowledge_relations "
            "WHERE source_knowledge_id IN "
            "(SELECT id FROM knowledge_points WHERE subject_id=:s)"));
        q.bindValue(QStringLiteral(":s"), subjectId);
        if (!q.exec())
            return sqlError(QStringLiteral("select existing relations"), q.lastError());
        while (q.next())
        {
            const QString key = QStringLiteral("%1|%2|%3")
                                    .arg(q.value(3).toString())
                                    .arg(q.value(1).toLongLong())
                                    .arg(q.value(2).toLongLong());
            existing.insert(key, {q.value(0).toLongLong(),
                                  q.value(4).toString() + QLatin1Char('|')
                                      + q.value(5).toString()});
        }
    }

    QSqlQuery insert(db);
    if (!insert.prepare(QStringLiteral(
            "INSERT INTO knowledge_relations "
            "(source_knowledge_id,target_knowledge_id,relation_type,confidence,source_type,"
            "review_status,reason,algorithm,algorithm_version,created_at,reviewed_at) "
            "VALUES (:src,:dst,:type,:conf,:stype,'pending',:reason,:algo,:ver,:ts,'')")))
        return sqlError(QStringLiteral("prepare insert relation"), insert.lastError());

    QSqlQuery update(db);
    if (!update.prepare(QStringLiteral(
            "UPDATE knowledge_relations SET confidence=:conf, reason=:reason, "
            "algorithm=:algo, algorithm_version=:ver "
            "WHERE id=:id AND review_status='pending' AND source_type<>'user'")))
        return sqlError(QStringLiteral("prepare update relation"), update.lastError());

    UpsertStat local;
    const QString timestamp = Database::nowIsoUtc();
    for (const domain::KnowledgeRelation &item : items)
    {
        const QString key = QStringLiteral("%1|%2|%3")
                                .arg(domain::relationTypeToString(item.type))
                                .arg(item.sourceId)
                                .arg(item.targetId);
        const auto found = existing.constFind(key);

        if (found != existing.constEnd())
        {
            const qint64 id = found.value().first;
            const QString state = found.value().second;
            const bool editable = state.endsWith(QStringLiteral("|pending"))
                                  && !state.startsWith(QStringLiteral("user|"));
            if (!editable)
            {
                ++local.protectedCount;
                continue;
            }
            update.bindValue(QStringLiteral(":conf"), item.confidence);
            update.bindValue(QStringLiteral(":reason"), item.reason);
            update.bindValue(QStringLiteral(":algo"), item.algorithm);
            update.bindValue(QStringLiteral(":ver"), item.algorithmVersion);
            update.bindValue(QStringLiteral(":id"), id);
            if (!update.exec())
                return sqlError(QStringLiteral("update relation"), update.lastError());
            if (update.numRowsAffected() > 0)
                ++local.updated;
            else
                ++local.protectedCount;
            const domain::AppError evidenceError = replaceEvidence(db, id, item.evidence);
            if (!evidenceError.isOk())
                return evidenceError;
            continue;
        }

        insert.bindValue(QStringLiteral(":src"), item.sourceId);
        insert.bindValue(QStringLiteral(":dst"), item.targetId);
        insert.bindValue(QStringLiteral(":type"), domain::relationTypeToString(item.type));
        insert.bindValue(QStringLiteral(":conf"), item.confidence);
        insert.bindValue(QStringLiteral(":stype"), item.sourceType.isEmpty()
                                                       ? QStringLiteral("auto")
                                                       : item.sourceType);
        insert.bindValue(QStringLiteral(":reason"), item.reason);
        insert.bindValue(QStringLiteral(":algo"), item.algorithm);
        insert.bindValue(QStringLiteral(":ver"), item.algorithmVersion);
        insert.bindValue(QStringLiteral(":ts"), timestamp);
        if (!insert.exec())
            return sqlError(QStringLiteral("insert relation"), insert.lastError());

        const qint64 id = insert.lastInsertId().toLongLong();
        const domain::AppError evidenceError = replaceEvidence(db, id, item.evidence);
        if (!evidenceError.isOk())
            return evidenceError;
        existing.insert(key, {id, item.sourceType + QStringLiteral("|pending")});
        ++local.inserted;
    }

    if (!tx.commit())
        return sqlError(QStringLiteral("commit relation upsert"), QSqlError());
    if (stat)
        *stat = local;
    return domain::AppError::ok();
}

domain::AppError RelationRepository::replaceEvidence(
    const QSqlDatabase &db, qint64 relationId,
    const QList<domain::RelationEvidence> &evidence)
{
    QSqlQuery del(db);
    if (!del.prepare(QStringLiteral("DELETE FROM relation_evidence WHERE relation_id=:id")))
        return sqlError(QStringLiteral("prepare clear relation evidence"), del.lastError());
    del.bindValue(QStringLiteral(":id"), relationId);
    if (!del.exec())
        return sqlError(QStringLiteral("clear relation evidence"), del.lastError());

    if (evidence.isEmpty())
        return domain::AppError::ok();

    QSqlQuery ins(db);
    if (!ins.prepare(QStringLiteral(
            "INSERT INTO relation_evidence "
            "(relation_id,resource_id,segment_id,evidence_text,evidence_start,evidence_end,"
            "cue,weight) VALUES (:rid,:res,:seg,:text,:start,:end,:cue,:weight)")))
        return sqlError(QStringLiteral("prepare insert relation evidence"), ins.lastError());
    for (const domain::RelationEvidence &item : evidence)
    {
        ins.bindValue(QStringLiteral(":rid"), relationId);
        ins.bindValue(QStringLiteral(":res"),
                      item.resourceId > 0 ? QVariant(item.resourceId) : QVariant());
        ins.bindValue(QStringLiteral(":seg"),
                      item.segmentId > 0 ? QVariant(item.segmentId) : QVariant());
        ins.bindValue(QStringLiteral(":text"), item.text);
        ins.bindValue(QStringLiteral(":start"), item.start);
        ins.bindValue(QStringLiteral(":end"), item.end);
        ins.bindValue(QStringLiteral(":cue"), item.cue);
        ins.bindValue(QStringLiteral(":weight"), item.weight);
        if (!ins.exec())
            return sqlError(QStringLiteral("insert relation evidence"), ins.lastError());
    }
    return domain::AppError::ok();
}

domain::AppError RelationRepository::list(
    qint64 subjectId, int statusFilter, QList<domain::KnowledgeRelation> *out)
{
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("output list must not be null"));
    out->clear();

    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for relations"));

    QString sql = QStringLiteral("SELECT ") + QString::fromUtf8(kSelectColumns)
                  + QStringLiteral("WHERE ks.subject_id=:s ");
    if (statusFilter >= 0)
        sql += QStringLiteral("AND r.review_status=:status ");
    sql += QStringLiteral("ORDER BY r.confidence DESC, r.id ASC");

    QSqlQuery q(db);
    if (!q.prepare(sql))
        return sqlError(QStringLiteral("prepare list relations"), q.lastError());
    q.bindValue(QStringLiteral(":s"), subjectId);
    if (statusFilter >= 0)
    {
        q.bindValue(QStringLiteral(":status"),
                    domain::relationReviewStatusToString(
                        static_cast<domain::RelationReviewStatus>(statusFilter)));
    }
    if (!q.exec())
        return sqlError(QStringLiteral("list relations"), q.lastError());

    while (q.next())
    {
        domain::KnowledgeRelation item;
        fillRelation(q, &item);
        out->append(item);
    }
    return domain::AppError::ok();
}

domain::AppError RelationRepository::find(qint64 id, domain::KnowledgeRelation *out)
{
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("output must not be null"));

    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for relations"));

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral("SELECT ") + QString::fromUtf8(kSelectColumns)
                   + QStringLiteral("WHERE r.id=:id")))
        return sqlError(QStringLiteral("prepare find relation"), q.lastError());
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("find relation"), q.lastError());
    if (!q.next())
        return domain::AppError(domain::ErrorCode::NotFound,
                                QStringLiteral("relation %1 not found").arg(id));
    fillRelation(q, out);
    return domain::AppError::ok();
}

domain::AppError RelationRepository::listEvidence(
    qint64 relationId, QList<domain::RelationEvidence> *out)
{
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("output list must not be null"));
    out->clear();

    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for relations"));

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "SELECT id, relation_id, COALESCE(resource_id,0), COALESCE(segment_id,0), "
            "evidence_text, evidence_start, evidence_end, cue, weight "
            "FROM relation_evidence WHERE relation_id=:id ORDER BY id ASC")))
        return sqlError(QStringLiteral("prepare list relation evidence"), q.lastError());
    q.bindValue(QStringLiteral(":id"), relationId);
    if (!q.exec())
        return sqlError(QStringLiteral("list relation evidence"), q.lastError());
    while (q.next())
    {
        domain::RelationEvidence item;
        item.id = q.value(0).toLongLong();
        item.relationId = q.value(1).toLongLong();
        item.resourceId = q.value(2).toLongLong();
        item.segmentId = q.value(3).toLongLong();
        item.text = q.value(4).toString();
        item.start = q.value(5).toInt();
        item.end = q.value(6).toInt();
        item.cue = q.value(7).toString();
        item.weight = q.value(8).toDouble();
        out->append(item);
    }
    return domain::AppError::ok();
}

domain::AppError RelationRepository::countByStatus(
    qint64 subjectId, const QString &status, int *out)
{
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("output must not be null"));
    *out = 0;

    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for relations"));

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "SELECT COUNT(*) FROM knowledge_relations r "
            "JOIN knowledge_points k ON k.id=r.source_knowledge_id "
            "WHERE k.subject_id=:s AND r.review_status=:status")))
        return sqlError(QStringLiteral("prepare count relations"), q.lastError());
    q.bindValue(QStringLiteral(":s"), subjectId);
    q.bindValue(QStringLiteral(":status"), status);
    if (!q.exec())
        return sqlError(QStringLiteral("count relations"), q.lastError());
    if (!q.next())
        return sqlError(QStringLiteral("count relations result"), q.lastError());
    *out = q.value(0).toInt();
    return domain::AppError::ok();
}

domain::AppError RelationRepository::resetToPending(qint64 id, int *affected)
{
    if (affected)
        *affected = 0;
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for relations"));

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "UPDATE knowledge_relations SET review_status='pending', reviewed_at='' "
            "WHERE id=:id AND review_status='confirmed'")))
        return sqlError(QStringLiteral("prepare reset relation to pending"), q.lastError());
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("reset relation to pending"), q.lastError());
    if (affected)
        *affected = q.numRowsAffected();
    return domain::AppError::ok();
}

domain::AppError RelationRepository::setReview(
    qint64 id, domain::RelationReviewStatus status, const QString &reviewedAt)
{
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for relations"));

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "UPDATE knowledge_relations SET review_status=:status, reviewed_at=:ts "
            "WHERE id=:id")))
        return sqlError(QStringLiteral("prepare review relation"), q.lastError());
    q.bindValue(QStringLiteral(":status"), domain::relationReviewStatusToString(status));
    q.bindValue(QStringLiteral(":ts"), reviewedAt);
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("review relation"), q.lastError());
    if (q.numRowsAffected() <= 0)
        return domain::AppError(domain::ErrorCode::NotFound,
                                QStringLiteral("relation %1 not found").arg(id));
    return domain::AppError::ok();
}

} // namespace infra
} // namespace kf
