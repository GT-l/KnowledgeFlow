#include "Infrastructure/ExerciseRepository.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlError>
#include <QSqlQuery>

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

QString optionsToJson(const QStringList &options)
{
    QJsonArray arr;
    for (const QString &o : options)
        arr.append(o);
    return QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
}

QStringList optionsFromJson(const QString &json)
{
    QStringList out;
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    if (!doc.isArray())
        return out;
    for (const QJsonValue &v : doc.array())
        if (v.isString())
            out.append(v.toString());
    return out;
}

domain::Exercise readRow(const QSqlQuery &q)
{
    domain::Exercise e;
    e.id = q.value(0).toLongLong();
    e.lessonId = q.value(1).toLongLong();
    e.knowledgeId = q.value(2).toLongLong();
    e.type = domain::exerciseTypeFrom(q.value(3).toString());
    e.stem = q.value(4).toString();
    e.options = optionsFromJson(q.value(5).toString());
    e.answerJson = q.value(6).toString();
    e.explanation = q.value(7).toString();
    e.wrongReason = q.value(8).toString();
    e.difficulty = q.value(9).toInt();
    e.source = q.value(10).toString();
    return e;
}

const char *const kSelectColumns =
    "id,lesson_id,knowledge_id,question_type,stem,options_json,answer_json,"
    "explanation,wrong_reason,difficulty,source";

} // namespace

ExerciseRepository::ExerciseRepository(Database &db) : m_db(db)
{
}

AppError ExerciseRepository::insert(const domain::Exercise &exercise, qint64 *outId)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "INSERT INTO lesson_exercises(lesson_id,knowledge_id,question_type,stem,options_json,"
        "answer_json,explanation,wrong_reason,difficulty,source,created_at) "
        "VALUES(?,?,?,?,?,?,?,?,?,?,?)"));
    q.addBindValue(exercise.lessonId);
    q.addBindValue(exercise.knowledgeId > 0 ? QVariant(exercise.knowledgeId) : QVariant());
    q.addBindValue(domain::toString(exercise.type));
    q.addBindValue(exercise.stem);
    q.addBindValue(optionsToJson(exercise.options));
    q.addBindValue(exercise.answerJson.isEmpty() ? QStringLiteral("{}") : exercise.answerJson);
    q.addBindValue(exercise.explanation.isNull() ? QStringLiteral("") : exercise.explanation);
    q.addBindValue(exercise.wrongReason.isNull() ? QStringLiteral("") : exercise.wrongReason);
    q.addBindValue(exercise.difficulty);
    q.addBindValue(exercise.source.isEmpty() ? QStringLiteral("generated") : exercise.source);
    q.addBindValue(Database::nowIsoUtc());
    if (!q.exec())
        return dbError(q, QStringLiteral("insert lesson exercise"));
    if (outId)
        *outId = q.lastInsertId().toLongLong();
    return AppError::ok();
}

AppError ExerciseRepository::find(qint64 exerciseId, domain::Exercise *out) const
{
    if (!out || exerciseId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("exerciseId 非法"));
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral("SELECT %1 FROM lesson_exercises WHERE id=?").arg(
        QString::fromUtf8(kSelectColumns)));
    q.addBindValue(exerciseId);
    if (!q.exec())
        return dbError(q, QStringLiteral("find lesson exercise"));
    if (!q.next())
        return AppError(ErrorCode::NotFound,
                        QStringLiteral("题目不存在：%1").arg(exerciseId));
    *out = readRow(q);
    return AppError::ok();
}

AppError ExerciseRepository::listForLesson(qint64 lessonId, QList<domain::Exercise> *out) const
{
    if (!out || lessonId <= 0)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("lessonId 非法"));
    out->clear();
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
                  "SELECT %1 FROM lesson_exercises WHERE lesson_id=? ORDER BY id")
                  .arg(QString::fromUtf8(kSelectColumns)));
    q.addBindValue(lessonId);
    if (!q.exec())
        return dbError(q, QStringLiteral("list lesson exercises"));
    while (q.next())
        out->append(readRow(q));
    return AppError::ok();
}

AppError ExerciseRepository::removeGeneratedForLesson(qint64 lessonId)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "DELETE FROM lesson_exercises WHERE lesson_id=? AND source='generated'"));
    q.addBindValue(lessonId);
    if (!q.exec())
        return dbError(q, QStringLiteral("clear generated exercises"));
    return AppError::ok();
}

AppError ExerciseRepository::remove(qint64 exerciseId)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral("DELETE FROM lesson_exercises WHERE id=?"));
    q.addBindValue(exerciseId);
    if (!q.exec())
        return dbError(q, QStringLiteral("delete lesson exercise"));
    if (q.numRowsAffected() == 0)
        return AppError(ErrorCode::NotFound,
                        QStringLiteral("题目不存在：%1").arg(exerciseId));
    return AppError::ok();
}

} // namespace infra
} // namespace kf
