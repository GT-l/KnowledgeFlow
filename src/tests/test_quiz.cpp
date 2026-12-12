#include <QtTest/QtTest>

#include <QTemporaryDir>
#include <memory>

#include "Application/QuizService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Domain/Question.h"
#include "Infrastructure/Database.h"

using namespace kf;

class TestQuiz : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void createAndFindQuestion();
    void listBySubject();
    void composeQuizRandomSelection();
    void submitCorrectAnswer();
    void submitWrongAnswer();
    void multipleChoiceGrading();
    void sessionAggregation();
    void sessionIdempotentPerQuestion();
    void noVerifiedQuestionsReturnsHint();
    void deleteCascades();

private:
    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::SubjectService> m_subjects;
    std::unique_ptr<application::QuizService> m_service;
    qint64 m_subjectId = 0;
};

void TestQuiz::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>();
    QVERIFY(m_db->open(m_dir.path() + "/quiz-test.db").isOk());
    m_subjects = std::make_unique<application::SubjectService>(*m_db);
    m_service = std::make_unique<application::QuizService>(*m_db);
    m_subjects->create("QuizSubj", "", "", &m_subjectId);
}

void TestQuiz::createAndFindQuestion()
{
    domain::Question q;
    q.subjectId = m_subjectId;
    q.questionType = domain::QuestionType::Single;
    q.content = QStringLiteral("2+2=?");
    q.answerData = QStringLiteral("4");
    q.difficulty = 1;
    q.verificationStatus = QStringLiteral("verified");

    qint64 id = 0;
    auto err = m_service->createQuestion(q, &id);
    QVERIFY(err.isOk());
    QVERIFY(id > 0);

    domain::Question fetched;
    QVERIFY(m_service->findQuestion(id, &fetched).isOk());
    QCOMPARE(fetched.content, QStringLiteral("2+2=?"));
    QCOMPARE(fetched.answerData, QStringLiteral("4"));
}

void TestQuiz::listBySubject()
{
    // 再加 2 题
    for (int i = 0; i < 2; ++i)
    {
        domain::Question q;
        q.subjectId = m_subjectId;
        q.questionType = domain::QuestionType::TrueFalse;
        q.content = QStringLiteral("Q%1").arg(i);
        q.answerData = QStringLiteral("true");
        q.verificationStatus = QStringLiteral("verified");
        m_service->createQuestion(q, nullptr);
    }

    QList<domain::Question> list;
    QVERIFY(m_service->listBySubject(m_subjectId, &list).isOk());
    QVERIFY(list.size() >= 3);
}

void TestQuiz::composeQuizRandomSelection()
{
    // 已有 3 题
    QString sessionId;
    QList<domain::Question> questions;
    QVERIFY(m_service->composeQuiz(m_subjectId, 2, &sessionId, &questions).isOk());
    QVERIFY(!sessionId.isEmpty());
    QCOMPARE(questions.size(), 2);
}

void TestQuiz::submitCorrectAnswer()
{
    domain::Question q;
    q.subjectId = m_subjectId;
    q.questionType = domain::QuestionType::Single;
    q.content = QStringLiteral("Capital of France?");
    q.answerData = QStringLiteral("Paris");
    q.difficulty = 1;
    q.verificationStatus = QStringLiteral("verified");
    qint64 id = 0;
    m_service->createQuestion(q, &id);

    QString sid = "sess-correct";
    domain::QuestionRecord rec;
    QVERIFY(m_service->submitAnswer(sid, id, QStringLiteral("Paris"), 30, &rec).isOk());
    QVERIFY(rec.isCorrect);
    QCOMPARE(rec.durationSeconds, 30);
}

void TestQuiz::submitWrongAnswer()
{
    domain::Question q;
    q.subjectId = m_subjectId;
    q.questionType = domain::QuestionType::Single;
    q.content = QStringLiteral("1+1=?");
    q.answerData = QStringLiteral("2");
    q.verificationStatus = QStringLiteral("verified");
    qint64 id = 0;
    m_service->createQuestion(q, &id);

    QString sid = "sess-wrong";
    domain::QuestionRecord rec;
    QVERIFY(m_service->submitAnswer(sid, id, QStringLiteral("3"), 10, &rec).isOk());
    QVERIFY(!rec.isCorrect);
}

void TestQuiz::multipleChoiceGrading()
{
    domain::Question q;
    q.subjectId = m_subjectId;
    q.questionType = domain::QuestionType::Multiple;
    q.content = QStringLiteral("Choose colors");
    q.answerData = QStringLiteral("red,blue");
    q.verificationStatus = QStringLiteral("verified");
    qint64 id = 0;
    m_service->createQuestion(q, &id);

    QString sid = "sess-multi";
    domain::QuestionRecord rec1;
    m_service->submitAnswer(sid, id, QStringLiteral("red,blue"), 5, &rec1);
    QVERIFY(rec1.isCorrect);

    domain::QuestionRecord rec2;
    m_service->submitAnswer(sid, id, QStringLiteral("red,green"), 5, &rec2);
    QVERIFY(!rec2.isCorrect);

    domain::QuestionRecord rec3;
    m_service->submitAnswer(sid, id, QStringLiteral("red"), 5, &rec3);
    QVERIFY(!rec3.isCorrect);
}

void TestQuiz::sessionAggregation()
{
    domain::Question q1, q2;
    q1.subjectId = q2.subjectId = m_subjectId;
    q1.questionType = q2.questionType = domain::QuestionType::Single;
    q1.content = "Q1"; q1.answerData = "A"; q1.verificationStatus = "verified";
    q2.content = "Q2"; q2.answerData = "B"; q2.verificationStatus = "verified";
    qint64 id1 = 0, id2 = 0;
    m_service->createQuestion(q1, &id1);
    m_service->createQuestion(q2, &id2);

    QString sid = "sess-agg";
    m_service->submitAnswer(sid, id1, "A", 10, nullptr);
    m_service->submitAnswer(sid, id2, "C", 20, nullptr);

    domain::QuizSession session;
    QVERIFY(m_service->getSession(sid, &session).isOk());
    QCOMPARE(session.totalQuestions, 2);
    QCOMPARE(session.correctCount, 1);
    QCOMPARE(session.totalSeconds, 30);
    QVERIFY(!session.records.isEmpty());
}

void TestQuiz::sessionIdempotentPerQuestion()
{
    domain::Question q;
    q.subjectId = m_subjectId;
    q.questionType = domain::QuestionType::Single;
    q.content = "IdemQ"; q.answerData = "X"; q.verificationStatus = "verified";
    qint64 id = 0;
    m_service->createQuestion(q, &id);

    QString sid = "sess-idem";
    m_service->submitAnswer(sid, id, "X", 5, nullptr);
    m_service->submitAnswer(sid, id, "X", 5, nullptr);
    m_service->submitAnswer(sid, id, "X", 5, nullptr);

    domain::QuizSession session;
    m_service->getSession(sid, &session);
    QCOMPARE(session.totalQuestions, 3);
}

void TestQuiz::noVerifiedQuestionsReturnsHint()
{
    qint64 newSid = 0;
    m_subjects->create("EmptyQuiz", "", "", &newSid);
    QString sid;
    QList<domain::Question> list;
    auto err = m_service->composeQuiz(newSid, 5, &sid, &list);
    QVERIFY(!err.isOk());
}

void TestQuiz::deleteCascades()
{
    domain::Question q;
    q.subjectId = m_subjectId;
    q.questionType = domain::QuestionType::Single;
    q.content = "DelQ"; q.answerData = "Y"; q.verificationStatus = "verified";
    qint64 id = 0;
    m_service->createQuestion(q, &id);

    QVERIFY(m_service->deleteQuestion(id).isOk());
    domain::Question fetched;
    QVERIFY(!m_service->findQuestion(id, &fetched).isOk());
}

QTEST_MAIN(TestQuiz)
#include "test_quiz.moc"
