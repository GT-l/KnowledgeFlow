#include "Infrastructure/CoverageRepository.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace kf
{
namespace infra
{

using domain::AppError;
using domain::CoverageAssessmentRecord;
using domain::ErrorCode;

namespace
{

QVariant nullableTaskId(qint64 taskId)
{
    return taskId > 0 ? QVariant(taskId) : QVariant();
}

void fillRecord(const QSqlQuery &q, CoverageAssessmentRecord *out)
{
    out->id = q.value(QStringLiteral("id")).toLongLong();
    out->subjectId = q.value(QStringLiteral("subject_id")).toLongLong();
    out->taskId = q.value(QStringLiteral("task_id")).toLongLong();
    out->topic = q.value(QStringLiteral("topic")).toString();
    out->overallScore = q.value(QStringLiteral("overall_score")).toDouble();
    out->weightsJson = q.value(QStringLiteral("weights_json")).toString();
    out->scoresJson = q.value(QStringLiteral("scores_json")).toString();
    out->gapsJson = q.value(QStringLiteral("gaps_json")).toString();
    out->algorithm = q.value(QStringLiteral("algorithm")).toString();
    out->algorithmVersion = q.value(QStringLiteral("algorithm_version")).toString();
    out->createdAt = q.value(QStringLiteral("created_at")).toString();
}

} // namespace

CoverageRepository::CoverageRepository(Database &db)
    : m_db(db)
{
}

AppError CoverageRepository::save(const CoverageAssessmentRecord &record, qint64 *outId)
{
    if (outId)
        *outId = 0;
    if (record.subjectId <= 0)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("coverage assessment requires positive subjectId"));
    if (record.topic.trimmed().isEmpty())
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("coverage assessment requires non-empty topic"));

    const QSqlDatabase db = m_db.acquireForCurrentThread();
    QSqlQuery q(db);
    q.prepare(QStringLiteral(
        "INSERT INTO coverage_assessments(subject_id,task_id,topic,overall_score,weights_json,"
        "scores_json,gaps_json,algorithm,algorithm_version,created_at) "
        "VALUES (:s,:t,:topic,:overall,:w,:sc,:g,:alg,:ver,:ts)"));
    q.bindValue(QStringLiteral(":s"), record.subjectId);
    q.bindValue(QStringLiteral(":t"), nullableTaskId(record.taskId));
    q.bindValue(QStringLiteral(":topic"), record.topic);
    q.bindValue(QStringLiteral(":overall"), record.overallScore);
    q.bindValue(QStringLiteral(":w"), record.weightsJson);
    q.bindValue(QStringLiteral(":sc"), record.scoresJson);
    q.bindValue(QStringLiteral(":g"), record.gapsJson);
    q.bindValue(QStringLiteral(":alg"), record.algorithm);
    q.bindValue(QStringLiteral(":ver"), record.algorithmVersion);
    q.bindValue(QStringLiteral(":ts"), record.createdAt.isEmpty() ? Database::nowIsoUtc()
                                                                 : record.createdAt);
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("save coverage assessment failed: %1")
                            .arg(q.lastError().text()));
    }
    if (outId)
        *outId = q.lastInsertId().toLongLong();
    return AppError::ok();
}

AppError CoverageRepository::find(qint64 id, CoverageAssessmentRecord *out)
{
    if (out)
        *out = CoverageAssessmentRecord();
    if (id <= 0)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("coverage assessment id must be positive"));

    const QSqlDatabase db = m_db.acquireForCurrentThread();
    QSqlQuery q(db);
    q.prepare(QStringLiteral(
        "SELECT id,subject_id,COALESCE(task_id,0) AS task_id,topic,overall_score,weights_json,"
        "scores_json,gaps_json,algorithm,algorithm_version,created_at "
        "FROM coverage_assessments WHERE id=:id"));
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("find coverage assessment failed: %1")
                            .arg(q.lastError().text()));
    }
    if (!q.next())
        return AppError(ErrorCode::NotFound,
                        QStringLiteral("coverage assessment %1 not found").arg(id));
    if (out)
        fillRecord(q, out);
    return AppError::ok();
}

AppError CoverageRepository::listBySubject(qint64 subjectId, int limit,
                                           QList<CoverageAssessmentRecord> *out)
{
    if (out)
        out->clear();
    if (subjectId <= 0)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("list coverage assessments requires positive subjectId"));
    const int bounded = limit <= 0 ? 50 : qBound(1, limit, 500);

    const QSqlDatabase db = m_db.acquireForCurrentThread();
    QSqlQuery q(db);
    q.prepare(QStringLiteral(
        "SELECT id,subject_id,COALESCE(task_id,0) AS task_id,topic,overall_score,weights_json,"
        "scores_json,gaps_json,algorithm,algorithm_version,created_at "
        "FROM coverage_assessments WHERE subject_id=:s "
        "ORDER BY created_at DESC, id DESC LIMIT :n"));
    q.bindValue(QStringLiteral(":s"), subjectId);
    q.bindValue(QStringLiteral(":n"), bounded);
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("list coverage assessments failed: %1")
                            .arg(q.lastError().text()));
    }
    QList<CoverageAssessmentRecord> rows;
    while (q.next())
    {
        CoverageAssessmentRecord rec;
        fillRecord(q, &rec);
        rows.append(rec);
    }
    if (out)
        *out = rows;
    return AppError::ok();
}

AppError CoverageRepository::remove(qint64 id)
{
    if (id <= 0)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("coverage assessment id must be positive"));
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    QSqlQuery q(db);
    q.prepare(QStringLiteral("DELETE FROM coverage_assessments WHERE id=:id"));
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("delete coverage assessment failed: %1")
                            .arg(q.lastError().text()));
    }
    if (q.numRowsAffected() <= 0)
        return AppError(ErrorCode::NotFound,
                        QStringLiteral("coverage assessment %1 not found").arg(id));
    return AppError::ok();
}

} // namespace infra
} // namespace kf
