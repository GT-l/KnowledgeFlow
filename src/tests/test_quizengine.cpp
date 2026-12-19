#include <QtTest/QtTest>

#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <memory>

#include "Application/QuizCompositionService.h"
#include "Domain/AppPaths.h"
#include "Domain/QuizComposition.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/QuizComposer.h"

using namespace kf;

/**
 * @brief B09 组卷引擎测试。
 *
 * 验收口径（批次提示词）：
 *  1. 专项 / 章节 / 综合 / 错题强化四种模式，取池范围各不相同；
 *  2. 组卷必须可复现（同 seed + 同题池 → 同卷），且覆盖优先；
 *  3. 难度蓝图与覆盖率目标要么达成，要么如实报告缺口，不得静默少题；
 *  4. 未审核题目默认不进卷；试卷必须留痕，按 sessionId 能还原卷面。
 */
class TestQuizEngine : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void topicModeSpreadsOverKnowledge();
    void sameSeedReproducesPaper();
    void chapterScopeOnlyIncludesSubtree();
    void comprehensiveRespectsDifficultyMix();
    void wrongRetryOnlyIncludesWrongQuestions();
    void wrongRetrySkipsMasteredKnowledge();
    void wrongRetryOrdersByWrongCount();
    void poolTooSmallIsReported();
    void unverifiedQuestionsExcluded();
    void difficultyBandEmptyIsReported();
    void typeFilterEmptyIsReported();
    void coverageUnreachableIsReported();
    void coverageTargetMetWhenEnough();
    void composePersistsPaperAndReloadsQuestions();
    void historyOrdersNewestFirst();
    void previewDoesNotPersist();
    void invalidOptionsAreRejected();
    void questionOptionsExposeChoicesOnlyForChoiceTypes();

private:
    qint64 newSubject(const QString &name);
    qint64 addKnowledge(qint64 subjectId, qint64 parentId, const QString &name, int difficulty);
    qint64 addQuestion(qint64 subjectId, qint64 knowledgeId, const QString &type, int difficulty,
                       const QString &status = QStringLiteral("verified"));
    qint64 addWrongRecord(qint64 questionId, const QString &sessionId, bool correct);
    void addMastery(qint64 subjectId, qint64 knowledgeId, double score, bool uncertain);

    QList<qint64> idsOf(const domain::ComposedPaper &paper) const;
    static domain::QuizCompositionOptions topicOptions(qint64 subjectId, int count, int seed);

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::QuizCompositionService> m_service;
    int m_questionSeq = 0;
};

void TestQuizEngine::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>(QStringLiteral("kf-quizengine-test"));
    QVERIFY2(m_db->open(m_dir.path() + QStringLiteral("/quizengine-test.db")).isOk(),
             "test database must open");
    QCOMPARE(m_db->schemaVersion(), 23);
    m_service = std::make_unique<application::QuizCompositionService>(*m_db);
}

qint64 TestQuizEngine::newSubject(const QString &name)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO subjects (name,keyword,description,status,created_at,updated_at) "
        "VALUES (?, '', '', 'active', ?, ?)"));
    q.addBindValue(name);
    q.addBindValue(infra::Database::nowIsoUtc());
    q.addBindValue(infra::Database::nowIsoUtc());
    if (!q.exec())
        return 0;
    return q.lastInsertId().toLongLong();
}

qint64 TestQuizEngine::addKnowledge(qint64 subjectId, qint64 parentId, const QString &name,
                                    int difficulty)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO knowledge_points "
        "(subject_id,parent_id,name,description,content,difficulty,estimated_minutes,"
        " importance,review_status,keywords,algorithm,algorithm_version,score,confidence,"
        " source_type,sort_order,created_at,updated_at) "
        "VALUES (?,?,?,'','',?,20,2,'confirmed','','manual','',0,0,'user',0,?,?)"));
    q.addBindValue(subjectId);
    q.addBindValue(parentId > 0 ? QVariant(parentId) : QVariant());
    q.addBindValue(name);
    q.addBindValue(difficulty);
    q.addBindValue(infra::Database::nowIsoUtc());
    q.addBindValue(infra::Database::nowIsoUtc());
    if (!q.exec())
        return 0;
    return q.lastInsertId().toLongLong();
}

qint64 TestQuizEngine::addQuestion(qint64 subjectId, qint64 knowledgeId, const QString &type,
                                   int difficulty, const QString &status)
{
    QString answerData;
    if (type == QStringLiteral("single"))
        answerData = QStringLiteral("{\"options\":[\"甲\",\"乙\",\"丙\"],\"answer\":0}");
    else if (type == QStringLiteral("multiple"))
        answerData = QStringLiteral("{\"options\":[\"甲\",\"乙\",\"丙\"],\"answer\":[0,2]}");
    else if (type == QStringLiteral("judge"))
        answerData = QStringLiteral("{\"answer\":true}");
    else
        answerData = QStringLiteral("{\"answer\":\"答案\"}");

    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO questions (subject_id,knowledge_id,question_type,content,answer_data,"
        "explanation,difficulty,verification_status,created_at,updated_at) "
        "VALUES (?,?,?,?,?,'',?,?,?,?)"));
    q.addBindValue(subjectId);
    q.addBindValue(knowledgeId > 0 ? QVariant(knowledgeId) : QVariant());
    q.addBindValue(type);
    q.addBindValue(QStringLiteral("第%1题题干").arg(++m_questionSeq));
    q.addBindValue(answerData);
    q.addBindValue(difficulty);
    q.addBindValue(status);
    q.addBindValue(infra::Database::nowIsoUtc());
    q.addBindValue(infra::Database::nowIsoUtc());
    if (!q.exec())
        return 0;
    return q.lastInsertId().toLongLong();
}

qint64 TestQuizEngine::addWrongRecord(qint64 questionId, const QString &sessionId, bool correct)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO question_records (question_id,session_id,user_answer,is_correct,"
        "duration_seconds,answered_at) VALUES (?,?,?,?,5,?)"));
    q.addBindValue(questionId);
    q.addBindValue(sessionId);
    q.addBindValue(QStringLiteral("x"));
    q.addBindValue(correct ? 1 : 0);
    q.addBindValue(infra::Database::nowIsoUtc());
    if (!q.exec())
        return 0;
    return q.lastInsertId().toLongLong();
}

void TestQuizEngine::addMastery(qint64 subjectId, qint64 knowledgeId, double score, bool uncertain)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO knowledge_mastery (subject_id,knowledge_id,score,confidence,uncertain,"
        "level,quiz_attempts,quiz_correct,review_count,study_count,days_since_activity,"
        "last_activity_at,components,explanation,algorithm,algorithm_version,computed_at) "
        "VALUES (?,?,?,?,?,'',5,4,0,0,0,'','','','b07-mastery','b07-mastery-v1',?)"));
    q.addBindValue(subjectId);
    q.addBindValue(knowledgeId);
    q.addBindValue(score);
    q.addBindValue(0.9);
    q.addBindValue(uncertain ? 1 : 0);
    q.addBindValue(infra::Database::nowIsoUtc());
    QVERIFY(q.exec());
}

QList<qint64> TestQuizEngine::idsOf(const domain::ComposedPaper &paper) const
{
    QList<qint64> ids;
    for (const domain::Question &question : paper.questions)
        ids.append(question.id);
    return ids;
}

domain::QuizCompositionOptions TestQuizEngine::topicOptions(qint64 subjectId, int count, int seed)
{
    domain::QuizCompositionOptions options;
    options.mode = domain::QuizMode::Topic;
    options.subjectId = subjectId;
    options.count = count;
    options.seed = seed;
    return options;
}

void TestQuizEngine::topicModeSpreadsOverKnowledge()
{
    const qint64 subjectId = newSubject(QStringLiteral("B09-专项"));
    QList<qint64> knowledge;
    for (int k = 1; k <= 4; ++k)
    {
        const qint64 knowledgeId = addKnowledge(subjectId, 0, QStringLiteral("专项知识点%1").arg(k), 2);
        QVERIFY(knowledgeId > 0);
        knowledge.append(knowledgeId);
        for (int i = 0; i < 3; ++i)
            QVERIFY(addQuestion(subjectId, knowledgeId, QStringLiteral("single"), 2) > 0);
    }

    domain::ComposedPaper paper;
    QVERIFY(m_service->compose(topicOptions(subjectId, 8, 11), &paper).isOk());
    QCOMPARE(paper.actualCount, 8);
    QCOMPARE(paper.coverage.coveredKnowledge, 4); // 覆盖优先：8 道必须铺满 4 个知识点
    QCOMPARE(paper.coverage.scopeKnowledge, 4);
    QCOMPARE(paper.shortfall, domain::PaperShortfall::None);

    QSet<qint64> unique;
    for (const qint64 id : idsOf(paper))
        unique.insert(id);
    QCOMPARE(unique.size(), 8); // 同一道题不得重复出现
}

void TestQuizEngine::sameSeedReproducesPaper()
{
    const qint64 subjectId = newSubject(QStringLiteral("B09-种子"));
    QList<qint64> knowledge;
    for (int k = 1; k <= 3; ++k)
    {
        const qint64 knowledgeId = addKnowledge(subjectId, 0, QStringLiteral("种子知识点%1").arg(k), 2);
        QVERIFY(knowledgeId > 0);
        knowledge.append(knowledgeId);
        for (int i = 0; i < 4; ++i)
            QVERIFY(addQuestion(subjectId, knowledgeId, QStringLiteral("judge"), 2) > 0);
    }

    domain::ComposedPaper first;
    domain::ComposedPaper second;
    QVERIFY(m_service->preview(topicOptions(subjectId, 12, 7), &first).isOk());
    QVERIFY(m_service->preview(topicOptions(subjectId, 12, 7), &second).isOk());
    QCOMPARE(idsOf(first), idsOf(second));

    domain::ComposedPaper otherSeed;
    QVERIFY(m_service->preview(topicOptions(subjectId, 12, 8), &otherSeed).isOk());
    QCOMPARE(otherSeed.actualCount, 12);
    QVERIFY2(idsOf(first) != idsOf(otherSeed), "不同 seed 不应给出完全相同的卷面顺序");
}

void TestQuizEngine::chapterScopeOnlyIncludesSubtree()
{
    const qint64 subjectId = newSubject(QStringLiteral("B09-章节"));
    const qint64 root = addKnowledge(subjectId, 0, QStringLiteral("章节根"), 2);
    const qint64 child = addKnowledge(subjectId, root, QStringLiteral("章节子节点"), 2);
    const qint64 outside = addKnowledge(subjectId, 0, QStringLiteral("章节外节点"), 2);
    QVERIFY(root > 0 && child > 0 && outside > 0);

    QList<qint64> insideQuestions;
    for (int i = 0; i < 2; ++i)
        insideQuestions.append(addQuestion(subjectId, root, QStringLiteral("judge"), 2));
    for (int i = 0; i < 2; ++i)
        insideQuestions.append(addQuestion(subjectId, child, QStringLiteral("judge"), 2));
    QList<qint64> outsideQuestions;
    for (int i = 0; i < 3; ++i)
        outsideQuestions.append(addQuestion(subjectId, outside, QStringLiteral("judge"), 2));

    domain::QuizCompositionOptions options = topicOptions(subjectId, 10, 3);
    options.mode = domain::QuizMode::Chapter;
    options.knowledgeId = root;

    domain::ComposedPaper paper;
    QVERIFY(m_service->preview(options, &paper).isOk());
    QCOMPARE(paper.actualCount, 4); // 子树只有 4 道题
    QCOMPARE(paper.coverage.scopeKnowledge, 2); // 根 + 子节点
    QCOMPARE(paper.shortfall, domain::PaperShortfall::PoolTooSmall);
    for (const qint64 id : idsOf(paper))
        QVERIFY2(!outsideQuestions.contains(id), "章节模式不得取到子树外的题目");
    for (const qint64 id : insideQuestions)
        QVERIFY2(idsOf(paper).contains(id), "子树内的题目都应被取用");
}

void TestQuizEngine::comprehensiveRespectsDifficultyMix()
{
    const qint64 subjectId = newSubject(QStringLiteral("B09-综合"));
    const qint64 knowledgeId = addKnowledge(subjectId, 0, QStringLiteral("综合知识点"), 3);
    QVERIFY(knowledgeId > 0);
    for (const int difficulty : {1, 3, 5})
    {
        for (int i = 0; i < 6; ++i)
            QVERIFY(addQuestion(subjectId, knowledgeId, QStringLiteral("single"), difficulty) > 0);
    }

    domain::QuizCompositionOptions options = topicOptions(subjectId, 10, 5);
    options.mode = domain::QuizMode::Comprehensive;
    options.difficultyMix = {0.4, 0.0, 0.4, 0.0, 0.2}; // 易 4 / 中 4 / 难 2

    domain::ComposedPaper paper;
    QVERIFY(m_service->preview(options, &paper).isOk());
    QCOMPARE(paper.actualCount, 10);
    QCOMPARE(paper.coverage.difficultyCounts.value(1), 4);
    QCOMPARE(paper.coverage.difficultyCounts.value(3), 4);
    QCOMPARE(paper.coverage.difficultyCounts.value(5), 2);
    QCOMPARE(paper.shortfall, domain::PaperShortfall::None);
}

void TestQuizEngine::wrongRetryOnlyIncludesWrongQuestions()
{
    const qint64 subjectId = newSubject(QStringLiteral("B09-错题"));
    const qint64 knowledgeId = addKnowledge(subjectId, 0, QStringLiteral("错题知识点"), 2);
    const qint64 wrong = addQuestion(subjectId, knowledgeId, QStringLiteral("judge"), 2);
    const qint64 right = addQuestion(subjectId, knowledgeId, QStringLiteral("judge"), 2);
    const qint64 untouched = addQuestion(subjectId, knowledgeId, QStringLiteral("judge"), 2);
    QVERIFY(wrong > 0 && right > 0 && untouched > 0);

    QVERIFY(addWrongRecord(wrong, QStringLiteral("s1"), false) > 0);
    QVERIFY(addWrongRecord(right, QStringLiteral("s1"), true) > 0);

    domain::QuizCompositionOptions options = topicOptions(subjectId, 5, 1);
    options.mode = domain::QuizMode::WrongRetry;

    domain::ComposedPaper paper;
    QVERIFY(m_service->preview(options, &paper).isOk());
    QCOMPARE(paper.actualCount, 1);
    QCOMPARE(idsOf(paper).first(), wrong);
    QCOMPARE(paper.shortfall, domain::PaperShortfall::PoolTooSmall);
}

void TestQuizEngine::wrongRetrySkipsMasteredKnowledge()
{
    const qint64 subjectId = newSubject(QStringLiteral("B09-错题已掌握"));
    const qint64 knowledgeId = addKnowledge(subjectId, 0, QStringLiteral("已掌握知识点"), 2);
    const qint64 questionId = addQuestion(subjectId, knowledgeId, QStringLiteral("judge"), 2);
    QVERIFY(questionId > 0);
    QVERIFY(addWrongRecord(questionId, QStringLiteral("s1"), false) > 0);
    addMastery(subjectId, knowledgeId, 0.95, false);

    domain::QuizCompositionOptions options = topicOptions(subjectId, 5, 1);
    options.mode = domain::QuizMode::WrongRetry;

    domain::ComposedPaper skipped;
    QVERIFY(m_service->preview(options, &skipped).isOk());
    QCOMPARE(skipped.actualCount, 0);
    QCOMPARE(skipped.shortfall, domain::PaperShortfall::NoWrongQuestions);

    options.wrongRetrySkipMastered = 0.0; // 显式关闭跳过
    domain::ComposedPaper kept;
    QVERIFY(m_service->preview(options, &kept).isOk());
    QCOMPARE(kept.actualCount, 1);
}

void TestQuizEngine::wrongRetryOrdersByWrongCount()
{
    const qint64 subjectId = newSubject(QStringLiteral("B09-错题排序"));
    const qint64 knowledgeId = addKnowledge(subjectId, 0, QStringLiteral("排序知识点"), 2);
    const qint64 onceWrong = addQuestion(subjectId, knowledgeId, QStringLiteral("judge"), 2);
    const qint64 manyWrong = addQuestion(subjectId, knowledgeId, QStringLiteral("judge"), 2);
    QVERIFY(onceWrong > 0 && manyWrong > 0);
    QVERIFY(addWrongRecord(onceWrong, QStringLiteral("s1"), false) > 0);
    for (int i = 0; i < 3; ++i)
        QVERIFY(addWrongRecord(manyWrong, QStringLiteral("s2"), false) > 0);

    domain::QuizCompositionOptions options = topicOptions(subjectId, 2, 1);
    options.mode = domain::QuizMode::WrongRetry;

    domain::ComposedPaper paper;
    QVERIFY(m_service->preview(options, &paper).isOk());
    QCOMPARE(paper.actualCount, 2);
    QCOMPARE(idsOf(paper).first(), manyWrong); // 错得多的先做

    // 错题强化的顺序来自「错情」而不是洗牌：换 seed 不改变顺序。
    options.seed = 99;
    domain::ComposedPaper otherSeed;
    QVERIFY(m_service->preview(options, &otherSeed).isOk());
    QCOMPARE(idsOf(otherSeed), idsOf(paper));
}

void TestQuizEngine::poolTooSmallIsReported()
{
    const qint64 subjectId = newSubject(QStringLiteral("B09-题池不足"));
    const qint64 knowledgeId = addKnowledge(subjectId, 0, QStringLiteral("题池知识点"), 2);
    for (int i = 0; i < 3; ++i)
        QVERIFY(addQuestion(subjectId, knowledgeId, QStringLiteral("single"), 2) > 0);

    domain::ComposedPaper paper;
    QVERIFY(m_service->preview(topicOptions(subjectId, 10, 0), &paper).isOk());
    QCOMPARE(paper.actualCount, 3);
    QCOMPARE(paper.requestedCount, 10);
    QCOMPARE(paper.shortfall, domain::PaperShortfall::PoolTooSmall);
    QVERIFY2(paper.explanation.contains(QStringLiteral("少于请求")), qPrintable(paper.explanation));
}

void TestQuizEngine::unverifiedQuestionsExcluded()
{
    const qint64 subjectId = newSubject(QStringLiteral("B09-未审核"));
    const qint64 knowledgeId = addKnowledge(subjectId, 0, QStringLiteral("未审核知识点"), 2);
    for (int i = 0; i < 2; ++i)
        QVERIFY(addQuestion(subjectId, knowledgeId, QStringLiteral("judge"), 2,
                            QStringLiteral("draft")) > 0);

    domain::ComposedPaper paper;
    QVERIFY(m_service->preview(topicOptions(subjectId, 5, 0), &paper).isOk());
    QCOMPARE(paper.actualCount, 0);
    QCOMPARE(paper.shortfall, domain::PaperShortfall::NoVerifiedQuestions);

    domain::QuizCompositionOptions relaxed = topicOptions(subjectId, 5, 0);
    relaxed.includeUnverified = true;
    domain::ComposedPaper practice;
    QVERIFY(m_service->preview(relaxed, &practice).isOk());
    QCOMPARE(practice.actualCount, 2);
}

void TestQuizEngine::difficultyBandEmptyIsReported()
{
    const qint64 subjectId = newSubject(QStringLiteral("B09-难度区间"));
    const qint64 knowledgeId = addKnowledge(subjectId, 0, QStringLiteral("难题知识点"), 5);
    for (int i = 0; i < 3; ++i)
        QVERIFY(addQuestion(subjectId, knowledgeId, QStringLiteral("single"), 5) > 0);

    domain::QuizCompositionOptions options = topicOptions(subjectId, 5, 0);
    options.minDifficulty = 1;
    options.maxDifficulty = 2;

    domain::ComposedPaper paper;
    QVERIFY(m_service->preview(options, &paper).isOk());
    QCOMPARE(paper.actualCount, 0);
    QCOMPARE(paper.shortfall, domain::PaperShortfall::DifficultyBandEmpty);
    QVERIFY2(paper.explanation.contains(QStringLiteral("难度")), qPrintable(paper.explanation));
}

void TestQuizEngine::typeFilterEmptyIsReported()
{
    const qint64 subjectId = newSubject(QStringLiteral("B09-题型过滤"));
    const qint64 knowledgeId = addKnowledge(subjectId, 0, QStringLiteral("题型知识点"), 2);
    for (int i = 0; i < 3; ++i)
        QVERIFY(addQuestion(subjectId, knowledgeId, QStringLiteral("single"), 2) > 0);

    domain::QuizCompositionOptions options = topicOptions(subjectId, 5, 0);
    options.types = {domain::QuestionType::Multiple};

    domain::ComposedPaper paper;
    QVERIFY(m_service->preview(options, &paper).isOk());
    QCOMPARE(paper.actualCount, 0);
    QCOMPARE(paper.shortfall, domain::PaperShortfall::TypeFilterEmpty);
}

void TestQuizEngine::coverageUnreachableIsReported()
{
    const qint64 subjectId = newSubject(QStringLiteral("B09-覆盖不足"));
    for (int k = 1; k <= 6; ++k)
    {
        const qint64 knowledgeId = addKnowledge(subjectId, 0, QStringLiteral("覆盖%1").arg(k), 2);
        QVERIFY(addQuestion(subjectId, knowledgeId, QStringLiteral("judge"), 2) > 0);
    }

    domain::QuizCompositionOptions options = topicOptions(subjectId, 2, 0);
    options.coverageTarget = 1.0;

    domain::ComposedPaper paper;
    QVERIFY(m_service->preview(options, &paper).isOk());
    QCOMPARE(paper.actualCount, 2);
    QCOMPARE(paper.coverage.coveredKnowledge, 2);
    QCOMPARE(paper.shortfall, domain::PaperShortfall::CoverageUnreachable);
    QVERIFY(!paper.coverage.targetMet);
    QVERIFY2(paper.explanation.contains(QStringLiteral("至少 6 道")), qPrintable(paper.explanation));
}

void TestQuizEngine::coverageTargetMetWhenEnough()
{
    const qint64 subjectId = newSubject(QStringLiteral("B09-覆盖达成"));
    for (int k = 1; k <= 4; ++k)
    {
        const qint64 knowledgeId = addKnowledge(subjectId, 0, QStringLiteral("达成%1").arg(k), 2);
        for (int i = 0; i < 2; ++i)
            QVERIFY(addQuestion(subjectId, knowledgeId, QStringLiteral("judge"), 2) > 0);
    }

    domain::QuizCompositionOptions options = topicOptions(subjectId, 4, 0);
    options.coverageTarget = 1.0;

    domain::ComposedPaper paper;
    QVERIFY(m_service->preview(options, &paper).isOk());
    QCOMPARE(paper.actualCount, 4);
    QCOMPARE(paper.coverage.coveredKnowledge, 4);
    QCOMPARE(paper.coverage.coverageRatio, 1.0);
    QVERIFY(paper.coverage.targetMet);
    QCOMPARE(paper.shortfall, domain::PaperShortfall::None);
}

void TestQuizEngine::composePersistsPaperAndReloadsQuestions()
{
    const qint64 subjectId = newSubject(QStringLiteral("B09-留痕"));
    const qint64 knowledgeId = addKnowledge(subjectId, 0, QStringLiteral("留痕知识点"), 2);
    for (int i = 0; i < 4; ++i)
        QVERIFY(addQuestion(subjectId, knowledgeId, QStringLiteral("single"), 2) > 0);

    domain::ComposedPaper composed;
    QVERIFY(m_service->compose(topicOptions(subjectId, 3, 42), &composed).isOk());
    QVERIFY(composed.id > 0);
    QVERIFY2(composed.sessionId.contains(QStringLiteral("-s42-")),
             qPrintable(composed.sessionId));

    domain::ComposedPaper loaded;
    QVERIFY(m_service->findPaper(composed.sessionId, &loaded).isOk());
    QCOMPARE(loaded.id, composed.id);
    QCOMPARE(loaded.seed, 42);
    QCOMPARE(loaded.mode, domain::QuizMode::Topic);
    QCOMPARE(idsOf(loaded), idsOf(composed)); // 卷面顺序必须原样还原
    QCOMPARE(loaded.coverage.coveredKnowledge, composed.coverage.coveredKnowledge);
    QCOMPARE(loaded.shortfall, composed.shortfall);
    QVERIFY(loaded.explanation.contains(QStringLiteral("覆盖")));
}

void TestQuizEngine::historyOrdersNewestFirst()
{
    const qint64 subjectId = newSubject(QStringLiteral("B09-历史"));
    const qint64 knowledgeId = addKnowledge(subjectId, 0, QStringLiteral("历史知识点"), 2);
    for (int i = 0; i < 4; ++i)
        QVERIFY(addQuestion(subjectId, knowledgeId, QStringLiteral("judge"), 2) > 0);

    domain::ComposedPaper first;
    domain::ComposedPaper second;
    QVERIFY(m_service->compose(topicOptions(subjectId, 2, 1), &first).isOk());
    QVERIFY(m_service->compose(topicOptions(subjectId, 3, 2), &second).isOk());

    QList<domain::PaperSummary> history;
    QVERIFY(m_service->history(subjectId, 10, &history).isOk());
    QCOMPARE(history.size(), 2);
    QCOMPARE(history.first().id, second.id); // 新的在前
    QCOMPARE(history.first().requestedCount, 3);
    QCOMPARE(history.last().seed, 1);
    QCOMPARE(history.last().mode, domain::QuizMode::Topic);
}

void TestQuizEngine::previewDoesNotPersist()
{
    const qint64 subjectId = newSubject(QStringLiteral("B09-预览"));
    const qint64 knowledgeId = addKnowledge(subjectId, 0, QStringLiteral("预览知识点"), 2);
    QVERIFY(addQuestion(subjectId, knowledgeId, QStringLiteral("judge"), 2) > 0);

    domain::ComposedPaper paper;
    QVERIFY(m_service->preview(topicOptions(subjectId, 1, 0), &paper).isOk());
    QCOMPARE(paper.id, 0);
    QVERIFY(!paper.sessionId.isEmpty());

    QList<domain::PaperSummary> history;
    QVERIFY(m_service->history(subjectId, 10, &history).isOk());
    QVERIFY(history.isEmpty());
}

void TestQuizEngine::invalidOptionsAreRejected()
{
    const qint64 subjectId = newSubject(QStringLiteral("B09-参数"));
    const qint64 knowledgeId = addKnowledge(subjectId, 0, QStringLiteral("参数知识点"), 2);
    QVERIFY(addQuestion(subjectId, knowledgeId, QStringLiteral("judge"), 2) > 0);

    domain::ComposedPaper paper;
    QCOMPARE(m_service->preview(topicOptions(subjectId, 0, 0), &paper).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(m_service->preview(topicOptions(subjectId, 101, 0), &paper).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(m_service->preview(topicOptions(0, 5, 0), &paper).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(m_service->preview(topicOptions(999999, 5, 0), &paper).code(),
             domain::ErrorCode::NotFound);

    domain::QuizCompositionOptions badBand = topicOptions(subjectId, 5, 0);
    badBand.minDifficulty = 4;
    badBand.maxDifficulty = 2;
    QCOMPARE(m_service->preview(badBand, &paper).code(), domain::ErrorCode::InvalidArgument);

    domain::QuizCompositionOptions badTarget = topicOptions(subjectId, 5, 0);
    badTarget.coverageTarget = 1.5;
    QCOMPARE(m_service->preview(badTarget, &paper).code(), domain::ErrorCode::InvalidArgument);

    domain::QuizCompositionOptions chapterWithoutRoot = topicOptions(subjectId, 5, 0);
    chapterWithoutRoot.mode = domain::QuizMode::Chapter;
    QCOMPARE(m_service->preview(chapterWithoutRoot, &paper).code(),
             domain::ErrorCode::InvalidArgument);

    domain::QuizCompositionOptions badMix = topicOptions(subjectId, 5, 0);
    badMix.difficultyMix = {0.5, 0.5};
    QCOMPARE(m_service->preview(badMix, &paper).code(), domain::ErrorCode::InvalidArgument);

    QCOMPARE(m_service->findPaper(QString(), &paper).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(m_service->findPaper(QStringLiteral("quiz-topic-s0-nope"), &paper).code(),
             domain::ErrorCode::NotFound);
}

void TestQuizEngine::questionOptionsExposeChoicesOnlyForChoiceTypes()
{
    domain::Question single;
    single.questionType = domain::QuestionType::Single;
    single.answerData = QStringLiteral("{\"options\":[\"甲\",\"乙\",\"丙\"],\"answer\":0}");
    const QStringList options = domain::questionOptions(single);
    QCOMPARE(options.size(), 3);
    QCOMPARE(options.at(1), QStringLiteral("乙"));

    domain::Question judge;
    judge.questionType = domain::QuestionType::TrueFalse;
    judge.answerData = QStringLiteral("{\"answer\":true}");
    QVERIFY(domain::questionOptions(judge).isEmpty());

    domain::Question broken;
    broken.questionType = domain::QuestionType::Single;
    broken.answerData = QStringLiteral("{oops");
    QVERIFY(domain::questionOptions(broken).isEmpty());
}

QTEST_MAIN(TestQuizEngine)
#include "test_quizengine.moc"
