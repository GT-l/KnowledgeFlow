#include "Infrastructure/AnalysisRepository.h"

#include <QSqlError>
#include <QSqlQuery>

namespace kf
{
namespace infra
{

AnalysisRepository::AnalysisRepository(Database &db)
    : m_db(db)
{
}

domain::AppError AnalysisRepository::dailyStudySeconds(qint64 subjectId,
                                                       const QDate &from,
                                                       const QDate &to,
                                                       QList<domain::ActivityDay> *out)
{
    if (out)
        out->clear();
    if (!out)
        return domain::AppError(ErrorCode::InvalidArgument,
                                QStringLiteral("dailyStudySeconds: out is null"));

    QSqlQuery q(m_db.connection());
    q.prepare(QStringLiteral(
        "SELECT date(sr.started_at) AS d, "
        "       COALESCE(SUM(sr.duration_seconds), 0) "
        "FROM study_records sr "
        "JOIN knowledge_points kp ON kp.id = sr.knowledge_id "
        "WHERE kp.subject_id = :sid AND sr.completed_at IS NOT NULL "
        "  AND date(sr.started_at) BETWEEN :fromDate AND :toDate "
        "GROUP BY d ORDER BY d"));
    q.bindValue(QStringLiteral(":sid"), subjectId);
    q.bindValue(QStringLiteral(":fromDate"), from.toString(Qt::ISODate));
    q.bindValue(QStringLiteral(":toDate"), to.toString(Qt::ISODate));
    if (!q.exec())
        return domain::AppError(ErrorCode::DatabaseError,
                                QStringLiteral("dailyStudySeconds failed: %1")
                                    .arg(q.lastError().text()));

    while (q.next())
    {
        domain::ActivityDay day;
        day.date = QDate::fromString(q.value(0).toString(), Qt::ISODate);
        day.studySeconds = q.value(1).toInt();
        day.studyMinutes = day.studySeconds / 60;
        if (day.date.isValid())
            out->append(day);
    }
    return domain::AppError::ok();
}

domain::AppError AnalysisRepository::dailyCompletedTasks(qint64 subjectId,
                                                         const QDate &from,
                                                         const QDate &to,
                                                         QList<domain::ActivityDay> *out)
{
    if (out)
        out->clear();
    if (!out)
        return domain::AppError(ErrorCode::InvalidArgument,
                                QStringLiteral("dailyCompletedTasks: out is null"));

    QSqlQuery q(m_db.connection());
    q.prepare(QStringLiteral(
        "SELECT t.date AS d, COUNT(*) "
        "FROM daily_tasks t "
        "JOIN study_plans p ON p.id = t.plan_id "
        "WHERE p.subject_id = :sid AND t.status = 'completed' "
        "  AND t.date BETWEEN :fromDate AND :toDate "
        "GROUP BY d ORDER BY d"));
    q.bindValue(QStringLiteral(":sid"), subjectId);
    q.bindValue(QStringLiteral(":fromDate"), from.toString(Qt::ISODate));
    q.bindValue(QStringLiteral(":toDate"), to.toString(Qt::ISODate));
    if (!q.exec())
        return domain::AppError(ErrorCode::DatabaseError,
                                QStringLiteral("dailyCompletedTasks failed: %1")
                                    .arg(q.lastError().text()));

    while (q.next())
    {
        domain::ActivityDay day;
        day.date = QDate::fromString(q.value(0).toString(), Qt::ISODate);
        day.tasksCompleted = q.value(1).toInt();
        if (day.date.isValid())
            out->append(day);
    }
    return domain::AppError::ok();
}

domain::AppError AnalysisRepository::dailyAnswers(qint64 subjectId,
                                                  const QDate &from,
                                                  const QDate &to,
                                                  QList<domain::ActivityDay> *out)
{
    if (out)
        out->clear();
    if (!out)
        return domain::AppError(ErrorCode::InvalidArgument,
                                QStringLiteral("dailyAnswers: out is null"));

    QSqlQuery q(m_db.connection());
    q.prepare(QStringLiteral(
        "SELECT date(r.answered_at) AS d, COUNT(*), "
        "       COALESCE(SUM(r.is_correct), 0) "
        "FROM question_records r "
        "JOIN questions qq ON qq.id = r.question_id "
        "WHERE qq.subject_id = :sid "
        "  AND date(r.answered_at) BETWEEN :fromDate AND :toDate "
        "GROUP BY d ORDER BY d"));
    q.bindValue(QStringLiteral(":sid"), subjectId);
    q.bindValue(QStringLiteral(":fromDate"), from.toString(Qt::ISODate));
    q.bindValue(QStringLiteral(":toDate"), to.toString(Qt::ISODate));
    if (!q.exec())
        return domain::AppError(ErrorCode::DatabaseError,
                                QStringLiteral("dailyAnswers failed: %1")
                                    .arg(q.lastError().text()));

    while (q.next())
    {
        domain::ActivityDay day;
        day.date = QDate::fromString(q.value(0).toString(), Qt::ISODate);
        day.answered = q.value(1).toInt();
        day.correct = q.value(2).toInt();
        if (day.date.isValid())
            out->append(day);
    }
    return domain::AppError::ok();
}

domain::AppError AnalysisRepository::hasAnyActivity(qint64 subjectId,
                                                    const QDate &from,
                                                    const QDate &to,
                                                    bool *out)
{
    if (!out)
        return domain::AppError(ErrorCode::InvalidArgument,
                                QStringLiteral("hasAnyActivity: out is null"));
    *out = false;

    QSqlQuery q(m_db.connection());
    q.prepare(QStringLiteral(
        "SELECT EXISTS("
        "  SELECT 1 FROM study_records sr "
        "  JOIN knowledge_points kp ON kp.id = sr.knowledge_id "
        "  WHERE kp.subject_id = :sid1 AND sr.completed_at IS NOT NULL "
        "    AND date(sr.started_at) BETWEEN :from1 AND :to1"
        ") OR EXISTS("
        "  SELECT 1 FROM question_records r "
        "  JOIN questions qq ON qq.id = r.question_id "
        "  WHERE qq.subject_id = :sid2 "
        "    AND date(r.answered_at) BETWEEN :from2 AND :to2"
        ")"));
    q.bindValue(QStringLiteral(":sid1"), subjectId);
    q.bindValue(QStringLiteral(":from1"), from.toString(Qt::ISODate));
    q.bindValue(QStringLiteral(":to1"), to.toString(Qt::ISODate));
    q.bindValue(QStringLiteral(":sid2"), subjectId);
    q.bindValue(QStringLiteral(":from2"), from.toString(Qt::ISODate));
    q.bindValue(QStringLiteral(":to2"), to.toString(Qt::ISODate));
    if (!q.exec())
        return domain::AppError(ErrorCode::DatabaseError,
                                QStringLiteral("hasAnyActivity failed: %1")
                                    .arg(q.lastError().text()));
    if (q.next())
        *out = q.value(0).toInt() != 0;
    return domain::AppError::ok();
}

} // namespace infra
} // namespace kf
