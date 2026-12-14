#include "Infrastructure/PacingSignalCollector.h"

#include <QSqlError>
#include <QSqlQuery>

namespace kf
{
namespace infra
{

PacingSignalCollector::PacingSignalCollector(Database &db)
    : m_db(db)
{
}

domain::AppError PacingSignalCollector::collect(qint64 subjectId, const QDate &today,
                                                int windowDays, PacingInputs *out,
                                                int *droppedAnomalies)
{
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("collect: out is null"));
    *out = PacingInputs();
    if (droppedAnomalies)
        *droppedAnomalies = 0;
    if (!today.isValid() || windowDays < 1)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("collect: invalid window"));

    out->subjectId = subjectId;
    out->windowEnd = today;
    out->windowStart = today.addDays(-(windowDays - 1));

    const QString from = out->windowStart.toString(Qt::ISODate);
    const QString to = out->windowEnd.toString(Qt::ISODate);

    // ---- 当前 active 计划的每日分钟数（没有计划时用默认 45） ----
    {
        QSqlQuery q(m_db.connection());
        q.prepare(QStringLiteral(
            "SELECT daily_minutes FROM study_plans "
            "WHERE subject_id = ? AND status = 'active' ORDER BY id DESC LIMIT 1"));
        q.addBindValue(subjectId);
        if (!q.exec())
            return domain::AppError(domain::ErrorCode::DatabaseError,
                                    QStringLiteral("pacing plan query failed: %1")
                                        .arg(q.lastError().text()));
        if (q.next())
        {
            out->dailyMinutes = q.value(0).toInt();
            out->hasActivePlan = true;
        }
        if (out->dailyMinutes <= 0)
            out->dailyMinutes = 45;
    }

    // ---- 任务样本：计划分钟 vs 实际分钟（同一任务的记录先聚合，避免一对一放大） ----
    // 负耗时在聚合里直接按 0 计（不参与耗时比），剔除条数由下方统一的异常计数给出，
    // 避免同一行被任务查询与会话查询各数一次。
    {
        QSqlQuery q(m_db.connection());
        q.prepare(QStringLiteral(
            "SELECT t.date, t.estimated_minutes, t.status, "
            "       COALESCE(sr.total_seconds, 0) "
            "FROM daily_tasks t "
            "JOIN study_plans p ON p.id = t.plan_id "
            "LEFT JOIN (SELECT task_id, "
            "                  SUM(CASE WHEN duration_seconds > 0 THEN duration_seconds ELSE 0 END) "
            "                      AS total_seconds "
            "           FROM study_records WHERE completed_at IS NOT NULL GROUP BY task_id) sr "
            "  ON sr.task_id = t.id "
            "WHERE p.subject_id = :sid AND t.date BETWEEN :fromDate AND :toDate "
            "ORDER BY t.date, t.id"));
        q.bindValue(QStringLiteral(":sid"), subjectId);
        q.bindValue(QStringLiteral(":fromDate"), from);
        q.bindValue(QStringLiteral(":toDate"), to);
        if (!q.exec())
            return domain::AppError(domain::ErrorCode::DatabaseError,
                                    QStringLiteral("pacing task query failed: %1")
                                        .arg(q.lastError().text()));
        while (q.next())
        {
            PacingTaskSample sample;
            sample.date = QDate::fromString(q.value(0).toString(), Qt::ISODate);
            sample.plannedMinutes = q.value(1).toInt();
            sample.completed = q.value(2).toString() == QStringLiteral("completed");
            sample.actualSeconds = q.value(3).toInt();
            if (!sample.date.isValid())
                continue;
            out->tasks.append(sample);
        }
    }

    // ---- 答题样本（窗口内） ----
    {
        QSqlQuery q(m_db.connection());
        q.prepare(QStringLiteral(
            "SELECT date(r.answered_at), r.is_correct, COALESCE(qq.knowledge_id, 0) "
            "FROM question_records r JOIN questions qq ON qq.id = r.question_id "
            "WHERE qq.subject_id = :sid "
            "  AND date(r.answered_at) BETWEEN :fromDate AND :toDate"));
        q.bindValue(QStringLiteral(":sid"), subjectId);
        q.bindValue(QStringLiteral(":fromDate"), from);
        q.bindValue(QStringLiteral(":toDate"), to);
        if (!q.exec())
            return domain::AppError(domain::ErrorCode::DatabaseError,
                                    QStringLiteral("pacing answer query failed: %1")
                                        .arg(q.lastError().text()));
        while (q.next())
        {
            PacingAnswerSample sample;
            sample.date = QDate::fromString(q.value(0).toString(), Qt::ISODate);
            sample.correct = q.value(1).toInt() != 0;
            sample.knowledgeId = q.value(2).toLongLong();
            if (sample.date.isValid())
                out->answers.append(sample);
        }
    }

    // ---- 会话样本（窗口内） ----
    {
        QSqlQuery q(m_db.connection());
        q.prepare(QStringLiteral(
            "SELECT date(sr.started_at), sr.duration_seconds "
            "FROM study_records sr JOIN knowledge_points kp ON kp.id = sr.knowledge_id "
            "WHERE kp.subject_id = :sid AND sr.completed_at IS NOT NULL "
            "  AND sr.duration_seconds > 0 "
            "  AND date(sr.started_at) BETWEEN :fromDate AND :toDate"));
        q.bindValue(QStringLiteral(":sid"), subjectId);
        q.bindValue(QStringLiteral(":fromDate"), from);
        q.bindValue(QStringLiteral(":toDate"), to);
        if (!q.exec())
            return domain::AppError(domain::ErrorCode::DatabaseError,
                                    QStringLiteral("pacing session query failed: %1")
                                        .arg(q.lastError().text()));
        while (q.next())
        {
            PacingSessionSample sample;
            sample.date = QDate::fromString(q.value(0).toString(), Qt::ISODate);
            sample.seconds = q.value(1).toInt();
            if (!sample.date.isValid())
                continue;
            out->sessions.append(sample);
        }
    }

    // ---- 异常记录计数（负耗时 / 完成时间早于开始时间）：一次性统一给出 ----
    // 「结果为什么比记录数少」必须可查，所以剔除的是哪类记录单独落一个计数
    // （算法文档 §2.8），不混进任何信号的分母。
    {
        QSqlQuery q(m_db.connection());
        q.prepare(QStringLiteral(
            "SELECT COUNT(*) FROM study_records sr "
            "JOIN knowledge_points kp ON kp.id = sr.knowledge_id "
            "WHERE kp.subject_id = :sid "
            "  AND date(sr.started_at) BETWEEN :fromDate AND :toDate "
            "  AND (sr.duration_seconds < 0 "
            "       OR (sr.completed_at IS NOT NULL AND sr.completed_at < sr.started_at))"));
        q.bindValue(QStringLiteral(":sid"), subjectId);
        q.bindValue(QStringLiteral(":fromDate"), from);
        q.bindValue(QStringLiteral(":toDate"), to);
        if (!q.exec())
            return domain::AppError(domain::ErrorCode::DatabaseError,
                                    QStringLiteral("pacing anomaly query failed: %1")
                                        .arg(q.lastError().text()));
        if (q.next() && droppedAnomalies)
            *droppedAnomalies = q.value(0).toInt();
    }

    // ---- 知识点窗口内错误聚合 ----
    {
        QSqlQuery q(m_db.connection());
        q.prepare(QStringLiteral(
            "SELECT qq.knowledge_id, kp.name, kp.estimated_minutes, COUNT(*) "
            "FROM question_records r "
            "JOIN questions qq ON qq.id = r.question_id "
            "JOIN knowledge_points kp ON kp.id = qq.knowledge_id "
            "WHERE qq.subject_id = :sid AND r.is_correct = 0 "
            "  AND date(r.answered_at) BETWEEN :fromDate AND :toDate "
            "GROUP BY qq.knowledge_id HAVING COUNT(*) > 0 ORDER BY COUNT(*) DESC"));
        q.bindValue(QStringLiteral(":sid"), subjectId);
        q.bindValue(QStringLiteral(":fromDate"), from);
        q.bindValue(QStringLiteral(":toDate"), to);
        if (!q.exec())
            return domain::AppError(domain::ErrorCode::DatabaseError,
                                    QStringLiteral("pacing failure query failed: %1")
                                        .arg(q.lastError().text()));
        while (q.next())
        {
            PacingFailSample sample;
            sample.knowledgeId = q.value(0).toLongLong();
            sample.knowledgeName = q.value(1).toString();
            sample.estimatedMinutes = q.value(2).toInt();
            sample.failures = q.value(3).toInt();
            if (sample.knowledgeId > 0)
                out->fails.append(sample);
        }
    }

    // ---- 全量正确率基线 ----
    {
        QSqlQuery q(m_db.connection());
        q.prepare(QStringLiteral(
            "SELECT COUNT(*), COALESCE(SUM(r.is_correct), 0) "
            "FROM question_records r JOIN questions qq ON qq.id = r.question_id "
            "WHERE qq.subject_id = ?"));
        q.addBindValue(subjectId);
        if (!q.exec())
            return domain::AppError(domain::ErrorCode::DatabaseError,
                                    QStringLiteral("pacing baseline query failed: %1")
                                        .arg(q.lastError().text()));
        if (q.next())
        {
            out->baselineAttempts = q.value(0).toInt();
            out->baselineCorrect = q.value(1).toInt();
        }
    }

    // ---- 最近 7 天 vs 前 7 天的学习日数（S6） ----
    {
        const QString lastFrom = today.addDays(-6).toString(Qt::ISODate);
        const QString prevFrom = today.addDays(-13).toString(Qt::ISODate);
        const QString prevTo = today.addDays(-7).toString(Qt::ISODate);

        QSqlQuery last(m_db.connection());
        last.prepare(QStringLiteral(
            "SELECT COUNT(DISTINCT date(sr.started_at)) "
            "FROM study_records sr JOIN knowledge_points kp ON kp.id = sr.knowledge_id "
            "WHERE kp.subject_id = :sid AND sr.completed_at IS NOT NULL "
            "  AND sr.duration_seconds > 0 "
            "  AND date(sr.started_at) BETWEEN :fromDate AND :toDate"));
        last.bindValue(QStringLiteral(":sid"), subjectId);
        last.bindValue(QStringLiteral(":fromDate"), lastFrom);
        last.bindValue(QStringLiteral(":toDate"), to);
        if (!last.exec())
            return domain::AppError(domain::ErrorCode::DatabaseError,
                                    QStringLiteral("pacing day query failed: %1")
                                        .arg(last.lastError().text()));
        if (last.next())
            out->learningDaysLast7 = last.value(0).toInt();

        QSqlQuery prev(m_db.connection());
        prev.prepare(QStringLiteral(
            "SELECT COUNT(DISTINCT date(sr.started_at)) "
            "FROM study_records sr JOIN knowledge_points kp ON kp.id = sr.knowledge_id "
            "WHERE kp.subject_id = :sid AND sr.completed_at IS NOT NULL "
            "  AND sr.duration_seconds > 0 "
            "  AND date(sr.started_at) BETWEEN :fromDate AND :toDate"));
        prev.bindValue(QStringLiteral(":sid"), subjectId);
        prev.bindValue(QStringLiteral(":fromDate"), prevFrom);
        prev.bindValue(QStringLiteral(":toDate"), prevTo);
        if (!prev.exec())
            return domain::AppError(domain::ErrorCode::DatabaseError,
                                    QStringLiteral("pacing previous day query failed: %1")
                                        .arg(prev.lastError().text()));
        if (prev.next())
            out->learningDaysPrev7 = prev.value(0).toInt();
    }

    return domain::AppError::ok();
}

} // namespace infra
} // namespace kf
