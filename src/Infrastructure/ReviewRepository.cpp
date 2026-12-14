#include "Infrastructure/ReviewRepository.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace kf
{
namespace infra
{

ReviewRepository::ReviewRepository(Database &db) : m_db(db) {}

AppError ReviewRepository::findState(qint64 knowledgeId, domain::ReviewState *out, bool *found)
{
    if (found) *found = false;
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "SELECT knowledge_id, subject_id, repetition, interval_days, ease_factor, due_date, "
        "last_reviewed_at, lapses, algorithm, algorithm_version, updated_at "
        "FROM review_states WHERE knowledge_id = ?"));
    q.addBindValue(knowledgeId);
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("find review state failed: %1").arg(q.lastError().text()));
    }
    if (q.next())
    {
        if (out)
        {
            out->knowledgeId = q.value(0).toLongLong();
            out->subjectId = q.value(1).toLongLong();
            out->repetition = q.value(2).toInt();
            out->intervalDays = q.value(3).toInt();
            out->easeFactor = q.value(4).toDouble();
            out->dueDate = q.value(5).toString();
            out->lastReviewedAt = q.value(6).toString();
            out->lapses = q.value(7).toInt();
            out->algorithm = q.value(8).toString();
            out->algorithmVersion = q.value(9).toString();
            out->updatedAt = q.value(10).toString();
        }
        if (found) *found = true;
    }
    return AppError::ok();
}

AppError ReviewRepository::listStates(qint64 subjectId, QList<domain::ReviewState> *out)
{
    if (out) out->clear();
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "SELECT knowledge_id, subject_id, repetition, interval_days, ease_factor, due_date, "
        "last_reviewed_at, lapses, algorithm, algorithm_version, updated_at "
        "FROM review_states WHERE subject_id = ? ORDER BY due_date ASC, knowledge_id ASC"));
    q.addBindValue(subjectId);
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("list review states failed: %1").arg(q.lastError().text()));
    }
    if (out)
    {
        while (q.next())
        {
            domain::ReviewState state;
            state.knowledgeId = q.value(0).toLongLong();
            state.subjectId = q.value(1).toLongLong();
            state.repetition = q.value(2).toInt();
            state.intervalDays = q.value(3).toInt();
            state.easeFactor = q.value(4).toDouble();
            state.dueDate = q.value(5).toString();
            state.lastReviewedAt = q.value(6).toString();
            state.lapses = q.value(7).toInt();
            state.algorithm = q.value(8).toString();
            state.algorithmVersion = q.value(9).toString();
            state.updatedAt = q.value(10).toString();
            out->append(state);
        }
    }
    return AppError::ok();
}

AppError ReviewRepository::upsertState(const domain::ReviewState &state)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "INSERT INTO review_states "
        "(subject_id, knowledge_id, repetition, interval_days, ease_factor, due_date, "
        " last_reviewed_at, lapses, algorithm, algorithm_version, updated_at) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
        "ON CONFLICT(knowledge_id) DO UPDATE SET "
        " subject_id = excluded.subject_id, repetition = excluded.repetition, "
        " interval_days = excluded.interval_days, ease_factor = excluded.ease_factor, "
        " due_date = excluded.due_date, last_reviewed_at = excluded.last_reviewed_at, "
        " lapses = excluded.lapses, algorithm = excluded.algorithm, "
        " algorithm_version = excluded.algorithm_version, updated_at = excluded.updated_at"));
    q.addBindValue(state.subjectId);
    q.addBindValue(state.knowledgeId);
    q.addBindValue(state.repetition);
    q.addBindValue(state.intervalDays);
    q.addBindValue(state.easeFactor);
    q.addBindValue(state.dueDate);
    q.addBindValue(state.lastReviewedAt.isNull() ? QString::fromUtf8("") : state.lastReviewedAt);
    q.addBindValue(state.lapses);
    q.addBindValue(state.algorithm);
    q.addBindValue(state.algorithmVersion);
    q.addBindValue(state.updatedAt.isEmpty() ? Database::nowIsoUtc() : state.updatedAt);
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("upsert review state failed: %1").arg(q.lastError().text()));
    }
    return AppError::ok();
}

AppError ReviewRepository::saveReview(const domain::ReviewState &state, int quality,
                                      int previousInterval, int nextInterval,
                                      double easeFactor, const QString &reviewedAt)
{
    QSqlDatabase connection = m_db.acquireForCurrentThread();
    DbTransaction tx(connection);
    if (!tx.isActive())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("cannot begin review transaction: %1").arg(tx.errorText()));
    }

    QSqlQuery record(connection);
    record.prepare(QStringLiteral(
        "INSERT INTO review_records "
        "(knowledge_id, quality, previous_interval, next_interval, ease_factor, "
        " reviewed_at, algorithm_version) VALUES (?, ?, ?, ?, ?, ?, ?)"));
    record.addBindValue(state.knowledgeId);
    record.addBindValue(quality);
    record.addBindValue(previousInterval);
    record.addBindValue(nextInterval);
    record.addBindValue(easeFactor);
    record.addBindValue(reviewedAt);
    record.addBindValue(state.algorithmVersion);
    if (!record.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("insert review record failed: %1").arg(record.lastError().text()));
    }

    QSqlQuery stateQuery(connection);
    stateQuery.prepare(QStringLiteral(
        "INSERT INTO review_states "
        "(subject_id, knowledge_id, repetition, interval_days, ease_factor, due_date, "
        " last_reviewed_at, lapses, algorithm, algorithm_version, updated_at) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
        "ON CONFLICT(knowledge_id) DO UPDATE SET "
        " subject_id = excluded.subject_id, repetition = excluded.repetition, "
        " interval_days = excluded.interval_days, ease_factor = excluded.ease_factor, "
        " due_date = excluded.due_date, last_reviewed_at = excluded.last_reviewed_at, "
        " lapses = excluded.lapses, algorithm = excluded.algorithm, "
        " algorithm_version = excluded.algorithm_version, updated_at = excluded.updated_at"));
    stateQuery.addBindValue(state.subjectId);
    stateQuery.addBindValue(state.knowledgeId);
    stateQuery.addBindValue(state.repetition);
    stateQuery.addBindValue(state.intervalDays);
    stateQuery.addBindValue(state.easeFactor);
    stateQuery.addBindValue(state.dueDate);
    stateQuery.addBindValue(reviewedAt);
    stateQuery.addBindValue(state.lapses);
    stateQuery.addBindValue(state.algorithm);
    stateQuery.addBindValue(state.algorithmVersion);
    stateQuery.addBindValue(reviewedAt);
    if (!stateQuery.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("update review state failed: %1").arg(stateQuery.lastError().text()));
    }

    if (!tx.commit())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("commit review transaction failed: %1").arg(tx.errorText()));
    }
    return AppError::ok();
}

AppError ReviewRepository::listDue(qint64 subjectId, const QDate &date, int limit,
                                  QList<domain::ReviewQueueItem> *out)
{
    if (out) out->clear();
    if (!date.isValid())
    {
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("due date query requires a valid date"));
    }
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "SELECT s.knowledge_id, s.subject_id, k.name, s.due_date, s.interval_days, "
        "       s.ease_factor, k.importance, "
        "       COALESCE(e.user_minutes, e.algorithm_minutes, k.estimated_minutes) "
        "FROM review_states s "
        "JOIN knowledge_points k ON k.id = s.knowledge_id "
        "     AND k.review_status = 'confirmed' AND k.merged_into_id IS NULL "
        "LEFT JOIN knowledge_effort_estimates e ON e.knowledge_id = k.id "
        "WHERE s.subject_id = ? AND s.due_date <= ? "
        "ORDER BY s.due_date ASC, k.importance DESC, s.knowledge_id ASC "
        "LIMIT ?"));
    q.addBindValue(subjectId);
    q.addBindValue(date.toString(Qt::ISODate));
    q.addBindValue(limit > 0 ? limit : -1);
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("list due reviews failed: %1").arg(q.lastError().text()));
    }
    if (out)
    {
        while (q.next())
        {
            domain::ReviewQueueItem item;
            item.knowledgeId = q.value(0).toLongLong();
            item.subjectId = q.value(1).toLongLong();
            item.knowledgeName = q.value(2).toString();
            item.dueDate = q.value(3).toString();
            item.intervalDays = q.value(4).toInt();
            item.easeFactor = q.value(5).toDouble();
            item.importance = q.value(6).toInt();
            item.estimatedMinutes = q.value(7).toInt();
            const QDate due = QDate::fromString(item.dueDate, Qt::ISODate);
            item.overdueDays = due.isValid()
                                   ? static_cast<int>(due.daysTo(date))
                                   : 0;
            out->append(item);
        }
    }
    return AppError::ok();
}

AppError ReviewRepository::countDue(qint64 subjectId, const QDate &date, int *out)
{
    if (out) *out = 0;
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "SELECT COUNT(*) FROM review_states s "
        "JOIN knowledge_points k ON k.id = s.knowledge_id "
        "     AND k.review_status = 'confirmed' AND k.merged_into_id IS NULL "
        "WHERE s.subject_id = ? AND s.due_date <= ?"));
    q.addBindValue(subjectId);
    q.addBindValue(date.toString(Qt::ISODate));
    if (!q.exec() || !q.next())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("count due reviews failed: %1").arg(q.lastError().text()));
    }
    if (out) *out = q.value(0).toInt();
    return AppError::ok();
}

AppError ReviewRepository::stats(qint64 subjectId, const QDate &date,
                                 domain::ReviewStats *out)
{
    domain::ReviewStats stats;
    QSqlQuery states(m_db.acquireForCurrentThread());
    states.prepare(QStringLiteral(
        "SELECT COUNT(*), COALESCE(AVG(ease_factor), 0), "
        "       COALESCE(AVG(interval_days), 0), "
        "       SUM(CASE WHEN due_date <= ? THEN 1 ELSE 0 END) "
        "FROM review_states WHERE subject_id = ?"));
    states.addBindValue(date.toString(Qt::ISODate));
    states.addBindValue(subjectId);
    if (!states.exec() || !states.next())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("review stats failed: %1").arg(states.lastError().text()));
    }
    stats.stateCount = states.value(0).toInt();
    stats.averageEase = stats.stateCount > 0 ? states.value(1).toDouble() : 0.0;
    stats.averageIntervalDays = stats.stateCount > 0 ? states.value(2).toDouble() : 0.0;
    stats.dueCount = states.value(3).toInt();

    QSqlQuery records(m_db.acquireForCurrentThread());
    records.prepare(QStringLiteral(
        "SELECT COUNT(*), SUM(CASE WHEN rr.quality < 3 THEN 1 ELSE 0 END) "
        "FROM review_records rr "
        "JOIN knowledge_points k ON k.id = rr.knowledge_id "
        "WHERE k.subject_id = ?"));
    records.addBindValue(subjectId);
    if (!records.exec() || !records.next())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("review record stats failed: %1").arg(records.lastError().text()));
    }
    stats.reviewCount = records.value(0).toInt();
    stats.lapseCount = records.value(1).toInt();
    if (out) *out = stats;
    return AppError::ok();
}

AppError ReviewRepository::enroll(qint64 subjectId, const QDate &dueDate,
                                 const QString &algorithm, const QString &version, int *created)
{
    if (created) *created = 0;
    if (!dueDate.isValid())
    {
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("enroll requires a valid due date"));
    }
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "INSERT INTO review_states "
        "(subject_id, knowledge_id, repetition, interval_days, ease_factor, due_date, "
        " last_reviewed_at, lapses, algorithm, algorithm_version, updated_at) "
        "SELECT ?, k.id, 0, 0, 2.5, ?, '', 0, ?, ?, ? "
        "FROM knowledge_points k "
        "WHERE k.subject_id = ? AND k.review_status = 'confirmed' "
        "  AND k.merged_into_id IS NULL "
        "  AND NOT EXISTS (SELECT 1 FROM review_states s WHERE s.knowledge_id = k.id)"));
    q.addBindValue(subjectId);
    q.addBindValue(dueDate.toString(Qt::ISODate));
    q.addBindValue(algorithm);
    q.addBindValue(version);
    q.addBindValue(Database::nowIsoUtc());
    q.addBindValue(subjectId);
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("enroll review states failed: %1").arg(q.lastError().text()));
    }
    if (created) *created = q.numRowsAffected();
    return AppError::ok();
}

AppError ReviewRepository::listReviews(qint64 knowledgeId, int limit,
                                      QList<int> *qualities,
                                      QList<QString> *reviewedAt) const
{
    if (qualities) qualities->clear();
    if (reviewedAt) reviewedAt->clear();
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "SELECT quality, reviewed_at FROM review_records "
        "WHERE knowledge_id = ? ORDER BY reviewed_at DESC, id DESC LIMIT ?"));
    q.addBindValue(knowledgeId);
    q.addBindValue(limit > 0 ? limit : -1);
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("list review records failed: %1").arg(q.lastError().text()));
    }
    while (q.next())
    {
        if (qualities) qualities->append(q.value(0).toInt());
        if (reviewedAt) reviewedAt->append(q.value(1).toString());
    }
    return AppError::ok();
}

} // namespace infra
} // namespace kf
