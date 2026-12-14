#include "Infrastructure/SubjectAccess.h"

#include <QSqlError>
#include <QSqlQuery>

namespace kf
{
namespace infra
{

namespace
{

AppError queryFailure(const QSqlQuery &q, const char *what)
{
    return AppError(ErrorCode::DatabaseError,
                    QStringLiteral("%1 failed: %2").arg(QLatin1String(what),
                                                         q.lastError().text()));
}

AppError notFound(const char *what, qint64 id)
{
    return AppError(ErrorCode::NotFound,
                    QStringLiteral("%1 %2 not found").arg(QLatin1String(what)).arg(id));
}

domain::CrossSubjectRef readRef(const QSqlQuery &q)
{
    domain::CrossSubjectRef ref;
    ref.id = q.value(0).toLongLong();
    ref.fromSubjectId = q.value(1).toLongLong();
    ref.toSubjectId = q.value(2).toLongLong();
    ref.knowledgeId = q.value(3).toLongLong();
    ref.knowledgeName = q.value(4).toString();
    ref.reason = q.value(5).toString();
    ref.status = domain::crossRefStatusFromString(q.value(6).toString());
    ref.createdAt = q.value(7).toString();
    ref.reviewedAt = q.value(8).toString();
    return ref;
}

const char *const kRefColumns =
    "r.id, r.from_subject_id, r.to_subject_id, r.knowledge_id, "
    "COALESCE(kp.name, ''), r.reason, r.status, r.created_at, r.reviewed_at";

} // namespace

SubjectAccess::SubjectAccess(Database &db)
    : m_db(db)
{
}

AppError SubjectAccess::status(qint64 subjectId, domain::SubjectStatus *out)
{
    if (!out)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("status: out is null"));
    *out = domain::SubjectStatus::Active;
    if (subjectId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("status: invalid subject"));

    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral("SELECT status FROM subjects WHERE id = ?"));
    q.addBindValue(subjectId);
    if (!q.exec())
        return queryFailure(q, "subject status");
    if (!q.next())
        return notFound("subject", subjectId);
    *out = domain::subjectStatusFromString(q.value(0).toString());
    return AppError::ok();
}

AppError SubjectAccess::subjectIdOfKnowledge(qint64 knowledgeId, qint64 *out)
{
    if (!out)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("knowledge subject: null"));
    *out = 0;
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral("SELECT subject_id FROM knowledge_points WHERE id = ?"));
    q.addBindValue(knowledgeId);
    if (!q.exec())
        return queryFailure(q, "knowledge subject");
    if (!q.next())
        return notFound("knowledge", knowledgeId);
    *out = q.value(0).toLongLong();
    return AppError::ok();
}

AppError SubjectAccess::subjectIdOfPlan(qint64 planId, qint64 *out)
{
    if (!out)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("plan subject: null"));
    *out = 0;
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral("SELECT subject_id FROM study_plans WHERE id = ?"));
    q.addBindValue(planId);
    if (!q.exec())
        return queryFailure(q, "plan subject");
    if (!q.next())
        return notFound("plan", planId);
    *out = q.value(0).toLongLong();
    return AppError::ok();
}

AppError SubjectAccess::subjectIdOfTask(qint64 taskId, qint64 *out)
{
    if (!out)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("task subject: null"));
    *out = 0;
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "SELECT p.subject_id FROM daily_tasks t "
        "JOIN study_plans p ON p.id = t.plan_id WHERE t.id = ?"));
    q.addBindValue(taskId);
    if (!q.exec())
        return queryFailure(q, "task subject");
    if (!q.next())
        return notFound("task", taskId);
    *out = q.value(0).toLongLong();
    return AppError::ok();
}

AppError SubjectAccess::subjectIdOfQuestion(qint64 questionId, qint64 *out)
{
    if (!out)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("question subject: null"));
    *out = 0;
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral("SELECT subject_id FROM questions WHERE id = ?"));
    q.addBindValue(questionId);
    if (!q.exec())
        return queryFailure(q, "question subject");
    if (!q.next())
        return notFound("question", questionId);
    *out = q.value(0).toLongLong();
    return AppError::ok();
}

AppError SubjectAccess::subjectIdOfDuplicate(qint64 candidateId, qint64 *out)
{
    if (!out)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("duplicate subject: null"));
    *out = 0;
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral("SELECT subject_id FROM knowledge_duplicates WHERE id = ?"));
    q.addBindValue(candidateId);
    if (!q.exec())
        return queryFailure(q, "duplicate subject");
    if (!q.next())
        return notFound("duplicate candidate", candidateId);
    *out = q.value(0).toLongLong();
    return AppError::ok();
}

AppError SubjectAccess::subjectIdOfRelation(qint64 relationId, qint64 *out)
{
    if (!out)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("relation subject: null"));
    *out = 0;
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "SELECT kp.subject_id FROM knowledge_relations r "
        "JOIN knowledge_points kp ON kp.id = r.source_knowledge_id WHERE r.id = ?"));
    q.addBindValue(relationId);
    if (!q.exec())
        return queryFailure(q, "relation subject");
    if (!q.next())
        return notFound("relation", relationId);
    *out = q.value(0).toLongLong();
    return AppError::ok();
}

AppError SubjectAccess::subjectIdOfSuggestion(qint64 suggestionId, qint64 *out)
{
    if (!out)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("suggestion subject: null"));
    *out = 0;
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral("SELECT subject_id FROM knowledge_classifications WHERE id = ?"));
    q.addBindValue(suggestionId);
    if (!q.exec())
        return queryFailure(q, "suggestion subject");
    if (!q.next())
        return notFound("classification suggestion", suggestionId);
    *out = q.value(0).toLongLong();
    return AppError::ok();
}

AppError SubjectAccess::insertRef(const domain::CrossSubjectRef &ref, qint64 *outId)
{
    if (ref.fromSubjectId <= 0 || ref.toSubjectId <= 0 || ref.knowledgeId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("insertRef: invalid ids"));

    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "INSERT INTO cross_subject_refs (from_subject_id, to_subject_id, knowledge_id, "
        "reason, status, created_at, reviewed_at) VALUES (?,?,?,?,?,?,?)"));
    q.addBindValue(ref.fromSubjectId);
    q.addBindValue(ref.toSubjectId);
    q.addBindValue(ref.knowledgeId);
    q.addBindValue(ref.reason);
    q.addBindValue(domain::crossRefStatusToString(ref.status));
    q.addBindValue(ref.createdAt.isEmpty() ? Database::nowIsoUtc() : ref.createdAt);
    // 空 QString 会被 Qt 绑成 NULL，而 reviewed_at 是 NOT NULL：必须显式给空串。
    q.addBindValue(ref.reviewedAt.isNull() ? QStringLiteral("") : ref.reviewedAt);
    if (!q.exec())
    {
        // 唯一索引冲突 = 同一对引用已存在：这是「重复引用」，不是数据库故障。
        const QString text = q.lastError().text();
        if (text.contains(QStringLiteral("UNIQUE"), Qt::CaseInsensitive))
            return AppError(ErrorCode::AlreadyExists,
                            QStringLiteral("cross reference already exists: %1").arg(text));
        return queryFailure(q, "insert cross reference");
    }
    if (outId)
        *outId = q.lastInsertId().toLongLong();
    return AppError::ok();
}

AppError SubjectAccess::findRef(qint64 id, domain::CrossSubjectRef *out)
{
    if (!out)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("findRef: out is null"));
    *out = domain::CrossSubjectRef();
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral("SELECT %1 FROM cross_subject_refs r "
                             "LEFT JOIN knowledge_points kp ON kp.id = r.knowledge_id "
                             "WHERE r.id = ?")
                  .arg(QString::fromUtf8(kRefColumns)));
    q.addBindValue(id);
    if (!q.exec())
        return queryFailure(q, "find cross reference");
    if (!q.next())
        return notFound("cross reference", id);
    *out = readRef(q);
    return AppError::ok();
}

AppError SubjectAccess::listRefs(qint64 subjectId, QList<domain::CrossSubjectRef> *out)
{
    if (!out)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("listRefs: out is null"));
    out->clear();
    if (subjectId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("listRefs: invalid subject"));

    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral("SELECT %1 FROM cross_subject_refs r "
                             "LEFT JOIN knowledge_points kp ON kp.id = r.knowledge_id "
                             "WHERE r.from_subject_id = ? OR r.to_subject_id = ? "
                             "ORDER BY r.id DESC")
                  .arg(QString::fromUtf8(kRefColumns)));
    q.addBindValue(subjectId);
    q.addBindValue(subjectId);
    if (!q.exec())
        return queryFailure(q, "list cross references");
    while (q.next())
        out->append(readRef(q));
    return AppError::ok();
}

AppError SubjectAccess::setRefStatus(qint64 id, domain::CrossRefStatus status)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral("UPDATE cross_subject_refs SET status = ?, reviewed_at = ? "
                             "WHERE id = ?"));
    q.addBindValue(domain::crossRefStatusToString(status));
    q.addBindValue(Database::nowIsoUtc());
    q.addBindValue(id);
    if (!q.exec())
        return queryFailure(q, "update cross reference");
    if (q.numRowsAffected() == 0)
        return notFound("cross reference", id);
    return AppError::ok();
}

AppError SubjectAccess::countRefs(qint64 subjectId, int *out)
{
    if (!out)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("countRefs: out is null"));
    *out = 0;
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral("SELECT COUNT(*) FROM cross_subject_refs "
                             "WHERE from_subject_id = ? OR to_subject_id = ?"));
    q.addBindValue(subjectId);
    q.addBindValue(subjectId);
    if (!q.exec())
        return queryFailure(q, "count cross references");
    if (q.next())
        *out = q.value(0).toInt();
    return AppError::ok();
}

AppError SubjectAccess::setting(const QString &key, QString *out)
{
    if (!out)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("setting: out is null"));
    out->clear();
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral("SELECT value FROM user_settings WHERE key = ?"));
    q.addBindValue(key);
    if (!q.exec())
        return queryFailure(q, "read setting");
    if (!q.next())
        return AppError(ErrorCode::NotFound, QStringLiteral("setting %1 not set").arg(key));
    *out = q.value(0).toString();
    return AppError::ok();
}

AppError SubjectAccess::setSetting(const QString &key, const QString &value)
{
    if (key.isEmpty())
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("setSetting: empty key"));
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral("INSERT INTO user_settings (key, value) VALUES (?, ?) "
                             "ON CONFLICT(key) DO UPDATE SET value = excluded.value"));
    q.addBindValue(key);
    q.addBindValue(value);
    if (!q.exec())
        return queryFailure(q, "write setting");
    return AppError::ok();
}

} // namespace infra
} // namespace kf
