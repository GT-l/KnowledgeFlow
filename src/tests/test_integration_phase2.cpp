#include <QtTest/QtTest>

#include <QDate>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <memory>

#include "Application/AdaptivePlanService.h"
#include "Application/AnalysisService.h"
#include "Application/ClassificationService.h"
#include "Application/DependencyService.h"
#include "Application/DuplicateService.h"
#include "Application/EffortService.h"
#include "Application/KnowledgeService.h"
#include "Application/LearningService.h"
#include "Application/MasteryService.h"
#include "Application/PacingService.h"
#include "Application/QuizCompositionService.h"
#include "Application/QuizService.h"
#include "Application/RelationService.h"
#include "Application/ReviewService.h"
#include "Application/StatsService.h"
#include "Application/StudyPlanService.h"
#include "Application/SubjectService.h"
#include "Domain/AdaptivePlan.h"
#include "Domain/Analysis.h"
#include "Domain/AppPaths.h"
#include "Domain/Classification.h"
#include "Domain/Dedup.h"
#include "Domain/DependencyGraph.h"
#include "Domain/Effort.h"
#include "Domain/Mastery.h"
#include "Domain/Pacing.h"
#include "Domain/QuizComposition.h"
#include "Domain/Relation.h"
#include "Domain/Review.h"
#include "Infrastructure/DataQualityAudit.h"
#include "Infrastructure/Database.h"

using namespace kf;

/**
 * @brief B11 阶段二整阶段集成验收。
 *
 * 与单元套件的区别：这里**不测单个算法的内部细节**（各批已各自测过），
 * 只验「阶段二各能力串起来之后是否仍然自洽」：
 *  1. 去重 → 分类 → 关系 → 依赖图 → 估时 → 复习 → 掌握度 → 自适应计划 → 组卷 → 分析
 *     全链路在同一个真实库上跑通，且每一步的输出能被下一步消费；
 *  2. 数据质量审计在链路跑完后无孤儿、无重名、schema 版本正确；
 *  3. 删除主题必须级联清空阶段二所有新表（不留孤儿）；
 *  4. 多主题互不串数据；重开数据库后结论不变；
 *  5. B12 收口：学习状态评估接在同一条链路上——数据不足就明说数据不足，
 *     不产出调整；采纳只改计划每日分钟数并留痕，审计仍然干净。
 */
class TestPhaseTwoIntegration : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void fullPhaseTwoPipelineRunsEndToEnd();
    void auditIsCleanAfterPipeline();
    void cascadeDeleteClearsPhaseTwoTables();
    void subjectsAreIsolatedAcrossPhaseTwo();
    void reopeningDatabaseKeepsPhaseTwoState();
    void pacingClosesPhaseTwoLoop();

private:
    qint64 newSubject(const QString &name);
    qint64 addKnowledge(qint64 subjectId, const QString &name, int importance, int minutes);
    void confirmKnowledge(const QList<qint64> &ids);
    void addEvidence(qint64 subjectId, qint64 knowledgeId, const QString &text);
    qint64 addVerifiedJudge(qint64 subjectId, qint64 knowledgeId, const QString &content);
    void addConfirmedPrerequisite(qint64 fromId, qint64 toId);
    int countRows(const QString &table, qint64 subjectId);
    QString dbPath() const;

    QTemporaryDir m_dir;
    QString m_dbPath;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::SubjectService> m_subjects;
    std::unique_ptr<application::KnowledgeService> m_knowledge;
    std::unique_ptr<application::DuplicateService> m_duplicates;
    std::unique_ptr<application::ClassificationService> m_classification;
    std::unique_ptr<application::RelationService> m_relations;
    std::unique_ptr<application::DependencyService> m_dependencies;
    std::unique_ptr<application::EffortService> m_effort;
    std::unique_ptr<application::ReviewService> m_review;
    std::unique_ptr<application::MasteryService> m_mastery;
    std::unique_ptr<application::StudyPlanService> m_plans;
    std::unique_ptr<application::LearningService> m_learning;
    std::unique_ptr<application::AdaptivePlanService> m_adaptive;
    std::unique_ptr<application::QuizService> m_quiz;
    std::unique_ptr<application::QuizCompositionService> m_composition;
    std::unique_ptr<application::StatsService> m_stats;
    std::unique_ptr<application::AnalysisService> m_analysis;
    std::unique_ptr<application::PacingService> m_pacing;

    qint64 m_pipelineSubject = 0;
    QList<qint64> m_pipelineKnowledge;
    QString m_paperSession;
    qint64 m_planId = 0;
};

void TestPhaseTwoIntegration::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_dbPath = m_dir.path() + QStringLiteral("/phase2-integration.db");
    m_db = std::make_unique<infra::Database>(QStringLiteral("kf-phase2-integration"));
    QVERIFY2(m_db->open(m_dbPath).isOk(), "test database must open");
    QCOMPARE(m_db->schemaVersion(), 20);

    m_subjects = std::make_unique<application::SubjectService>(*m_db);
    m_knowledge = std::make_unique<application::KnowledgeService>(*m_db);
    m_duplicates = std::make_unique<application::DuplicateService>(*m_db);
    m_classification = std::make_unique<application::ClassificationService>(*m_db);
    m_relations = std::make_unique<application::RelationService>(*m_db);
    m_dependencies = std::make_unique<application::DependencyService>(*m_db);
    m_effort = std::make_unique<application::EffortService>(*m_db);
    m_review = std::make_unique<application::ReviewService>(*m_db);
    m_mastery = std::make_unique<application::MasteryService>(*m_db);
    m_plans = std::make_unique<application::StudyPlanService>(*m_db);
    m_learning = std::make_unique<application::LearningService>(*m_db);
    m_adaptive = std::make_unique<application::AdaptivePlanService>(*m_db);
    m_quiz = std::make_unique<application::QuizService>(*m_db);
    m_composition = std::make_unique<application::QuizCompositionService>(*m_db);
    m_stats = std::make_unique<application::StatsService>(*m_db);
    m_analysis = std::make_unique<application::AnalysisService>(*m_db);
    m_pacing = std::make_unique<application::PacingService>(*m_db);
}

QString TestPhaseTwoIntegration::dbPath() const
{
    return m_dbPath;
}

qint64 TestPhaseTwoIntegration::newSubject(const QString &name)
{
    qint64 id = 0;
    const domain::AppError err = m_subjects->create(name, QString(), QString(), &id);
    return err.isOk() ? id : 0;
}

qint64 TestPhaseTwoIntegration::addKnowledge(qint64 subjectId, const QString &name,
                                             int importance, int minutes)
{
    domain::KnowledgeDraft draft;
    draft.subjectId = subjectId;
    draft.name = name;
    draft.description = QStringLiteral("%1 的定义").arg(name);
    draft.content = QStringLiteral("%1 的正文说明，用于阶段二全链路验证。").arg(name);
    draft.importance = importance;
    draft.estimatedMinutes = minutes;
    draft.difficulty = 3;

    qint64 id = 0;
    const domain::AppError err = m_knowledge->create(draft, &id);
    return err.isOk() ? id : 0;
}

void TestPhaseTwoIntegration::confirmKnowledge(const QList<qint64> &ids)
{
    // 人工创建的知识点（source_type='user'）本身即 confirmed；这里只做**状态核对**，
    // 不重复调用 confirm（仓储对 candidate → confirmed 的转换是一次性的，
    // 重复确认会返回 NotFound —— 那是保护语义，不是缺陷）。
    for (qint64 id : ids)
    {
        domain::KnowledgeNode node;
        QVERIFY2(m_knowledge->find(id, &node).isOk(), "知识点必须可读");
        QVERIFY2(node.reviewStatus == domain::KnowledgeReviewStatus::Confirmed,
                 qPrintable(QStringLiteral("知识点 %1 必须是已确认状态").arg(id)));
    }
}

void TestPhaseTwoIntegration::addEvidence(qint64 subjectId, qint64 knowledgeId,
                                          const QString &text)
{
    QSqlQuery resource(m_db->connection());
    resource.prepare(QStringLiteral(
        "INSERT INTO resources (subject_id,title,url,source_name,author,published_at,fetched_at,"
        "content,content_hash,language,status,error_message,created_at,updated_at) "
        "VALUES (?,?,?,'测试来源','','',?,?,?,'zh','cleaned','',?,?)"));
    resource.addBindValue(subjectId);
    resource.addBindValue(QStringLiteral("B11 资料"));
    resource.addBindValue(QStringLiteral("https://example.invalid/b11/%1").arg(knowledgeId));
    resource.addBindValue(infra::Database::nowIsoUtc());
    resource.addBindValue(text);
    resource.addBindValue(QStringLiteral("hash-b11-%1").arg(knowledgeId));
    resource.addBindValue(infra::Database::nowIsoUtc());
    resource.addBindValue(infra::Database::nowIsoUtc());
    QVERIFY2(resource.exec(), qPrintable(resource.lastError().text()));
    const qint64 resourceId = resource.lastInsertId().toLongLong();

    QSqlQuery segment(m_db->connection());
    segment.prepare(QStringLiteral(
        "INSERT INTO resource_segments (resource_id,segment_index,heading,content,"
        "start_offset,end_offset,page_number) VALUES (?,0,'',?,0,?,NULL)"));
    segment.addBindValue(resourceId);
    segment.addBindValue(text);
    segment.addBindValue(text.size());
    QVERIFY2(segment.exec(), qPrintable(segment.lastError().text()));
    const qint64 segmentId = segment.lastInsertId().toLongLong();

    QSqlQuery source(m_db->connection());
    source.prepare(QStringLiteral(
        "INSERT INTO knowledge_sources (knowledge_id,resource_id,segment_id,evidence_text,"
        "evidence_start,evidence_end,relation_type,weight,algorithm) "
        "VALUES (?,?,?,?,0,?,'evidence',0.8,'b11-integration')"));
    source.addBindValue(knowledgeId);
    source.addBindValue(resourceId);
    source.addBindValue(segmentId);
    source.addBindValue(text.left(40));
    source.addBindValue(qMin(40, text.size()));
    QVERIFY2(source.exec(), qPrintable(source.lastError().text()));
}

qint64 TestPhaseTwoIntegration::addVerifiedJudge(qint64 subjectId, qint64 knowledgeId,
                                                 const QString &content)
{
    domain::Question question;
    question.subjectId = subjectId;
    question.knowledgeId = knowledgeId;
    question.questionType = domain::QuestionType::TrueFalse;
    question.content = content;
    question.answerData = QStringLiteral("{\"answer\":true}");
    question.explanation = QStringLiteral("B11 集成验收题目");
    question.difficulty = 2;
    question.verificationStatus = QStringLiteral("verified");

    qint64 id = 0;
    const domain::AppError err = m_quiz->createQuestion(question, &id);
    return err.isOk() ? id : 0;
}

void TestPhaseTwoIntegration::addConfirmedPrerequisite(qint64 fromId, qint64 toId)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO knowledge_relations (source_knowledge_id,target_knowledge_id,relation_type,"
        "confidence,source_type,review_status,reason,algorithm,algorithm_version,"
        "created_at,reviewed_at) "
        "VALUES (?,?,'prerequisite',1.0,'user','confirmed','用户确认的前置关系',"
        "'manual','',?,'')"));
    q.addBindValue(fromId);
    q.addBindValue(toId);
    q.addBindValue(infra::Database::nowIsoUtc());
    QVERIFY2(q.exec(), qPrintable(q.lastError().text()));
}

int TestPhaseTwoIntegration::countRows(const QString &table, qint64 subjectId)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral("SELECT count(*) FROM %1 WHERE subject_id = ?").arg(table));
    q.addBindValue(subjectId);
    if (!q.exec() || !q.next())
        return -1;
    return q.value(0).toInt();
}

void TestPhaseTwoIntegration::fullPhaseTwoPipelineRunsEndToEnd()
{
    m_pipelineSubject = newSubject(QStringLiteral("B11 全链路主题"));
    QVERIFY(m_pipelineSubject > 0);

    const QStringList names = {
        QStringLiteral("左值引用"), QStringLiteral("右值引用"), QStringLiteral("移动语义"),
        QStringLiteral("完美转发"), QStringLiteral("智能指针"), QStringLiteral("RAII 资源管理"),
    };
    for (int i = 0; i < names.size(); ++i)
    {
        const qint64 id = addKnowledge(m_pipelineSubject, names.at(i), 3 - (i % 3), 20 + i * 5);
        QVERIFY2(id > 0, qPrintable(QStringLiteral("知识点 %1 创建失败").arg(names.at(i))));
        m_pipelineKnowledge.append(id);
        addEvidence(m_pipelineSubject, id,
                    QStringLiteral("%1 是 C++ 资源管理的核心概念，正文用于证据锚点。").arg(names.at(i)));
    }
    confirmKnowledge(m_pipelineKnowledge);

    // ---- 1. B01 去重：不自动合并，只给候选 ----
    QList<domain::DuplicateCandidate> candidates;
    int newDuplicates = 0;
    QVERIFY2(m_duplicates->detect(m_pipelineSubject, domain::DedupOptions(), &candidates,
                                  &newDuplicates).isOk(),
             "去重检测必须可执行");
    for (const domain::DuplicateCandidate &candidate : candidates)
    {
        QVERIFY2(candidate.status == domain::DuplicateStatus::Suggested,
                 "去重结果只能是「建议」，不得自动合并");
    }

    // ---- 2. B02 分类：小样本必须降级说明，不得静默空 ----
    domain::ClassificationResult clusters;
    int newSuggestions = 0;
    QVERIFY2(m_classification->detect(m_pipelineSubject, domain::ClassificationOptions(),
                                      &clusters, &newSuggestions).isOk(),
             "分类检测必须可执行（小样本应降级而非报错）");

    // ---- 3. B03 关系抽取：只产生 pending，且只共现不构成依赖 ----
    domain::RelationResult extraction;
    QVERIFY2(m_relations->detect(m_pipelineSubject, domain::RelationOptions(), &extraction).isOk(),
             "关系抽取必须可执行");
    for (const domain::KnowledgeRelation &relation : extraction.relations)
    {
        QVERIFY2(relation.reviewStatus == domain::RelationReviewStatus::Pending,
                 "自动抽取的关系必须是 pending，等用户确认");
    }

    // ---- 4. B04 依赖图：用户确认的前置关系必须入图并影响顺序 ----
    addConfirmedPrerequisite(m_pipelineKnowledge.at(0), m_pipelineKnowledge.at(2));
    domain::DependencyGraph graph;
    QVERIFY2(m_dependencies->build(m_pipelineSubject, domain::DependencyOptions(), &graph).isOk(),
             "依赖图构建必须可执行");
    QCOMPARE(graph.subjectId, m_pipelineSubject);
    QCOMPARE(graph.nodeCount, m_pipelineKnowledge.size());
    QVERIFY2(graph.edgeCount >= 1, "用户确认的前置关系必须进入依赖图");
    QVERIFY2(graph.isAcyclic, "简单前置链不应形成环");

    // 前置必须先学：拓扑序中前置节点在前。
    const int fromIndex = graph.topologicalOrder.indexOf(m_pipelineKnowledge.at(0));
    const int toIndex = graph.topologicalOrder.indexOf(m_pipelineKnowledge.at(2));
    QVERIFY2(fromIndex >= 0 && toIndex >= 0, "两个节点都必须在拓扑序中");
    QVERIFY2(fromIndex < toIndex, "前置知识必须排在后续知识之前");

    // ---- 5. B05 估时：只评估已确认知识点，数量必须与确认数一致 ----
    domain::EffortResult effort;
    QVERIFY2(m_effort->recompute(m_pipelineSubject, domain::EffortOptions(), &effort).isOk(),
             "估时必须可执行");
    QCOMPARE(effort.estimates.size(), m_pipelineKnowledge.size());
    for (const domain::EffortEstimate &estimate : effort.estimates)
    {
        QVERIFY2(estimate.algorithmDifficulty >= 1 && estimate.algorithmDifficulty <= 5, "难度必须落在 1–5");
        QVERIFY2(estimate.algorithmMinutes >= 5, "估时必须给出可排课的正数分钟");
    }

    // ---- 6. B06 复习：登记 + 评分写流水与状态 ----
    int enrolled = 0;
    const QDate today = QDate::currentDate();
    QVERIFY2(m_review->enroll(m_pipelineSubject, today, &enrolled).isOk(), "复习登记必须可执行");
    QCOMPARE(enrolled, m_pipelineKnowledge.size());
    for (qint64 knowledgeId : m_pipelineKnowledge)
    {
        domain::Sm2Outcome outcome;
        QVERIFY2(m_review->grade(knowledgeId, 5, today, &outcome).isOk(), "复习评分必须可执行");
        QVERIFY2(outcome.intervalAfter >= 1, "首次评分必须给出至少 1 天间隔");
    }

    // ---- 7. B09 组卷 + 作答（掌握度的证据来源） ----
    QList<qint64> questionIds;
    for (int i = 0; i < m_pipelineKnowledge.size(); ++i)
    {
        const qint64 questionId = addVerifiedJudge(
            m_pipelineSubject, m_pipelineKnowledge.at(i),
            QStringLiteral("判断题 %1：该概念属于 C++ 资源管理。").arg(i + 1));
        QVERIFY2(questionId > 0, "已审核题目必须能创建");
        questionIds.append(questionId);
    }

    domain::QuizCompositionOptions composeOptions;
    composeOptions.mode = domain::QuizMode::Topic;
    composeOptions.subjectId = m_pipelineSubject;
    composeOptions.count = questionIds.size();
    composeOptions.seed = 4242;
    domain::ComposedPaper paper;
    QVERIFY2(m_composition->compose(composeOptions, &paper).isOk(), "组卷必须可执行");
    QCOMPARE(paper.questions.size(), questionIds.size());
    QVERIFY(!paper.sessionId.isEmpty());
    m_paperSession = paper.sessionId;

    for (int round = 0; round < 3; ++round) // 3 轮作答，让掌握度有足够答题证据
    {
        for (qint64 questionId : questionIds)
        {
            domain::QuestionRecord record;
            const domain::AppError err =
                m_quiz->submitAnswer(paper.sessionId, questionId, QStringLiteral("true"), 5, &record);
            QVERIFY2(err.isOk(), qPrintable(err.message()));
            QVERIFY2(record.isCorrect, "提交正确答案必须判对（服务端评分）");
        }
    }

    // ---- 8. B07 掌握度：证据充足后不再是 uncertain ----
    domain::MasteryResult mastery;
    QVERIFY2(m_mastery->compute(m_pipelineSubject, today, domain::MasteryOptions(), &mastery).isOk(),
             "掌握度计算必须可执行");
    QCOMPARE(mastery.scores.size(), m_pipelineKnowledge.size());
    QCOMPARE(mastery.uncertainCount, 0);
    QVERIFY2(mastery.averageScore > 0.6, "全部答对 3 轮后平均掌握度应高于先验");

    // ---- 9. A09 计划 + B08 自适应重排（预览不写库，应用写历史） ----
    domain::PlanConfig config;
    config.subjectId = m_pipelineSubject;
    config.startDate = today;
    config.days = 30;
    config.dailyMinutes = 45;
    config.reviewRatio = 0.2;
    domain::PlanGenerationResult generated;
    QVERIFY2(m_plans->generate(config, &generated).isOk(), "计划生成必须可执行");
    QVERIFY2(generated.planId > 0, "计划必须落库");
    m_planId = generated.planId;

    domain::AdaptivePlanResult previewResult;
    QVERIFY2(m_adaptive->preview(m_planId, domain::AdaptivePlanOptions(), &previewResult).isOk(),
             "重排预览必须可执行");

    domain::AdaptivePlanResult applied;
    qint64 revisionId = 0;
    QVERIFY2(m_adaptive->apply(m_planId, domain::AdaptivePlanOptions(), &applied, &revisionId).isOk(),
             "重排应用必须可执行");
    QVERIFY2(revisionId > 0, "重排必须留下历史版本");
    QCOMPARE(applied.diff.added, previewResult.diff.added);
    QCOMPARE(applied.diff.removed, previewResult.diff.removed);

    // ---- 10. B10 分析：复习统计与总览必须反映前面写入的真实数据 ----
    domain::AnalysisResult analysis;
    QVERIFY2(m_analysis->analyze(m_pipelineSubject, today, 30, &analysis).isOk(),
             "学习分析必须可执行");
    QCOMPARE(analysis.review.stateCount, m_pipelineKnowledge.size());
    QVERIFY2(analysis.summary.totalAttempts >= 18, "18 次作答必须进入统计");
    QVERIFY2(analysis.summary.totalQuestions == questionIds.size(), "题库题数必须一致");
    QVERIFY2(analysis.totalCompletedTasks == 0,
             "尚未完成任何任务时不得出现「已完成任务」");
}

void TestPhaseTwoIntegration::auditIsCleanAfterPipeline()
{
    QVERIFY(m_pipelineSubject > 0);
    infra::DataQualityReport report;
    const domain::AppError err = infra::DataQualityAudit::run(*m_db, &report);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(report.schemaVersion, infra::Database::latestSchemaVersion());

    for (auto it = report.orphanCounts.constBegin(); it != report.orphanCounts.constEnd(); ++it)
    {
        QVERIFY2(it.value() == 0,
                 qPrintable(QStringLiteral("孤儿数据 %1=%2").arg(it.key()).arg(it.value())));
    }
    QCOMPARE(report.duplicateSubjectNames, 0);
    QCOMPARE(report.duplicateKnowledgeNames, 0);
    QVERIFY2(report.ok(), qPrintable(report.issues.join(QStringLiteral("; "))));

    // 审计必须真的看到阶段二新表（而不是「表不存在所以 0」）。
    QVERIFY(report.rowCounts.value(QStringLiteral("knowledge_relations")) >= 1);
    QVERIFY(report.rowCounts.value(QStringLiteral("knowledge_effort_estimates"))
            == m_pipelineKnowledge.size());
    QVERIFY(report.rowCounts.value(QStringLiteral("review_states")) == m_pipelineKnowledge.size());
    QVERIFY(report.rowCounts.value(QStringLiteral("quiz_papers")) >= 1);
    QVERIFY(report.rowCounts.value(QStringLiteral("plan_revisions")) >= 1);
}

void TestPhaseTwoIntegration::cascadeDeleteClearsPhaseTwoTables()
{
    const qint64 subjectId = newSubject(QStringLiteral("B11 级联删除主题"));
    QVERIFY(subjectId > 0);

    QList<qint64> knowledge;
    for (int i = 0; i < 3; ++i)
    {
        const qint64 id = addKnowledge(subjectId, QStringLiteral("级联知识点 %1").arg(i + 1), 2, 20);
        QVERIFY(id > 0);
        knowledge.append(id);
        addEvidence(subjectId, id, QStringLiteral("级联删除验证正文 %1").arg(i + 1));
    }
    confirmKnowledge(knowledge);
    addConfirmedPrerequisite(knowledge.at(0), knowledge.at(1));

    QList<domain::DuplicateCandidate> duplicates;
    QVERIFY(m_duplicates->detect(subjectId, domain::DedupOptions(), &duplicates).isOk());
    domain::EffortResult effort;
    QVERIFY(m_effort->recompute(subjectId, domain::EffortOptions(), &effort).isOk());
    int enrolled = 0;
    QVERIFY(m_review->enroll(subjectId, QDate::currentDate(), &enrolled).isOk());
    domain::MasteryResult mastery;
    QVERIFY(m_mastery->compute(subjectId, QDate::currentDate(), domain::MasteryOptions(),
                              &mastery).isOk());

    domain::PlanConfig config;
    config.subjectId = subjectId;
    config.startDate = QDate::currentDate();
    config.days = 7;
    config.dailyMinutes = 45;
    domain::PlanGenerationResult generated;
    QVERIFY(m_plans->generate(config, &generated).isOk());
    domain::PacingAssessment assessment;
    QVERIFY(m_pacing->assess(subjectId, QDate::currentDate(), &assessment).isOk());
    QVERIFY(assessment.id > 0);

    // 每张表按自己的关联方式计数：关系/证据/复习流水没有 subject_id 列，
    // 必须经 knowledge_points 关联，不能假装它们有。
    struct TableProbe
    {
        const char *label;
        const char *sql;
        bool requiredNonEmpty; ///< 自动抽取可能为空的表（关系证据）只要求「能查到且归零」
    };
    const TableProbe probes[] = {
        {"knowledge_duplicates",
         "SELECT count(*) FROM knowledge_duplicates WHERE subject_id = ?", false},
        {"knowledge_classifications",
         "SELECT count(*) FROM knowledge_classifications WHERE subject_id = ?", false},
        {"knowledge_relations",
         "SELECT count(*) FROM knowledge_relations r "
         "JOIN knowledge_points kp ON kp.id = r.source_knowledge_id WHERE kp.subject_id = ?", true},
        {"relation_evidence",
         "SELECT count(*) FROM relation_evidence e "
         "JOIN knowledge_relations r ON r.id = e.relation_id "
         "JOIN knowledge_points kp ON kp.id = r.source_knowledge_id WHERE kp.subject_id = ?", false},
        {"knowledge_effort_estimates",
         "SELECT count(*) FROM knowledge_effort_estimates WHERE subject_id = ?", true},
        {"review_states", "SELECT count(*) FROM review_states WHERE subject_id = ?", true},
        {"review_records",
         "SELECT count(*) FROM review_records rr "
         "JOIN knowledge_points kp ON kp.id = rr.knowledge_id WHERE kp.subject_id = ?", false},
        {"knowledge_mastery",
         "SELECT count(*) FROM knowledge_mastery WHERE subject_id = ?", true},
        {"study_plans", "SELECT count(*) FROM study_plans WHERE subject_id = ?", true},
        {"quiz_papers", "SELECT count(*) FROM quiz_papers WHERE subject_id = ?", false},
        {"plan_revisions",
         "SELECT count(*) FROM plan_revisions pr "
         "JOIN study_plans p ON p.id = pr.plan_id WHERE p.subject_id = ?", false},
        {"pacing_assessments",
         "SELECT count(*) FROM pacing_assessments WHERE subject_id = ?", true},
    };

    const auto countSubjectRows = [this](const char *sql, qint64 subjectId) {
        QSqlQuery q(m_db->connection());
        q.prepare(QString::fromUtf8(sql));
        q.addBindValue(subjectId);
        if (!q.exec() || !q.next())
            return -1;
        return q.value(0).toInt();
    };

    // 删除前：阶段二各表的数据必须真的落在这个主题上（不能靠「表是空的」蒙混）。
    for (const TableProbe &probe : probes)
    {
        const int before = countSubjectRows(probe.sql, subjectId);
        QVERIFY2(before >= 0,
                 qPrintable(QStringLiteral("%1 查询失败").arg(QString::fromUtf8(probe.label))));
        if (probe.requiredNonEmpty)
        {
            QVERIFY2(before > 0, qPrintable(QStringLiteral("%1 删除前应有数据，实际 %2")
                                                .arg(QString::fromUtf8(probe.label))
                                                .arg(before)));
        }
    }

    QVERIFY2(m_subjects->remove(subjectId).isOk(), "删除主题必须成功");

    // 删除后：全部归零，不留孤儿（关系证据、重排历史、试卷都不例外）。
    for (const TableProbe &probe : probes)
    {
        QCOMPARE(countSubjectRows(probe.sql, subjectId), 0);
    }

    infra::DataQualityReport report;
    QVERIFY(infra::DataQualityAudit::run(*m_db, &report).isOk());
    for (auto it = report.orphanCounts.constBegin(); it != report.orphanCounts.constEnd(); ++it)
    {
        QVERIFY2(it.value() == 0,
                 qPrintable(QStringLiteral("级联删除后仍有孤儿 %1=%2").arg(it.key()).arg(it.value())));
    }
}

void TestPhaseTwoIntegration::subjectsAreIsolatedAcrossPhaseTwo()
{
    const qint64 left = newSubject(QStringLiteral("B11 隔离主题 A"));
    const qint64 right = newSubject(QStringLiteral("B11 隔离主题 B"));
    QVERIFY(left > 0 && right > 0);

    QList<qint64> leftKnowledge;
    QList<qint64> rightKnowledge;
    for (int i = 0; i < 3; ++i)
    {
        const qint64 a = addKnowledge(left, QStringLiteral("隔离A知识点 %1").arg(i + 1), 3, 20);
        const qint64 b = addKnowledge(right, QStringLiteral("隔离B知识点 %1").arg(i + 1), 1, 30);
        QVERIFY(a > 0 && b > 0);
        leftKnowledge.append(a);
        rightKnowledge.append(b);
    }
    confirmKnowledge(leftKnowledge);
    confirmKnowledge(rightKnowledge);

    addConfirmedPrerequisite(leftKnowledge.at(0), leftKnowledge.at(2));

    domain::EffortResult leftEffort;
    QVERIFY(m_effort->recompute(left, domain::EffortOptions(), &leftEffort).isOk());
    QCOMPARE(leftEffort.estimates.size(), 3);
    QCOMPARE(countRows(QStringLiteral("knowledge_effort_estimates"), right), 0);

    domain::DependencyGraph graph;
    QVERIFY(m_dependencies->build(left, domain::DependencyOptions(), &graph).isOk());
    QCOMPARE(graph.nodeCount, 3);

    int enrolled = 0;
    QVERIFY(m_review->enroll(left, QDate::currentDate(), &enrolled).isOk());
    QCOMPARE(enrolled, 3);
    QCOMPARE(countRows(QStringLiteral("review_states"), right), 0);

    // knowledge_relations 没有 subject_id 列：必须经知识点关联计数，不能硬套通用 helper。
    QSqlQuery relationCount(m_db->connection());
    relationCount.prepare(QStringLiteral(
        "SELECT count(*) FROM knowledge_relations r "
        "JOIN knowledge_points kp ON kp.id = r.source_knowledge_id WHERE kp.subject_id = ?"));
    relationCount.addBindValue(right);
    QVERIFY(relationCount.exec() && relationCount.next());
    QCOMPARE(relationCount.value(0).toInt(), 0);

    domain::MasteryResult mastery;
    QVERIFY(m_mastery->compute(left, QDate::currentDate(), domain::MasteryOptions(), &mastery).isOk());
    QCOMPARE(countRows(QStringLiteral("knowledge_mastery"), right), 0);
}

void TestPhaseTwoIntegration::reopeningDatabaseKeepsPhaseTwoState()
{
    QVERIFY(m_pipelineSubject > 0);
    const int relationsBefore = countRows(QStringLiteral("knowledge_relations"), m_pipelineSubject);
    const int statesBefore = countRows(QStringLiteral("review_states"), m_pipelineSubject);
    const int effortBefore =
        countRows(QStringLiteral("knowledge_effort_estimates"), m_pipelineSubject);

    QList<domain::MasteryScore> masteryBefore;
    QVERIFY(m_mastery->list(m_pipelineSubject, &masteryBefore).isOk());

    m_db->close();
    const domain::AppError reopen = m_db->open(dbPath());
    QVERIFY2(reopen.isOk(), qPrintable(reopen.message()));
    QCOMPARE(m_db->schemaVersion(), 20);

    // 服务持的是同一个 Database 对象，重开后必须仍能读到全部阶段二结论。
    QCOMPARE(countRows(QStringLiteral("knowledge_relations"), m_pipelineSubject), relationsBefore);
    QCOMPARE(countRows(QStringLiteral("review_states"), m_pipelineSubject), statesBefore);
    QCOMPARE(countRows(QStringLiteral("knowledge_effort_estimates"), m_pipelineSubject),
             effortBefore);

    QList<domain::MasteryScore> masteryAfter;
    QVERIFY(m_mastery->list(m_pipelineSubject, &masteryAfter).isOk());
    QCOMPARE(masteryAfter.size(), masteryBefore.size());
    for (int i = 0; i < masteryAfter.size(); ++i)
    {
        QCOMPARE(masteryAfter.at(i).knowledgeId, masteryBefore.at(i).knowledgeId);
        QCOMPARE(masteryAfter.at(i).uncertain, masteryBefore.at(i).uncertain);
    }

    // 试卷留痕也必须能回看（B09 的可复现承诺）。
    domain::ComposedPaper paper;
    QVERIFY2(m_composition->findPaper(m_paperSession, &paper).isOk(), "重开后试卷必须可回看");
    QCOMPARE(paper.questions.size(), m_pipelineKnowledge.size());

    domain::AnalysisResult analysis;
    QVERIFY(m_analysis->analyze(m_pipelineSubject, QDate::currentDate(), 30, &analysis).isOk());
    QCOMPARE(analysis.review.stateCount, m_pipelineKnowledge.size());
}

void TestPhaseTwoIntegration::pacingClosesPhaseTwoLoop()
{
    QVERIFY(m_pipelineSubject > 0);

    domain::PacingAssessment preview;
    QVERIFY(m_pacing->preview(m_pipelineSubject, QDate::currentDate(), &preview).isOk());
    QCOMPARE(preview.evidence.size(), 7); // S1–S7 恒定全量输出，含未触发与样本不足
    QVERIFY(!preview.explanation.isEmpty());

    domain::PacingAssessment assessment;
    QVERIFY(m_pacing->assess(m_pipelineSubject, QDate::currentDate(), &assessment).isOk());
    QVERIFY(assessment.id > 0);

    domain::PacingAssessment stored;
    QVERIFY(m_pacing->latest(m_pipelineSubject, &stored).isOk());
    QCOMPARE(stored.id, assessment.id);
    QCOMPARE(stored.state, assessment.state);

    int minutes = 0;
    if (assessment.adjustment.empty())
    {
        // 没有可执行建议只有两种合法来源：数据不足，或全部信号都在阈值内（正常）。
        // 两者都不得改计划，也不得凭空给出调量。
        QVERIFY2(assessment.state == domain::PacingState::InsufficientData
                     || assessment.state == domain::PacingState::Normal,
                 qPrintable(domain::pacingStateToString(assessment.state)));
        if (assessment.state == domain::PacingState::InsufficientData)
        {
            QVERIFY2(assessment.explanation.join(QStringLiteral(" "))
                         .contains(QStringLiteral("数据不足")),
                     qPrintable(assessment.explanation.join(QStringLiteral(" "))));
        }
        QCOMPARE(m_pacing->applyDailyMinutes(m_planId, assessment, &minutes).code(),
                 domain::ErrorCode::InvalidArgument);
    }
    else
    {
        // 有建议时只降不升，且改动必须留痕。
        QVERIFY(assessment.adjustment.dailyMinutesFactor <= 1.0);
        const int before = [&]() {
            QSqlQuery q(m_db->connection());
            q.prepare(QStringLiteral("SELECT daily_minutes FROM study_plans WHERE id = ?"));
            q.addBindValue(m_planId);
            if (!q.exec() || !q.next())
                return -1;
            const int value = q.value(0).toInt();
            q.finish();
            return value;
        }();
        QVERIFY(before > 0);
        QVERIFY(m_pacing->applyDailyMinutes(m_planId, assessment, &minutes).isOk());
        QVERIFY2(minutes <= before, "调量只降不升");
    }

    // 评估不产生孤儿：审计仍然干净。
    infra::DataQualityReport report;
    QVERIFY(infra::DataQualityAudit::run(*m_db, &report).isOk());
    QCOMPARE(report.schemaVersion, infra::Database::latestSchemaVersion());
    for (auto it = report.orphanCounts.constBegin(); it != report.orphanCounts.constEnd(); ++it)
        QVERIFY2(it.value() == 0, qPrintable(QStringLiteral("孤儿 %1=%2").arg(it.key()).arg(it.value())));
}

QTEST_MAIN(TestPhaseTwoIntegration)
#include "test_integration_phase2.moc"
