#include "DuplicateRepository.h"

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

void fillCandidate(const QSqlQuery &q, domain::DuplicateCandidate *out)
{
    out->id = q.value(QStringLiteral("id")).toLongLong();
    out->subjectId = q.value(QStringLiteral("subject_id")).toLongLong();
    out->sourceId = q.value(QStringLiteral("source_id")).toLongLong();
    out->targetId = q.value(QStringLiteral("target_id")).toLongLong();
    out->score = q.value(QStringLiteral("score")).toDouble();
    out->reason = q.value(QStringLiteral("reason")).toString();
    out->algorithm = q.value(QStringLiteral("algorithm")).toString();
    out->algorithmVersion = q.value(QStringLiteral("algorithm_version")).toString();
    out->status = domain::duplicateStatusFromString(
        q.value(QStringLiteral("status")).toString());
    out->mergedIntoId = q.value(QStringLiteral("merged_into_id")).toLongLong();
    out->createdAt = q.value(QStringLiteral("created_at")).toString();
    out->reviewedAt = q.value(QStringLiteral("reviewed_at")).toString();
}

} // namespace

DuplicateRepository::DuplicateRepository(Database &db)
    : m_db(db)
{
}

domain::AppError DuplicateRepository::upsertSuggestions(
    qint64 subjectId, const QList<domain::DuplicateCandidate> &items, int *inserted)
{
    if (inserted)
        *inserted = 0;
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for duplicates"));

    // FIX-03 F-18：INSERT OR IGNORE 会连带吞掉外键/CHECK 违例（违例被当成「0 行」静默跳过）。
    // 改为只忽略唯一索引 idx_kdup_pair(source_id,target_id) 的冲突，其余约束照常报错。
    // BEGIN 失败也必须进入错误链（F-11）。
    DbTransaction tx(db);
    if (!tx.isActive())
        return sqlError(QStringLiteral("BEGIN upsert duplicate"), QSqlError(tx.errorText()));
    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "INSERT INTO knowledge_duplicates "
            "(subject_id,source_id,target_id,score,reason,algorithm,algorithm_version,"
            "status,merged_into_id,created_at,reviewed_at) "
            "VALUES (:s,:src,:dst,:score,:reason,:algo,:ver,'suggested',NULL,:ts,'') "
            "ON CONFLICT(source_id,target_id) DO NOTHING")))
        return sqlError(QStringLiteral("prepare upsert duplicate"), q.lastError());

    int count = 0;
    for (const domain::DuplicateCandidate &item : items)
    {
        q.bindValue(QStringLiteral(":s"), subjectId);
        q.bindValue(QStringLiteral(":src"), item.sourceId);
        q.bindValue(QStringLiteral(":dst"), item.targetId);
        q.bindValue(QStringLiteral(":score"), item.score);
        q.bindValue(QStringLiteral(":reason"), item.reason);
        q.bindValue(QStringLiteral(":algo"), item.algorithm);
        q.bindValue(QStringLiteral(":ver"), item.algorithmVersion);
        q.bindValue(QStringLiteral(":ts"), Database::nowIsoUtc());
        if (!q.exec())
            return sqlError(QStringLiteral("upsert duplicate"), q.lastError());
        count += q.numRowsAffected() > 0 ? 1 : 0;
    }
    if (!tx.commit())
        return sqlError(QStringLiteral("commit duplicate upsert"), QSqlError());
    if (inserted)
        *inserted = count;
    return domain::AppError::ok();
}

domain::AppError DuplicateRepository::list(qint64 subjectId, int statusFilter,
                                           QList<domain::DuplicateCandidate> *out)
{
    if (out)
        out->clear();
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for duplicates"));

    QSqlQuery q(db);
    QString sql = QStringLiteral(
        "SELECT * FROM knowledge_duplicates WHERE subject_id=:s");
    if (statusFilter >= 0)
        sql += QStringLiteral(" AND status=:st");
    sql += QStringLiteral(" ORDER BY score DESC, id ASC");
    if (!q.prepare(sql))
        return sqlError(QStringLiteral("prepare list duplicates"), q.lastError());
    q.bindValue(QStringLiteral(":s"), subjectId);
    if (statusFilter >= 0)
        q.bindValue(QStringLiteral(":st"),
                    domain::duplicateStatusToString(static_cast<domain::DuplicateStatus>(statusFilter)));
    if (!q.exec())
        return sqlError(QStringLiteral("list duplicates"), q.lastError());
    while (q.next())
    {
        if (!out)
            continue;
        domain::DuplicateCandidate item;
        fillCandidate(q, &item);
        out->append(item);
    }
    return domain::AppError::ok();
}

domain::AppError DuplicateRepository::find(qint64 id, domain::DuplicateCandidate *out)
{
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for duplicates"));

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral("SELECT * FROM knowledge_duplicates WHERE id=:id")))
        return sqlError(QStringLiteral("prepare find duplicate"), q.lastError());
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("find duplicate"), q.lastError());
    if (!q.next())
        return domain::AppError(domain::ErrorCode::NotFound,
                                QStringLiteral("duplicate candidate %1 not found").arg(id));
    if (out)
        fillCandidate(q, out);
    return domain::AppError::ok();
}

domain::AppError DuplicateRepository::setReview(qint64 id, domain::DuplicateStatus status,
                                                const QString &reviewedAt)
{
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for duplicates"));
    return setReviewInTransaction(db, id, status, reviewedAt);
}

domain::AppError DuplicateRepository::setReviewInTransaction(
    const QSqlDatabase &db, qint64 id, domain::DuplicateStatus status, const QString &reviewedAt)
{
    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "UPDATE knowledge_duplicates SET status=:st,reviewed_at=:ts WHERE id=:id")))
        return sqlError(QStringLiteral("prepare review duplicate"), q.lastError());
    q.bindValue(QStringLiteral(":st"), domain::duplicateStatusToString(status));
    q.bindValue(QStringLiteral(":ts"), reviewedAt);
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("review duplicate"), q.lastError());
    // FIX-03 F-18：UPDATE 命中 0 行必须返回 NotFound，不得当作成功（F-13 回滚依赖此错误）。
    if (q.numRowsAffected() == 0)
        return domain::AppError(domain::ErrorCode::NotFound,
                                QStringLiteral("duplicate candidate %1 not found for review").arg(id));
    return domain::AppError::ok();
}

domain::AppError DuplicateRepository::markMerged(qint64 id, qint64 targetId,
                                                 const QString &reviewedAt)
{
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for duplicates"));
    return markMergedInTransaction(db, id, targetId, reviewedAt);
}

domain::AppError DuplicateRepository::markMergedInTransaction(
    const QSqlDatabase &db, qint64 id, qint64 targetId, const QString &reviewedAt)
{
    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "UPDATE knowledge_duplicates SET status='merged',merged_into_id=:t,"
            "reviewed_at=:ts WHERE id=:id")))
        return sqlError(QStringLiteral("prepare mark duplicate merged"), q.lastError());
    q.bindValue(QStringLiteral(":t"), targetId);
    q.bindValue(QStringLiteral(":ts"), reviewedAt);
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("mark duplicate merged"), q.lastError());
    // FIX-03 F-18：UPDATE 命中 0 行 → NotFound。
    if (q.numRowsAffected() == 0)
        return domain::AppError(domain::ErrorCode::NotFound,
                                QStringLiteral("duplicate candidate %1 not found for markMerged").arg(id));
    return domain::AppError::ok();
}

domain::AppError DuplicateRepository::resolveAfterMerge(qint64 sourceId, qint64 targetId,
                                                        const QString &reviewedAt)
{
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("no thread-local sqlite connection for duplicates"));
    return resolveAfterMergeInTransaction(db, sourceId, targetId, reviewedAt);
}

domain::AppError DuplicateRepository::resolveAfterMergeInTransaction(
    const QSqlDatabase &db, qint64 sourceId, qint64 targetId, const QString &reviewedAt)
{
    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "UPDATE knowledge_duplicates SET status='merged',merged_into_id=:t,"
            "reviewed_at=:ts WHERE (source_id=:s OR target_id=:s) "
            "AND status='suggested'")))
        return sqlError(QStringLiteral("prepare resolve duplicates"), q.lastError());
    q.bindValue(QStringLiteral(":t"), targetId);
    q.bindValue(QStringLiteral(":ts"), reviewedAt);
    q.bindValue(QStringLiteral(":s"), sourceId);
    if (!q.exec())
        return sqlError(QStringLiteral("resolve duplicates after merge"), q.lastError());
    // 批量清理：命中 0 行属正常（没有其它悬挂建议），不报 NotFound。
    return domain::AppError::ok();
}

} // namespace infra
} // namespace kf
