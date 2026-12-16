#include <QtTest/QtTest>

#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <memory>

#include "Application/MasteryService.h"
#include "Domain/AppPaths.h"
#include "Domain/Mastery.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/MasteryCalculator.h"

using namespace kf;

/**
 * @brief B07 掌握度模型测试。
 *
 * 验收口径：
 *  1. 无证据 → 先验 0.5 + 证据不足，不得编造高分；
 *  2. 答题不足 minSamples → 一律 uncertain（复习多也不行，记忆 ≠ 理解）；
 *  3. 贝叶斯收缩：2 次全对不等于 1.0；
 *  4. 近期表现影响分数；长期不活动按半衰期衰减回先验；
 *  5. 证据与结论一起持久化；重算幂等；跨主题隔离。
 */
class TestMastery : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void noEvidenceIsUncertainWithPrior();
    void perfectQuizIsHighButShrunk();
    void twoCorrectStillUncertain();
    void recentFailuresPullScoreDown();
    void reviewsAloneDoNotMakeItCertain();
    void highQualityReviewsRaiseScore();
    void staleActivityDecaysTowardPrior();
    void confidenceGrowsWithSamples();
    void levelLabelsAreMonotonic();
    void computePersistsAndIsIdempotent();
    void candidateAndArchivedAreExcluded();
    void crossSubjectIsolation();
    void findMissingAndInvalidSubject();
    void weakPointsAreOrderedAndLimited();
    void stateSurvivesReload();

private:
    qint64 newSubject(const QString &name);
    qint64 addKnowledge(qint64 subjectId, const QString &name,
                        const QString &status = QStringLiteral("confirmed"));
    qint64 addQuestion(qint64 subjectId, qint64 knowledgeId);
    void addAttempts(qint64 questionId, int correctCount, int wrongCount,
                     const QString &answeredAt);
    void addReviews(qint64 knowledgeId, int count, int quality, const QString &reviewedAt);
    void addStudy(qint64 knowledgeId, const QString &completedAt);

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::MasteryService> m_service;
};

void TestMastery::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>(QStringLiteral("kf-mastery-test"));
    QVERIFY2(m_db->open(m_dir.path() + QStringLiteral("/mastery-test.db")).isOk(),
             "test database must open");
    QCOMPARE(m_db->schemaVersion(), 22);
    m_service = std::make_unique<application::MasteryService>(*m_db);
}

qint64 TestMastery::newSubject(const QString &name)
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

qint64 TestMastery::addKnowledge(qint64 subjectId, const QString &name, const QString &status)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO knowledge_points "
        "(subject_id,parent_id,name,description,content,difficulty,estimated_minutes,"
        " importance,review_status,keywords,algorithm,algorithm_version,score,confidence,"
        " source_type,sort_order,created_at,updated_at) "
        "VALUES (?,NULL,?,'','',2,20,2,?,'','manual','',0,0,'user',0,?,?)"));
    q.addBindValue(subjectId);
    q.addBindValue(name);
    q.addBindValue(status);
    q.addBindValue(infra::Database::nowIsoUtc());
    q.addBindValue(infra::Database::nowIsoUtc());
    return q.exec() ? q.lastInsertId().toLongLong() : 0;
}

qint64 TestMastery::addQuestion(qint64 subjectId, qint64 knowledgeId)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO questions (subject_id,knowledge_id,question_type,content,answer_data,"
        "explanation,difficulty,verification_status,created_at,updated_at) "
        "VALUES (?,?,'judge','题干','{\"answer\":true}','',2,'verified',?,?)"));
    q.addBindValue(subjectId);
    q.addBindValue(knowledgeId);
    q.addBindValue(infra::Database::nowIsoUtc());
    q.addBindValue(infra::Database::nowIsoUtc());
    return q.exec() ? q.lastInsertId().toLongLong() : 0;
}

void TestMastery::addAttempts(qint64 questionId, int correctCount, int wrongCount,
                              const QString &answeredAt)
{
    for (int i = 0; i < correctCount + wrongCount; ++i)
    {
        QSqlQuery q(m_db->connection());
        q.prepare(QStringLiteral(
            "INSERT INTO question_records (question_id,session_id,user_answer,is_correct,"
            "duration_seconds,answered_at) VALUES (?,'','',?,12,?)"));
        q.addBindValue(questionId);
        q.addBindValue(i < correctCount ? 1 : 0);
        q.addBindValue(answeredAt);
        QVERIFY(q.exec());
    }
}

void TestMastery::addReviews(qint64 knowledgeId, int count, int quality,
                             const QString &reviewedAt)
{
    for (int i = 0; i < count; ++i)
    {
        QSqlQuery q(m_db->connection());
        q.prepare(QStringLiteral(
            "INSERT INTO review_records (knowledge_id,quality,previous_interval,next_interval,"
            "ease_factor,reviewed_at,algorithm_version) VALUES (?,?,1,6,2.5,?,'b06-sm2-v1')"));
        q.addBindValue(knowledgeId);
        q.addBindValue(quality);
        q.addBindValue(reviewedAt);
        QVERIFY(q.exec());
    }
}

void TestMastery::addStudy(qint64 knowledgeId, const QString &completedAt)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO study_records (knowledge_id,task_id,started_at,completed_at,"
        "duration_seconds,result) VALUES (?,NULL,?,?,60,'')"));
    q.addBindValue(knowledgeId);
    q.addBindValue(completedAt);
    q.addBindValue(completedAt);
    QVERIFY(q.exec());
}

void TestMastery::noEvidenceIsUncertainWithPrior()
{
    const qint64 subjectId = newSubject(QStringLiteral("掌握-无证据"));
    const qint64 id = addKnowledge(subjectId, QStringLiteral("从未接触"));
    QVERIFY(id > 0);

    domain::MasteryResult result;
    QVERIFY(m_service->compute(subjectId, QDate(2026, 5, 10), domain::MasteryOptions(),
                               &result).isOk());
    QCOMPARE(result.scores.size(), 1);
    const domain::MasteryScore &score = result.scores.first();
    QCOMPARE(score.score, 0.5);
    QCOMPARE(score.confidence, 0.0);
    QVERIFY(score.uncertain);
    QCOMPARE(score.level, QStringLiteral("证据不足"));
    QCOMPARE(score.sampleCount, 0);
    QCOMPARE(result.uncertainCount, 1);
    QCOMPARE(result.averageScore, 0.0); // 无样本不编平均分
    QVERIFY(result.summary.contains(QStringLiteral("证据不足")));
}

void TestMastery::perfectQuizIsHighButShrunk()
{
    const qint64 subjectId = newSubject(QStringLiteral("掌握-全对"));
    const qint64 id = addKnowledge(subjectId, QStringLiteral("全对知识点"));
    const qint64 question = addQuestion(subjectId, id);
    QVERIFY(id > 0 && question > 0);
    addAttempts(question, 5, 0, QStringLiteral("2026-05-09T10:00:00.000Z"));

    domain::MasteryResult result;
    QVERIFY(m_service->compute(subjectId, QDate(2026, 5, 10), domain::MasteryOptions(),
                               &result).isOk());
    const domain::MasteryScore &score = result.scores.first();
    QVERIFY2(score.score > 0.75 && score.score < 0.9,
             qPrintable(QString::number(score.score)));
    QVERIFY(!score.uncertain);
    QCOMPARE(score.level, QStringLiteral("熟练"));
    QVERIFY2(score.confidence > 0.4, qPrintable(QString::number(score.confidence)));
    QCOMPARE(score.components.size(), 3);
}

void TestMastery::twoCorrectStillUncertain()
{
    const qint64 subjectId = newSubject(QStringLiteral("掌握-样本少"));
    const qint64 id = addKnowledge(subjectId, QStringLiteral("两次全对"));
    const qint64 question = addQuestion(subjectId, id);
    addAttempts(question, 2, 0, QStringLiteral("2026-05-09T10:00:00.000Z"));

    domain::MasteryResult result;
    QVERIFY(m_service->compute(subjectId, QDate(2026, 5, 10), domain::MasteryOptions(),
                               &result).isOk());
    const domain::MasteryScore &score = result.scores.first();
    QVERIFY(score.uncertain);
    QVERIFY(score.confidence <= 0.6);
    QCOMPARE(score.level, QStringLiteral("证据不足"));
    QVERIFY2(score.explanation.contains(QStringLiteral("答题证据不足")),
             qPrintable(score.explanation));
}

void TestMastery::recentFailuresPullScoreDown()
{
    const qint64 subjectId = newSubject(QStringLiteral("掌握-近期"));
    const qint64 good = addKnowledge(subjectId, QStringLiteral("稳定正确"));
    const qint64 falling = addKnowledge(subjectId, QStringLiteral("近期错多"));
    const qint64 q1 = addQuestion(subjectId, good);
    const qint64 q2 = addQuestion(subjectId, falling);
    addAttempts(q1, 6, 0, QStringLiteral("2026-05-09T10:00:00.000Z"));
    // 前 2 次对、后 4 次错：累计正确率与「近期全对」差别不大，但近期表现应拉低
    addAttempts(q2, 2, 4, QStringLiteral("2026-05-09T10:00:00.000Z"));
    // 时间顺序：同一时间戳时 id 升序决定先后（前 2 对，后 4 错）

    domain::MasteryResult result;
    QVERIFY(m_service->compute(subjectId, QDate(2026, 5, 10), domain::MasteryOptions(),
                               &result).isOk());
    QCOMPARE(result.scores.size(), 2);
    const domain::MasteryScore &a = result.scores.at(0);
    const domain::MasteryScore &b = result.scores.at(1);
    QCOMPARE(a.knowledgeId, good);
    QCOMPARE(b.knowledgeId, falling);
    QVERIFY2(a.score > b.score, qPrintable(QStringLiteral("%1 vs %2").arg(a.score).arg(b.score)));
}

void TestMastery::reviewsAloneDoNotMakeItCertain()
{
    const qint64 subjectId = newSubject(QStringLiteral("掌握-只复习"));
    const qint64 id = addKnowledge(subjectId, QStringLiteral("只复习没测验"));
    addReviews(id, 6, 5, QStringLiteral("2026-05-09T10:00:00.000Z"));

    domain::MasteryResult result;
    QVERIFY(m_service->compute(subjectId, QDate(2026, 5, 10), domain::MasteryOptions(),
                               &result).isOk());
    const domain::MasteryScore &score = result.scores.first();
    QVERIFY(score.uncertain); // 记忆调度 ≠ 理解
    QCOMPARE(score.quizAttempts, 0);
    QCOMPARE(score.reviewCount, 6);
    QVERIFY2(score.explanation.contains(QStringLiteral("复习次数不能替代答题证据")),
             qPrintable(score.explanation));
}

void TestMastery::highQualityReviewsRaiseScore()
{
    const qint64 subjectId = newSubject(QStringLiteral("掌握-复习加分"));
    const qint64 weak = addKnowledge(subjectId, QStringLiteral("没复习"));
    const qint64 strong = addKnowledge(subjectId, QStringLiteral("复习很好"));
    const qint64 q1 = addQuestion(subjectId, weak);
    const qint64 q2 = addQuestion(subjectId, strong);
    addAttempts(q1, 4, 2, QStringLiteral("2026-05-09T10:00:00.000Z"));
    addAttempts(q2, 4, 2, QStringLiteral("2026-05-09T10:00:00.000Z"));
    addReviews(strong, 4, 5, QStringLiteral("2026-05-09T11:00:00.000Z"));

    domain::MasteryResult result;
    QVERIFY(m_service->compute(subjectId, QDate(2026, 5, 10), domain::MasteryOptions(),
                               &result).isOk());
    // 排序按 score 升序 → weak 在前
    QCOMPARE(result.scores.first().knowledgeId, weak);
    QVERIFY(result.scores.at(1).score > result.scores.first().score);
}

void TestMastery::staleActivityDecaysTowardPrior()
{
    domain::MasteryEvidence fresh;
    fresh.knowledgeId = 1;
    fresh.quizAttempts = 10;
    fresh.quizCorrect = 10;
    fresh.quizResults = QList<int>(10, 1);
    fresh.daysSinceLastActivity = 1;

    domain::MasteryEvidence stale = fresh;
    stale.knowledgeId = 2;
    stale.daysSinceLastActivity = 120;

    domain::MasteryOptions options;
    const domain::MasteryScore a = infra::MasteryCalculator::compute(fresh, options);
    const domain::MasteryScore b = infra::MasteryCalculator::compute(stale, options);
    QVERIFY(a.score > b.score);
    QVERIFY2(b.score > 0.5 && b.score < 0.6, qPrintable(QString::number(b.score)));
    QVERIFY2(b.explanation.contains(QStringLiteral("未活动")), qPrintable(b.explanation));
}

void TestMastery::confidenceGrowsWithSamples()
{
    domain::MasteryEvidence small;
    small.quizAttempts = 1;
    small.quizCorrect = 1;
    small.quizResults = QList<int>{1};
    small.daysSinceLastActivity = 0;

    domain::MasteryEvidence large = small;
    large.quizAttempts = 12;
    large.quizCorrect = 12;
    large.quizResults = QList<int>(12, 1);

    const domain::MasteryOptions options;
    const domain::MasteryScore a = infra::MasteryCalculator::compute(small, options);
    const domain::MasteryScore b = infra::MasteryCalculator::compute(large, options);
    QVERIFY(b.confidence > a.confidence);
    QVERIFY2(b.confidence >= 0.75, qPrintable(QString::number(b.confidence)));
}

void TestMastery::levelLabelsAreMonotonic()
{
    QCOMPARE(infra::MasteryCalculator::levelFor(0.2, false), QStringLiteral("薄弱"));
    QCOMPARE(infra::MasteryCalculator::levelFor(0.45, false), QStringLiteral("不稳"));
    QCOMPARE(infra::MasteryCalculator::levelFor(0.6, false), QStringLiteral("巩固中"));
    QCOMPARE(infra::MasteryCalculator::levelFor(0.8, false), QStringLiteral("熟练"));
    QCOMPARE(infra::MasteryCalculator::levelFor(0.95, false), QStringLiteral("稳定"));
    QCOMPARE(infra::MasteryCalculator::levelFor(0.95, true), QStringLiteral("证据不足"));
}

void TestMastery::computePersistsAndIsIdempotent()
{
    const qint64 subjectId = newSubject(QStringLiteral("掌握-幂等"));
    const qint64 id = addKnowledge(subjectId, QStringLiteral("幂等知识点"));
    const qint64 question = addQuestion(subjectId, id);
    addAttempts(question, 4, 1, QStringLiteral("2026-05-09T10:00:00.000Z"));

    domain::MasteryResult first;
    QVERIFY(m_service->compute(subjectId, QDate(2026, 5, 10), domain::MasteryOptions(),
                               &first).isOk());
    domain::MasteryResult second;
    QVERIFY(m_service->compute(subjectId, QDate(2026, 5, 10), domain::MasteryOptions(),
                               &second).isOk());
    QCOMPARE(first.scores.first().score, second.scores.first().score);

    QSqlQuery count(m_db->connection());
    count.prepare(QStringLiteral("SELECT COUNT(*) FROM knowledge_mastery WHERE knowledge_id = ?"));
    count.addBindValue(id);
    QVERIFY(count.exec() && count.next());
    QCOMPARE(count.value(0).toInt(), 1);

    domain::MasteryScore stored;
    bool found = false;
    QVERIFY(m_service->find(id, &stored, &found).isOk());
    QVERIFY(found);
    QCOMPARE(stored.components.size(), 3);
    QVERIFY(stored.algorithmVersion.startsWith(QStringLiteral("b07-mastery")));
}

void TestMastery::candidateAndArchivedAreExcluded()
{
    const qint64 subjectId = newSubject(QStringLiteral("掌握-范围"));
    QVERIFY(addKnowledge(subjectId, QStringLiteral("已确认")) > 0);
    QVERIFY(addKnowledge(subjectId, QStringLiteral("候选"), QStringLiteral("candidate")) > 0);
    QVERIFY(addKnowledge(subjectId, QStringLiteral("归档"), QStringLiteral("archived")) > 0);

    domain::MasteryResult result;
    QVERIFY(m_service->compute(subjectId, QDate(2026, 5, 10), domain::MasteryOptions(),
                               &result).isOk());
    QCOMPARE(result.scores.size(), 1);
    QCOMPARE(result.scores.first().knowledgeName, QStringLiteral("已确认"));
}

void TestMastery::crossSubjectIsolation()
{
    const qint64 first = newSubject(QStringLiteral("掌握-主题甲"));
    const qint64 second = newSubject(QStringLiteral("掌握-主题乙"));
    const qint64 idA = addKnowledge(first, QStringLiteral("甲知识点"));
    const qint64 idB = addKnowledge(second, QStringLiteral("乙知识点"));
    const qint64 question = addQuestion(first, idA);
    addAttempts(question, 5, 0, QStringLiteral("2026-05-09T10:00:00.000Z"));

    domain::MasteryResult resultA;
    domain::MasteryResult resultB;
    QVERIFY(m_service->compute(first, QDate(2026, 5, 10), domain::MasteryOptions(),
                               &resultA).isOk());
    QVERIFY(m_service->compute(second, QDate(2026, 5, 10), domain::MasteryOptions(),
                               &resultB).isOk());
    QCOMPARE(resultA.scores.first().knowledgeId, idA);
    QCOMPARE(resultB.scores.first().knowledgeId, idB);
    QVERIFY(resultB.scores.first().uncertain);
    QVERIFY(resultB.scores.first().quizAttempts == 0);
}

void TestMastery::findMissingAndInvalidSubject()
{
    domain::MasteryScore score;
    bool found = true;
    QVERIFY(m_service->find(999999, &score, &found).isOk());
    QVERIFY(!found);

    QCOMPARE(m_service->compute(0, QDate(2026, 5, 10), domain::MasteryOptions(), nullptr).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(m_service->compute(999999, QDate(2026, 5, 10), domain::MasteryOptions(),
                                nullptr).code(),
             domain::ErrorCode::NotFound);
    QCOMPARE(m_service->compute(1, QDate(), domain::MasteryOptions(), nullptr).code(),
             domain::ErrorCode::InvalidArgument);
}

void TestMastery::weakPointsAreOrderedAndLimited()
{
    const qint64 subjectId = newSubject(QStringLiteral("掌握-薄弱"));
    const qint64 worst = addKnowledge(subjectId, QStringLiteral("最弱"));
    const qint64 middle = addKnowledge(subjectId, QStringLiteral("较弱"));
    const qint64 good = addKnowledge(subjectId, QStringLiteral("较好"));
    const qint64 qWorst = addQuestion(subjectId, worst);
    const qint64 qMiddle = addQuestion(subjectId, middle);
    const qint64 qGood = addQuestion(subjectId, good);
    addAttempts(qWorst, 0, 5, QStringLiteral("2026-05-09T10:00:00.000Z"));
    addAttempts(qMiddle, 2, 4, QStringLiteral("2026-05-09T10:00:00.000Z"));
    addAttempts(qGood, 6, 0, QStringLiteral("2026-05-09T10:00:00.000Z"));

    domain::MasteryResult result;
    QVERIFY(m_service->compute(subjectId, QDate(2026, 5, 10), domain::MasteryOptions(),
                               &result).isOk());
    QList<domain::MasteryScore> weak;
    QVERIFY(m_service->weakPoints(subjectId, 10, &weak).isOk());
    QCOMPARE(weak.size(), 2);
    QCOMPARE(weak.first().knowledgeId, worst);
    QCOMPARE(weak.at(1).knowledgeId, middle);

    QList<domain::MasteryScore> limited;
    QVERIFY(m_service->weakPoints(subjectId, 1, &limited).isOk());
    QCOMPARE(limited.size(), 1);
    QCOMPARE(limited.first().knowledgeId, worst);
}

void TestMastery::stateSurvivesReload()
{
    const qint64 subjectId = newSubject(QStringLiteral("掌握-重启"));
    const qint64 id = addKnowledge(subjectId, QStringLiteral("重启知识点"));
    const qint64 question = addQuestion(subjectId, id);
    addAttempts(question, 5, 0, QStringLiteral("2026-05-09T10:00:00.000Z"));
    addStudy(id, QStringLiteral("2026-05-09T11:00:00.000Z"));

    domain::MasteryResult result;
    QVERIFY(m_service->compute(subjectId, QDate(2026, 5, 10), domain::MasteryOptions(),
                               &result).isOk());

    application::MasteryService reopened(*m_db);
    domain::MasteryScore stored;
    bool found = false;
    QVERIFY(reopened.find(id, &stored, &found).isOk());
    QVERIFY(found);
    QCOMPARE(stored.score, result.scores.first().score);
    QCOMPARE(stored.studyCount, 1);
    QCOMPARE(stored.quizAttempts, 5);
    QCOMPARE(stored.daysSinceLastActivity, 1);
}

QTEST_MAIN(TestMastery)
#include "test_mastery.moc"
