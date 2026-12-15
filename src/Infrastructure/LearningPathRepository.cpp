#include "Infrastructure/LearningPathRepository.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlError>
#include <QSqlQuery>

namespace kf
{
namespace infra
{

namespace
{

const char *const kColumns =
    "id, subject_id, name, goal, target_ids_json, status, step_count, "
    "algorithm, algorithm_version, summary, created_at, revoked_at, steps_json";

QJsonArray stepsToJson(const QList<domain::PathStep> &steps)
{
    QJsonArray array;
    for (const domain::PathStep &step : steps)
    {
        QJsonObject obj;
        obj[QStringLiteral("knowledge_id")] = step.knowledgeId;
        obj[QStringLiteral("name")] = step.name;
        obj[QStringLiteral("order")] = step.order;
        obj[QStringLiteral("reason")] = domain::pathStepReasonToString(step.reason);
        obj[QStringLiteral("minutes")] = step.estimatedMinutes;
        obj[QStringLiteral("mastery")] = step.mastery;
        obj[QStringLiteral("uncertain")] = step.masteryUncertain;
        obj[QStringLiteral("skip")] = step.skip;
        obj[QStringLiteral("explain")] = step.explain;
        array.append(obj);
    }
    return array;
}

QList<domain::PathStep> jsonToSteps(const QString &json)
{
    QList<domain::PathStep> steps;
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    if (!doc.isArray())
        return steps;
    const QJsonArray array = doc.array();
    for (const QJsonValue &value : array)
    {
        const QJsonObject obj = value.toObject();
        domain::PathStep step;
        step.knowledgeId = obj.value(QStringLiteral("knowledge_id")).toInt();
        step.name = obj.value(QStringLiteral("name")).toString();
        step.order = obj.value(QStringLiteral("order")).toInt();
        step.reason = domain::pathStepReasonFromString(
            obj.value(QStringLiteral("reason")).toString());
        step.estimatedMinutes = obj.value(QStringLiteral("minutes")).toInt();
        step.mastery = obj.value(QStringLiteral("mastery")).toDouble(0.5);
        step.masteryUncertain = obj.value(QStringLiteral("uncertain")).toBool(true);
        step.skip = obj.value(QStringLiteral("skip")).toBool(false);
        step.explain = obj.value(QStringLiteral("explain")).toString();
        steps.append(step);
    }
    return steps;
}

domain::LearningPath readRow(const QSqlQuery &q)
{
    domain::LearningPath path;
    path.id = q.value(0).toLongLong();
    path.subjectId = q.value(1).toLongLong();
    path.name = q.value(2).toString();
    path.goal = q.value(3).toString();
    path.targetIdsJson = q.value(4).toString();
    path.status = domain::pathStatusFromString(q.value(5).toString());
    path.stepCount = q.value(6).toInt();
    path.algorithm = q.value(7).toString();
    path.algorithmVersion = q.value(8).toString();
    path.summary = q.value(9).toString();
    path.createdAt = q.value(10).toString();
    path.revokedAt = q.value(11).toString();
    path.steps = jsonToSteps(q.value(12).toString());
    return path;
}

AppError sqlFailure(const QSqlQuery &q, const char *what)
{
    return AppError(ErrorCode::DatabaseError,
                    QStringLiteral("%1 failed: %2").arg(QLatin1String(what),
                                                         q.lastError().text()));
}

QString encodeJson(const QJsonArray &array)
{
    return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
}

} // namespace

LearningPathRepository::LearningPathRepository(Database &db) : m_db(db)
{
}

AppError LearningPathRepository::insertInTransaction(const QSqlDatabase &connection,
                                                     const domain::LearningPath &path,
                                                     qint64 *outId)
{
    if (outId)
        *outId = 0;
    if (path.subjectId <= 0)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("learning path insert: subject required"));

    QSqlQuery q(connection);
    q.prepare(QStringLiteral(
        "INSERT INTO learning_paths (subject_id, name, goal, target_ids_json, status, "
        "step_count, algorithm, algorithm_version, summary, created_at, revoked_at, "
        "steps_json) VALUES (?,?,?,?,?,?,?,?,?,?,?,?)"));
    q.addBindValue(path.subjectId);
    // name/goal/target_ids_json/summary 都是 NOT NULL：null QString 会被绑成 SQL NULL。
    q.addBindValue(path.name.isEmpty() ? QStringLiteral("") : path.name);
    q.addBindValue(path.goal.isEmpty() ? QStringLiteral("") : path.goal);
    q.addBindValue(path.targetIdsJson.isEmpty() ? QStringLiteral("[]") : path.targetIdsJson);
    q.addBindValue(domain::pathStatusToString(path.status));
    q.addBindValue(path.stepCount);
    q.addBindValue(path.algorithm.isEmpty() ? QStringLiteral("") : path.algorithm);
    q.addBindValue(path.algorithmVersion.isEmpty() ? QStringLiteral("") : path.algorithmVersion);
    q.addBindValue(path.summary.isEmpty() ? QStringLiteral("") : path.summary);
    q.addBindValue(path.createdAt.isEmpty() ? Database::nowIsoUtc() : path.createdAt);
    // revoked_at 是 NOT NULL：null QString 会被 Qt 绑成 SQL NULL 触发约束失败；
    // QStringLiteral("") 是 empty-but-not-null，必须显式用它而不是空 QString()。
    q.addBindValue(path.revokedAt.isEmpty() ? QStringLiteral("") : path.revokedAt);
    q.addBindValue(encodeJson(stepsToJson(path.steps)));
    if (!q.exec())
        return sqlFailure(q, "learning path insert");
    if (outId)
        *outId = q.lastInsertId().toLongLong();
    return AppError::ok();
}

AppError LearningPathRepository::find(qint64 pathId, domain::LearningPath *out)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral("SELECT %1 FROM learning_paths WHERE id=?").arg(
        QLatin1String(kColumns)));
    q.addBindValue(pathId);
    if (!q.exec())
        return sqlFailure(q, "learning path find");
    if (!q.next())
        return AppError(ErrorCode::NotFound,
                        QStringLiteral("learning path %1 not found").arg(pathId));
    if (out)
        *out = readRow(q);
    q.finish();
    return AppError::ok();
}

AppError LearningPathRepository::listBySubject(qint64 subjectId,
                                               QList<domain::LearningPath> *out)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral("SELECT %1 FROM learning_paths WHERE subject_id=? ORDER BY id DESC")
                  .arg(QLatin1String(kColumns)));
    q.addBindValue(subjectId);
    if (!q.exec())
        return sqlFailure(q, "learning path list");
    if (out)
    {
        out->clear();
        while (q.next())
            out->append(readRow(q));
    }
    q.finish();
    return AppError::ok();
}

AppError LearningPathRepository::revoke(qint64 pathId)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "UPDATE learning_paths SET status='revoked', revoked_at=? WHERE id=?"));
    q.addBindValue(Database::nowIsoUtc());
    q.addBindValue(pathId);
    if (!q.exec())
        return sqlFailure(q, "learning path revoke");
    if (q.numRowsAffected() <= 0)
        return AppError(ErrorCode::NotFound,
                        QStringLiteral("learning path %1 not found").arg(pathId));
    return AppError::ok();
}

AppError LearningPathRepository::countBySubject(qint64 subjectId, int *out)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral("SELECT COUNT(*) FROM learning_paths WHERE subject_id=?"));
    q.addBindValue(subjectId);
    if (!q.exec())
        return sqlFailure(q, "learning path count");
    if (out)
        *out = q.next() ? q.value(0).toInt() : 0;
    q.finish();
    return AppError::ok();
}

} // namespace infra
} // namespace kf
