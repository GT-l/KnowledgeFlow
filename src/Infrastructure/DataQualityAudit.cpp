#include "DataQualityAudit.h"

#include <QSqlQuery>
#include <QString>

#include "Domain/Dedup.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace infra
{

namespace
{

int scalarCount(const QSqlDatabase &db, const QString &sql, bool *ok)
{
    QSqlQuery q(db);
    if (!q.exec(sql) || !q.next())
    {
        // FIX-03 F-17：失败一旦发生必须持续污染整体结果（累积），
        // 旧实现成功时写 *ok=true 覆盖前一个失败，会谎报「全部正常」。
        if (ok) *ok = false;
        return 0;
    }
    if (ok) *ok = (*ok && true); // 只累积，不重置
    return q.value(0).toInt();
}

void countTable(const QSqlDatabase &db, const QString &table, DataQualityReport *out, bool *ok)
{
    out->rowCounts.insert(table,
                          scalarCount(db, QStringLiteral("SELECT COUNT(*) FROM ") + table, ok));
}

void countOrphan(const QSqlDatabase &db, const QString &key, const QString &sql,
                 DataQualityReport *out, bool *ok)
{
    out->orphanCounts.insert(key, scalarCount(db, sql, ok));
}

/// FIX-05 F-42：knowledge_duplicates 的 status 分布。
/// 四个合法状态即使一条都没有也要出现在报告里（填 0），
/// 否则「某状态一条都没有」与「审计根本没查这个状态」无法区分。
void duplicateStatusDistribution(const QSqlDatabase &db, DataQualityReport *out, bool *ok)
{
    QSqlQuery q(db);
    if (!q.exec(QStringLiteral("SELECT status, COUNT(*) FROM knowledge_duplicates "
                               "GROUP BY status")))
    {
        if (ok) *ok = false;
        return;
    }
    while (q.next())
        out->duplicateStatusCounts.insert(q.value(0).toString(), q.value(1).toInt());

    for (const auto status : {domain::DuplicateStatus::Suggested,
                              domain::DuplicateStatus::Confirmed,
                              domain::DuplicateStatus::Rejected,
                              domain::DuplicateStatus::Merged})
    {
        const QString key = domain::duplicateStatusToString(status);
        if (!out->duplicateStatusCounts.contains(key))
            out->duplicateStatusCounts.insert(key, 0);
    }
}

} // namespace

domain::AppError DataQualityAudit::run(Database &db, DataQualityReport *out)
{
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("data quality audit requires output report"));
    *out = DataQualityReport();
    if (!db.isOpen())
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("database is not open"));

    out->schemaVersion = db.schemaVersion();
    const QSqlDatabase connection = db.connection();
    bool ok = true;

    for (const QString &table : {QStringLiteral("subjects"), QStringLiteral("resources"),
                                 QStringLiteral("resource_segments"),
                                 QStringLiteral("knowledge_points"),
                                 QStringLiteral("knowledge_sources"),
                                 QStringLiteral("knowledge_relations"),
                                 QStringLiteral("study_plans"), QStringLiteral("daily_tasks"),
                                 QStringLiteral("questions"), QStringLiteral("question_records"),
                                 QStringLiteral("study_records"), QStringLiteral("review_records"),
                                 QStringLiteral("user_settings"),
                                 // FIX-03 F-17/F-42：B01 新增重复审核表此前未纳入审计清单。
                                 QStringLiteral("knowledge_duplicates"),
                                 // B02：分类建议表同样必须进审计清单。
                                 QStringLiteral("knowledge_classifications"),
                                 // B03：关系证据表（每条自动关系的可追溯来源）。
                                 QStringLiteral("relation_evidence"),
                                 // B05：难度/工作量评估（算法值与人工值分列保存）。
                                 QStringLiteral("knowledge_effort_estimates"),
                                 // B06：SM-2 复习状态（一个知识点一行）。
                                 QStringLiteral("review_states"),
                                 // B07：掌握度快照（分数与证据计数一起存）。
                                 QStringLiteral("knowledge_mastery"),
                                 // B08：计划重排历史。
                                 QStringLiteral("plan_revisions"),
                                 // B09：试卷留痕（卷面题目、覆盖与缺口）。
                                 QStringLiteral("quiz_papers")})
    {
        countTable(connection, table, out, &ok);
    }

    countOrphan(connection, QStringLiteral("resources.subject"),
                QStringLiteral("SELECT COUNT(*) FROM resources r "
                               "LEFT JOIN subjects s ON s.id=r.subject_id "
                               "WHERE s.id IS NULL"), out, &ok);
    countOrphan(connection, QStringLiteral("segments.resource"),
                QStringLiteral("SELECT COUNT(*) FROM resource_segments sg "
                               "LEFT JOIN resources r ON r.id=sg.resource_id "
                               "WHERE r.id IS NULL"), out, &ok);
    countOrphan(connection, QStringLiteral("knowledge.subject"),
                QStringLiteral("SELECT COUNT(*) FROM knowledge_points k "
                               "LEFT JOIN subjects s ON s.id=k.subject_id "
                               "WHERE s.id IS NULL"), out, &ok);
    countOrphan(connection, QStringLiteral("knowledge.parent"),
                QStringLiteral("SELECT COUNT(*) FROM knowledge_points k "
                               "WHERE k.parent_id IS NOT NULL AND k.parent_id<>0 "
                               "AND k.parent_id NOT IN (SELECT id FROM knowledge_points)"),
                out, &ok);
    countOrphan(connection, QStringLiteral("evidence.knowledge"),
                QStringLiteral("SELECT COUNT(*) FROM knowledge_sources ks "
                               "LEFT JOIN knowledge_points k ON k.id=ks.knowledge_id "
                               "WHERE k.id IS NULL"), out, &ok);
    countOrphan(connection, QStringLiteral("evidence.resource"),
                QStringLiteral("SELECT COUNT(*) FROM knowledge_sources ks "
                               "WHERE ks.resource_id>0 AND ks.resource_id "
                               "NOT IN (SELECT id FROM resources)"), out, &ok);
    countOrphan(connection, QStringLiteral("relations.source"),
                QStringLiteral("SELECT COUNT(*) FROM knowledge_relations kr "
                               "WHERE kr.source_knowledge_id NOT IN "
                               "(SELECT id FROM knowledge_points)"), out, &ok);
    countOrphan(connection, QStringLiteral("relations.target"),
                QStringLiteral("SELECT COUNT(*) FROM knowledge_relations kr "
                               "WHERE kr.target_knowledge_id NOT IN "
                               "(SELECT id FROM knowledge_points)"), out, &ok);
    countOrphan(connection, QStringLiteral("tasks.plan"),
                QStringLiteral("SELECT COUNT(*) FROM daily_tasks t "
                               "WHERE t.plan_id NOT IN (SELECT id FROM study_plans)"), out, &ok);
    countOrphan(connection, QStringLiteral("questions.subject"),
                QStringLiteral("SELECT COUNT(*) FROM questions q "
                               "WHERE q.subject_id NOT IN (SELECT id FROM subjects)"), out, &ok);
    countOrphan(connection, QStringLiteral("records.question"),
                QStringLiteral("SELECT COUNT(*) FROM question_records qr "
                               "WHERE qr.question_id NOT IN (SELECT id FROM questions)"), out, &ok);
    countOrphan(connection, QStringLiteral("study.knowledge"),
                QStringLiteral("SELECT COUNT(*) FROM study_records sr "
                               "WHERE sr.knowledge_id NOT IN "
                               "(SELECT id FROM knowledge_points)"), out, &ok);
    // FIX-05 F-42：重复审核表的三个外键都要查孤儿——外键失效（F-23 场景）时
    // 一条指向已删除知识点的建议会让用户在审核界面看到空白对象。
    // B03：关系证据的悬挂检查——证据丢了，关系就无法解释，等于「无依据的结论」。
    countOrphan(connection, QStringLiteral("relationEvidence.relation"),
                QStringLiteral("SELECT COUNT(*) FROM relation_evidence e "
                               "WHERE e.relation_id NOT IN (SELECT id FROM knowledge_relations)"),
                out, &ok);
    countOrphan(connection, QStringLiteral("relationEvidence.resource"),
                QStringLiteral("SELECT COUNT(*) FROM relation_evidence e "
                               "WHERE e.resource_id IS NOT NULL AND e.resource_id NOT IN "
                               "(SELECT id FROM resources)"),
                out, &ok);
    countOrphan(connection, QStringLiteral("relationEvidence.segment"),
                QStringLiteral("SELECT COUNT(*) FROM relation_evidence e "
                               "WHERE e.segment_id IS NOT NULL AND e.segment_id NOT IN "
                               "(SELECT id FROM resource_segments)"),
                out, &ok);

    // B08：重排历史的计划外键。
    countOrphan(connection, QStringLiteral("planRevisions.plan"),
                QStringLiteral("SELECT COUNT(*) FROM plan_revisions r "
                               "WHERE r.plan_id NOT IN (SELECT id FROM study_plans)"),
                out, &ok);

    // B07：掌握度行的知识点外键。
    countOrphan(connection, QStringLiteral("mastery.knowledge"),
                QStringLiteral("SELECT COUNT(*) FROM knowledge_mastery m "
                               "WHERE m.knowledge_id NOT IN (SELECT id FROM knowledge_points)"),
                out, &ok);

    // B06：复习状态的知识点外键。
    countOrphan(connection, QStringLiteral("reviewStates.knowledge"),
                QStringLiteral("SELECT COUNT(*) FROM review_states s "
                               "WHERE s.knowledge_id NOT IN (SELECT id FROM knowledge_points)"),
                out, &ok);

    // B05：评估行的知识点外键——悬挂行会让评估结果指向不存在的知识点。
    countOrphan(connection, QStringLiteral("effort.knowledge"),
                QStringLiteral("SELECT COUNT(*) FROM knowledge_effort_estimates e "
                               "WHERE e.knowledge_id NOT IN (SELECT id FROM knowledge_points)"),
                out, &ok);

    // B09：试卷的主题外键（主题被删后试卷仍在，等于一份查不到归属的卷子）。
    countOrphan(connection, QStringLiteral("quizPapers.subject"),
                QStringLiteral("SELECT COUNT(*) FROM quiz_papers p "
                               "WHERE p.subject_id NOT IN (SELECT id FROM subjects)"),
                out, &ok);
    countOrphan(connection, QStringLiteral("quizPapers.knowledge"),
                QStringLiteral("SELECT COUNT(*) FROM quiz_papers p "
                               "WHERE p.knowledge_id IS NOT NULL AND p.knowledge_id<>0 "
                               "AND p.knowledge_id NOT IN (SELECT id FROM knowledge_points)"),
                out, &ok);

    // B02：分类建议的三个外键——指向已删除的知识点会让审核界面出现空白对象。
    countOrphan(connection, QStringLiteral("classifications.knowledge"),
                QStringLiteral("SELECT COUNT(*) FROM knowledge_classifications c "
                               "WHERE c.knowledge_id NOT IN (SELECT id FROM knowledge_points)"),
                out, &ok);
    countOrphan(connection, QStringLiteral("classifications.parent"),
                QStringLiteral("SELECT COUNT(*) FROM knowledge_classifications c "
                               "WHERE c.suggested_parent_id NOT IN "
                               "(SELECT id FROM knowledge_points)"),
                out, &ok);
    countOrphan(connection, QStringLiteral("duplicates.subject"),
                QStringLiteral("SELECT COUNT(*) FROM knowledge_duplicates d "
                               "WHERE d.subject_id NOT IN (SELECT id FROM subjects)"),
                out, &ok);
    countOrphan(connection, QStringLiteral("duplicates.source"),
                QStringLiteral("SELECT COUNT(*) FROM knowledge_duplicates d "
                               "WHERE d.source_id NOT IN (SELECT id FROM knowledge_points)"),
                out, &ok);
    countOrphan(connection, QStringLiteral("duplicates.target"),
                QStringLiteral("SELECT COUNT(*) FROM knowledge_duplicates d "
                               "WHERE d.target_id NOT IN (SELECT id FROM knowledge_points)"),
                out, &ok);
    countOrphan(connection, QStringLiteral("duplicates.mergedInto"),
                QStringLiteral("SELECT COUNT(*) FROM knowledge_duplicates d "
                               "WHERE d.merged_into_id IS NOT NULL AND d.merged_into_id<>0 "
                               "AND d.merged_into_id NOT IN (SELECT id FROM knowledge_points)"),
                out, &ok);
    countOrphan(connection, QStringLiteral("review.knowledge"),
                QStringLiteral("SELECT COUNT(*) FROM review_records rr "
                               "WHERE rr.knowledge_id NOT IN "
                               "(SELECT id FROM knowledge_points)"), out, &ok);

    out->pointsWithoutEvidence = scalarCount(
        connection,
        QStringLiteral("SELECT COUNT(*) FROM knowledge_points k WHERE NOT EXISTS "
                       "(SELECT 1 FROM knowledge_sources ks WHERE ks.knowledge_id=k.id)"),
        &ok);
    out->duplicateSubjectNames = scalarCount(
        connection,
        QStringLiteral("SELECT COUNT(*) FROM (SELECT name FROM subjects "
                       "GROUP BY name HAVING COUNT(*)>1)"), &ok);
    out->duplicateKnowledgeNames = scalarCount(
        connection,
        QStringLiteral("SELECT COUNT(*) FROM (SELECT subject_id,name FROM knowledge_points "
                       "GROUP BY subject_id,name HAVING COUNT(*)>1)"), &ok);
    duplicateStatusDistribution(connection, out, &ok);
    out->emptyResources = scalarCount(
        connection,
        QStringLiteral("SELECT COUNT(*) FROM resources WHERE TRIM(COALESCE(content,''))=''"),
        &ok);

    if (!ok)
    {
        return domain::AppError(domain::ErrorCode::DatabaseError,
                                QStringLiteral("data quality audit query failed"));
    }

    if (out->schemaVersion != Database::latestSchemaVersion())
        out->issues.append(QStringLiteral("schema version %1 != %2")
                               .arg(out->schemaVersion)
                               .arg(Database::latestSchemaVersion()));
    for (auto it = out->orphanCounts.constBegin(); it != out->orphanCounts.constEnd(); ++it)
    {
        if (it.value() > 0)
            out->issues.append(QStringLiteral("orphan %1=%2").arg(it.key()).arg(it.value()));
    }
    if (out->duplicateSubjectNames > 0)
        out->issues.append(QStringLiteral("duplicate subject names=%1")
                               .arg(out->duplicateSubjectNames));
    if (out->duplicateKnowledgeNames > 0)
        out->issues.append(QStringLiteral("duplicate knowledge names=%1")
                               .arg(out->duplicateKnowledgeNames));

    return domain::AppError::ok();
}

} // namespace infra
} // namespace kf
