#include "Infrastructure/MasteryRepository.h"

#include <QHash>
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

QString laterOf(const QString &a, const QString &b)
{
    return a > b ? a : b;
}

QString encodeComponents(const QList<domain::MasteryComponent> &components)
{
    QJsonArray array;
    for (const domain::MasteryComponent &component : components)
    {
        QJsonObject item;
        item.insert(QStringLiteral("key"), component.key);
        item.insert(QStringLiteral("label"), component.label);
        item.insert(QStringLiteral("value"), component.value);
        item.insert(QStringLiteral("weight"), component.weight);
        item.insert(QStringLiteral("contribution"), component.contribution);
        item.insert(QStringLiteral("note"), component.note);
        array.append(item);
    }
    return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
}

QList<domain::MasteryComponent> decodeComponents(const QString &text)
{
    QList<domain::MasteryComponent> out;
    const QJsonDocument doc = QJsonDocument::fromJson(text.toUtf8());
    if (!doc.isArray())
        return out;
    const QJsonArray array = doc.array();
    for (const QJsonValue &value : array)
    {
        const QJsonObject item = value.toObject();
        domain::MasteryComponent component;
        component.key = item.value(QStringLiteral("key")).toString();
        component.label = item.value(QStringLiteral("label")).toString();
        component.value = item.value(QStringLiteral("value")).toDouble();
        component.weight = item.value(QStringLiteral("weight")).toDouble();
        component.contribution = item.value(QStringLiteral("contribution")).toDouble();
        component.note = item.value(QStringLiteral("note")).toString();
        out.append(component);
    }
    return out;
}

domain::MasteryScore readRow(const QSqlQuery &q)
{
    domain::MasteryScore score;
    score.knowledgeId = q.value(0).toLongLong();
    score.subjectId = q.value(1).toLongLong();
    score.score = q.value(2).toDouble();
    score.confidence = q.value(3).toDouble();
    score.uncertain = q.value(4).toInt() != 0;
    score.level = q.value(5).toString();
    score.quizAttempts = q.value(6).toInt();
    score.quizCorrect = q.value(7).toInt();
    score.reviewCount = q.value(8).toInt();
    score.studyCount = q.value(9).toInt();
    score.daysSinceLastActivity = q.value(10).toInt();
    score.lastActivityAt = q.value(11).toString();
    score.sampleCount = score.quizAttempts + score.reviewCount + score.studyCount;
    score.components = decodeComponents(q.value(12).toString());
    score.explanation = q.value(13).toString();
    score.algorithm = q.value(14).toString();
    score.algorithmVersion = q.value(15).toString();
    score.computedAt = q.value(16).toString();
    return score;
}

const char *const kSelectColumns = R"(
    SELECT m.knowledge_id, m.subject_id, m.score, m.confidence, m.uncertain, m.level,
           m.quiz_attempts, m.quiz_correct, m.review_count, m.study_count,
           m.days_since_activity, m.last_activity_at, m.components, m.explanation,
           m.algorithm, m.algorithm_version, m.computed_at
    FROM knowledge_mastery m)";

} // namespace

MasteryRepository::MasteryRepository(Database &db) : m_db(db) {}

AppError MasteryRepository::listEvidence(qint64 subjectId,
                                         QList<domain::MasteryEvidence> *out)
{
    if (out) out->clear();
    QHash<qint64, domain::MasteryEvidence> byKnowledge;

    QSqlQuery knowledge(m_db.acquireForCurrentThread());
    knowledge.prepare(QStringLiteral(
        "SELECT id, subject_id, name, importance FROM knowledge_points "
        "WHERE subject_id = ? AND review_status = 'confirmed' AND merged_into_id IS NULL "
        "ORDER BY id ASC"));
    knowledge.addBindValue(subjectId);
    if (!knowledge.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("list mastery knowledge failed: %1")
                            .arg(knowledge.lastError().text()));
    }
    QList<qint64> order;
    while (knowledge.next())
    {
        domain::MasteryEvidence evidence;
        evidence.knowledgeId = knowledge.value(0).toLongLong();
        evidence.subjectId = knowledge.value(1).toLongLong();
        evidence.knowledgeName = knowledge.value(2).toString();
        evidence.importance = knowledge.value(3).toInt();
        byKnowledge.insert(evidence.knowledgeId, evidence);
        order.append(evidence.knowledgeId);
    }

    QSqlQuery answers(m_db.acquireForCurrentThread());
    answers.prepare(QStringLiteral(
        "SELECT q.knowledge_id, qr.is_correct, qr.answered_at "
        "FROM question_records qr JOIN questions q ON q.id = qr.question_id "
        "WHERE q.subject_id = ? AND q.knowledge_id IS NOT NULL "
        "ORDER BY qr.answered_at ASC, qr.id ASC"));
    answers.addBindValue(subjectId);
    if (!answers.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("list mastery answers failed: %1")
                            .arg(answers.lastError().text()));
    }
    while (answers.next())
    {
        const qint64 knowledgeId = answers.value(0).toLongLong();
        auto it = byKnowledge.find(knowledgeId);
        if (it == byKnowledge.end())
            continue;
        const int correct = answers.value(1).toInt();
        ++it->quizAttempts;
        if (correct != 0)
            ++it->quizCorrect;
        it->quizResults.append(correct);
        it->lastActivityAt = laterOf(it->lastActivityAt, answers.value(2).toString());
    }

    QSqlQuery reviews(m_db.acquireForCurrentThread());
    reviews.prepare(QStringLiteral(
        "SELECT rr.knowledge_id, rr.quality, rr.reviewed_at "
        "FROM review_records rr JOIN knowledge_points k ON k.id = rr.knowledge_id "
        "WHERE k.subject_id = ? ORDER BY rr.reviewed_at ASC, rr.id ASC"));
    reviews.addBindValue(subjectId);
    if (!reviews.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("list mastery reviews failed: %1")
                            .arg(reviews.lastError().text()));
    }
    QHash<qint64, double> qualitySum;
    while (reviews.next())
    {
        const qint64 knowledgeId = reviews.value(0).toLongLong();
        auto it = byKnowledge.find(knowledgeId);
        if (it == byKnowledge.end())
            continue;
        const int quality = reviews.value(1).toInt();
        ++it->reviewCount;
        if (quality < 3)
            ++it->reviewLapses;
        qualitySum[knowledgeId] += quality;
        it->lastActivityAt = laterOf(it->lastActivityAt, reviews.value(2).toString());
    }
    for (auto it = byKnowledge.begin(); it != byKnowledge.end(); ++it)
    {
        if (it->reviewCount > 0)
            it->averageQuality = qualitySum.value(it->knowledgeId) / it->reviewCount;
    }

    QSqlQuery studies(m_db.acquireForCurrentThread());
    studies.prepare(QStringLiteral(
        "SELECT sr.knowledge_id, sr.completed_at FROM study_records sr "
        "JOIN knowledge_points k ON k.id = sr.knowledge_id "
        "WHERE k.subject_id = ? AND sr.completed_at IS NOT NULL AND sr.completed_at <> ''"));
    studies.addBindValue(subjectId);
    if (!studies.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("list mastery studies failed: %1")
                            .arg(studies.lastError().text()));
    }
    while (studies.next())
    {
        auto it = byKnowledge.find(studies.value(0).toLongLong());
        if (it == byKnowledge.end())
            continue;
        ++it->studyCount;
        it->lastActivityAt = laterOf(it->lastActivityAt, studies.value(1).toString());
    }

    // E12-R-F：把真实练习作答流水（exercise_attempts）并入知识级掌握度证据。
    // 未携带 knowledge_id 的作答按课时主知识点映射回退；只统计已确认知识点的主题。
    QSqlQuery practices(m_db.acquireForCurrentThread());
    practices.prepare(QStringLiteral(
        "SELECT COALESCE(NULLIF(ea.knowledge_id,0), ("
        "  SELECT m.knowledge_id FROM lesson_knowledge_mapping m "
        "  WHERE m.lesson_id=ea.lesson_id "
        "  ORDER BY CASE m.teaching_role WHEN 'primary' THEN 0 ELSE 1 END, m.sort_order, m.id LIMIT 1"
        ")) AS kid, ea.correct, ea.partial, ea.created_at "
        "FROM exercise_attempts ea JOIN curriculum_lessons cl ON cl.id=ea.lesson_id "
        "WHERE cl.subject_id=? ORDER BY ea.id ASC"));
    practices.addBindValue(subjectId);
    if (!practices.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("list mastery practice attempts failed: %1")
                            .arg(practices.lastError().text()));
    }
    while (practices.next())
    {
        const qint64 knowledgeId = practices.value(0).toLongLong();
        auto it = byKnowledge.find(knowledgeId);
        if (it == byKnowledge.end())
            continue;
        const int correct = practices.value(1).toInt();
        const int partial = practices.value(2).toInt();
        // 部分正确（如多选漏选）按未答对计入近期表现，和课时闭环口径一致。
        const int ok = (correct != 0 && partial == 0) ? 1 : 0;
        ++it->quizAttempts;
        if (ok)
            ++it->quizCorrect;
        it->quizResults.append(ok);
        it->lastActivityAt = laterOf(it->lastActivityAt, practices.value(3).toString());
    }

    if (out)
    {
        for (const qint64 id : order)
            out->append(byKnowledge.value(id));
    }
    return AppError::ok();
}

AppError MasteryRepository::upsert(const domain::MasteryScore &score)
{
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QStringLiteral(
        "INSERT INTO knowledge_mastery "
        "(subject_id, knowledge_id, score, confidence, uncertain, level, quiz_attempts, "
        " quiz_correct, review_count, study_count, days_since_activity, last_activity_at, "
        " components, explanation, algorithm, algorithm_version, computed_at) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
        "ON CONFLICT(knowledge_id) DO UPDATE SET "
        " subject_id = excluded.subject_id, score = excluded.score, "
        " confidence = excluded.confidence, uncertain = excluded.uncertain, "
        " level = excluded.level, quiz_attempts = excluded.quiz_attempts, "
        " quiz_correct = excluded.quiz_correct, review_count = excluded.review_count, "
        " study_count = excluded.study_count, days_since_activity = excluded.days_since_activity, "
        " last_activity_at = excluded.last_activity_at, components = excluded.components, "
        " explanation = excluded.explanation, algorithm = excluded.algorithm, "
        " algorithm_version = excluded.algorithm_version, computed_at = excluded.computed_at"));
    q.addBindValue(score.subjectId);
    q.addBindValue(score.knowledgeId);
    q.addBindValue(score.score);
    q.addBindValue(score.confidence);
    q.addBindValue(score.uncertain ? 1 : 0);
    q.addBindValue(score.level);
    q.addBindValue(score.quizAttempts);
    q.addBindValue(score.quizCorrect);
    q.addBindValue(score.reviewCount);
    q.addBindValue(score.studyCount);
    q.addBindValue(score.daysSinceLastActivity);
    q.addBindValue(score.lastActivityAt.isNull() ? QString::fromUtf8("") : score.lastActivityAt);
    q.addBindValue(encodeComponents(score.components));
    q.addBindValue(score.explanation);
    q.addBindValue(score.algorithm);
    q.addBindValue(score.algorithmVersion);
    q.addBindValue(score.computedAt.isEmpty() ? Database::nowIsoUtc() : score.computedAt);
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("upsert mastery failed: %1").arg(q.lastError().text()));
    }
    return AppError::ok();
}

AppError MasteryRepository::listBySubject(qint64 subjectId, QList<domain::MasteryScore> *out)
{
    if (out) out->clear();
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QString::fromUtf8(kSelectColumns)
              + QStringLiteral(" WHERE m.subject_id = ? ORDER BY m.score ASC, m.knowledge_id ASC"));
    q.addBindValue(subjectId);
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("list mastery failed: %1").arg(q.lastError().text()));
    }
    if (out)
    {
        while (q.next())
            out->append(readRow(q));
    }
    return AppError::ok();
}

AppError MasteryRepository::find(qint64 knowledgeId, domain::MasteryScore *out, bool *found)
{
    if (found) *found = false;
    QSqlQuery q(m_db.acquireForCurrentThread());
    q.prepare(QString::fromUtf8(kSelectColumns)
              + QStringLiteral(" WHERE m.knowledge_id = ?"));
    q.addBindValue(knowledgeId);
    if (!q.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("find mastery failed: %1").arg(q.lastError().text()));
    }
    if (q.next())
    {
        if (out) *out = readRow(q);
        if (found) *found = true;
    }
    return AppError::ok();
}

} // namespace infra
} // namespace kf
