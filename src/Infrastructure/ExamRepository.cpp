#include "Infrastructure/ExamRepository.h"

#include <QSqlError>
#include <QSqlQuery>

namespace kf
{
namespace infra
{

namespace
{

const char *const kColumns =
    "id, subject_id, name, paper_session_id, time_limit_minutes, question_count, "
    "status, started_at, ended_at, score, correct_count, answered_count, total_seconds, shortfall";

domain::Exam readRow(const QSqlQuery &q)
{
    domain::Exam exam;
    exam.id = q.value(0).toLongLong();
    exam.subjectId = q.value(1).toLongLong();
    exam.name = q.value(2).toString();
    exam.paperSessionId = q.value(3).toString();
    exam.timeLimitMinutes = q.value(4).toInt();
    exam.questionCount = q.value(5).toInt();
    exam.status = domain::examStatusFromString(q.value(6).toString());
    exam.startedAt = q.value(7).toString();
    exam.endedAt = q.value(8).toString();
    exam.score = q.value(9).toInt();
    exam.correctCount = q.value(10).toInt();
    exam.answeredCount = q.value(11).toInt();
    exam.totalSeconds = q.value(12).toInt();
    exam.shortfall = q.value(13).toString();
    return exam;
}

domain::ExamSummary readSummary(const QSqlQuery &q)
{
    domain::ExamSummary summary;
    summary.id = q.value(0).toLongLong();
    summary.subjectId = q.value(1).toLongLong();
    summary.name = q.value(2).toString();
    summary.startedAt = q.value(3).toString();
    summary.endedAt = q.value(4).toString();
    summary.status = domain::examStatusFromString(q.value(5).toString());
    summary.score = q.value(6).toInt();
    summary.questionCount = q.value(7).toInt();
    summary.correctCount = q.value(8).toInt();
    return summary;
}

AppError sqlFailure(const QSqlQuery &q, const char *what)
{
    return AppError(ErrorCode::DatabaseError,
                    QStringLiteral("%1 failed: %2").arg(QLatin1String(what),
                                                         q.lastError().text()));
}

} // namespace

ExamRepository::ExamRepository(Database &db) : m_db(db)
{
}

AppError ExamRepository::insert(const domain::Exam &exam, qint64 *outId)
{
    if (outId)
        *outId = 0;
    if (exam.subjectId <= 0 || exam.paperSessionId.isEmpty())
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("exam insert: subject and paper session required"));

    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "INSERT INTO exams (subject_id, name, paper_session_id, time_limit_minutes, "
        "question_count, status, started_at, ended_at, score, correct_count, "
        "answered_count, total_seconds, shortfall) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?)"));
    q.addBindValue(exam.subjectId);
    q.addBindValue(exam.name.isEmpty() ? QStringLiteral("") : exam.name);
    q.addBindValue(exam.paperSessionId);
    q.addBindValue(exam.timeLimitMinutes);
    q.addBindValue(exam.questionCount);
    q.addBindValue(domain::examStatusToString(exam.status));
    q.addBindValue(exam.startedAt.isEmpty() ? Database::nowIsoUtc() : exam.startedAt);
    q.addBindValue(exam.endedAt.isEmpty() ? QStringLiteral("") : exam.endedAt);
    q.addBindValue(exam.score);
    q.addBindValue(exam.correctCount);
    q.addBindValue(exam.answeredCount);
    q.addBindValue(exam.totalSeconds);
    q.addBindValue(exam.shortfall.isEmpty() ? QStringLiteral("none") : exam.shortfall);
    if (!q.exec())
        return sqlFailure(q, "exam insert");
    if (outId)
        *outId = q.lastInsertId().toLongLong();
    return AppError::ok();
}

AppError ExamRepository::find(qint64 examId, domain::Exam *out)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral("SELECT %1 FROM exams WHERE id=?").arg(QLatin1String(kColumns)));
    q.addBindValue(examId);
    if (!q.exec())
        return sqlFailure(q, "exam find");
    if (!q.next())
        return AppError(ErrorCode::NotFound,
                        QStringLiteral("exam %1 not found").arg(examId));
    if (out)
        *out = readRow(q);
    q.finish();
    return AppError::ok();
}

AppError ExamRepository::findBySession(const QString &sessionId, domain::Exam *out)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral("SELECT %1 FROM exams WHERE paper_session_id=? ORDER BY id DESC")
                  .arg(QLatin1String(kColumns)));
    q.addBindValue(sessionId);
    if (!q.exec())
        return sqlFailure(q, "exam find by session");
    if (!q.next())
        return AppError(ErrorCode::NotFound,
                        QStringLiteral("exam for session %1 not found").arg(sessionId));
    if (out)
        *out = readRow(q);
    q.finish();
    return AppError::ok();
}

AppError ExamRepository::listBySubject(qint64 subjectId, int limit,
                                       QList<domain::ExamSummary> *out)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    QString sql = QStringLiteral(
        "SELECT id, subject_id, name, started_at, ended_at, status, score, question_count, "
        "correct_count FROM exams WHERE subject_id=? ORDER BY started_at DESC, id DESC");
    if (limit > 0)
        sql += QStringLiteral(" LIMIT %1").arg(limit);
    q.prepare(sql);
    q.addBindValue(subjectId);
    if (!q.exec())
        return sqlFailure(q, "exam list");
    if (out)
    {
        out->clear();
        while (q.next())
            out->append(readSummary(q));
    }
    q.finish();
    return AppError::ok();
}

AppError ExamRepository::finish(qint64 examId, domain::ExamStatus status, int score,
                                int correctCount, int answeredCount, int totalSeconds,
                                const QString *endedAt)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    // 只有 active 可结束：已交卷/超时是终态，防止重复提交篡改成绩。
    q.prepare(QStringLiteral(
        "UPDATE exams SET status=?, ended_at=?, score=?, correct_count=?, "
        "answered_count=?, total_seconds=? WHERE id=? AND status='active'"));
    q.addBindValue(domain::examStatusToString(status));
    q.addBindValue(endedAt && !endedAt->isEmpty() ? *endedAt : Database::nowIsoUtc());
    q.addBindValue(score);
    q.addBindValue(correctCount);
    q.addBindValue(answeredCount);
    q.addBindValue(totalSeconds);
    q.addBindValue(examId);
    if (!q.exec())
        return sqlFailure(q, "exam finish");
    if (q.numRowsAffected() <= 0)
    {
        domain::Exam existing;
        const AppError found = find(examId, &existing);
        if (!found.isOk())
            return found;
        return AppError(ErrorCode::AlreadyExists,
                        QStringLiteral("exam %1 already finished or not found").arg(examId));
    }
    return AppError::ok();
}

} // namespace infra
} // namespace kf
