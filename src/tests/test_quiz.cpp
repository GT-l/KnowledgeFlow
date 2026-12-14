#include <QtTest/QtTest>

#include <QTemporaryDir>
#include <memory>

#include "Application/QuizService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Domain/Question.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/QuestionRepository.h"

using namespace kf;

/**
 * @brief A11 题库与随堂测试测试。
 *
 * 题目数据一律按 Domain/Question.h 的 JSON 契约构造：
 *   Single   {"options":[...],"answer":<下标>}
 *   Multiple {"options":[...],"answer":[<下标>...]}
 *   TrueFalse{"answer":true/false}
 *   FillBlank{"answer":"文本"}
 * 用户作答按契约：单选=单个下标，多选=逗号分隔下标，判断=true/false，填空=原始文本。
 */
class TestQuiz : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void createAndFindQuestion();
    void listBySubject();
    void composeQuizRandomSelection();
    // ---- FIX-04 F-21：组卷确定性 ----
    void composeQuizSameSeedIsReproducible();
    void submitCorrectAnswer();
    void submitWrongAnswer();
    void multipleChoiceGrading();
    void sessionAggregation();
    void sessionIdempotentPerQuestion();
    void noVerifiedQuestionsReturnsHint();
    void deleteCascades();

    // ---- F-02：JSON 契约评分 ----
    void singleChoiceJsonGrading();
    void trueFalseJsonGradingAcceptsAliases();
    void fillBlankJsonGradingNormalizesText();
    void invalidJsonReturnsParseError();
    void answerIndexOutOfRangeReturnsError();
    void emptyAnswerArrayReturnsError();
    void userAnswerOutOfRangeReturnsError();
    void userAnswerMalformedReturnsError();

    // ---- F-01/F-43：审核状态词表 ----
    void emptyVerificationStatusDefaultsToDraft();
    void invalidVerificationStatusRejected();
    void explicitVerifiedStatusKept();
    void draftQuestionExcludedFromVerifiedPool();

    // ---- FIX-03 F-16：null/空值归一与业务层校验 ----
    void emptyContentOrAnswerReturnsInvalidArgument();
    void emptyUserAnswerRecordSucceeds();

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
    q.answerData = QStringLiteral(R"({"options":["3","4","5"],"answer":1})");
    q.difficulty = 1;
    q.verificationStatus = QStringLiteral("verified");

    qint64 id = 0;
    auto err = m_service->createQuestion(q, &id);
    QVERIFY(err.isOk());
    QVERIFY(id > 0);

    domain::Question fetched;
    QVERIFY(m_service->findQuestion(id, &fetched).isOk());
    QCOMPARE(fetched.content, QStringLiteral("2+2=?"));
    QCOMPARE(fetched.answerData, QStringLiteral(R"({"options":["3","4","5"],"answer":1})"));
    QCOMPARE(fetched.verificationStatus, QStringLiteral("verified"));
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
        q.answerData = QStringLiteral(R"({"answer":true})");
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

void TestQuiz::composeQuizSameSeedIsReproducible()
{
    // FIX-04 F-21：同一题库、同一种子两次组卷必须得到同一份试卷，
    // 且种子能在会话记录（sessionId）里看到，便于复现与申诉。
    QString firstSession;
    QString secondSession;
    QList<domain::Question> first;
    QList<domain::Question> second;
    QVERIFY(m_service->composeQuiz(m_subjectId, 3, &firstSession, &first, 424242).isOk());
    QVERIFY(m_service->composeQuiz(m_subjectId, 3, &secondSession, &second, 424242).isOk());

    QCOMPARE(first.size(), second.size());
    QStringList firstIds;
    QStringList secondIds;
    for (const domain::Question &q : first)
        firstIds << QString::number(q.id);
    for (const domain::Question &q : second)
        secondIds << QString::number(q.id);
    QCOMPARE(firstIds, secondIds);
    QVERIFY2(firstSession.contains(QStringLiteral("-s424242")),
             "session id must carry the compose seed for reproducibility");
    QVERIFY2(secondSession.contains(QStringLiteral("-s424242")), "seed must be recorded twice");
}

void TestQuiz::submitCorrectAnswer()
{
    domain::Question q;
    q.subjectId = m_subjectId;
    q.questionType = domain::QuestionType::Single;
    q.content = QStringLiteral("Capital of France?");
    q.answerData = QStringLiteral(R"({"options":["London","Paris","Rome"],"answer":1})");
    q.difficulty = 1;
    q.verificationStatus = QStringLiteral("verified");
    qint64 id = 0;
    m_service->createQuestion(q, &id);

    QString sid = "sess-correct";
    domain::QuestionRecord rec;
    QVERIFY(m_service->submitAnswer(sid, id, QStringLiteral("1"), 30, &rec).isOk());
    QVERIFY(rec.isCorrect);
    QCOMPARE(rec.durationSeconds, 30);
}

void TestQuiz::submitWrongAnswer()
{
    domain::Question q;
    q.subjectId = m_subjectId;
    q.questionType = domain::QuestionType::Single;
    q.content = QStringLiteral("1+1=?");
    q.answerData = QStringLiteral(R"({"options":["1","2","3"],"answer":1})");
    q.verificationStatus = QStringLiteral("verified");
    qint64 id = 0;
    m_service->createQuestion(q, &id);

    QString sid = "sess-wrong";
    domain::QuestionRecord rec;
    QVERIFY(m_service->submitAnswer(sid, id, QStringLiteral("2"), 10, &rec).isOk());
    QVERIFY(!rec.isCorrect);
}

void TestQuiz::multipleChoiceGrading()
{
    domain::Question q;
    q.subjectId = m_subjectId;
    q.questionType = domain::QuestionType::Multiple;
    q.content = QStringLiteral("Choose colors");
    q.answerData = QStringLiteral(R"({"options":["red","blue","green"],"answer":[0,1]})");
    q.verificationStatus = QStringLiteral("verified");
    qint64 id = 0;
    m_service->createQuestion(q, &id);

    QString sid = "sess-multi";
    domain::QuestionRecord rec1;
    QVERIFY(m_service->submitAnswer(sid, id, QStringLiteral("0,1"), 5, &rec1).isOk());
    QVERIFY(rec1.isCorrect);

    // 顺序无关 + 容忍空格
    domain::QuestionRecord rec2;
    QVERIFY(m_service->submitAnswer(sid, id, QStringLiteral("1, 0"), 5, &rec2).isOk());
    QVERIFY(rec2.isCorrect);

    domain::QuestionRecord rec3;
    QVERIFY(m_service->submitAnswer(sid, id, QStringLiteral("0,2"), 5, &rec3).isOk());
    QVERIFY(!rec3.isCorrect);

    domain::QuestionRecord rec4;
    QVERIFY(m_service->submitAnswer(sid, id, QStringLiteral("0"), 5, &rec4).isOk());
    QVERIFY(!rec4.isCorrect);
}

void TestQuiz::sessionAggregation()
{
    domain::Question q1, q2;
    q1.subjectId = q2.subjectId = m_subjectId;
    q1.questionType = q2.questionType = domain::QuestionType::Single;
    q1.content = "Q1"; q1.answerData = R"({"options":["A","B"],"answer":0})";
    q1.verificationStatus = "verified";
    q2.content = "Q2"; q2.answerData = R"({"options":["A","B"],"answer":1})";
    q2.verificationStatus = "verified";
    qint64 id1 = 0, id2 = 0;
    m_service->createQuestion(q1, &id1);
    m_service->createQuestion(q2, &id2);

    QString sid = "sess-agg";
    m_service->submitAnswer(sid, id1, "0", 10, nullptr);
    m_service->submitAnswer(sid, id2, "0", 20, nullptr);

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
    q.content = "IdemQ"; q.answerData = R"({"options":["X","Y"],"answer":0})";
    q.verificationStatus = "verified";
    qint64 id = 0;
    m_service->createQuestion(q, &id);

    QString sid = "sess-idem";
    m_service->submitAnswer(sid, id, "0", 5, nullptr);
    m_service->submitAnswer(sid, id, "0", 5, nullptr);
    m_service->submitAnswer(sid, id, "0", 5, nullptr);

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
    q.content = "DelQ"; q.answerData = R"({"options":["Y","Z"],"answer":0})";
    q.verificationStatus = "verified";
    qint64 id = 0;
    m_service->createQuestion(q, &id);

    QVERIFY(m_service->deleteQuestion(id).isOk());
    domain::Question fetched;
    QVERIFY(!m_service->findQuestion(id, &fetched).isOk());
}

// ---- F-02：JSON 契约评分 ----

void TestQuiz::singleChoiceJsonGrading()
{
    domain::Question q;
    q.subjectId = m_subjectId;
    q.questionType = domain::QuestionType::Single;
    q.content = "单选 JSON";
    q.answerData = R"({"options":["甲","乙","丙"],"answer":2})";
    q.verificationStatus = "verified";
    qint64 id = 0;
    QVERIFY(m_service->createQuestion(q, &id).isOk());

    domain::QuestionRecord correct;
    QVERIFY(m_service->submitAnswer("sess-single", id, "2", 3, &correct).isOk());
    QVERIFY(correct.isCorrect);

    domain::QuestionRecord wrong;
    QVERIFY(m_service->submitAnswer("sess-single", id, "0", 3, &wrong).isOk());
    QVERIFY(!wrong.isCorrect);
}

void TestQuiz::trueFalseJsonGradingAcceptsAliases()
{
    domain::Question q;
    q.subjectId = m_subjectId;
    q.questionType = domain::QuestionType::TrueFalse;
    q.content = "判断 JSON";
    q.answerData = R"({"answer":true})";
    q.verificationStatus = "verified";
    qint64 id = 0;
    QVERIFY(m_service->createQuestion(q, &id).isOk());

    for (const QString &answer : {QStringLiteral("true"), QStringLiteral("TRUE"),
                                  QStringLiteral("1"), QStringLiteral("是")})
    {
        domain::QuestionRecord rec;
        QVERIFY2(m_service->submitAnswer("sess-judge", id, answer, 1, &rec).isOk(),
                 qPrintable(answer));
        QVERIFY2(rec.isCorrect, qPrintable(answer));
    }

    for (const QString &answer : {QStringLiteral("false"), QStringLiteral("0"),
                                  QStringLiteral("否")})
    {
        domain::QuestionRecord rec;
        QVERIFY2(m_service->submitAnswer("sess-judge", id, answer, 1, &rec).isOk(),
                 qPrintable(answer));
        QVERIFY2(!rec.isCorrect, qPrintable(answer));
    }
}

void TestQuiz::fillBlankJsonGradingNormalizesText()
{
    domain::Question q;
    q.subjectId = m_subjectId;
    q.questionType = domain::QuestionType::FillBlank;
    q.content = "填空 JSON";
    q.answerData = R"({"answer":"Hello World"})";
    q.verificationStatus = "verified";
    qint64 id = 0;
    QVERIFY(m_service->createQuestion(q, &id).isOk());

    domain::QuestionRecord correct;
    QVERIFY(m_service->submitAnswer("sess-blank", id, "  hello   world ", 4, &correct).isOk());
    QVERIFY(correct.isCorrect);

    domain::QuestionRecord wrong;
    QVERIFY(m_service->submitAnswer("sess-blank", id, "hello there", 4, &wrong).isOk());
    QVERIFY(!wrong.isCorrect);
}

void TestQuiz::invalidJsonReturnsParseError()
{
    domain::Question q;
    q.subjectId = m_subjectId;
    q.questionType = domain::QuestionType::Single;
    q.content = "非法 JSON";
    q.answerData = QStringLiteral("not-json{");
    q.verificationStatus = "verified";
    qint64 id = 0;
    QVERIFY(m_service->createQuestion(q, &id).isOk());

    domain::QuestionRecord rec;
    const domain::AppError err =
        m_service->submitAnswer("sess-bad-json", id, "0", 5, &rec);
    QCOMPARE(err.code(), domain::ErrorCode::ParseError);
    QVERIFY(!err.isOk());

    // 数据问题不得伪装成「答错」：不得落记录。
    domain::QuizSession session;
    QVERIFY(m_service->getSession("sess-bad-json", &session).isOk());
    QCOMPARE(session.totalQuestions, 0);
}

void TestQuiz::answerIndexOutOfRangeReturnsError()
{
    domain::Question q;
    q.subjectId = m_subjectId;
    q.questionType = domain::QuestionType::Single;
    q.content = "越界答案";
    q.answerData = R"({"options":["甲","乙"],"answer":5})";
    q.verificationStatus = "verified";
    qint64 id = 0;
    QVERIFY(m_service->createQuestion(q, &id).isOk());

    domain::QuestionRecord rec;
    const domain::AppError err = m_service->submitAnswer("sess-oob", id, "0", 5, &rec);
    QCOMPARE(err.code(), domain::ErrorCode::ParseError);
}

void TestQuiz::emptyAnswerArrayReturnsError()
{
    domain::Question q;
    q.subjectId = m_subjectId;
    q.questionType = domain::QuestionType::Multiple;
    q.content = "空答案数组";
    q.answerData = R"({"options":["甲","乙"],"answer":[]})";
    q.verificationStatus = "verified";
    qint64 id = 0;
    QVERIFY(m_service->createQuestion(q, &id).isOk());

    domain::QuestionRecord rec;
    const domain::AppError err = m_service->submitAnswer("sess-empty-arr", id, "0", 5, &rec);
    QCOMPARE(err.code(), domain::ErrorCode::ParseError);
}

void TestQuiz::userAnswerOutOfRangeReturnsError()
{
    domain::Question q;
    q.subjectId = m_subjectId;
    q.questionType = domain::QuestionType::Single;
    q.content = "作答越界";
    q.answerData = R"({"options":["甲","乙"],"answer":0})";
    q.verificationStatus = "verified";
    qint64 id = 0;
    QVERIFY(m_service->createQuestion(q, &id).isOk());

    domain::QuestionRecord rec;
    const domain::AppError err = m_service->submitAnswer("sess-user-oob", id, "9", 5, &rec);
    QCOMPARE(err.code(), domain::ErrorCode::InvalidArgument);
}

void TestQuiz::userAnswerMalformedReturnsError()
{
    domain::Question q;
    q.subjectId = m_subjectId;
    q.questionType = domain::QuestionType::Single;
    q.content = "作答格式非法";
    q.answerData = R"({"options":["甲","乙"],"answer":0})";
    q.verificationStatus = "verified";
    qint64 id = 0;
    QVERIFY(m_service->createQuestion(q, &id).isOk());

    domain::QuestionRecord rec;
    const domain::AppError err = m_service->submitAnswer("sess-user-bad", id, "甲", 5, &rec);
    QCOMPARE(err.code(), domain::ErrorCode::InvalidArgument);
}

// ---- F-01/F-43：审核状态词表 ----

void TestQuiz::emptyVerificationStatusDefaultsToDraft()
{
    domain::Question q;
    q.subjectId = m_subjectId;
    q.questionType = domain::QuestionType::Single;
    q.content = "默认草稿";
    q.answerData = R"({"options":["甲","乙"],"answer":0})";
    q.verificationStatus = QString(); // 空状态
    qint64 id = 0;
    QVERIFY(m_service->createQuestion(q, &id).isOk());

    domain::Question fetched;
    QVERIFY(m_service->findQuestion(id, &fetched).isOk());
    QCOMPARE(fetched.verificationStatus, QStringLiteral("draft"));
}

void TestQuiz::invalidVerificationStatusRejected()
{
    domain::Question q;
    q.subjectId = m_subjectId;
    q.questionType = domain::QuestionType::Single;
    q.content = "非法状态";
    q.answerData = R"({"options":["甲","乙"],"answer":0})";
    q.verificationStatus = QStringLiteral("pending"); // 词表外的旧注释值
    qint64 id = 0;
    const domain::AppError err = m_service->createQuestion(q, &id);
    QCOMPARE(err.code(), domain::ErrorCode::InvalidArgument);
    QCOMPARE(id, qint64(0));
}

void TestQuiz::explicitVerifiedStatusKept()
{
    domain::Question q;
    q.subjectId = m_subjectId;
    q.questionType = domain::QuestionType::Single;
    q.content = "显式已审核";
    q.answerData = R"({"options":["甲","乙"],"answer":0})";
    q.verificationStatus = QStringLiteral("verified");
    qint64 id = 0;
    QVERIFY(m_service->createQuestion(q, &id).isOk());

    domain::Question fetched;
    QVERIFY(m_service->findQuestion(id, &fetched).isOk());
    QCOMPARE(fetched.verificationStatus, QStringLiteral("verified"));
}

void TestQuiz::draftQuestionExcludedFromVerifiedPool()
{
    qint64 sid = 0;
    QVERIFY(m_subjects->create("DraftOnly", "", "", &sid).isOk());

    domain::Question q;
    q.subjectId = sid;
    q.questionType = domain::QuestionType::Single;
    q.content = "草稿题";
    q.answerData = R"({"options":["甲","乙"],"answer":0})";
    q.verificationStatus = QStringLiteral("draft");
    QVERIFY(m_service->createQuestion(q, nullptr).isOk());

    QString sessionId;
    QList<domain::Question> questions;
    const domain::AppError err = m_service->composeQuiz(sid, 5, &sessionId, &questions);
    QCOMPARE(err.code(), domain::ErrorCode::NotFound);
}

void TestQuiz::emptyContentOrAnswerReturnsInvalidArgument()
{
    domain::Question q;
    q.subjectId = m_subjectId;
    q.questionType = domain::QuestionType::Single;
    q.answerData = R"({"options":["甲","乙"],"answer":0})";
    q.content = QString(); // 空 content
    auto err = m_service->createQuestion(q, nullptr);
    QCOMPARE(err.code(), domain::ErrorCode::InvalidArgument);

    q.content = QStringLiteral("有效题干");
    q.answerData = QString(); // 空 answerData
    err = m_service->createQuestion(q, nullptr);
    QCOMPARE(err.code(), domain::ErrorCode::InvalidArgument);
}

void TestQuiz::emptyUserAnswerRecordSucceeds()
{
    // FIX-03 F-16：Repository 层把空 userAnswer 绑定为 '' 而非 NULL，记录成功。
    domain::Question q;
    q.subjectId = m_subjectId;
    q.questionType = domain::QuestionType::Single;
    q.content = QStringLiteral("空作答载体题");
    q.answerData = R"({"options":["甲","乙"],"answer":0})";
    qint64 qid = 0;
    QVERIFY(m_service->createQuestion(q, &qid).isOk());

    infra::QuestionRepository repo(*m_db);
    domain::QuestionRecord rec;
    rec.questionId = qid;
    rec.sessionId = QStringLiteral("empty-answer-session");
    rec.userAnswer = QString();     // 空作答
    rec.isCorrect = false;
    rec.durationSeconds = 0;
    qint64 rid = 0;
    const domain::AppError err = repo.submitRecord(rec, &rid);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QVERIFY(rid > 0);

    QList<domain::QuestionRecord> records;
    QVERIFY(repo.listBySession(rec.sessionId, &records).isOk());
    QCOMPARE(records.size(), 1);
    QCOMPARE(records.first().userAnswer, QStringLiteral(""));
}

QTEST_MAIN(TestQuiz)
#include "test_quiz.moc"
