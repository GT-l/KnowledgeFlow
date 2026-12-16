#include <QtTest/QtTest>

#include <QLabel>
#include <QPushButton>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <memory>

#include "Application/LearningService.h"
#include "Application/PacingService.h"
#include "Application/StudyPlanService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Domain/Pacing.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/PacingEvaluator.h"
#include "Infrastructure/PlanRepository.h"
#include "Presentation/pages/TodayPage.h"

using namespace kf;

/**
 * @brief B12 学习状态识别与动态调量测试。
 *
 * 验收依据 `docs/ALGO_ADAPTIVE_PACING_V1.md` §2.9（T1–T8）：
 *  1. 空/稀薄数据 → insufficient_data，绝不产出调整，也不显示虚构比例；
 *  2. 吃力（S1+S2）→ struggle，factor=0.7、新知识上限 1、复习占比 +0.1；
 *  3. 倦怠（S4+S5）→ burnout_risk，factor=0.6，且超载作为次要状态一并报告；
 *  4. 超载（S7 且 S1 不成立）→ overloaded，按实际可用时间重算；
 *  5. 反复答错 → 无论状态如何都给出拆分建议（≤10 分钟/段），且只给建议；
 *  6. 单一信号不足以下结论时，明确说「证据不足」；
 *  7. 异常记录（负耗时）剔除并计数，结果与没有它时一致；
 *  8. 评估落库可复查、可历史、跨主题隔离、级联删除清理干净。
 */
class TestPacing : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    // ---- 纯函数判定（T1–T7） ----
    void t1EmptyDataIsInsufficient();
    void t2StruggleLowersLoad();
    void t3BurnoutRiskAlsoReportsOverload();
    void t4OverloadRecalculatesByAvailableTime();
    void t5ThinSamplesAreInsufficient();
    void t6RepeatedFailuresProduceSplitSuggestions();
    void t7SingleSignalIsNotEnough();
    void signalsAlwaysExplainThemselves();
    void factorIsClampedAndNeverRaises();

    // ---- 真实数据库链路 ----
    void assessPersistsAndCanBeReviewed();
    void previewDoesNotWrite();
    void latestWithoutAssessmentIsNotFound();
    void unknownSubjectIsRejected();
    void optionsComeFromUserSettings();
    void crossSubjectIsolation();
    void anomalousRecordIsDroppedAndCounted();
    void cascadeDeleteClearsAssessments();
    void applyChangesPlanMinutesAndKeepsHistory();
    void suggestDoesNotWrite();
    void todayPageShowsStateAndAppliesSuggestion();

private:
    infra::PacingInputs baseInputs(const QDate &today) const;
    void addTask(infra::PacingInputs &inputs, const QDate &date, int plannedMinutes,
                 bool completed, int actualSeconds) const;
    void addAnswer(infra::PacingInputs &inputs, const QDate &date, bool correct,
                   qint64 knowledgeId = 1) const;

    qint64 newSubject(const QString &name);
    qint64 addKnowledge(qint64 subjectId, const QString &name);
    qint64 addPlan(qint64 subjectId, int dailyMinutes);
    qint64 addTaskRow(qint64 planId, qint64 knowledgeId, const QDate &date,
                      int estimatedMinutes, const QString &status);
    void addStudy(qint64 knowledgeId, qint64 taskId, const QDate &date, int seconds);
    qint64 addQuestion(qint64 subjectId, qint64 knowledgeId);
    void addAttempt(qint64 questionId, bool correct, const QDateTime &when);
    /// 造一个「6 天 × 每天 1 个任务、实际耗时是计划 1.5 倍 + 近 7 天正确率 0.45」的场景。
    /// @return 计划 id（apply / UI 用例需要）。
    qint64 seedStruggleSubject(qint64 subjectId, const QDate &today);
    int planDailyMinutes(qint64 planId);

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::PacingService> m_service;
    QDate m_today;
};

void TestPacing::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>(QStringLiteral("kf-pacing-test"));
    QVERIFY2(m_db->open(m_dir.path() + QStringLiteral("/pacing-test.db")).isOk(),
             "test database must open");
    QCOMPARE(m_db->schemaVersion(), 20);
    m_service = std::make_unique<application::PacingService>(*m_db);
    m_today = QDate(2026, 12, 15);
}

// ---------------------------------------------------------------- 构造输入

infra::PacingInputs TestPacing::baseInputs(const QDate &today) const
{
    infra::PacingInputs inputs;
    inputs.subjectId = 1;
    inputs.windowEnd = today;
    inputs.windowStart = today.addDays(-13);
    inputs.dailyMinutes = 45;
    inputs.hasActivePlan = true;
    return inputs;
}

void TestPacing::addTask(infra::PacingInputs &inputs, const QDate &date, int plannedMinutes,
                         bool completed, int actualSeconds) const
{
    infra::PacingTaskSample sample;
    sample.date = date;
    sample.plannedMinutes = plannedMinutes;
    sample.completed = completed;
    sample.actualSeconds = actualSeconds;
    inputs.tasks.append(sample);
}

void TestPacing::addAnswer(infra::PacingInputs &inputs, const QDate &date, bool correct,
                           qint64 knowledgeId) const
{
    infra::PacingAnswerSample sample;
    sample.date = date;
    sample.correct = correct;
    sample.knowledgeId = knowledgeId;
    inputs.answers.append(sample);
}

// ---------------------------------------------------------------- T1–T7

void TestPacing::t1EmptyDataIsInsufficient()
{
    const domain::PacingOptions options;
    const domain::PacingAssessment result =
        infra::PacingEvaluator::evaluate(baseInputs(m_today), options);

    QCOMPARE(result.state, domain::PacingState::InsufficientData);
    QCOMPARE(result.confidence, 0.0);
    QVERIFY2(result.adjustment.empty(), "数据不足时不得产出任何调整");
    QCOMPARE(result.secondaryStates.size(), 0);
    QCOMPARE(result.evidence.size(), 7);
    for (const domain::PacingSignal &signal : result.evidence)
        QVERIFY2(signal.insufficient, qPrintable(signal.id + QStringLiteral(" 应为样本不足")));
    QVERIFY(result.explanation.join(QStringLiteral(" ")).contains(QStringLiteral("数据不足")));
}

void TestPacing::t2StruggleLowersLoad()
{
    infra::PacingInputs inputs = baseInputs(m_today);
    // 6 个已完成任务，实际耗时恒为计划的 1.5 倍。
    for (int i = 0; i < 6; ++i)
        addTask(inputs, m_today.addDays(-i), 10, true, 900);
    // 近 7 天 20 次作答只对 9 次（0.45）；全量基线 15/20 = 0.75。
    for (int i = 0; i < 20; ++i)
        addAnswer(inputs, m_today.addDays(-1), i < 9);
    inputs.baselineAttempts = 20;
    inputs.baselineCorrect = 15;

    const domain::PacingOptions options;
    const domain::PacingAssessment result = infra::PacingEvaluator::evaluate(inputs, options);

    QCOMPARE(result.state, domain::PacingState::Struggle);
    QVERIFY(qAbs(result.adjustment.dailyMinutesFactor - 0.7) < 1e-9);
    QCOMPARE(result.adjustment.maxNewPointsPerDay, 1);
    QVERIFY(qAbs(result.adjustment.reviewRatioDelta - 0.1) < 1e-9);
    QVERIFY2(!result.adjustment.empty(), "吃力必须给出可执行建议");
    // 结论必须能指回原始数字。
    const QString text = result.explanation.join(QStringLiteral(" "));
    QVERIFY2(text.contains(QStringLiteral("1.50")), qPrintable(text));
    QVERIFY2(text.contains(QStringLiteral("0.45")), qPrintable(text));
}

void TestPacing::t3BurnoutRiskAlsoReportsOverload()
{
    infra::PacingInputs inputs = baseInputs(m_today);
    // 6 天 × 每天 5 个任务，只完成 2 个；完成的任务耗时=计划（不算吃力）。
    for (int day = 0; day < 6; ++day)
    {
        for (int slot = 0; slot < 5; ++slot)
            addTask(inputs, m_today.addDays(-day), 60, slot < 2, slot < 2 ? 3600 : 0);
    }
    // 6 次会话，每次 15 分钟 < 0.5 × 45。
    for (int day = 0; day < 6; ++day)
        inputs.sessions.append({m_today.addDays(-day), 900});

    const domain::PacingOptions options;
    const domain::PacingAssessment result = infra::PacingEvaluator::evaluate(inputs, options);

    QCOMPARE(result.state, domain::PacingState::BurnoutRisk);
    QVERIFY(qAbs(result.adjustment.dailyMinutesFactor - 0.6) < 1e-9);
    QCOMPARE(result.adjustment.maxNewPointsPerDay, 1);
    // 计划排量同时超过实际可用时间 → 超载作为次要状态一并报告，不只报一个词。
    QVERIFY(result.secondaryStates.contains(domain::PacingState::Overloaded));
    QVERIFY(result.explanation.join(QStringLiteral(" ")).contains(QStringLiteral("倦怠")));
}

void TestPacing::t4OverloadRecalculatesByAvailableTime()
{
    infra::PacingInputs inputs = baseInputs(m_today);
    // 6 天 × 每天 4 个 30 分钟任务，只完成 3 个（完成率 0.75 正常）；耗时=计划。
    for (int day = 0; day < 6; ++day)
    {
        for (int slot = 0; slot < 4; ++slot)
            addTask(inputs, m_today.addDays(-day), 30, slot < 3, slot < 3 ? 1800 : 0);
    }

    const domain::PacingOptions options;
    const domain::PacingAssessment result = infra::PacingEvaluator::evaluate(inputs, options);

    QCOMPARE(result.state, domain::PacingState::Overloaded);
    // 计划 120 分钟 / 实际可用 90 分钟 → 0.75 倍（只降不升、按可用时间重算）。
    QVERIFY2(qAbs(result.adjustment.dailyMinutesFactor - 0.75) < 1e-9,
             qPrintable(QString::number(result.adjustment.dailyMinutesFactor)));
    QCOMPARE(result.adjustment.maxNewPointsPerDay, 0);
    QVERIFY(result.explanation.join(QStringLiteral(" ")).contains(QStringLiteral("排量")));
}

void TestPacing::t5ThinSamplesAreInsufficient()
{
    infra::PacingInputs inputs = baseInputs(m_today);
    // 只有 2 天记录：任何一个信号都够不到最小样本。
    for (int day = 0; day < 2; ++day)
        addTask(inputs, m_today.addDays(-day), 30, true, 3600);

    const domain::PacingOptions options;
    const domain::PacingAssessment result = infra::PacingEvaluator::evaluate(inputs, options);

    QCOMPARE(result.state, domain::PacingState::InsufficientData);
    QVERIFY(result.adjustment.empty());
    for (const domain::PacingSignal &signal : result.evidence)
    {
        QVERIFY2(!signal.triggered,
                 qPrintable(signal.id + QStringLiteral(" 在稀薄样本下不得触发")));
        QVERIFY(signal.insufficient);
    }
}

void TestPacing::t6RepeatedFailuresProduceSplitSuggestions()
{
    infra::PacingInputs inputs = baseInputs(m_today);
    for (int day = 0; day < 6; ++day)
        addTask(inputs, m_today.addDays(-day), 10, true, 600);
    infra::PacingFailSample fail;
    fail.knowledgeId = 7;
    fail.knowledgeName = QStringLiteral("KP-7");
    fail.estimatedMinutes = 25;
    fail.failures = 3;
    inputs.fails.append(fail);

    const domain::PacingOptions options;
    const domain::PacingAssessment result = infra::PacingEvaluator::evaluate(inputs, options);

    QCOMPARE(result.adjustment.splitSuggestions.size(), 1);
    const domain::PacingSplitSuggestion split = result.adjustment.splitSuggestions.first();
    QCOMPARE(split.knowledgeId, 7LL);
    QVERIFY2(split.proposedChunkMinutes > 0 && split.proposedChunkMinutes <= 10,
             qPrintable(QString::number(split.proposedChunkMinutes)));
    QVERIFY(split.chunkCount >= 2 && split.chunkCount <= 3);
    QVERIFY(result.explanation.join(QStringLiteral(" ")).contains(QStringLiteral("KP-7")));
    // 只给建议，不擅自改知识点：不因为一条 S3 就下调每日量。
    QVERIFY(qAbs(result.adjustment.dailyMinutesFactor - 1.0) < 1e-9);
}

void TestPacing::t7SingleSignalIsNotEnough()
{
    infra::PacingInputs inputs = baseInputs(m_today);
    // 完成率 0.4（S4 触发），但任务耗时远超计划（S1 触发）——没有正确率/反复错误证据。
    for (int day = 0; day < 6; ++day)
    {
        for (int slot = 0; slot < 5; ++slot)
            addTask(inputs, m_today.addDays(-day), 10, slot < 2, slot < 2 ? 2400 : 0);
    }

    const domain::PacingOptions options;
    const domain::PacingAssessment result = infra::PacingEvaluator::evaluate(inputs, options);

    QVERIFY2(result.state != domain::PacingState::BurnoutRisk,
             "只有完成率低、会话与间隔未萎缩时不得判倦怠");
    QVERIFY(result.state != domain::PacingState::Struggle);
    QVERIFY2(result.lowConfidence, "冲突信号下必须标记低置信度");
    QVERIFY(result.explanation.join(QStringLiteral(" ")).contains(QStringLiteral("证据不足")));
}

void TestPacing::signalsAlwaysExplainThemselves()
{
    infra::PacingInputs inputs = baseInputs(m_today);
    for (int day = 0; day < 6; ++day)
        addTask(inputs, m_today.addDays(-day), 10, true, 900);

    const domain::PacingAssessment result =
        infra::PacingEvaluator::evaluate(inputs, domain::PacingOptions());

    QStringList ids;
    for (const domain::PacingSignal &signal : result.evidence)
    {
        ids.append(signal.id);
        QVERIFY2(!signal.note.isEmpty(), qPrintable(signal.id + QStringLiteral(" 缺少解释")));
        QVERIFY2(signal.minSamples >= 0, "最小样本必须可追溯");
    }
    QCOMPARE(ids, QStringList({QStringLiteral("S1"), QStringLiteral("S2"), QStringLiteral("S3"),
                               QStringLiteral("S4"), QStringLiteral("S5"), QStringLiteral("S6"),
                               QStringLiteral("S7")}));
    QVERIFY(!result.explanation.isEmpty());
    QCOMPARE(result.algorithm, QStringLiteral("b12-pacing"));
    QCOMPARE(result.algorithmVersion, QStringLiteral("b12-pacing-v1"));
}

void TestPacing::factorIsClampedAndNeverRaises()
{
    infra::PacingInputs inputs = baseInputs(m_today);
    // 计划 120 分钟、实际只做 1 分钟：重算也不得低于 0.5（不是「别学了」）。
    for (int day = 0; day < 6; ++day)
    {
        for (int slot = 0; slot < 4; ++slot)
            addTask(inputs, m_today.addDays(-day), 30, slot < 2, slot < 2 ? 60 : 0);
    }

    const domain::PacingAssessment result =
        infra::PacingEvaluator::evaluate(inputs, domain::PacingOptions());

    QCOMPARE(result.state, domain::PacingState::Overloaded);
    QVERIFY(result.adjustment.dailyMinutesFactor >= 0.5);
    QVERIFY(result.adjustment.dailyMinutesFactor <= 1.0);
}

// ---------------------------------------------------------------- 数据库链路

qint64 TestPacing::newSubject(const QString &name)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO subjects (name,keyword,description,status,created_at,updated_at) "
        "VALUES (?, '', '', 'active', ?, ?)"));
    q.addBindValue(name);
    q.addBindValue(infra::Database::nowIsoUtc());
    q.addBindValue(infra::Database::nowIsoUtc());
    return q.exec() ? q.lastInsertId().toLongLong() : 0;
}

qint64 TestPacing::addKnowledge(qint64 subjectId, const QString &name)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO knowledge_points (subject_id,name,description,difficulty,estimated_minutes,"
        "review_status,algorithm,algorithm_version,score,confidence,source_type,"
        "created_at,updated_at) "
        "VALUES (?, ?, '', 3, 10, 'confirmed', 'manual', '1.0.0', 0.5, 0.4, 'user', ?, ?)"));
    q.addBindValue(subjectId);
    q.addBindValue(name);
    q.addBindValue(infra::Database::nowIsoUtc());
    q.addBindValue(infra::Database::nowIsoUtc());
    return q.exec() ? q.lastInsertId().toLongLong() : 0;
}

qint64 TestPacing::addPlan(qint64 subjectId, int dailyMinutes)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO study_plans (subject_id,start_date,end_date,daily_minutes,review_ratio,"
        "status,created_at,allow_weekend,allowed_weekdays,max_new_per_day) "
        "VALUES (?,?,?,?,0.3,'active',?,1,'',3)"));
    q.addBindValue(subjectId);
    q.addBindValue(m_today.addDays(-14).toString(Qt::ISODate));
    q.addBindValue(m_today.addDays(7).toString(Qt::ISODate));
    q.addBindValue(dailyMinutes);
    q.addBindValue(infra::Database::nowIsoUtc());
    return q.exec() ? q.lastInsertId().toLongLong() : 0;
}

qint64 TestPacing::addTaskRow(qint64 planId, qint64 knowledgeId, const QDate &date,
                              int estimatedMinutes, const QString &status)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO daily_tasks (plan_id,date,task_type,knowledge_id,estimated_minutes,"
        "status,sort_order,locked_by_user) VALUES (?,?,'new',?,?,?,0,0)"));
    q.addBindValue(planId);
    q.addBindValue(date.toString(Qt::ISODate));
    q.addBindValue(knowledgeId);
    q.addBindValue(estimatedMinutes);
    q.addBindValue(status);
    return q.exec() ? q.lastInsertId().toLongLong() : 0;
}

void TestPacing::addStudy(qint64 knowledgeId, qint64 taskId, const QDate &date, int seconds)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO study_records (knowledge_id,task_id,started_at,completed_at,"
        "duration_seconds,result) VALUES (?,?,?,?,?,'ok')"));
    q.addBindValue(knowledgeId);
    q.addBindValue(taskId);
    q.addBindValue(date.toString(Qt::ISODate) + QStringLiteral("T09:00:00Z"));
    q.addBindValue(date.toString(Qt::ISODate) + QStringLiteral("T09:20:00Z"));
    q.addBindValue(seconds);
    QVERIFY2(q.exec(), qPrintable(q.lastError().text()));
}

qint64 TestPacing::addQuestion(qint64 subjectId, qint64 knowledgeId)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO questions (subject_id,knowledge_id,question_type,content,answer_data,"
        "explanation,difficulty,verification_status,created_at,updated_at) "
        "VALUES (?,?,'judge','判断','\"true\"','',2,'verified',?,?)"));
    q.addBindValue(subjectId);
    q.addBindValue(knowledgeId);
    q.addBindValue(infra::Database::nowIsoUtc());
    q.addBindValue(infra::Database::nowIsoUtc());
    return q.exec() ? q.lastInsertId().toLongLong() : 0;
}

void TestPacing::addAttempt(qint64 questionId, bool correct, const QDateTime &when)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO question_records (question_id,session_id,user_answer,is_correct,"
        "duration_seconds,answered_at) VALUES (?, '', '', ?, 10, ?)"));
    q.addBindValue(questionId);
    q.addBindValue(correct ? 1 : 0);
    q.addBindValue(when.toString(Qt::ISODate));
    QVERIFY2(q.exec(), qPrintable(q.lastError().text()));
}

qint64 TestPacing::seedStruggleSubject(qint64 subjectId, const QDate &today)
{
    const qint64 knowledgeId = addKnowledge(subjectId, QStringLiteral("吃力知识点"));
    if (knowledgeId <= 0)
        return 0;
    const qint64 planId = addPlan(subjectId, 45);
    if (planId <= 0)
        return 0;
    // 6 天、每天 1 个 10 分钟任务，实际 15 分钟（1.5 倍）。
    for (int day = 0; day < 6; ++day)
    {
        const qint64 taskId = addTaskRow(planId, knowledgeId, today.addDays(-day), 10,
                                         QStringLiteral("completed"));
        if (taskId <= 0)
            return 0;
        addStudy(knowledgeId, taskId, today.addDays(-day), 900);
    }
    // 近 7 天 20 次作答只对 9 次（0.45），全量基线 15/20 = 0.75。
    const qint64 questionId = addQuestion(subjectId, knowledgeId);
    if (questionId <= 0)
        return 0;
    for (int i = 0; i < 20; ++i)
        addAttempt(questionId, i < 9, QDateTime(today.addDays(-1), QTime(10, 0)));
    return planId;
}

int TestPacing::planDailyMinutes(qint64 planId)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral("SELECT daily_minutes FROM study_plans WHERE id = ?"));
    q.addBindValue(planId);
    if (!q.exec() || !q.next())
        return -1;
    const int minutes = q.value(0).toInt();
    q.finish(); // 不留未结束的 SELECT，否则该连接会一直停在旧快照上
    return minutes;
}

void TestPacing::assessPersistsAndCanBeReviewed()
{
    const qint64 subjectId = newSubject(QStringLiteral("B12 吃力主题"));
    QVERIFY(subjectId > 0);
    seedStruggleSubject(subjectId, m_today);

    domain::PacingAssessment assessment;
    const domain::AppError err = m_service->assess(subjectId, m_today, &assessment);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(assessment.state, domain::PacingState::Struggle);
    QVERIFY(assessment.id > 0);
    QVERIFY(qAbs(assessment.adjustment.dailyMinutesFactor - 0.7) < 1e-9);
    QCOMPARE(assessment.windowEnd, m_today);
    QCOMPARE(assessment.windowStart, m_today.addDays(-13));

    domain::PacingAssessment stored;
    QVERIFY2(m_service->latest(subjectId, &stored).isOk(), "评估必须可复查");
    QCOMPARE(stored.id, assessment.id);
    QCOMPARE(stored.state, assessment.state);
    QCOMPARE(stored.evidence.size(), assessment.evidence.size());
    QCOMPARE(stored.explanation, assessment.explanation);
    QVERIFY(qAbs(stored.adjustment.dailyMinutesFactor
                 - assessment.adjustment.dailyMinutesFactor)
            < 1e-9);
    QCOMPARE(stored.algorithmVersion, QStringLiteral("b12-pacing-v1"));
}

void TestPacing::previewDoesNotWrite()
{
    const qint64 subjectId = newSubject(QStringLiteral("B12 预览主题"));
    QVERIFY(subjectId > 0);
    seedStruggleSubject(subjectId, m_today);

    domain::PacingAssessment assessment;
    QVERIFY(m_service->preview(subjectId, m_today, &assessment).isOk());
    QCOMPARE(assessment.state, domain::PacingState::Struggle);

    int rows = -1;
    infra::PacingRepository repo(*m_db);
    QVERIFY(repo.count(subjectId, &rows).isOk());
    QCOMPARE(rows, 0);
    QCOMPARE(m_service->latest(subjectId, &assessment).code(), domain::ErrorCode::NotFound);
}

void TestPacing::latestWithoutAssessmentIsNotFound()
{
    const qint64 subjectId = newSubject(QStringLiteral("B12 空主题"));
    QVERIFY(subjectId > 0);
    domain::PacingAssessment assessment;
    const domain::AppError err = m_service->latest(subjectId, &assessment);
    QCOMPARE(err.code(), domain::ErrorCode::NotFound);
    QCOMPARE(err.userMessage(), QStringLiteral("未找到所请求的内容"));
}

void TestPacing::unknownSubjectIsRejected()
{
    domain::PacingAssessment assessment;
    QCOMPARE(m_service->assess(999999, m_today, &assessment).code(),
             domain::ErrorCode::NotFound);
    QCOMPARE(m_service->assess(0, m_today, &assessment).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(m_service->assess(1, QDate(), &assessment).code(),
             domain::ErrorCode::InvalidArgument);
}

void TestPacing::optionsComeFromUserSettings()
{
    QSqlQuery q(m_db->connection());
    QVERIFY(q.exec(QStringLiteral(
        "INSERT OR REPLACE INTO user_settings (key,value) VALUES "
        "('pacing.repeat_failures','2'), ('pacing.factor_struggle','0.8'),"
        "('pacing.window_days','7'), ('pacing.session_ratio','不合法')")));

    const domain::PacingOptions options = application::PacingService::loadOptions(*m_db);
    QCOMPARE(options.repeatFailures, 2);
    QVERIFY(qAbs(options.factorStruggle - 0.8) < 1e-9);
    QCOMPARE(options.windowDays, 7);
    // 脏配置回落到默认值，不改变结论结构。
    QVERIFY(qAbs(options.sessionRatio - domain::PacingOptions().sessionRatio) < 1e-9);

    QVERIFY(q.exec(QStringLiteral("DELETE FROM user_settings WHERE key LIKE 'pacing.%'")));
    const domain::PacingOptions restored = application::PacingService::loadOptions(*m_db);
    QCOMPARE(restored.repeatFailures, domain::PacingOptions().repeatFailures);
    QCOMPARE(restored.windowDays, 14);
}

void TestPacing::crossSubjectIsolation()
{
    const qint64 busy = newSubject(QStringLiteral("B12 隔离-有数据"));
    const qint64 idle = newSubject(QStringLiteral("B12 隔离-无数据"));
    QVERIFY(busy > 0 && idle > 0);
    seedStruggleSubject(busy, m_today);

    domain::PacingAssessment busyResult;
    domain::PacingAssessment idleResult;
    QVERIFY(m_service->assess(busy, m_today, &busyResult).isOk());
    QVERIFY(m_service->assess(idle, m_today, &idleResult).isOk());

    QCOMPARE(busyResult.state, domain::PacingState::Struggle);
    QCOMPARE(idleResult.state, domain::PacingState::InsufficientData);
    QVERIFY(idleResult.adjustment.empty());
    QVERIFY(idleResult.evidence.size() == 7);

    int busyRows = 0;
    int idleRows = 0;
    infra::PacingRepository repo(*m_db);
    QVERIFY(repo.count(busy, &busyRows).isOk());
    QVERIFY(repo.count(idle, &idleRows).isOk());
    QCOMPARE(busyRows, 1);
    QCOMPARE(idleRows, 1);
}

void TestPacing::anomalousRecordIsDroppedAndCounted()
{
    const qint64 clean = newSubject(QStringLiteral("B12 异常-干净"));
    const qint64 dirty = newSubject(QStringLiteral("B12 异常-含负耗时"));
    QVERIFY(clean > 0 && dirty > 0);
    seedStruggleSubject(clean, m_today);
    seedStruggleSubject(dirty, m_today);

    // 两个主题原本一模一样。clean 删掉一条学习记录；dirty 把同一条改成 -5 秒。
    // 若剔除逻辑正确，两者结论必须逐项一致（T8）。
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral("SELECT id FROM study_records "
                             "WHERE knowledge_id IN (SELECT id FROM knowledge_points "
                             "WHERE subject_id = ?) ORDER BY id LIMIT 1"));
    q.addBindValue(clean);
    QVERIFY(q.exec());
    QVERIFY(q.next());
    const qint64 cleanRecordId = q.value(0).toLongLong();

    q.prepare(QStringLiteral("SELECT id FROM study_records "
                             "WHERE knowledge_id IN (SELECT id FROM knowledge_points "
                             "WHERE subject_id = ?) ORDER BY id LIMIT 1"));
    q.addBindValue(dirty);
    QVERIFY(q.exec());
    QVERIFY(q.next());
    const qint64 dirtyRecordId = q.value(0).toLongLong();

    QVERIFY(q.exec(QStringLiteral("DELETE FROM study_records WHERE id = %1").arg(cleanRecordId)));
    QVERIFY(q.exec(QStringLiteral("UPDATE study_records SET duration_seconds = -5 WHERE id = %1")
                       .arg(dirtyRecordId)));

    domain::PacingAssessment cleanResult;
    domain::PacingAssessment dirtyResult;
    QVERIFY(m_service->assess(clean, m_today, &cleanResult).isOk());
    QVERIFY(m_service->lastDroppedAnomalies() == 0);
    QVERIFY(m_service->assess(dirty, m_today, &dirtyResult).isOk());
    QCOMPARE(m_service->lastDroppedAnomalies(), 1);
    QCOMPARE(dirtyResult.state, cleanResult.state);
    QCOMPARE(dirtyResult.evidence.size(), cleanResult.evidence.size());
    for (int i = 0; i < dirtyResult.evidence.size(); ++i)
    {
        QVERIFY2(qAbs(dirtyResult.evidence.at(i).value - cleanResult.evidence.at(i).value) < 1e-9,
                 qPrintable(QStringLiteral("%1 value %2 vs %3")
                                .arg(dirtyResult.evidence.at(i).id)
                                .arg(dirtyResult.evidence.at(i).value)
                                .arg(cleanResult.evidence.at(i).value)));
        QVERIFY2(dirtyResult.evidence.at(i).sampleCount
                     == cleanResult.evidence.at(i).sampleCount,
                 qPrintable(QStringLiteral("%1 samples %2 vs %3")
                                .arg(dirtyResult.evidence.at(i).id)
                                .arg(dirtyResult.evidence.at(i).sampleCount)
                                .arg(cleanResult.evidence.at(i).sampleCount)));
    }
}

void TestPacing::cascadeDeleteClearsAssessments()
{
    const qint64 subjectId = newSubject(QStringLiteral("B12 级联删除"));
    QVERIFY(subjectId > 0);
    seedStruggleSubject(subjectId, m_today);

    domain::PacingAssessment assessment;
    QVERIFY(m_service->assess(subjectId, m_today, &assessment).isOk());
    int rows = 0;
    infra::PacingRepository repo(*m_db);
    QVERIFY(repo.count(subjectId, &rows).isOk());
    QCOMPARE(rows, 1);

    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral("DELETE FROM subjects WHERE id = ?"));
    q.addBindValue(subjectId);
    QVERIFY2(q.exec(), qPrintable(q.lastError().text()));

    QVERIFY(repo.count(subjectId, &rows).isOk());
    QCOMPARE(rows, 0);
}

void TestPacing::applyChangesPlanMinutesAndKeepsHistory()
{
    const qint64 subjectId = newSubject(QStringLiteral("B12 采纳建议"));
    QVERIFY(subjectId > 0);
    const qint64 planId = seedStruggleSubject(subjectId, m_today);
    QVERIFY(planId > 0);
    QCOMPARE(planDailyMinutes(planId), 45);

    QSqlQuery countTasks(m_db->connection());
    QVERIFY(countTasks.exec(QStringLiteral("SELECT COUNT(*) FROM daily_tasks WHERE plan_id = %1")
                                .arg(planId)));
    QVERIFY(countTasks.next());
    const int tasksBefore = countTasks.value(0).toInt();
    countTasks.finish();

    domain::PacingAssessment assessment;
    QVERIFY(m_service->assess(subjectId, m_today, &assessment).isOk());
    QCOMPARE(assessment.state, domain::PacingState::Struggle);

    int minutes = 0;
    QVERIFY2(m_service->applyDailyMinutes(planId, assessment, &minutes).isOk(),
             "采纳建议必须能真的改每日分钟数");
    QCOMPARE(minutes, 32); // 45 × 0.7 = 31.5 → 32
    QCOMPARE(planDailyMinutes(planId), 32);

    // 历史与已完成任务一律不动（§2.5-1）。
    QSqlQuery countAfter(m_db->connection());
    QVERIFY(countAfter.exec(QStringLiteral("SELECT COUNT(*) FROM daily_tasks WHERE plan_id = %1")
                                .arg(planId)));
    QVERIFY(countAfter.next());
    QCOMPARE(countAfter.value(0).toInt(), tasksBefore);
    countAfter.finish();

    // 改动必须留痕：plan_revisions 里能查到「为什么改」。
    QSqlQuery revision(m_db->connection());
    QVERIFY(revision.exec(QStringLiteral(
        "SELECT summary, algorithm FROM plan_revisions WHERE plan_id = %1 "
        "ORDER BY id DESC LIMIT 1").arg(planId)));
    QVERIFY(revision.next());
    QVERIFY2(revision.value(0).toString().contains(QStringLiteral("学习吃力")),
             qPrintable(revision.value(0).toString()));
    QCOMPARE(revision.value(1).toString(), QStringLiteral("b12-pacing"));
    revision.finish();

    // 没有可采纳调整的评估不得改计划。
    domain::PacingAssessment empty = assessment;
    empty.adjustment = domain::PacingAdjustment();
    QCOMPARE(m_service->applyDailyMinutes(planId, empty, &minutes).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(planDailyMinutes(planId), 32);
}

void TestPacing::suggestDoesNotWrite()
{
    const qint64 subjectId = newSubject(QStringLiteral("B12 试算"));
    QVERIFY(subjectId > 0);
    const qint64 planId = seedStruggleSubject(subjectId, m_today);

    domain::PacingAssessment assessment;
    QVERIFY(m_service->preview(subjectId, m_today, &assessment).isOk());
    int minutes = 0;
    QVERIFY(m_service->suggestDailyMinutes(planId, assessment, &minutes).isOk());
    QCOMPARE(minutes, 32);
    QCOMPARE(planDailyMinutes(planId), 45); // 只读，不落库

    QSqlQuery revisions(m_db->connection());
    QVERIFY(revisions.exec(QStringLiteral(
        "SELECT COUNT(*) FROM plan_revisions WHERE plan_id = %1").arg(planId)));
    QVERIFY(revisions.next());
    QCOMPARE(revisions.value(0).toInt(), 0);
    revisions.finish();
}

void TestPacing::todayPageShowsStateAndAppliesSuggestion()
{
    const qint64 subjectId = newSubject(QStringLiteral("B12 今日页"));
    QVERIFY(subjectId > 0);
    // 页面用「今天」取窗口，所以数据也按今天造。
    const qint64 planId = seedStruggleSubject(subjectId, QDate::currentDate());
    QVERIFY(planId > 0);

    application::SubjectService subjects(*m_db);
    application::StudyPlanService plans(*m_db);
    application::LearningService learning(*m_db);
    presentation::TodayPage page(&subjects, &plans, &learning, m_service.get());

    auto *banner = page.findChild<QLabel *>(QStringLiteral("todayPacingBanner"));
    QVERIFY(banner);
    QVERIFY2(!banner->isHidden(), "有评估结果时必须显示状态横幅");
    const QString text = banner->text();
    QVERIFY2(text.contains(QStringLiteral("学习吃力")), qPrintable(text));
    QVERIFY2(text.contains(QStringLiteral("置信度")), qPrintable(text));

    auto *apply = page.findChild<QPushButton *>(QStringLiteral("todayPacingApply"));
    QVERIFY(apply);
    QVERIFY2(!apply->isHidden(), "有可执行建议时必须给出采纳按钮");
    QVERIFY2(apply->text().contains(QStringLiteral("32")), qPrintable(apply->text()));

    apply->click();
    QCOMPARE(planDailyMinutes(planId), 32);
    // 采纳必须同时把评估落库（可复查）。
    domain::PacingAssessment stored;
    QVERIFY(m_service->latest(subjectId, &stored).isOk());
    QCOMPARE(stored.state, domain::PacingState::Struggle);
}

QTEST_MAIN(TestPacing)
#include "test_pacing.moc"
