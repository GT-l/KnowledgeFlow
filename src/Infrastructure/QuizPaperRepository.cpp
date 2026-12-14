#include "QuizPaperRepository.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>
#include <QStringList>

namespace kf
{
namespace infra
{

using domain::questionTypeFromString;
using domain::questionTypeToString;
using domain::quizModeFromString;
using domain::quizModeToString;

namespace
{

/// questions 表的固定投影（顺序与 hydrate 一一对应）。
const char *const kQuestionColumns =
    "q.id, q.subject_id, q.knowledge_id, q.question_type, q.content, q.answer_data, "
    "q.explanation, q.difficulty, q.source_id, q.verification_status";

/// 章节范围递归 CTE：子树根 + 全部后代。绑定顺序 (rootId, subjectId)。
const char *const kChapterScopeCte =
    "WITH RECURSIVE scope(id) AS ("
    " SELECT id FROM knowledge_points WHERE id = ? AND subject_id = ?"
    " UNION ALL"
    " SELECT kp.id FROM knowledge_points kp JOIN scope s ON kp.parent_id = s.id) ";

/// 空串按 NULL 绑定会撞 NOT NULL 约束（FIX-03 F-16 的同类问题）。
QVariant nonNullText(const QString &text)
{
    return QVariant(text.isNull() ? QStringLiteral("") : text);
}

} // namespace

QuizPaperRepository::QuizPaperRepository(Database &db) : m_db(db)
{
}

AppError QuizPaperRepository::hydrate(const QSqlQuery &query, domain::Question *out,
                                      int columnOffset)
{
    if (!out)
        return AppError::ok();
    out->id = query.value(columnOffset + 0).toLongLong();
    out->subjectId = query.value(columnOffset + 1).toLongLong();
    out->knowledgeId = query.value(columnOffset + 2).toLongLong();
    out->questionType = questionTypeFromString(query.value(columnOffset + 3).toString());
    out->content = query.value(columnOffset + 4).toString();
    out->answerData = query.value(columnOffset + 5).toString();
    out->explanation = query.value(columnOffset + 6).toString();
    out->difficulty = query.value(columnOffset + 7).toInt();
    out->sourceId = query.value(columnOffset + 8).toLongLong();
    out->verificationStatus = query.value(columnOffset + 9).toString();
    return AppError::ok();
}

AppError QuizPaperRepository::subjectExists(qint64 subjectId, bool *out)
{
    if (out)
        *out = false;
    QSqlQuery query(m_db.acquireForCurrentThread());
    query.prepare(QStringLiteral("SELECT 1 FROM subjects WHERE id = ?"));
    query.addBindValue(subjectId);
    if (!query.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("check subject %1 failed: %2")
                            .arg(subjectId)
                            .arg(query.lastError().text()));
    }
    if (out)
        *out = query.next();
    return AppError::ok();
}

AppError QuizPaperRepository::countScopeKnowledge(qint64 subjectId, qint64 knowledgeId,
                                                  int *out)
{
    if (out)
        *out = 0;
    QSqlQuery query(m_db.acquireForCurrentThread());
    // 覆盖率分母只算 confirmed 的正式知识点：candidate 还没进知识体系，
    // 把它算进分母会让覆盖率永远偏低，等于用一个没人认的指标评价组卷。
    if (knowledgeId > 0)
    {
        query.prepare(QString::fromUtf8(kChapterScopeCte)
                      + QStringLiteral("SELECT COUNT(*) FROM knowledge_points k "
                                       "WHERE k.review_status = 'confirmed' "
                                       "AND k.id IN (SELECT id FROM scope)"));
        query.addBindValue(knowledgeId);
        query.addBindValue(subjectId);
    }
    else
    {
        query.prepare(QStringLiteral("SELECT COUNT(*) FROM knowledge_points "
                                     "WHERE subject_id = ? AND review_status = 'confirmed'"));
        query.addBindValue(subjectId);
    }
    if (!query.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("count scope knowledge failed: %1")
                            .arg(query.lastError().text()));
    }
    if (query.next() && out)
        *out = query.value(0).toInt();
    return AppError::ok();
}

AppError QuizPaperRepository::listCandidates(const domain::QuizCompositionOptions &options,
                                             QList<domain::Question> *out)
{
    if (out)
        out->clear();
    QSqlQuery query(m_db.acquireForCurrentThread());
    if (options.knowledgeId > 0)
    {
        query.prepare(QString::fromUtf8(kChapterScopeCte)
                      + QStringLiteral("SELECT %1 FROM questions q "
                                       "WHERE q.subject_id = ? "
                                       "AND q.knowledge_id IN (SELECT id FROM scope) "
                                       "ORDER BY q.id")
                            .arg(QString::fromUtf8(kQuestionColumns)));
        query.addBindValue(options.knowledgeId);
        query.addBindValue(options.subjectId);
        query.addBindValue(options.subjectId);
    }
    else
    {
        query.prepare(QStringLiteral("SELECT %1 FROM questions q "
                                     "WHERE q.subject_id = ? ORDER BY q.id")
                          .arg(QString::fromUtf8(kQuestionColumns)));
        query.addBindValue(options.subjectId);
    }
    if (!query.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("list quiz candidates failed: %1")
                            .arg(query.lastError().text()));
    }
    if (out)
    {
        while (query.next())
        {
            out->append(domain::Question());
            hydrate(query, &out->last(), 0);
        }
    }
    return AppError::ok();
}

AppError QuizPaperRepository::listWrongRetryCandidates(
    const domain::QuizCompositionOptions &options, QList<domain::Question> *out)
{
    if (out)
        out->clear();

    // 错题强化题池：只取「至少错过 N 次」的题；已掌握（非不确定且分数达标）的
    // 知识点排除在外——否则强化卷会反复考学生已经会的东西。
    const QString masteryFilter =
        options.wrongRetrySkipMastered > 0.0
            ? QStringLiteral("AND NOT EXISTS (SELECT 1 FROM knowledge_mastery m "
                             "WHERE m.knowledge_id = q.knowledge_id "
                             "AND m.uncertain = 0 AND m.score >= ?) ")
            : QString();

    QString sql;
    if (options.knowledgeId > 0)
        sql = QString::fromUtf8(kChapterScopeCte);
    sql += QStringLiteral("SELECT %1, w.cnt, w.last_at FROM questions q "
                          "JOIN (SELECT question_id, COUNT(*) AS cnt, "
                          "MAX(answered_at) AS last_at FROM question_records "
                          "WHERE is_correct = 0 GROUP BY question_id) w "
                          "ON w.question_id = q.id "
                          "WHERE q.subject_id = ? ")
               .arg(QString::fromUtf8(kQuestionColumns));
    if (options.knowledgeId > 0)
        sql += QStringLiteral("AND q.knowledge_id IN (SELECT id FROM scope) ");
    sql += masteryFilter;
    sql += QStringLiteral("AND w.cnt >= ? ORDER BY w.cnt DESC, w.last_at DESC, q.id ASC");

    // 占位符顺序：scope CTE(rootId, subjectId) → subjectId → [mastery] → minWrong
    QSqlQuery query(m_db.acquireForCurrentThread());
    query.prepare(sql);
    if (options.knowledgeId > 0)
    {
        query.addBindValue(options.knowledgeId);
        query.addBindValue(options.subjectId);
    }
    query.addBindValue(options.subjectId);
    if (options.wrongRetrySkipMastered > 0.0)
        query.addBindValue(options.wrongRetrySkipMastered);
    query.addBindValue(qMax(1, options.wrongRetryMinWrong));
    if (!query.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("list wrong retry candidates failed: %1")
                            .arg(query.lastError().text()));
    }
    if (out)
    {
        while (query.next())
        {
            out->append(domain::Question());
            hydrate(query, &out->last(), 0);
        }
    }
    return AppError::ok();
}

AppError QuizPaperRepository::insertPaper(const domain::ComposedPaper &paper, qint64 *outId)
{
    QJsonArray ids;
    for (const domain::Question &question : paper.questions)
        ids.append(QJsonValue(static_cast<double>(question.id)));

    QJsonObject coverage;
    coverage.insert(QStringLiteral("scopeKnowledge"), paper.coverage.scopeKnowledge);
    coverage.insert(QStringLiteral("coveredKnowledge"), paper.coverage.coveredKnowledge);
    coverage.insert(QStringLiteral("coverageRatio"), paper.coverage.coverageRatio);
    coverage.insert(QStringLiteral("targetMet"), paper.coverage.targetMet);
    QJsonObject types;
    for (auto it = paper.coverage.typeCounts.constBegin();
         it != paper.coverage.typeCounts.constEnd(); ++it)
        types.insert(it.key(), it.value());
    QJsonObject difficulties;
    for (auto it = paper.coverage.difficultyCounts.constBegin();
         it != paper.coverage.difficultyCounts.constEnd(); ++it)
        difficulties.insert(QString::number(it.key()), it.value());
    coverage.insert(QStringLiteral("typeCounts"), types);
    coverage.insert(QStringLiteral("difficultyCounts"), difficulties);

    QSqlQuery query(m_db.acquireForCurrentThread());
    query.prepare(R"(INSERT INTO quiz_papers
        (session_id, subject_id, knowledge_id, mode, algorithm, algorithm_version, seed,
         requested_count, question_count, coverage_ratio, shortfall, explanation,
         question_ids, coverage, created_at)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?))");
    query.addBindValue(paper.sessionId);
    query.addBindValue(paper.subjectId);
    query.addBindValue(paper.knowledgeId > 0 ? QVariant(paper.knowledgeId) : QVariant());
    query.addBindValue(quizModeToString(paper.mode));
    query.addBindValue(nonNullText(paper.algorithm));
    query.addBindValue(nonNullText(paper.algorithmVersion));
    query.addBindValue(paper.seed);
    query.addBindValue(paper.requestedCount);
    query.addBindValue(paper.actualCount);
    query.addBindValue(paper.coverage.coverageRatio);
    query.addBindValue(domain::paperShortfallToString(paper.shortfall));
    query.addBindValue(nonNullText(paper.explanation));
    query.addBindValue(QString::fromUtf8(QJsonDocument(ids).toJson(QJsonDocument::Compact)));
    query.addBindValue(QString::fromUtf8(QJsonDocument(coverage).toJson(QJsonDocument::Compact)));
    query.addBindValue(paper.createdAt.isEmpty() ? Database::nowIsoUtc() : paper.createdAt);
    if (!query.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("insert quiz paper failed: %1")
                            .arg(query.lastError().text()));
    }
    if (outId)
        *outId = query.lastInsertId().toLongLong();
    return AppError::ok();
}

AppError QuizPaperRepository::questionsByIds(const QList<qint64> &ids,
                                             QList<domain::Question> *out, int *missingCount)
{
    if (out)
        out->clear();
    if (missingCount)
        *missingCount = 0;
    if (ids.isEmpty())
        return AppError::ok();

    QStringList placeholders;
    for (int i = 0; i < ids.size(); ++i)
        placeholders.append(QStringLiteral("?"));
    QSqlQuery query(m_db.acquireForCurrentThread());
    query.prepare(QStringLiteral("SELECT %1 FROM questions q WHERE q.id IN (%2)")
                      .arg(QString::fromUtf8(kQuestionColumns), placeholders.join(QLatin1Char(','))));
    for (const qint64 id : ids)
        query.addBindValue(id);
    if (!query.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("load paper questions failed: %1")
                            .arg(query.lastError().text()));
    }

    QHash<qint64, domain::Question> byId;
    while (query.next())
    {
        domain::Question question;
        hydrate(query, &question, 0);
        byId.insert(question.id, question);
    }
    // 按卷面原顺序还原：IN 查询的返回顺序不可依赖。
    for (const qint64 id : ids)
    {
        const auto found = byId.constFind(id);
        if (found == byId.constEnd())
        {
            if (missingCount)
                ++(*missingCount);
            continue;
        }
        if (out)
            out->append(found.value());
    }
    return AppError::ok();
}

AppError QuizPaperRepository::findPaper(const QString &sessionId, domain::ComposedPaper *out)
{
    if (out)
        *out = domain::ComposedPaper();
    QSqlQuery query(m_db.acquireForCurrentThread());
    query.prepare(QStringLiteral(
        "SELECT id, session_id, subject_id, knowledge_id, mode, algorithm, algorithm_version, "
        "seed, requested_count, question_count, coverage_ratio, shortfall, explanation, "
        "question_ids, coverage, created_at FROM quiz_papers WHERE session_id = ?"));
    query.addBindValue(sessionId);
    if (!query.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("find quiz paper failed: %1")
                            .arg(query.lastError().text()));
    }
    if (!query.next())
        return AppError(ErrorCode::NotFound,
                        QStringLiteral("quiz paper %1 not found").arg(sessionId));
    if (!out)
        return AppError::ok();

    out->id = query.value(0).toLongLong();
    out->sessionId = query.value(1).toString();
    out->subjectId = query.value(2).toLongLong();
    out->knowledgeId = query.value(3).toLongLong();
    domain::QuizMode mode = domain::QuizMode::Topic;
    if (!quizModeFromString(query.value(4).toString(), &mode))
    {
        return AppError(ErrorCode::ParseError,
                        QStringLiteral("quiz paper %1 has invalid mode: %2")
                            .arg(sessionId, query.value(4).toString()));
    }
    out->mode = mode;
    out->algorithm = query.value(5).toString();
    out->algorithmVersion = query.value(6).toString();
    out->seed = query.value(7).toInt();
    out->requestedCount = query.value(8).toInt();
    out->actualCount = query.value(9).toInt();
    out->coverage.coverageRatio = query.value(10).toDouble();
    out->createdAt = query.value(15).toString();

    // 缺口词表解析失败按「未知缺口」保留原文，不静默当成无缺口。
    domain::PaperShortfall shortfall = domain::PaperShortfall::None;
    if (!domain::paperShortfallFromString(query.value(11).toString(), &shortfall))
    {
        // 不谎报成某一种缺口，也不隐瞒：原文与「无法解析」一起展示。
        out->shortfall = domain::PaperShortfall::None;
        out->explanation = QStringLiteral("%1（缺口词表无法解析：%2）")
                               .arg(query.value(12).toString(), query.value(11).toString());
    }
    else
    {
        out->shortfall = shortfall;
        out->explanation = query.value(12).toString();
    }

    QList<qint64> ids;
    const QJsonDocument idsDoc = QJsonDocument::fromJson(query.value(13).toString().toUtf8());
    if (idsDoc.isArray())
    {
        for (const QJsonValue &value : idsDoc.array())
            ids.append(static_cast<qint64>(value.toDouble()));
    }
    const QJsonDocument coverageDoc =
        QJsonDocument::fromJson(query.value(14).toString().toUtf8());
    if (coverageDoc.isObject())
    {
        const QJsonObject coverage = coverageDoc.object();
        out->coverage.scopeKnowledge = coverage.value(QStringLiteral("scopeKnowledge")).toInt();
        out->coverage.coveredKnowledge = coverage.value(QStringLiteral("coveredKnowledge")).toInt();
        out->coverage.targetMet = coverage.value(QStringLiteral("targetMet")).toBool(true);
        const QJsonObject types = coverage.value(QStringLiteral("typeCounts")).toObject();
        for (auto it = types.constBegin(); it != types.constEnd(); ++it)
            out->coverage.typeCounts.insert(it.key(), it.value().toInt());
        const QJsonObject difficulties =
            coverage.value(QStringLiteral("difficultyCounts")).toObject();
        for (auto it = difficulties.constBegin(); it != difficulties.constEnd(); ++it)
            out->coverage.difficultyCounts.insert(it.key().toInt(), it.value().toInt());
    }

    int missing = 0;
    const AppError err = questionsByIds(ids, &out->questions, &missing);
    if (!err.isOk())
        return err;
    if (missing > 0)
    {
        out->explanation += QStringLiteral("（原卷 %1 道题中 %2 道已被删除）")
                                .arg(ids.size())
                                .arg(missing);
    }
    out->actualCount = out->questions.size();
    return AppError::ok();
}

AppError QuizPaperRepository::listPapers(qint64 subjectId, int limit,
                                         QList<domain::PaperSummary> *out)
{
    if (out)
        out->clear();
    QSqlQuery query(m_db.acquireForCurrentThread());
    query.prepare(QStringLiteral(
        "SELECT id, session_id, mode, subject_id, knowledge_id, seed, requested_count, "
        "question_count, coverage_ratio, created_at FROM quiz_papers "
        "WHERE subject_id = ? ORDER BY created_at DESC, id DESC LIMIT ?"));
    query.addBindValue(subjectId);
    query.addBindValue(limit > 0 ? limit : 50);
    if (!query.exec())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("list quiz papers failed: %1")
                            .arg(query.lastError().text()));
    }
    if (out)
    {
        while (query.next())
        {
            domain::PaperSummary summary;
            summary.id = query.value(0).toLongLong();
            summary.sessionId = query.value(1).toString();
            domain::QuizMode mode = domain::QuizMode::Topic;
            if (!quizModeFromString(query.value(2).toString(), &mode))
                continue; // 词表异常的行跳过，不让一条坏数据毁掉整张列表
            summary.mode = mode;
            summary.subjectId = query.value(3).toLongLong();
            summary.knowledgeId = query.value(4).toLongLong();
            summary.seed = query.value(5).toInt();
            summary.requestedCount = query.value(6).toInt();
            summary.actualCount = query.value(7).toInt();
            summary.coverageRatio = query.value(8).toDouble();
            summary.createdAt = query.value(9).toString();
            out->append(summary);
        }
    }
    return AppError::ok();
}

} // namespace infra
} // namespace kf
