#include "KnowledgeRepository.h"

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

QVariant nonNullText(const QString &text)
{
    return QVariant(text.isEmpty() ? QStringLiteral("") : text);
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
                "evidence_end,relation_type,weight,algorithm) "
                "VALUES (:k,:r,:s,:t,:st,:en,:rel,:w,:alg)")))
        {
            return sqlError(QStringLiteral("prepare insert evidence"), q.lastError());
        }
        q.bindValue(QStringLiteral(":k"), knowledgeId);
        q.bindValue(QStringLiteral(":r"), item.resourceId);
        q.bindValue(QStringLiteral(":s"), item.segmentId > 0 ? QVariant(item.segmentId) : QVariant());
        q.bindValue(QStringLiteral(":t"), nonNullText(item.evidenceText));
        q.bindValue(QStringLiteral(":st"), item.evidenceStart);
        q.bindValue(QStringLiteral(":en"), item.evidenceEnd);
        q.bindValue(QStringLiteral(":rel"), nonNullText(item.relationType));
        q.bindValue(QStringLiteral(":w"), item.weight);
        q.bindValue(QStringLiteral(":alg"), nonNullText(algorithm));
        if (!q.exec())
            return sqlError(QStringLiteral("insert evidence"), q.lastError());
    }

    if (!tx.commit())
        return sqlError(QStringLiteral("commit evidence"), QSqlError());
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
        QSqlQuery q(db);
        if (!q.prepare(QStringLiteral(
                "UPDATE knowledge_points SET description=:d, keywords=:kw, algorithm=:alg, "
                "algorithm_version=:av, score=:sc, confidence=:cf, updated_at=:ts WHERE id=:id")))
        {
            return sqlError(QStringLiteral("prepare update candidate"), q.lastError());
        }
        q.bindValue(QStringLiteral(":d"), nonNullText(candidate.summary));
        q.bindValue(QStringLiteral(":kw"), nonNullText(candidate.keywords.join(QLatin1Char(','))));
        q.bindValue(QStringLiteral(":alg"), nonNullText(candidate.algorithm));
        q.bindValue(QStringLiteral(":av"), nonNullText(candidate.algorithmVersion));
        q.bindValue(QStringLiteral(":sc"), candidate.score);
        q.bindValue(QStringLiteral(":cf"), candidate.confidence);
        q.bindValue(QStringLiteral(":ts"), now);
        q.bindValue(QStringLiteral(":id"), existingId);
        if (!q.exec())
            return sqlError(QStringLiteral("update candidate"), q.lastError());

        const AppError evidenceError =
            replaceEvidence(existingId, candidate.algorithm, candidate.evidence);
        if (!evidenceError.isOk())
            return evidenceError;

        if (outOutcome)
            *outOutcome = UpsertOutcome::Updated;
        if (outId)
            *outId = existingId;
        return AppError::ok();
    }

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "INSERT INTO knowledge_points "
            "(subject_id,parent_id,name,description,content,difficulty,estimated_minutes,"
            "importance,review_status,keywords,algorithm,algorithm_version,score,confidence,"
            "source_type,created_at,updated_at) "
            "VALUES (:s,NULL,:n,:d,'',2,20,2,'candidate',:kw,:alg,:av,:sc,:cf,'auto',:ts,:ts)")))
    {
        return sqlError(QStringLiteral("prepare insert candidate"), q.lastError());
    }
    q.bindValue(QStringLiteral(":s"), subjectId);
    q.bindValue(QStringLiteral(":n"), nonNullText(candidate.name));
    q.bindValue(QStringLiteral(":d"), nonNullText(candidate.summary));
    q.bindValue(QStringLiteral(":kw"), nonNullText(candidate.keywords.join(QLatin1Char(','))));
    q.bindValue(QStringLiteral(":alg"), nonNullText(candidate.algorithm));
    q.bindValue(QStringLiteral(":av"), nonNullText(candidate.algorithmVersion));
    q.bindValue(QStringLiteral(":sc"), candidate.score);
    q.bindValue(QStringLiteral(":cf"), candidate.confidence);
    q.bindValue(QStringLiteral(":ts"), now);
    if (!q.exec())
        return sqlError(QStringLiteral("insert candidate"), q.lastError());

    const qint64 knowledgeId = q.lastInsertId().toLongLong();
    const AppError evidenceError =
        replaceEvidence(knowledgeId, candidate.algorithm, candidate.evidence);
    if (!evidenceError.isOk())
        return evidenceError;

    if (outOutcome)
        *outOutcome = UpsertOutcome::Created;
    if (outId)
        *outId = knowledgeId;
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

    for (int i = 0; out && i < out->size(); ++i)
    {
        QSqlQuery evidenceQuery(db);
        if (!evidenceQuery.prepare(QStringLiteral(
                "SELECT resource_id,segment_id,evidence_text,evidence_start,evidence_end,"
                "weight FROM knowledge_sources WHERE knowledge_id=:k ORDER BY weight DESC, id")))
        {
            return sqlError(QStringLiteral("prepare list evidence"), evidenceQuery.lastError());
        }
        evidenceQuery.bindValue(QStringLiteral(":k"), ids.at(i));
        if (!evidenceQuery.exec())
            return sqlError(QStringLiteral("list evidence"), evidenceQuery.lastError());
        while (evidenceQuery.next())
        {
            domain::CandidateEvidence item;
            item.resourceId = evidenceQuery.value(QStringLiteral("resource_id")).toLongLong();
            item.segmentId = evidenceQuery.value(QStringLiteral("segment_id")).toLongLong();
            item.evidenceText = evidenceQuery.value(QStringLiteral("evidence_text")).toString();
            item.evidenceStart = evidenceQuery.value(QStringLiteral("evidence_start")).toInt();
            item.evidenceEnd = evidenceQuery.value(QStringLiteral("evidence_end")).toInt();
            item.weight = evidenceQuery.value(QStringLiteral("weight")).toDouble();
            out->operator[](i).evidence.append(item);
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

} // namespace infra
} // namespace kf
