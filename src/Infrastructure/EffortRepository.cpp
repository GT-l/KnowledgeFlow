#include "Infrastructure/EffortRepository.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace kf
{
namespace infra
{

namespace
{

QString encodeBreakdown(const QList<domain::EffortFeature> &features)
{
    QJsonArray array;
    for (const domain::EffortFeature &feature : features)
    {
        QJsonObject item;
        item.insert(QStringLiteral("key"), feature.key);
        item.insert(QStringLiteral("label"), feature.label);
        item.insert(QStringLiteral("raw"), feature.raw);
        item.insert(QStringLiteral("normalized"), feature.normalized);
        item.insert(QStringLiteral("weight"), feature.weight);
        item.insert(QStringLiteral("contribution"), feature.contribution);
        array.append(item);
    }
    return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
}

QList<domain::EffortFeature> decodeBreakdown(const QString &text)
{
    QList<domain::EffortFeature> out;
    if (text.trimmed().isEmpty())
        return out;
    const QJsonDocument doc = QJsonDocument::fromJson(text.toUtf8());
    if (!doc.isArray())
        return out;
    const QJsonArray array = doc.array();
    for (const QJsonValue &value : array)
    {
        const QJsonObject item = value.toObject();
        domain::EffortFeature feature;
        feature.key = item.value(QStringLiteral("key")).toString();
        feature.label = item.value(QStringLiteral("label")).toString();
        feature.raw = item.value(QStringLiteral("raw")).toDouble();
        feature.normalized = item.value(QStringLiteral("normalized")).toDouble();
        feature.weight = item.value(QStringLiteral("weight")).toDouble();
        feature.contribution = item.value(QStringLiteral("contribution")).toDouble();
        out.append(feature);
    }
    return out;
}

domain::EffortEstimate readRow(const QSqlQuery &q)
{
    domain::EffortEstimate e;
    e.knowledgeId = q.value(0).toLongLong();
    e.subjectId = q.value(1).toLongLong();
    e.textLength = q.value(2).toInt();
    e.keywordCount = q.value(3).toInt();
    e.evidenceCount = q.value(4).toInt();
    e.prerequisiteCount = q.value(5).toInt();
    e.childCount = q.value(6).toInt();
    e.questionCount = q.value(7).toInt();
    e.score = q.value(8).toDouble();
    e.algorithmDifficulty = q.value(9).toInt();
    e.algorithmMinutes = q.value(10).toInt();
    e.confidence = q.value(11).toDouble();
    e.uncertainty = q.value(12).toDouble();
    e.features = decodeBreakdown(q.value(13).toString());
    const QString gaps = q.value(14).toString();
    if (!gaps.isEmpty())
        e.dataGaps = gaps.split(QStringLiteral(";"), Qt::SkipEmptyParts);
    e.explanation = q.value(15).toString();
    e.userDifficulty = q.value(16).toInt();
    e.userMinutes = q.value(17).toInt();
    e.algorithm = q.value(18).toString();
    e.algorithmVersion = q.value(19).toString();
    e.updatedAt = q.value(20).toString();
    return e;
}

const char *const kSelectColumns = R"(
    SELECT e.knowledge_id, e.subject_id, e.text_length, e.keyword_count,
           e.evidence_count, e.prerequisite_count, e.child_count, e.question_count,
           e.feature_score, e.algorithm_difficulty, e.algorithm_minutes,
           e.algorithm_confidence, e.algorithm_uncertainty, e.breakdown, e.data_gaps,
           e.explanation, COALESCE(e.user_difficulty, 0), COALESCE(e.user_minutes, 0),
           e.algorithm, e.algorithm_version, e.updated_at
    FROM knowledge_effort_estimates e)";

} // namespace

EffortRepository::EffortRepository(Database &db) : m_db(db) {}

AppError EffortRepository::listFacts(qint64 subjectId, QList<domain::EffortFacts> *out)
{
    if (out) out->clear();
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(R"(SELECT k.id, k.subject_id, k.name, k.description, k.content, k.keywords,
                        (SELECT COUNT(*) FROM knowledge_sources s
                          WHERE s.knowledge_id = k.id) AS evidence_count,
                        (SELECT COUNT(*) FROM knowledge_relations r
                          WHERE r.target_knowledge_id = k.id
                            AND r.relation_type = 'prerequisite'
                            AND r.review_status = 'confirmed') AS prereq_count,
                        (SELECT COUNT(*) FROM knowledge_points c
                          WHERE c.parent_id = k.id
                            AND c.merged_into_id IS NULL
                            AND c.review_status <> 'archived') AS child_count,
                        (SELECT COUNT(*) FROM questions qu
                          WHERE qu.knowledge_id = k.id
                            AND qu.verification_status IN ('verified','pending_review')) AS question_count
                 FROM knowledge_points k
                 WHERE k.subject_id = ?
                   AND k.review_status = 'confirmed'
                   AND k.merged_into_id IS NULL
                 ORDER BY k.importance DESC, k.id ASC)");
    q.addBindValue(subjectId);
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("list effort facts failed: %1")
                            .arg(q.lastError().text()));
    }
    if (out)
    {
        while (q.next())
        {
            domain::EffortFacts facts;
            facts.knowledgeId = q.value(0).toLongLong();
            facts.subjectId = q.value(1).toLongLong();
            facts.name = q.value(2).toString();
            facts.description = q.value(3).toString();
            facts.content = q.value(4).toString();
            facts.keywords = q.value(5).toString();
            facts.keywordCount = facts.keywords.split(QChar(','), Qt::SkipEmptyParts).size();
            facts.evidenceCount = q.value(6).toInt();
            facts.prerequisiteCount = q.value(7).toInt();
            facts.childCount = q.value(8).toInt();
            facts.questionCount = q.value(9).toInt();
            out->append(facts);
        }
    }
    return AppError::ok();
}

AppError EffortRepository::find(qint64 knowledgeId, domain::EffortEstimate *out, bool *found)
{
    if (found) *found = false;
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QString::fromUtf8(kSelectColumns)
              + QStringLiteral(" WHERE e.knowledge_id = ?"));
    q.addBindValue(knowledgeId);
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("find effort estimate failed: %1")
                            .arg(q.lastError().text()));
    }
    if (q.next())
    {
        if (out) *out = readRow(q);
        if (found) *found = true;
    }
    return AppError::ok();
}

AppError EffortRepository::listBySubject(qint64 subjectId, QList<domain::EffortEstimate> *out)
{
    if (out) out->clear();
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QString::fromUtf8(kSelectColumns)
              + QStringLiteral(" WHERE e.subject_id = ? ORDER BY e.algorithm_difficulty DESC, e.knowledge_id ASC"));
    q.addBindValue(subjectId);
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("list effort estimates failed: %1")
                            .arg(q.lastError().text()));
    }
    if (out)
    {
        while (q.next())
            out->append(readRow(q));
    }
    return AppError::ok();
}

AppError EffortRepository::upsertAlgorithm(const domain::EffortEstimate &estimate)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(R"(INSERT INTO knowledge_effort_estimates
                    (subject_id, knowledge_id, text_length, keyword_count, evidence_count,
                     prerequisite_count, child_count, question_count, feature_score,
                     algorithm_difficulty, algorithm_minutes, algorithm_confidence,
                     algorithm_uncertainty, breakdown, data_gaps, explanation,
                     algorithm, algorithm_version, created_at, updated_at)
                 VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
                 ON CONFLICT(knowledge_id) DO UPDATE SET
                     subject_id = excluded.subject_id,
                     text_length = excluded.text_length,
                     keyword_count = excluded.keyword_count,
                     evidence_count = excluded.evidence_count,
                     prerequisite_count = excluded.prerequisite_count,
                     child_count = excluded.child_count,
                     question_count = excluded.question_count,
                     feature_score = excluded.feature_score,
                     algorithm_difficulty = excluded.algorithm_difficulty,
                     algorithm_minutes = excluded.algorithm_minutes,
                     algorithm_confidence = excluded.algorithm_confidence,
                     algorithm_uncertainty = excluded.algorithm_uncertainty,
                     breakdown = excluded.breakdown,
                     data_gaps = excluded.data_gaps,
                     explanation = excluded.explanation,
                     algorithm = excluded.algorithm,
                     algorithm_version = excluded.algorithm_version,
                     updated_at = excluded.updated_at)");
    q.addBindValue(estimate.subjectId);
    q.addBindValue(estimate.knowledgeId);
    q.addBindValue(estimate.textLength);
    q.addBindValue(estimate.keywordCount);
    q.addBindValue(estimate.evidenceCount);
    q.addBindValue(estimate.prerequisiteCount);
    q.addBindValue(estimate.childCount);
    q.addBindValue(estimate.questionCount);
    q.addBindValue(estimate.score);
    q.addBindValue(estimate.algorithmDifficulty);
    q.addBindValue(estimate.algorithmMinutes);
    q.addBindValue(estimate.confidence);
    q.addBindValue(estimate.uncertainty);
    q.addBindValue(encodeBreakdown(estimate.features));
    const QString gapsText = estimate.dataGaps.isEmpty()
                                 ? QString::fromUtf8("")
                                 : estimate.dataGaps.join(QChar(';'));
    q.addBindValue(gapsText);
    q.addBindValue(estimate.explanation);
    q.addBindValue(estimate.algorithm);
    q.addBindValue(estimate.algorithmVersion);
    q.addBindValue(estimate.updatedAt.isEmpty() ? Database::nowIsoUtc() : estimate.updatedAt);
    q.addBindValue(Database::nowIsoUtc());
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("upsert effort estimate failed: %1")
                            .arg(q.lastError().text()));
    }
    return AppError::ok();
}

AppError EffortRepository::setOverride(qint64 knowledgeId, int difficulty, int minutes)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "UPDATE knowledge_effort_estimates "
        "SET user_difficulty = ?, user_minutes = ?, updated_at = ? "
        "WHERE knowledge_id = ?"));
    if (difficulty > 0)
        q.addBindValue(difficulty);
    else
        q.addBindValue(QVariant());
    if (minutes > 0)
        q.addBindValue(minutes);
    else
        q.addBindValue(QVariant());
    q.addBindValue(Database::nowIsoUtc());
    q.addBindValue(knowledgeId);
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("set effort override failed: %1")
                            .arg(q.lastError().text()));
    }
    if (q.numRowsAffected() == 0)
    {
        return AppError(ErrorCode::NotFound,
                        QStringLiteral("effort estimate for knowledge %1 not found; run recompute first")
                            .arg(knowledgeId));
    }
    return AppError::ok();
}

} // namespace infra
} // namespace kf
