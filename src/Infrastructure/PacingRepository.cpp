#include "Infrastructure/PacingRepository.h"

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

QString encodeSignals(const QList<domain::PacingSignal> &evidence)
{
    QJsonArray array;
    for (const domain::PacingSignal &signal : evidence)
    {
        QJsonObject item;
        item.insert(QStringLiteral("id"), signal.id);
        item.insert(QStringLiteral("label"), signal.label);
        item.insert(QStringLiteral("triggered"), signal.triggered);
        item.insert(QStringLiteral("insufficient"), signal.insufficient);
        item.insert(QStringLiteral("value"), signal.value);
        item.insert(QStringLiteral("threshold"), signal.threshold);
        item.insert(QStringLiteral("sampleCount"), signal.sampleCount);
        item.insert(QStringLiteral("minSamples"), signal.minSamples);
        item.insert(QStringLiteral("note"), signal.note);
        array.append(item);
    }
    return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
}

QList<domain::PacingSignal> decodeSignals(const QString &text)
{
    QList<domain::PacingSignal> out;
    const QJsonDocument doc = QJsonDocument::fromJson(text.toUtf8());
    if (!doc.isArray())
        return out;
    for (const QJsonValue &value : doc.array())
    {
        const QJsonObject item = value.toObject();
        domain::PacingSignal signal;
        signal.id = item.value(QStringLiteral("id")).toString();
        signal.label = item.value(QStringLiteral("label")).toString();
        signal.triggered = item.value(QStringLiteral("triggered")).toBool();
        signal.insufficient = item.value(QStringLiteral("insufficient")).toBool();
        signal.value = item.value(QStringLiteral("value")).toDouble();
        signal.threshold = item.value(QStringLiteral("threshold")).toDouble();
        signal.sampleCount = item.value(QStringLiteral("sampleCount")).toInt();
        signal.minSamples = item.value(QStringLiteral("minSamples")).toInt();
        signal.note = item.value(QStringLiteral("note")).toString();
        out.append(signal);
    }
    return out;
}

QString encodeAdjustment(const domain::PacingAdjustment &adjustment)
{
    QJsonObject object;
    object.insert(QStringLiteral("dailyMinutesFactor"), adjustment.dailyMinutesFactor);
    object.insert(QStringLiteral("maxNewPointsPerDay"), adjustment.maxNewPointsPerDay);
    object.insert(QStringLiteral("reviewRatioDelta"), adjustment.reviewRatioDelta);
    QJsonArray splits;
    for (const domain::PacingSplitSuggestion &split : adjustment.splitSuggestions)
    {
        QJsonObject item;
        item.insert(QStringLiteral("knowledgeId"), static_cast<double>(split.knowledgeId));
        item.insert(QStringLiteral("knowledgeName"), split.knowledgeName);
        item.insert(QStringLiteral("estimatedMinutes"), split.estimatedMinutes);
        item.insert(QStringLiteral("chunkCount"), split.chunkCount);
        item.insert(QStringLiteral("proposedChunkMinutes"), split.proposedChunkMinutes);
        item.insert(QStringLiteral("reason"), split.reason);
        splits.append(item);
    }
    object.insert(QStringLiteral("splitSuggestions"), splits);
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
}

domain::PacingAdjustment decodeAdjustment(const QString &text)
{
    domain::PacingAdjustment adjustment;
    const QJsonDocument doc = QJsonDocument::fromJson(text.toUtf8());
    if (!doc.isObject())
        return adjustment;
    const QJsonObject object = doc.object();
    adjustment.dailyMinutesFactor =
        object.value(QStringLiteral("dailyMinutesFactor")).toDouble(1.0);
    adjustment.maxNewPointsPerDay = object.value(QStringLiteral("maxNewPointsPerDay")).toInt();
    adjustment.reviewRatioDelta = object.value(QStringLiteral("reviewRatioDelta")).toDouble();
    for (const QJsonValue &value :
         object.value(QStringLiteral("splitSuggestions")).toArray())
    {
        const QJsonObject item = value.toObject();
        domain::PacingSplitSuggestion split;
        split.knowledgeId =
            static_cast<qint64>(item.value(QStringLiteral("knowledgeId")).toDouble());
        split.knowledgeName = item.value(QStringLiteral("knowledgeName")).toString();
        split.estimatedMinutes = item.value(QStringLiteral("estimatedMinutes")).toInt();
        split.chunkCount = item.value(QStringLiteral("chunkCount")).toInt();
        split.proposedChunkMinutes =
            item.value(QStringLiteral("proposedChunkMinutes")).toInt();
        split.reason = item.value(QStringLiteral("reason")).toString();
        adjustment.splitSuggestions.append(split);
    }
    return adjustment;
}

QString encodeStates(const QList<domain::PacingState> &states)
{
    QJsonArray array;
    for (domain::PacingState state : states)
        array.append(domain::pacingStateToString(state));
    return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
}

QList<domain::PacingState> decodeStates(const QString &text)
{
    QList<domain::PacingState> out;
    const QJsonDocument doc = QJsonDocument::fromJson(text.toUtf8());
    if (!doc.isArray())
        return out;
    for (const QJsonValue &value : doc.array())
        out.append(domain::pacingStateFromString(value.toString()));
    return out;
}

QString encodeExplanation(const QStringList &lines)
{
    QJsonArray array;
    for (const QString &line : lines)
        array.append(line);
    return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
}

QStringList decodeExplanation(const QString &text)
{
    QStringList out;
    const QJsonDocument doc = QJsonDocument::fromJson(text.toUtf8());
    if (!doc.isArray())
        return out;
    for (const QJsonValue &value : doc.array())
        out.append(value.toString());
    return out;
}

/// 列顺序固定：id, subject_id, window_start, window_end, state, secondary_states,
/// confidence, low_confidence, signals, adjustment, explanation, algorithm,
/// algorithm_version, created_at
domain::PacingAssessment readRow(const QSqlQuery &query)
{
    domain::PacingAssessment assessment;
    assessment.id = query.value(0).toLongLong();
    assessment.subjectId = query.value(1).toLongLong();
    assessment.windowStart = QDate::fromString(query.value(2).toString(), Qt::ISODate);
    assessment.windowEnd = QDate::fromString(query.value(3).toString(), Qt::ISODate);
    assessment.state = domain::pacingStateFromString(query.value(4).toString());
    assessment.secondaryStates = decodeStates(query.value(5).toString());
    assessment.confidence = query.value(6).toDouble();
    assessment.lowConfidence = query.value(7).toInt() != 0;
    assessment.evidence = decodeSignals(query.value(8).toString());
    assessment.adjustment = decodeAdjustment(query.value(9).toString());
    assessment.explanation = decodeExplanation(query.value(10).toString());
    assessment.algorithm = query.value(11).toString();
    assessment.algorithmVersion = query.value(12).toString();
    assessment.createdAt = query.value(13).toString();
    return assessment;
}

const char *const kSelectColumns =
    "id, subject_id, window_start, window_end, state, secondary_states, confidence, "
    "low_confidence, signals, adjustment, explanation, algorithm, algorithm_version, "
    "created_at";

} // namespace

PacingRepository::PacingRepository(Database &db)
    : m_db(db)
{
}

domain::AppError PacingRepository::insert(const domain::PacingAssessment &assessment,
                                          qint64 *outId)
{
    if (assessment.subjectId <= 0 || !assessment.windowStart.isValid()
        || !assessment.windowEnd.isValid())
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("pacing insert: invalid assessment"));

    const QString createdAt = assessment.createdAt.isEmpty() ? Database::nowIsoUtc()
                                                             : assessment.createdAt;

    QSqlQuery q(m_db.connection());
    q.prepare(QStringLiteral(
        "INSERT INTO pacing_assessments (subject_id, window_start, window_end, state, "
        "secondary_states, confidence, low_confidence, signals, adjustment, explanation, "
        "algorithm, algorithm_version, created_at) "
        "VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?)"));
    q.addBindValue(assessment.subjectId);
    q.addBindValue(assessment.windowStart.toString(Qt::ISODate));
    q.addBindValue(assessment.windowEnd.toString(Qt::ISODate));
    q.addBindValue(domain::pacingStateToString(assessment.state));
    q.addBindValue(encodeStates(assessment.secondaryStates));
    q.addBindValue(assessment.confidence);
    q.addBindValue(assessment.lowConfidence ? 1 : 0);
    q.addBindValue(encodeSignals(assessment.evidence));
    q.addBindValue(encodeAdjustment(assessment.adjustment));
    q.addBindValue(encodeExplanation(assessment.explanation));
    q.addBindValue(assessment.algorithm);
    q.addBindValue(assessment.algorithmVersion);
    q.addBindValue(createdAt);
    if (!q.exec())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("pacing insert failed: %1")
                                    .arg(q.lastError().text()));
    if (outId)
        *outId = q.lastInsertId().toLongLong();
    return domain::AppError::ok();
}

domain::AppError PacingRepository::latest(qint64 subjectId, domain::PacingAssessment *out)
{
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("pacing latest: out is null"));
    *out = domain::PacingAssessment();
    if (subjectId <= 0)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("pacing latest: invalid subject"));

    QSqlQuery q(m_db.connection());
    q.prepare(QStringLiteral("SELECT %1 FROM pacing_assessments WHERE subject_id = ? "
                             "ORDER BY created_at DESC, id DESC LIMIT 1")
                  .arg(QString::fromUtf8(kSelectColumns)));
    q.addBindValue(subjectId);
    if (!q.exec())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("pacing latest failed: %1")
                                    .arg(q.lastError().text()));
    if (!q.next())
        return domain::AppError(domain::ErrorCode::NotFound,
                                QStringLiteral("pacing latest: no assessment for subject %1")
                                    .arg(subjectId));
    *out = readRow(q);
    return domain::AppError::ok();
}

domain::AppError PacingRepository::list(qint64 subjectId, int limit,
                                        QList<domain::PacingAssessment> *out)
{
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("pacing list: out is null"));
    out->clear();
    if (subjectId <= 0)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("pacing list: invalid subject"));
    const int capped = limit > 0 ? limit : 20;

    QSqlQuery q(m_db.connection());
    q.prepare(QStringLiteral("SELECT %1 FROM pacing_assessments WHERE subject_id = ? "
                             "ORDER BY created_at DESC, id DESC LIMIT ?")
                  .arg(QString::fromUtf8(kSelectColumns)));
    q.addBindValue(subjectId);
    q.addBindValue(capped);
    if (!q.exec())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("pacing list failed: %1")
                                    .arg(q.lastError().text()));
    while (q.next())
        out->append(readRow(q));
    return domain::AppError::ok();
}

domain::AppError PacingRepository::count(qint64 subjectId, int *out)
{
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("pacing count: out is null"));
    *out = 0;
    QSqlQuery q(m_db.connection());
    q.prepare(QStringLiteral(
        "SELECT COUNT(*) FROM pacing_assessments WHERE subject_id = ?"));
    q.addBindValue(subjectId);
    if (!q.exec())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("pacing count failed: %1")
                                    .arg(q.lastError().text()));
    if (q.next())
        *out = q.value(0).toInt();
    return domain::AppError::ok();
}

} // namespace infra
} // namespace kf
