#include "StatsService.h"

#include <QSqlError>
#include <QSqlQuery>

namespace kf
{
namespace application
{

StatsService::StatsService(infra::Database &db) : m_db(db)
{
}

domain::AppError StatsService::wrongQuestions(qint64 subjectId,
                                                QList<domain::WrongQuestion> *out)
{
    if (out) out->clear();
    QSqlQuery q(m_db.connection());
    q.prepare(R"(SELECT qr.question_id, qr.user_answer, COUNT(*) AS cnt,
                        MAX(qr.answered_at)
                 FROM question_records qr
                 JOIN questions q ON qr.question_id = q.id
                 WHERE q.subject_id = ? AND qr.is_correct = 0
                 GROUP BY qr.question_id
                 ORDER BY MAX(qr.answered_at) DESC)");
    q.addBindValue(subjectId);
    if (!q.exec())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                 QStringLiteral("wrongQuestions: %1").arg(q.lastError().text()));
    if (out)
    {
        while (q.next())
        {
            domain::WrongQuestion w;
            w.questionId = q.value(0).toLongLong();
            w.lastUserAnswer = q.value(1).toString();
            w.wrongCount = q.value(2).toInt();
            w.lastWrongAt = q.value(3).toString();
            out->append(w);
        }
    }
    return domain::AppError::ok();
}

namespace
{
/// FIX-03 F-14：统计子查询失败必须返回 DatabaseError，不得静默当成 0。
domain::AppError statError(const QString &what, const QSqlQuery &q)
{
    return domain::AppError(domain::ErrorCode::DatabaseError,
                            QStringLiteral("summary %1: %2").arg(what, q.lastError().text()));
}
} // namespace

domain::AppError StatsService::summary(qint64 subjectId, domain::StatsSummary *out)
{
    if (!out) return domain::AppError::ok();
    *out = domain::StatsSummary();

    // 1. 题库题目数
    {
        QSqlQuery q(m_db.connection());
        q.prepare("SELECT COUNT(*) FROM questions WHERE subject_id = ?");
        q.addBindValue(subjectId);
        if (!q.exec())
            return statError(QStringLiteral("count questions"), q);
        if (q.next())
            out->totalQuestions = q.value(0).toInt();
    }

    // 2. 答题统计（通过 question_records JOIN questions）
    {
        QSqlQuery q(m_db.connection());
        q.prepare(R"(SELECT COUNT(*) AS total,
                            SUM(CASE WHEN is_correct = 1 THEN 1 ELSE 0 END) AS correct
                     FROM question_records qr
                     JOIN questions q ON qr.question_id = q.id
                     WHERE q.subject_id = ?)");
        q.addBindValue(subjectId);
        if (!q.exec())
            return statError(QStringLiteral("count answers"), q);
        if (q.next())
        {
            out->totalAttempts = q.value(0).toInt();
            out->totalAnswered = q.value(1).toInt();
            out->accuracy = out->totalAttempts > 0
                                ? static_cast<double>(out->totalAnswered)
                                      / out->totalAttempts * 100.0
                                : 0.0;
        }
    }

    // 3. 错题数（wrongQuestions 自身已在 exec 失败时返回 DatabaseError）
    {
        QList<domain::WrongQuestion> wrong;
        const domain::AppError wrongErr = wrongQuestions(subjectId, &wrong);
        if (!wrongErr.isOk())
            return wrongErr;
        out->wrongCount = wrong.size();
    }

    // 4. 学习时长（study_records JOIN knowledge_points）
    {
        QSqlQuery q(m_db.connection());
        q.prepare(R"(SELECT COALESCE(SUM(sr.duration_seconds), 0)
                     FROM study_records sr
                     JOIN knowledge_points kp ON sr.knowledge_id = kp.id
                     WHERE kp.subject_id = ? AND sr.completed_at IS NOT NULL)");
        q.addBindValue(subjectId);
        if (!q.exec())
            return statError(QStringLiteral("sum study time"), q);
        if (q.next())
            out->totalStudySeconds = q.value(0).toLongLong();
    }

    // 5. 计划数
    {
        QSqlQuery q(m_db.connection());
        q.prepare("SELECT COUNT(*), SUM(CASE WHEN status = 'active' THEN 1 ELSE 0 END) "
                  "FROM study_plans WHERE subject_id = ?");
        q.addBindValue(subjectId);
        if (!q.exec())
            return statError(QStringLiteral("count plans"), q);
        if (q.next())
        {
            out->plansCreated = q.value(0).toInt();
            out->activePlans = q.value(1).toInt();
        }
    }

    return domain::AppError::ok();
}

} // namespace application
} // namespace kf
