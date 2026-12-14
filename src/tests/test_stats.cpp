#include <QtTest/QtTest>

#include <QTemporaryDir>
#include <memory>

#include "Application/QuizService.h"
#include "Application/StatsService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Domain/Question.h"
#include "Infrastructure/Database.h"

using namespace kf;

class TestStats : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void wrongQuestionsAggregated();
    void summaryAggregates();
    void emptySubjectReturnsZero();

private:
    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::SubjectService> m_subjects;
    std::unique_ptr<application::QuizService> m_quiz;
    std::unique_ptr<application::StatsService> m_stats;
    qint64 m_sid = 0;
};

void TestStats::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>();
    m_db->open(m_dir.path() + "/stats-test.db");
    m_subjects = std::make_unique<application::SubjectService>(*m_db);
    m_quiz = std::make_unique<application::QuizService>(*m_db);
    m_stats = std::make_unique<application::StatsService>(*m_db);
    m_subjects->create("StatsSubj", "", "", &m_sid);

    // 建 3 题
    for (int i = 1; i <= 3; ++i)
    {
        domain::Question q;
        q.subjectId = m_sid;
        q.questionType = domain::QuestionType::Single;
        q.content = QStringLiteral("Q%1").arg(i);
        // answerData 按 Domain/Question.h 的 JSON 契约构造：单选 = 选项下标
        q.answerData = QStringLiteral(R"({"options":["甲","乙"],"answer":0})");
        q.verificationStatus = "verified";
        m_quiz->createQuestion(q, nullptr);
    }

    // 模拟答题：Q1 答对（下标 0），Q2 答错 2 次，Q3 答错 1 次（下标 1 = 错）
    m_quiz->submitAnswer("s1", 1, "0", 5, nullptr);  // ✓
    m_quiz->submitAnswer("s2", 2, "1", 5, nullptr);   // ✗
    m_quiz->submitAnswer("s3", 2, "1", 5, nullptr);  // ✗ (错题计数+1)
    m_quiz->submitAnswer("s4", 3, "1", 5, nullptr);   // ✗
}

void TestStats::wrongQuestionsAggregated()
{
    QList<domain::WrongQuestion> list;
    QVERIFY(m_stats->wrongQuestions(m_sid, &list).isOk());
    QVERIFY(list.size() >= 2); // Q2 和 Q3 是错题
}

void TestStats::summaryAggregates()
{
    domain::StatsSummary s;
    QVERIFY(m_stats->summary(m_sid, &s).isOk());
    QCOMPARE(s.totalQuestions, 3);
    QCOMPARE(s.totalAttempts, 4);
    QCOMPARE(s.totalAnswered, 1);
    QCOMPARE(s.wrongCount, 2);
    QVERIFY(s.accuracy > 0.0);  // 25%
}

void TestStats::emptySubjectReturnsZero()
{
    qint64 emptySid = 0;
    m_subjects->create("EmptyStats", "", "", &emptySid);
    domain::StatsSummary s;
    QVERIFY(m_stats->summary(emptySid, &s).isOk());
    QCOMPARE(s.totalQuestions, 0);
    QCOMPARE(s.totalAttempts, 0);
}

QTEST_MAIN(TestStats)
#include "test_stats.moc"
