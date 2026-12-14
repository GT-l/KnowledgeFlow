#include "QuestionRepository.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>

namespace kf
{
namespace infra
{

using domain::questionTypeToString;
using domain::questionTypeFromString;
using domain::verificationStatusToString;

namespace
{
/// FIX-03 F-16：Qt 6 把空 QString 绑定成 SQL NULL，会撞 NOT NULL 约束。
/// content / answer_data / user_answer 统一归一为非空串。
QVariant nonNullText(const QString &text)
{
    return QVariant(text.isNull() || text.isEmpty() ? QStringLiteral("") : text);
}
} // namespace

QuestionRepository::QuestionRepository(Database &db) : m_db(db)
{
}

AppError QuestionRepository::hydrate(const QSqlQuery &q, domain::Question *out)
{
    if (!out) return AppError::ok();
    out->id = q.value(0).toLongLong();
    out->subjectId = q.value(1).toLongLong();
    out->knowledgeId = q.value(2).toLongLong();
    out->questionType = questionTypeFromString(q.value(3).toString());
    out->content = q.value(4).toString();
    out->answerData = q.value(5).toString();
    out->explanation = q.value(6).toString();
    out->difficulty = q.value(7).toInt();
    out->sourceId = q.value(8).toLongLong();
    out->verificationStatus = q.value(9).toString();
    return AppError::ok();
}

AppError QuestionRepository::hydrateRecord(const QSqlQuery &q, domain::QuestionRecord *out)
{
    if (!out) return AppError::ok();
    out->id = q.value(0).toLongLong();
    out->questionId = q.value(1).toLongLong();
    out->sessionId = q.value(2).toString();
    out->userAnswer = q.value(3).toString();
    out->isCorrect = q.value(4).toInt() != 0;
    out->durationSeconds = q.value(5).toInt();
    out->answeredAt = q.value(6).toString();
    return AppError::ok();
}

AppError QuestionRepository::createQuestion(const domain::Question &q, qint64 *outId)
{
    // 审核状态归一：空值 → draft（与 schema DEFAULT 一致），仓储层不发明业务语义
    // （不再自动升级为 verified）；非法词表值直接报错，避免撞 CHECK 约束。
    domain::VerificationStatus status = domain::VerificationStatus::Draft;
    if (!domain::verificationStatusNormalize(q.verificationStatus, &status))
    {
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("invalid verification_status: %1")
                            .arg(q.verificationStatus));
    }

    QSqlQuery query(m_db.acquireForCurrentThread());
    query.prepare(R"(INSERT INTO questions
        (subject_id, knowledge_id, question_type, content, answer_data,
         explanation, difficulty, source_id, verification_status,
         created_at, updated_at)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?))");
    query.addBindValue(q.subjectId);
    query.addBindValue(q.knowledgeId ? QVariant(q.knowledgeId) : QVariant());
    query.addBindValue(questionTypeToString(q.questionType));
    query.addBindValue(nonNullText(q.content));      // FIX-03 F-16
    query.addBindValue(nonNullText(q.answerData));   // FIX-03 F-16
    query.addBindValue(nonNullText(q.explanation));
    query.addBindValue(q.difficulty);
    query.addBindValue(q.sourceId ? QVariant(q.sourceId) : QVariant());
    query.addBindValue(verificationStatusToString(status));
    query.addBindValue(Database::nowIsoUtc()); // created_at
    query.addBindValue(Database::nowIsoUtc()); // updated_at
    if (!query.exec())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("insert question: %1").arg(query.lastError().text()));
    if (outId) *outId = query.lastInsertId().toLongLong();
    return AppError::ok();
}

AppError QuestionRepository::findQuestion(qint64 id, domain::Question *out)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare("SELECT id, subject_id, knowledge_id, question_type, content, "
              "answer_data, explanation, difficulty, source_id, verification_status "
              "FROM questions WHERE id = ?");
    q.addBindValue(id);
    // FIX-04 F-22：exec 失败与无行分开，数据库故障不得伪装成 NotFound。
    if (!q.exec())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("find question failed: %1").arg(q.lastError().text()));
    if (!q.next())
        return AppError(ErrorCode::NotFound, QStringLiteral("question %1 not found").arg(id));
    hydrate(q, out);
    return AppError::ok();
}

AppError QuestionRepository::updateQuestion(qint64 id, const domain::Question &q)
{
    // 同 createQuestion：绑定前归一，空状态按 draft 落库，避免撞 CHECK 约束。
    domain::VerificationStatus status = domain::VerificationStatus::Draft;
    if (!domain::verificationStatusNormalize(q.verificationStatus, &status))
    {
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("invalid verification_status: %1")
                            .arg(q.verificationStatus));
    }

    QSqlQuery query(m_db.acquireForCurrentThread());
    query.prepare(R"(UPDATE questions SET knowledge_id=?, question_type=?, content=?,
                         answer_data=?, explanation=?, difficulty=?,
                         verification_status=? WHERE id=?)");
    query.addBindValue(q.knowledgeId ? QVariant(q.knowledgeId) : QVariant());
    query.addBindValue(questionTypeToString(q.questionType));
    query.addBindValue(nonNullText(q.content));      // FIX-03 F-16
    query.addBindValue(nonNullText(q.answerData));   // FIX-03 F-16
    query.addBindValue(nonNullText(q.explanation));
    query.addBindValue(q.difficulty);
    query.addBindValue(verificationStatusToString(status));
    query.addBindValue(id);
    if (!query.exec())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("update question: %1").arg(query.lastError().text()));
    if (query.numRowsAffected() == 0)
        return AppError(ErrorCode::NotFound, QStringLiteral("question %1 not found").arg(id));
    return AppError::ok();
}

AppError QuestionRepository::deleteQuestion(qint64 id)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare("DELETE FROM questions WHERE id = ?");
    q.addBindValue(id);
    if (!q.exec())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("delete question: %1").arg(q.lastError().text()));
    return AppError::ok();
}

AppError QuestionRepository::listBySubject(qint64 subjectId, QList<domain::Question> *out)
{
    if (out) out->clear();
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare("SELECT id, subject_id, knowledge_id, question_type, content, "
              "answer_data, explanation, difficulty, source_id, verification_status "
              "FROM questions WHERE subject_id = ? ORDER BY id DESC");
    q.addBindValue(subjectId);
    if (!q.exec())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("list questions: %1").arg(q.lastError().text()));
    if (out)
        while (q.next()) { out->append(domain::Question()); hydrate(q, &out->last()); }
    return AppError::ok();
}

AppError QuestionRepository::listByKnowledge(qint64 knowledgeId, QList<domain::Question> *out)
{
    if (out) out->clear();
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare("SELECT id, subject_id, knowledge_id, question_type, content, "
              "answer_data, explanation, difficulty, source_id, verification_status "
              "FROM questions WHERE knowledge_id = ? ORDER BY id DESC");
    q.addBindValue(knowledgeId);
    if (!q.exec())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("list by knowledge: %1").arg(q.lastError().text()));
    if (out)
        while (q.next()) { out->append(domain::Question()); hydrate(q, &out->last()); }
    return AppError::ok();
}

AppError QuestionRepository::listVerified(qint64 subjectId, int limit,
                                            QList<domain::Question> *out)
{
    if (out) out->clear();
    QSqlQuery q(m_db.acquireForCurrentThread());
    // FIX-04 F-21：组卷取池改确定序（ORDER BY id），随机性上移到服务层用固定种子洗牌，
    // 保证同一种子可复现同一份试卷。ORDER BY RANDOM() 会让两次调用结果不同且不可复现。
    q.prepare("SELECT id, subject_id, knowledge_id, question_type, content, "
              "answer_data, explanation, difficulty, source_id, verification_status "
              "FROM questions WHERE subject_id = ? AND verification_status = 'verified' "
              "ORDER BY id LIMIT ?");
    q.addBindValue(subjectId);
    q.addBindValue(limit);
    if (!q.exec())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("list verified: %1").arg(q.lastError().text()));
    if (out)
        while (q.next()) { out->append(domain::Question()); hydrate(q, &out->last()); }
    return AppError::ok();
}

// ---- question_records ----

AppError QuestionRepository::submitRecord(const domain::QuestionRecord &rec, qint64 *outId)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(R"(INSERT INTO question_records
        (question_id, session_id, user_answer, is_correct, duration_seconds, answered_at)
        VALUES (?, ?, ?, ?, ?, ?))");
    q.addBindValue(rec.questionId);
    q.addBindValue(rec.sessionId);
    q.addBindValue(nonNullText(rec.userAnswer));  // FIX-03 F-16：空作答也要能记录为 ''
    q.addBindValue(rec.isCorrect ? 1 : 0);
    q.addBindValue(qMax(0, rec.durationSeconds));
    q.addBindValue(Database::nowIsoUtc());
    if (!q.exec())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("submit record: %1").arg(q.lastError().text()));
    if (outId) *outId = q.lastInsertId().toLongLong();
    return AppError::ok();
}

AppError QuestionRepository::listBySession(const QString &sessionId,
                                             QList<domain::QuestionRecord> *out)
{
    if (out) out->clear();
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare("SELECT id, question_id, session_id, user_answer, is_correct, "
              "duration_seconds, answered_at FROM question_records "
              "WHERE session_id = ? ORDER BY answered_at ASC");
    q.addBindValue(sessionId);
    if (!q.exec())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("list by session: %1").arg(q.lastError().text()));
    if (out)
        while (q.next()) { out->append(domain::QuestionRecord()); hydrateRecord(q, &out->last()); }
    return AppError::ok();
}

AppError QuestionRepository::listByQuestion(qint64 questionId,
                                             QList<domain::QuestionRecord> *out)
{
    if (out) out->clear();
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare("SELECT id, question_id, session_id, user_answer, is_correct, "
              "duration_seconds, answered_at FROM question_records "
              "WHERE question_id = ? ORDER BY answered_at DESC");
    q.addBindValue(questionId);
    if (!q.exec())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("list by question: %1").arg(q.lastError().text()));
    if (out)
        while (q.next()) { out->append(domain::QuestionRecord()); hydrateRecord(q, &out->last()); }
    return AppError::ok();
}

AppError QuestionRepository::deleteRecordsBySession(const QString &sessionId)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare("DELETE FROM question_records WHERE session_id = ?");
    q.addBindValue(sessionId);
    if (!q.exec())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("delete session: %1").arg(q.lastError().text()));
    return AppError::ok();
}


// ---- FIX-05 F-37：统计查询下沉（Application 层不再手写 SQL）----

AppError QuestionRepository::countBySubject(qint64 subjectId, int *out)
{
    if (out)
        *out = 0;
    QSqlQuery q(m_db.acquireForCurrentThread());
    if (!q.prepare(QStringLiteral("SELECT COUNT(*) FROM questions WHERE subject_id = ?")))
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("prepare count questions failed: %1")
                            .arg(q.lastError().text()));
    q.addBindValue(subjectId);
    if (!q.exec())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("count questions failed: %1").arg(q.lastError().text()));
    if (q.next() && out)
        *out = q.value(0).toInt();
    return AppError::ok();
}

AppError QuestionRepository::answerStats(qint64 subjectId, int *total, int *correct)
{
    if (total)
        *total = 0;
    if (correct)
        *correct = 0;
    QSqlQuery q(m_db.acquireForCurrentThread());
    if (!q.prepare(R"(SELECT COUNT(*) AS total,
                            SUM(CASE WHEN qr.is_correct = 1 THEN 1 ELSE 0 END) AS correct
                     FROM question_records qr
                     JOIN questions q ON qr.question_id = q.id
                     WHERE q.subject_id = ?)"))
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("prepare answer stats failed: %1")
                            .arg(q.lastError().text()));
    }
    q.addBindValue(subjectId);
    if (!q.exec())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("answer stats failed: %1").arg(q.lastError().text()));
    if (q.next())
    {
        if (total)
            *total = q.value(0).toInt();
        if (correct)
            *correct = q.value(1).toInt();
    }
    return AppError::ok();
}

AppError QuestionRepository::wrongQuestions(qint64 subjectId,
                                            QList<domain::WrongQuestion> *out)
{
    if (out)
        out->clear();
    QSqlQuery q(m_db.acquireForCurrentThread());
    if (!q.prepare(R"(SELECT qr.question_id, qr.user_answer, COUNT(*) AS cnt,
                            MAX(qr.answered_at)
                     FROM question_records qr
                     JOIN questions q ON qr.question_id = q.id
                     WHERE q.subject_id = ? AND qr.is_correct = 0
                     GROUP BY qr.question_id
                     ORDER BY MAX(qr.answered_at) DESC)"))
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("prepare wrong questions failed: %1")
                            .arg(q.lastError().text()));
    }
    q.addBindValue(subjectId);
    if (!q.exec())
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("wrong questions failed: %1").arg(q.lastError().text()));
    while (q.next())
    {
        if (!out)
            continue;
        domain::WrongQuestion item;
        item.questionId = q.value(0).toLongLong();
        item.lastUserAnswer = q.value(1).toString();
        item.wrongCount = q.value(2).toInt();
        item.lastWrongAt = q.value(3).toString();
        out->append(item);
    }
    return AppError::ok();
}

} // namespace infra
} // namespace kf
