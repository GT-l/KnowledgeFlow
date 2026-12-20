#include "Infrastructure/LessonProgressRepository.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QSqlError>
#include <QSqlQuery>
#include <QStringList>

namespace kf
{
namespace infra
{

using domain::AppError;
using domain::ErrorCode;

namespace
{

AppError dbError(const QSqlQuery &q, const QString &what)
{
    return AppError(ErrorCode::DatabaseError,
                    QStringLiteral("%1 failed: %2").arg(what, q.lastError().text()));
}

QStringList jsonStringList(const QString &json)
{
    QStringList out;
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    if (!doc.isArray())
        return out;
    for (const QJsonValue &v : doc.array())
        if (v.isString() && !v.toString().trimmed().isEmpty())
            out.append(v.toString());
    return out;
}

QString stringListJson(const QStringList &values)
{
    QJsonArray arr;
    for (const QString &v : values)
        arr.append(v);
    return QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
}

domain::LessonProgressRecord readProgress(const QSqlQuery &q)
{
    domain::LessonProgressRecord row;
    row.id = q.value(0).toLongLong();
    row.lessonId = q.value(1).toLongLong();
    row.subjectId = q.value(2).toLongLong();
    row.status = domain::lessonProgressStatusFrom(q.value(3).toString());
    row.startedAt = q.value(4).toString();
    row.completedAt = q.value(5).toString();
    row.lastPosition = q.value(6).toInt();
    row.accumulatedSeconds = q.value(7).toInt();
    row.masteryScore = q.value(8).toDouble();
    row.completedSections = jsonStringList(q.value(9).toString());
    return row;
}

domain::LessonNote readNote(const QSqlQuery &q)
{
    domain::LessonNote note;
    note.id = q.value(0).toLongLong();
    note.lessonId = q.value(1).toLongLong();
    note.knowledgeId = q.value(2).toLongLong();
    note.sectionId = q.value(3).toLongLong();
    note.content = q.value(4).toString();
    note.isKeyPoint = q.value(5).toInt() != 0;
    note.createdAt = q.value(6).toString();
    note.updatedAt = q.value(7).toString();
    return note;
}

} // namespace

LessonProgressRepository::LessonProgressRepository(Database &db) : m_db(db)
{
}

domain::AppError LessonProgressRepository::find(qint64 lessonId,
                                                 domain::LessonProgressRecord *out) const
{
    if (!out || lessonId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("lessonId 非法"));
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "SELECT id,lesson_id,subject_id,status,started_at,completed_at,last_position,"
        "accumulated_seconds,mastery_score,completed_sections_json FROM lesson_progress "
        "WHERE lesson_id=?"));
    q.addBindValue(lessonId);
    if (!q.exec())
        return dbError(q, QStringLiteral("find lesson progress"));
    if (!q.next())
        return AppError(ErrorCode::NotFound,
                        QStringLiteral("课时 %1 尚无学习进度").arg(lessonId));
    *out = readProgress(q);
    return AppError::ok();
}

domain::AppError LessonProgressRepository::listBySubject(
    qint64 subjectId, QList<domain::LessonProgressRecord> *out) const
{
    if (!out || subjectId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("参数非法"));
    out->clear();
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "SELECT id,lesson_id,subject_id,status,started_at,completed_at,last_position,"
        "accumulated_seconds,mastery_score,completed_sections_json FROM lesson_progress "
        "WHERE subject_id=? ORDER BY lesson_id"));
    q.addBindValue(subjectId);
    if (!q.exec())
        return dbError(q, QStringLiteral("list lesson progress"));
    while (q.next())
        out->append(readProgress(q));
    return AppError::ok();
}

domain::AppError LessonProgressRepository::upsert(const domain::LessonProgressRecord &record)
{
    if (record.lessonId <= 0 || record.subjectId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("lessonId/subjectId 非法"));
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "INSERT INTO lesson_progress(lesson_id,subject_id,status,started_at,completed_at,"
        "last_position,accumulated_seconds,mastery_score,completed_sections_json,updated_at) "
        "VALUES(?,?,?,?,?,?,?,?,?,?) "
        "ON CONFLICT(lesson_id) DO UPDATE SET subject_id=excluded.subject_id,"
        "status=excluded.status,started_at=excluded.started_at,completed_at=excluded.completed_at,"
        "last_position=excluded.last_position,accumulated_seconds=excluded.accumulated_seconds,"
        "mastery_score=excluded.mastery_score,"
        "completed_sections_json=excluded.completed_sections_json,updated_at=excluded.updated_at"));
    q.addBindValue(record.lessonId);
    q.addBindValue(record.subjectId);
    q.addBindValue(domain::toString(record.status));
    // 未开始的 started_at / 未完成的 completed_at 必须绑空串而不是 null（列有 NOT NULL 约束）。
    q.addBindValue(record.startedAt.isNull() ? QStringLiteral("") : record.startedAt);
    q.addBindValue(record.completedAt.isNull() ? QStringLiteral("") : record.completedAt);
    q.addBindValue(record.lastPosition);
    q.addBindValue(record.accumulatedSeconds);
    q.addBindValue(record.masteryScore);
    q.addBindValue(stringListJson(record.completedSections));
    q.addBindValue(Database::nowIsoUtc());
    if (!q.exec())
        return dbError(q, QStringLiteral("upsert lesson progress"));
    return AppError::ok();
}

domain::AppError LessonProgressRepository::addNote(const domain::LessonNote &note, qint64 *outId)
{
    if (note.lessonId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("lessonId 非法"));
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "INSERT INTO lesson_notes(lesson_id,knowledge_id,section_id,content,is_key_point,"
        "created_at,updated_at) VALUES(?,?,?,?,?,?,?)"));
    q.addBindValue(note.lessonId);
    q.addBindValue(note.knowledgeId > 0 ? QVariant(note.knowledgeId) : QVariant());
    q.addBindValue(note.sectionId);
    q.addBindValue(note.content);
    q.addBindValue(note.isKeyPoint ? 1 : 0);
    const QString now = Database::nowIsoUtc();
    q.addBindValue(now);
    q.addBindValue(now);
    if (!q.exec())
        return dbError(q, QStringLiteral("insert lesson note"));
    if (outId)
        *outId = q.lastInsertId().toLongLong();
    return AppError::ok();
}

domain::AppError LessonProgressRepository::listNotes(qint64 lessonId,
                                                      QList<domain::LessonNote> *out) const
{
    if (!out || lessonId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("参数非法"));
    out->clear();
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "SELECT id,lesson_id,knowledge_id,section_id,content,is_key_point,created_at,updated_at "
        "FROM lesson_notes WHERE lesson_id=? ORDER BY id"));
    q.addBindValue(lessonId);
    if (!q.exec())
        return dbError(q, QStringLiteral("list lesson notes"));
    while (q.next())
        out->append(readNote(q));
    return AppError::ok();
}

domain::AppError LessonProgressRepository::findNote(qint64 noteId, domain::LessonNote *out) const
{
    if (!out || noteId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("noteId 非法"));
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "SELECT id,lesson_id,knowledge_id,section_id,content,is_key_point,created_at,updated_at "
        "FROM lesson_notes WHERE id=?"));
    q.addBindValue(noteId);
    if (!q.exec())
        return dbError(q, QStringLiteral("find lesson note"));
    if (!q.next())
        return AppError(ErrorCode::NotFound, QStringLiteral("笔记不存在：%1").arg(noteId));
    *out = readNote(q);
    return AppError::ok();
}

domain::AppError LessonProgressRepository::updateNote(qint64 noteId, const QString &content,
                                                       bool isKeyPoint)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "UPDATE lesson_notes SET content=?,is_key_point=?,updated_at=? WHERE id=?"));
    q.addBindValue(content);
    q.addBindValue(isKeyPoint ? 1 : 0);
    q.addBindValue(Database::nowIsoUtc());
    q.addBindValue(noteId);
    if (!q.exec())
        return dbError(q, QStringLiteral("update lesson note"));
    if (q.numRowsAffected() == 0)
        return AppError(ErrorCode::NotFound, QStringLiteral("笔记不存在：%1").arg(noteId));
    return AppError::ok();
}

domain::AppError LessonProgressRepository::removeNote(qint64 noteId)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral("DELETE FROM lesson_notes WHERE id=?"));
    q.addBindValue(noteId);
    if (!q.exec())
        return dbError(q, QStringLiteral("delete lesson note"));
    if (q.numRowsAffected() == 0)
        return AppError(ErrorCode::NotFound, QStringLiteral("笔记不存在：%1").arg(noteId));
    return AppError::ok();
}

} // namespace infra
} // namespace kf
