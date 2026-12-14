#include <QtTest/QtTest>

#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <memory>

#include "Application/ReviewService.h"
#include "Domain/AppPaths.h"
#include "Domain/Review.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/Sm2Scheduler.h"

using namespace kf;

/**
 * @brief B06 SM-2 复习引擎测试。
 *
 * 验收口径：
 *  1. 首次复习 1 天、第二次 6 天、之后按 EF 增长；
 *  2. 评分 < 3 必须归零间隔并累计遗忘次数，但 EF 仍按下调公式更新且有 1.3 下限；
 *  3. 间隔有上限；跨月/闰日按日历计算，不做 30 天近似；
 *  4. 评分写流水与状态必须同一事务；试算不得落库；
 *  5. 到期队列只含已确认且真到期的知识点，逾期天数可解释。
 */
class TestReview : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void firstSuccessSchedulesOneDay();
    void secondSuccessSchedulesSixDays();
    void thirdSuccessUsesEaseFactor();
    void perfectScoreRaisesEase();
    void hardScoreLowersEaseButStillSchedules();
    void failureResetsIntervalAndCountsLapse();
    void easeFactorHasFloor();
    void intervalIsCapped();
    void leapDayAndMonthBoundary();
    void invalidQualityAndDateAreRejected();
    void previewDoesNotPersist();
    void gradeWritesRecordAndState();
    void gradeWithoutEnrollCreatesInitialState();
    void candidateCannotBeReviewed();
    void dueQueueFiltersAndOrders();
    void enrollIsIdempotent();
    void statsAreHonestWhenEmpty();
    void stateSurvivesReload();

private:
    qint64 newSubject(const QString &name);
    qint64 addKnowledge(qint64 subjectId, const QString &name,
                        const QString &status = QStringLiteral("confirmed"));

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::ReviewService> m_service;
};

void TestReview::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>(QStringLiteral("kf-review-test"));
    QVERIFY2(m_db->open(m_dir.path() + QStringLiteral("/review-test.db")).isOk(),
             "test database must open");
    QCOMPARE(m_db->schemaVersion(), 14);
    m_service = std::make_unique<application::ReviewService>(*m_db);
}

qint64 TestReview::newSubject(const QString &name)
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

qint64 TestReview::addKnowledge(qint64 subjectId, const QString &name, const QString &status)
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

void TestReview::firstSuccessSchedulesOneDay()
{
    domain::ReviewState state;
    state.easeFactor = 2.5;
    domain::Sm2Outcome outcome;
    QVERIFY(infra::Sm2Scheduler::next(state, 4, QDate(2026, 5, 10), domain::Sm2Options(),
                                      &outcome).isOk());
    QCOMPARE(outcome.state.repetition, 1);
    QCOMPARE(outcome.state.intervalDays, 1);
    QCOMPARE(outcome.intervalBefore, 0);
    QCOMPARE(outcome.intervalAfter, 1);
    QCOMPARE(outcome.state.dueDate, QStringLiteral("2026-05-11"));
    QVERIFY(qAbs(outcome.state.easeFactor - 2.5) < 1e-9); // q=4 的 delta 为 0
    QVERIFY2(outcome.explanation.contains(QStringLiteral("间隔 0 → 1 天")),
             qPrintable(outcome.explanation));
}

void TestReview::secondSuccessSchedulesSixDays()
{
    domain::ReviewState state;
    state.repetition = 1;
    state.intervalDays = 1;
    state.easeFactor = 2.5;
    domain::Sm2Outcome outcome;
    QVERIFY(infra::Sm2Scheduler::next(state, 5, QDate(2026, 5, 11), domain::Sm2Options(),
                                      &outcome).isOk());
    QCOMPARE(outcome.state.repetition, 2);
    QCOMPARE(outcome.state.intervalDays, 6);
    QCOMPARE(outcome.state.dueDate, QStringLiteral("2026-05-17"));
    QVERIFY(qAbs(outcome.state.easeFactor - 2.6) < 1e-9);
}

void TestReview::thirdSuccessUsesEaseFactor()
{
    domain::ReviewState state;
    state.repetition = 2;
    state.intervalDays = 6;
    state.easeFactor = 2.5;
    domain::Sm2Outcome outcome;
    QVERIFY(infra::Sm2Scheduler::next(state, 4, QDate(2026, 5, 17), domain::Sm2Options(),
                                      &outcome).isOk());
    QCOMPARE(outcome.state.repetition, 3);
    QCOMPARE(outcome.state.intervalDays, 15); // round(6 × 2.5)
    QCOMPARE(outcome.state.dueDate, QStringLiteral("2026-06-01"));
}

void TestReview::perfectScoreRaisesEase()
{
    domain::ReviewState state;
    state.easeFactor = 2.5;
    domain::Sm2Outcome outcome;
    QVERIFY(infra::Sm2Scheduler::next(state, 5, QDate(2026, 5, 10), domain::Sm2Options(),
                                      &outcome).isOk());
    QVERIFY(outcome.easeBefore == 2.5);
    QVERIFY(qAbs(outcome.easeAfter - 2.6) < 1e-9);
}

void TestReview::hardScoreLowersEaseButStillSchedules()
{
    domain::ReviewState state;
    state.easeFactor = 2.5;
    domain::Sm2Outcome outcome;
    QVERIFY(infra::Sm2Scheduler::next(state, 3, QDate(2026, 5, 10), domain::Sm2Options(),
                                      &outcome).isOk());
    QVERIFY(qAbs(outcome.easeAfter - 2.36) < 1e-9);
    QCOMPARE(outcome.state.repetition, 1);
    QCOMPARE(outcome.state.intervalDays, 1);
    QVERIFY(!outcome.reset);
}

void TestReview::failureResetsIntervalAndCountsLapse()
{
    domain::ReviewState state;
    state.repetition = 3;
    state.intervalDays = 15;
    state.easeFactor = 2.5;
    state.lapses = 2;
    domain::Sm2Outcome outcome;
    QVERIFY(infra::Sm2Scheduler::next(state, 2, QDate(2026, 6, 1), domain::Sm2Options(),
                                      &outcome).isOk());
    QCOMPARE(outcome.state.repetition, 0);
    QCOMPARE(outcome.state.intervalDays, 1);
    QCOMPARE(outcome.state.lapses, 3);
    QCOMPARE(outcome.state.dueDate, QStringLiteral("2026-06-02"));
    QVERIFY(outcome.reset);
    QVERIFY(qAbs(outcome.easeAfter - 2.18) < 1e-9);
}

void TestReview::easeFactorHasFloor()
{
    domain::ReviewState state;
    state.easeFactor = 1.35;
    domain::Sm2Outcome outcome;
    QVERIFY(infra::Sm2Scheduler::next(state, 0, QDate(2026, 6, 1), domain::Sm2Options(),
                                      &outcome).isOk());
    QCOMPARE(outcome.easeAfter, 1.3);
    QVERIFY(outcome.state.easeFactor >= 1.3);
}

void TestReview::intervalIsCapped()
{
    domain::ReviewState state;
    state.repetition = 6;
    state.intervalDays = 300;
    state.easeFactor = 2.5;
    domain::Sm2Options options;
    options.maxIntervalDays = 365;
    domain::Sm2Outcome outcome;
    QVERIFY(infra::Sm2Scheduler::next(state, 4, QDate(2026, 1, 1), options, &outcome).isOk());
    QCOMPARE(outcome.intervalAfter, 365);
    QCOMPARE(outcome.state.dueDate, QStringLiteral("2027-01-01"));
}

void TestReview::leapDayAndMonthBoundary()
{
    domain::Sm2Options options;
    domain::ReviewState state;
    domain::Sm2Outcome outcome;
    // 2028 是闰年：02-28 + 1 天 = 02-29
    QVERIFY(infra::Sm2Scheduler::next(state, 4, QDate(2028, 2, 28), options, &outcome).isOk());
    QCOMPARE(outcome.state.dueDate, QStringLiteral("2028-02-29"));

    // 02-28 + 6 天 = 03-05（不是 03-06）
    domain::ReviewState second;
    second.repetition = 1;
    second.intervalDays = 1;
    QVERIFY(infra::Sm2Scheduler::next(second, 4, QDate(2028, 2, 28), options, &outcome).isOk());
    QCOMPARE(outcome.state.dueDate, QStringLiteral("2028-03-05"));
}

void TestReview::invalidQualityAndDateAreRejected()
{
    domain::ReviewState state;
    domain::Sm2Outcome outcome;
    QCOMPARE(infra::Sm2Scheduler::next(state, -1, QDate(2026, 1, 1), domain::Sm2Options(),
                                       &outcome).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(infra::Sm2Scheduler::next(state, 6, QDate(2026, 1, 1), domain::Sm2Options(),
                                       &outcome).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(infra::Sm2Scheduler::next(state, 4, QDate(), domain::Sm2Options(), &outcome).code(),
             domain::ErrorCode::InvalidArgument);
}

void TestReview::previewDoesNotPersist()
{
    const qint64 subjectId = newSubject(QStringLiteral("复习-试算"));
    const qint64 knowledgeId = addKnowledge(subjectId, QStringLiteral("试算知识点"));
    QVERIFY(knowledgeId > 0);

    domain::Sm2Outcome outcome;
    QVERIFY(m_service->preview(knowledgeId, 5, QDate(2026, 5, 10), &outcome).isOk());
    QCOMPARE(outcome.state.dueDate, QStringLiteral("2026-05-11"));
    domain::ReviewState stored;
    bool found = true;
    QVERIFY(m_service->state(knowledgeId, &stored, &found).isOk());
    QVERIFY2(!found, "试算不得写库");
}

void TestReview::gradeWritesRecordAndState()
{
    const qint64 subjectId = newSubject(QStringLiteral("复习-写入"));
    const qint64 knowledgeId = addKnowledge(subjectId, QStringLiteral("写入知识点"));
    QVERIFY(knowledgeId > 0);

    domain::Sm2Outcome outcome;
    QVERIFY(m_service->grade(knowledgeId, 5, QDate(2026, 5, 10), &outcome).isOk());
    QCOMPARE(outcome.state.repetition, 1);
    QCOMPARE(outcome.state.intervalDays, 1);
    QCOMPARE(outcome.state.lastReviewedAt.isEmpty(), false);

    domain::ReviewState stored;
    bool found = false;
    QVERIFY(m_service->state(knowledgeId, &stored, &found).isOk());
    QVERIFY(found);
    QCOMPARE(stored.dueDate, QStringLiteral("2026-05-11"));
    QCOMPARE(stored.subjectId, subjectId);
    QVERIFY(stored.algorithmVersion.startsWith(QStringLiteral("b06-sm2")));

    QSqlQuery count(m_db->connection());
    count.prepare(QStringLiteral("SELECT COUNT(*), quality FROM review_records "
                                 "WHERE knowledge_id = ? GROUP BY quality"));
    count.addBindValue(knowledgeId);
    QVERIFY(count.exec());
    QVERIFY(count.next());
    QCOMPARE(count.value(0).toInt(), 1);
    QCOMPARE(count.value(1).toInt(), 5);
}

void TestReview::gradeWithoutEnrollCreatesInitialState()
{
    const qint64 subjectId = newSubject(QStringLiteral("复习-未登记"));
    const qint64 knowledgeId = addKnowledge(subjectId, QStringLiteral("未登记知识点"));
    QVERIFY(knowledgeId > 0);

    domain::Sm2Outcome outcome;
    QVERIFY(m_service->grade(knowledgeId, 3, QDate(2026, 5, 10), &outcome).isOk());
    QCOMPARE(outcome.intervalBefore, 0);
    QCOMPARE(outcome.state.repetition, 1);

    domain::ReviewState stored;
    bool found = false;
    QVERIFY(m_service->state(knowledgeId, &stored, &found).isOk());
    QVERIFY(found);
    QCOMPARE(stored.lapses, 0);
}

void TestReview::candidateCannotBeReviewed()
{
    const qint64 subjectId = newSubject(QStringLiteral("复习-候选"));
    const qint64 candidate = addKnowledge(subjectId, QStringLiteral("候选点"),
                                          QStringLiteral("candidate"));
    QVERIFY(candidate > 0);
    domain::Sm2Outcome outcome;
    QCOMPARE(m_service->grade(candidate, 4, QDate(2026, 5, 10), &outcome).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(m_service->preview(candidate, 4, QDate(2026, 5, 10), &outcome).code(),
             domain::ErrorCode::InvalidArgument);
    QCOMPARE(m_service->grade(999999, 4, QDate(2026, 5, 10), &outcome).code(),
             domain::ErrorCode::NotFound);
}

void TestReview::dueQueueFiltersAndOrders()
{
    const qint64 subjectId = newSubject(QStringLiteral("复习-队列"));
    const qint64 a = addKnowledge(subjectId, QStringLiteral("到期甲"));
    const qint64 b = addKnowledge(subjectId, QStringLiteral("到期乙"));
    const qint64 future = addKnowledge(subjectId, QStringLiteral("未到期"));
    const qint64 archived = addKnowledge(subjectId, QStringLiteral("已归档"),
                                         QStringLiteral("archived"));
    QVERIFY(a > 0 && b > 0 && future > 0 && archived > 0);

    const QDate today(2026, 5, 10);
    int created = 0;
    QVERIFY(m_service->enroll(subjectId, today.addDays(3), &created).isOk());
    QCOMPARE(created, 3); // archived 不登记

    QSqlQuery adjustA(m_db->connection());
    adjustA.prepare(QStringLiteral("UPDATE review_states SET due_date = ? WHERE knowledge_id = ?"));
    adjustA.addBindValue(QStringLiteral("2026-05-08"));
    adjustA.addBindValue(a);
    QVERIFY(adjustA.exec());
    QSqlQuery adjustB(m_db->connection());
    adjustB.prepare(QStringLiteral("UPDATE review_states SET due_date = ? WHERE knowledge_id = ?"));
    adjustB.addBindValue(QStringLiteral("2026-05-10"));
    adjustB.addBindValue(b);
    QVERIFY(adjustB.exec());

    QList<domain::ReviewQueueItem> queue;
    QVERIFY(m_service->dueQueue(subjectId, today, 10, &queue).isOk());
    QCOMPARE(queue.size(), 2);
    QCOMPARE(queue.first().knowledgeId, a);       // 逾期最久排最前
    QCOMPARE(queue.first().overdueDays, 2);
    QCOMPARE(queue.at(1).knowledgeId, b);
    QCOMPARE(queue.at(1).overdueDays, 0);

    int dueCount = 0;
    QVERIFY(m_service->dueCount(subjectId, today, &dueCount).isOk());
    QCOMPARE(dueCount, 2);

    QList<domain::ReviewQueueItem> limited;
    QVERIFY(m_service->dueQueue(subjectId, today, 1, &limited).isOk());
    QCOMPARE(limited.size(), 1);
    QCOMPARE(limited.first().knowledgeId, a);
}

void TestReview::enrollIsIdempotent()
{
    const qint64 subjectId = newSubject(QStringLiteral("复习-幂等"));
    QVERIFY(addKnowledge(subjectId, QStringLiteral("甲")) > 0);
    QVERIFY(addKnowledge(subjectId, QStringLiteral("乙")) > 0);
    int created = 0;
    QVERIFY(m_service->enroll(subjectId, QDate(2026, 5, 10), &created).isOk());
    QCOMPARE(created, 2);
    QVERIFY(m_service->enroll(subjectId, QDate(2026, 5, 10), &created).isOk());
    QCOMPARE(created, 0);
}

void TestReview::statsAreHonestWhenEmpty()
{
    const qint64 subjectId = newSubject(QStringLiteral("复习-空统计"));
    domain::ReviewStats stats;
    QVERIFY(m_service->stats(subjectId, QDate(2026, 5, 10), &stats).isOk());
    QCOMPARE(stats.stateCount, 0);
    QCOMPARE(stats.reviewCount, 0);
    QCOMPARE(stats.averageEase, 0.0); // 没有样本就不编一个 2.5
    QCOMPARE(stats.averageIntervalDays, 0.0);
}

void TestReview::stateSurvivesReload()
{
    const qint64 subjectId = newSubject(QStringLiteral("复习-重启"));
    const qint64 knowledgeId = addKnowledge(subjectId, QStringLiteral("重启知识点"));
    QVERIFY(knowledgeId > 0);
    domain::Sm2Outcome outcome;
    QVERIFY(m_service->grade(knowledgeId, 5, QDate(2026, 5, 10), &outcome).isOk());
    QVERIFY(m_service->grade(knowledgeId, 5, QDate(2026, 5, 11), &outcome).isOk());
    QCOMPARE(outcome.state.repetition, 2);
    QCOMPARE(outcome.state.intervalDays, 6);

    application::ReviewService reopened(*m_db);
    domain::ReviewState stored;
    bool found = false;
    QVERIFY(reopened.state(knowledgeId, &stored, &found).isOk());
    QVERIFY(found);
    QCOMPARE(stored.repetition, 2);
    QCOMPARE(stored.dueDate, QStringLiteral("2026-05-17"));
    QVERIFY(qAbs(stored.easeFactor - 2.7) < 1e-9); // 两次 q=5，各 +0.1
}

QTEST_MAIN(TestReview)
#include "test_review.moc"
