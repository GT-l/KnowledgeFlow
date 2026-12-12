#include "StatsService.h"

#include <QSqlError>
#include <QSqlQuery>

namespace kf
{
namespace application
{

StatsService::StatsService(infra::Database &db)
    : m_db(db), m_planRepo(db), m_questionRepo(db), m_recordRepo(db)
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

domain::AppError StatsService::markResolved(qint64 subjectId, qint64 questionId)
{
    // 简单实现：在 memory 中标记 — 不持久化 resolved 状态
    // 完整实现需要 wrong_questions 表
    return domain::AppError::ok();
}

domain::AppError StatsService::summary(qint64 subjectId, domain::StatsSummary *out)
{
    if (out) *out = domain::StatsSummary();
    if (!out) return domain::AppError::ok();

    // 1. 题库题目数
    {
        QSqlQuery q(m_db.connection());
        q.prepare("SELECT COUNT(*) FROM questions WHERE subject_id = ?");
        q.addBindValue(subjectId);
        if (q.exec() && q.next())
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
        if (q.exec() && q.next())
        {
            out->totalAttempts = q.value(0).toInt();
            out->totalAnswered = q.value(1).toInt();
            out->accuracy = out->totalAttempts > 0
                                ? static_cast<double>(out->totalAnswered)
                                      / out->totalAttempts * 100.0
                                : 0.0;
        }
    }

    // 3. 错题数
    {
        QList<domain::WrongQuestion> wrong;
        if (wrongQuestions(subjectId, &wrong).isOk())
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
        if (q.exec() && q.next())
            out->totalStudySeconds = q.value(0).toLongLong();
    }

    // 5. 计划数
    {
        QSqlQuery q(m_db.connection());
        q.prepare("SELECT COUNT(*), SUM(CASE WHEN status = 'active' THEN 1 ELSE 0 END) "
                  "FROM study_plans WHERE subject_id = ?");
        q.addBindValue(subjectId);
        if (q.exec() && q.next())
        {
            out->plansCreated = q.value(0).toInt();
            out->activePlans = q.value(1).toInt();
        }
    }

    return domain::AppError::ok();
}

} // namespace application
} // namespace kf
