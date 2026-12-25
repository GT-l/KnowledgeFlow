#include "Infrastructure/LearningLoopRepository.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace kf
{
namespace infra
{

using domain::AppError;
using domain::ErrorCode;
using domain::AttemptRecord;

namespace
{

AppError dbError(const QSqlQuery &q, const QString &what)
{
    return AppError(ErrorCode::DatabaseError,
                    QStringLiteral("%1 failed: %2").arg(what, q.lastError().text()));
}

} // namespace

LearningLoopRepository::LearningLoopRepository(Database &db) : m_db(db)
{
}

AppError LearningLoopRepository::insertAttempt(const AttemptRecord &attempt, qint64 *outId)
{
    if (attempt.lessonId <= 0 || attempt.exerciseId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("作答流水的课时/题目非法"));
    if (attempt.attemptDate.isEmpty())
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("作答日期不能为空"));
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "INSERT INTO exercise_attempts(lesson_id,exercise_id,knowledge_id,correct,partial,score,"
        "wrong_reason,attempt_date,created_at) VALUES(?,?,?,?,?,?,?,?,?)"));
    q.addBindValue(attempt.lessonId);
    q.addBindValue(attempt.exerciseId);
    q.addBindValue(attempt.knowledgeId > 0 ? QVariant(attempt.knowledgeId) : QVariant());
    q.addBindValue(attempt.correct ? 1 : 0);
    q.addBindValue(attempt.partial ? 1 : 0);
    q.addBindValue(attempt.score);
    q.addBindValue(attempt.wrongReason.isNull() ? QStringLiteral("") : attempt.wrongReason);
    q.addBindValue(attempt.attemptDate);
    q.addBindValue(Database::nowIsoUtc());
    if (!q.exec())
        return dbError(q, QStringLiteral("insert exercise attempt"));
    if (outId)
        *outId = q.lastInsertId().toLongLong();
    return AppError::ok();
}

AppError LearningLoopRepository::listAttempts(qint64 lessonId,
                                              QList<AttemptRecord> *out) const
{
    if (!out || lessonId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("lessonId 非法"));
    out->clear();
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "SELECT id,lesson_id,exercise_id,knowledge_id,correct,partial,score,wrong_reason,"
        "attempt_date,created_at FROM exercise_attempts WHERE lesson_id=? ORDER BY id ASC"));
    q.addBindValue(lessonId);
    if (!q.exec())
        return dbError(q, QStringLiteral("list exercise attempts"));
    while (q.next())
    {
        AttemptRecord a;
        a.id = q.value(0).toLongLong();
        a.lessonId = q.value(1).toLongLong();
        a.exerciseId = q.value(2).toLongLong();
        a.knowledgeId = q.value(3).toLongLong();
        a.correct = q.value(4).toInt() != 0;
        a.partial = q.value(5).toInt() != 0;
        a.score = q.value(6).toInt();
        a.wrongReason = q.value(7).toString();
        a.attemptDate = q.value(8).toString();
        a.createdAt = q.value(9).toString();
        out->append(a);
    }
    return AppError::ok();
}

AppError LearningLoopRepository::countAttemptsOnDate(qint64 subjectId, const QString &dateIso,
                                                     int *total, int *correct) const
{
    if (total) *total = 0;
    if (correct) *correct = 0;
    if (subjectId <= 0 || dateIso.isEmpty())
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("主题或日期非法"));
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "SELECT COUNT(*), COALESCE(SUM(a.correct),0) FROM exercise_attempts a "
        "JOIN curriculum_lessons l ON l.id = a.lesson_id "
        "WHERE l.subject_id=? AND a.attempt_date=?"));
    q.addBindValue(subjectId);
    q.addBindValue(dateIso);
    if (!q.exec())
        return dbError(q, QStringLiteral("count attempts on date"));
    if (q.next())
    {
        if (total) *total = q.value(0).toInt();
        if (correct) *correct = q.value(1).toInt();
    }
    return AppError::ok();
}

AppError LearningLoopRepository::countTasksOnDate(qint64 subjectId, const QDate &date,
                                                  int *planned, int *completed) const
{
    if (planned) *planned = 0;
    if (completed) *completed = 0;
    if (subjectId <= 0 || !date.isValid())
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("主题或日期非法"));
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "SELECT COUNT(*), COALESCE(SUM(CASE WHEN t.status='completed' THEN 1 ELSE 0 END),0) "
        "FROM daily_tasks t JOIN study_plans p ON p.id = t.plan_id "
        "WHERE p.subject_id=? AND t.date=?"));
    q.addBindValue(subjectId);
    q.addBindValue(date.toString(Qt::ISODate));
    if (!q.exec())
        return dbError(q, QStringLiteral("count tasks on date"));
    if (q.next())
    {
        if (planned) *planned = q.value(0).toInt();
        if (completed) *completed = q.value(1).toInt();
    }
    return AppError::ok();
}

AppError LearningLoopRepository::countLessonsCompletedOnDate(qint64 subjectId,
                                                             const QString &dateIso,
                                                             int *out) const
{
    if (out) *out = 0;
    if (subjectId <= 0 || dateIso.isEmpty())
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("主题或日期非法"));
    const QDate wanted = QDate::fromString(dateIso, Qt::ISODate);
    if (!wanted.isValid())
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("日期格式非法"));
    // completed_at 以 UTC ISO 时间落库，而每日总结按用户本地日期统计；
    // 直接比较 substr(...,1,10) 会在 UTC+8 的 00:00–08:00 漏算当日完成课时。
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "SELECT completed_at FROM lesson_progress p "
        "WHERE p.subject_id=? AND p.completed_at IS NOT NULL AND p.completed_at != ''"));
    q.addBindValue(subjectId);
    if (!q.exec())
        return dbError(q, QStringLiteral("count lessons completed on date"));
    int completed = 0;
    while (q.next())
    {
        const QString raw = q.value(0).toString();
        const QDateTime utc = QDateTime::fromString(raw, Qt::ISODate);
        const QDate day = utc.isValid() ? utc.toLocalTime().date()
                                        : QDate::fromString(raw.left(10), Qt::ISODate);
        if (day == wanted)
            ++completed;
    }
    if (out)
        *out = completed;
    return AppError::ok();
}

AppError LearningLoopRepository::countLessonStatuses(qint64 subjectId, int *mastered,
                                                     int *needsReview) const
{
    if (mastered) *mastered = 0;
    if (needsReview) *needsReview = 0;
    if (subjectId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("主题非法"));
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "SELECT COALESCE(SUM(CASE WHEN status='mastered' THEN 1 ELSE 0 END),0), "
        "COALESCE(SUM(CASE WHEN status='needs_review' THEN 1 ELSE 0 END),0) "
        "FROM lesson_progress WHERE subject_id=?"));
    q.addBindValue(subjectId);
    if (!q.exec())
        return dbError(q, QStringLiteral("count lesson statuses"));
    if (q.next())
    {
        if (mastered) *mastered = q.value(0).toInt();
        if (needsReview) *needsReview = q.value(1).toInt();
    }
    return AppError::ok();
}

AppError LearningLoopRepository::saveSummary(qint64 subjectId, const QDate &date,
                                             const QString &payloadJson)
{
    if (subjectId <= 0 || !date.isValid())
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("主题或日期非法"));
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "INSERT INTO daily_summaries(subject_id,summary_date,payload_json,created_at) "
        "VALUES(?,?,?,?) ON CONFLICT(subject_id,summary_date) DO UPDATE SET "
        "payload_json=excluded.payload_json, created_at=excluded.created_at"));
    q.addBindValue(subjectId);
    q.addBindValue(date.toString(Qt::ISODate));
    q.addBindValue(payloadJson);
    q.addBindValue(Database::nowIsoUtc());
    if (!q.exec())
        return dbError(q, QStringLiteral("save daily summary"));
    return AppError::ok();
}

AppError LearningLoopRepository::findSummary(qint64 subjectId, const QDate &date,
                                             QString *payloadJson, bool *found) const
{
    if (found) *found = false;
    if (payloadJson) payloadJson->clear();
    if (subjectId <= 0 || !date.isValid())
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("主题或日期非法"));
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "SELECT payload_json FROM daily_summaries WHERE subject_id=? AND summary_date=?"));
    q.addBindValue(subjectId);
    q.addBindValue(date.toString(Qt::ISODate));
    if (!q.exec())
        return dbError(q, QStringLiteral("find daily summary"));
    if (q.next())
    {
        if (found) *found = true;
        if (payloadJson) *payloadJson = q.value(0).toString();
    }
    return AppError::ok();
}

AppError LearningLoopRepository::listOverdueReviews(qint64 subjectId, const QDate &beforeDate,
                                                    QList<domain::OverdueReview> *out) const
{
    if (out) out->clear();
    if (!out || subjectId <= 0 || !beforeDate.isValid())
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("参数非法"));
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "SELECT s.knowledge_id, s.due_date FROM review_states s "
        "JOIN knowledge_points k ON k.id = s.knowledge_id "
        "WHERE s.subject_id=? AND s.due_date < ? "
        "AND k.review_status='confirmed' AND k.merged_into_id IS NULL "
        "ORDER BY s.due_date ASC, s.knowledge_id ASC"));
    q.addBindValue(subjectId);
    q.addBindValue(beforeDate.toString(Qt::ISODate));
    if (!q.exec())
        return dbError(q, QStringLiteral("list overdue reviews"));
    while (q.next())
    {
        domain::OverdueReview item;
        item.knowledgeId = q.value(0).toLongLong();
        item.dueDate = q.value(1).toString();
        out->append(item);
    }
    return AppError::ok();
}

AppError LearningLoopRepository::lessonIdsForKnowledge(qint64 knowledgeId,
                                                       QList<qint64> *out) const
{
    if (!out || knowledgeId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("knowledgeId 非法"));
    out->clear();
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "SELECT lesson_id FROM lesson_knowledge_mapping WHERE knowledge_id=? ORDER BY lesson_id"));
    q.addBindValue(knowledgeId);
    if (!q.exec())
        return dbError(q, QStringLiteral("lessons for knowledge"));
    while (q.next())
        out->append(q.value(0).toLongLong());
    return AppError::ok();
}

} // namespace infra
} // namespace kf
