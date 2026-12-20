#include <QtTest/QtTest>

#include <QJsonDocument>
#include <QSet>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <memory>

#include "Application/ExamService.h"
#include "Application/QuizService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Domain/Exam.h"
#include "Infrastructure/Database.h"

using namespace kf;

/**
 * @brief C05 限时考试与组卷测试。
 *
 * 验收口径（批次提示词）：
 *  1. 限时考试：开考组卷、交卷、超时三种状态；
 *  2. 题目蓝图、覆盖率、难度分布由 B09 提供（本批复用，不重造）；
 *  3. 考试历史与成绩分析基于真实答题流水；
 *  4. 题库不足时明确提示，不伪造题目。
 */
class TestExam : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void startCreatesExamFromPaper();
    void questionBankShortageIsReported();
    void submitComputesScoreFromRecords();
    void expireMarksTimeoutAndCountsUnansweredAsWrong();
    void finishedExamCannotBeSubmittedAgain();
    void resultHasDifficultyAndKnowledgeBuckets();
    void historyAndAnalyticsOverRealRecords();
    void analyticsInsufficientDataIsHonest();
    void invalidParametersRejected();
    void archivedSubjectCannotStart();
    void cascadingDeleteRemovesExams();
    void findAndPaperReturnExamQuestions();

private:
    qint64 newSubject(const QString &name);
    qint64 addKnowledge(qint64 subjectId, const QString &name);
    qint64 addJudgeQuestion(qint64 subjectId, qint64 knowledgeId, bool answer, int difficulty);
    void answerAll(application::ExamService &exams, const domain::Exam &exam,
                   bool correct, application::QuizService &quiz);

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::SubjectService> m_subjects;
};

void TestExam::initTestCase()
{
    QVERIFY(m_dir.isValid());
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>(QStringLiteral("kf-exam-test"));
    QVERIFY2(m_db->open(m_dir.path() + QStringLiteral("/exam-test.db")).isOk(),
             "test database must open");
    QCOMPARE(m_db->schemaVersion(), 29);
    m_subjects = std::make_unique<application::SubjectService>(*m_db);
}

qint64 TestExam::newSubject(const QString &name)
{
    qint64 id = 0;
    return m_subjects->create(name, QString(), QString(), &id).isOk() ? id : 0;
}

qint64 TestExam::addKnowledge(qint64 subjectId, const QString &name)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO knowledge_points "
        "(subject_id,parent_id,name,description,content,difficulty,estimated_minutes,"
        " importance,review_status,keywords,algorithm,algorithm_version,score,confidence,"
        " source_type,sort_order,created_at,updated_at) "
        "VALUES (?,NULL,?,'','',2,20,2,'confirmed','','manual','',0,0,'user',0,?,?)"));
    q.addBindValue(subjectId);
    q.addBindValue(name);
    q.addBindValue(infra::Database::nowIsoUtc());
    q.addBindValue(infra::Database::nowIsoUtc());
    return q.exec() ? q.lastInsertId().toLongLong() : 0;
}

qint64 TestExam::addJudgeQuestion(qint64 subjectId, qint64 knowledgeId, bool answer,
                                  int difficulty)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO questions (subject_id,knowledge_id,question_type,content,answer_data,"
        "explanation,difficulty,verification_status,created_at,updated_at) "
        "VALUES (?,?,'judge','判断题',?,'',?,'verified',?,?)"));
    q.addBindValue(subjectId);
    q.addBindValue(knowledgeId > 0 ? QVariant(knowledgeId) : QVariant());
    q.addBindValue(QStringLiteral("{\"answer\":%1}").arg(answer ? QStringLiteral("true")
                                                                : QStringLiteral("false")));
    q.addBindValue(difficulty);
    q.addBindValue(infra::Database::nowIsoUtc());
    q.addBindValue(infra::Database::nowIsoUtc());
    return q.exec() ? q.lastInsertId().toLongLong() : 0;
}

void TestExam::answerAll(application::ExamService &exams, const domain::Exam &exam,
                         bool correct, application::QuizService &quiz)
{
    Q_UNUSED(exams)
    // 从试卷拿题目 id 列表。
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral("SELECT question_ids FROM quiz_papers WHERE session_id=?"));
    q.addBindValue(exam.paperSessionId);
    QVERIFY(q.exec());
    QVERIFY(q.next());
    const QJsonDocument doc = QJsonDocument::fromJson(q.value(0).toString().toUtf8());
    for (const QJsonValue &value : doc.array())
    {
        const qint64 questionId = value.toInt();
        domain::Question question;
        QVERIFY(quiz.findQuestion(questionId, &question).isOk());
        // 判断题：正确答案是 answerData 里的 answer；correct=false 时给相反答案。
        const QJsonDocument answerDoc = QJsonDocument::fromJson(question.answerData.toUtf8());
        const bool right = answerDoc.object().value(QStringLiteral("answer")).toBool();
        const bool given = correct ? right : !right;
        domain::QuestionRecord record;
        QVERIFY(quiz.submitAnswer(exam.paperSessionId, questionId,
                                  given ? QStringLiteral("true") : QStringLiteral("false"),
                                  10, &record).isOk());
    }
    q.finish();
}

void TestExam::startCreatesExamFromPaper()
{
    const qint64 s = newSubject(QStringLiteral("开考"));
    const qint64 k = addKnowledge(s, QStringLiteral("知识点"));
    addJudgeQuestion(s, k, true, 2);
    application::ExamService exams(*m_db);
    domain::ExamOptions options;
    options.subjectId = s;
    options.questionCount = 1;
    options.timeLimitMinutes = 20;
    options.name = QStringLiteral("单元测试");
    domain::Exam exam;
    QString shortfall;
    QVERIFY(exams.start(options, &exam, &shortfall).isOk());
    QVERIFY(exam.id > 0);
    QCOMPARE(exam.subjectId, s);
    QCOMPARE(exam.status, domain::ExamStatus::Active);
    QCOMPARE(exam.questionCount, 1);
    QCOMPARE(exam.timeLimitMinutes, 20);
    QCOMPARE(exam.name, QStringLiteral("单元测试"));
    QVERIFY(!exam.paperSessionId.isEmpty());
    QVERIFY(!exam.startedAt.isEmpty());
    QCOMPARE(shortfall, QStringLiteral("none"));

    // result 对未交卷考试也应能分析（只是 0 分）。
    domain::ExamResult result;
    QVERIFY(exams.result(exam.id, &result).isOk());
    QCOMPARE(result.score, 0);
}

void TestExam::questionBankShortageIsReported()
{
    const qint64 s = newSubject(QStringLiteral("题库不足"));
    const qint64 k = addKnowledge(s, QStringLiteral("知识点"));
    addJudgeQuestion(s, k, true, 2); // 只有 1 题
    application::ExamService exams(*m_db);
    domain::ExamOptions options;
    options.subjectId = s;
    options.questionCount = 5; // 请求 5 题
    domain::Exam exam;
    QString shortfall;
    QVERIFY(exams.start(options, &exam, &shortfall).isOk());
    QCOMPARE(exam.questionCount, 1); // 实际只有 1 题，不伪造
    QVERIFY2(shortfall != QStringLiteral("none"), "题库不足必须如实报告缺口");
}

void TestExam::submitComputesScoreFromRecords()
{
    const qint64 s = newSubject(QStringLiteral("交卷"));
    const qint64 k = addKnowledge(s, QStringLiteral("知识点"));
    addJudgeQuestion(s, k, true, 2);
    addJudgeQuestion(s, k, false, 3);
    application::ExamService exams(*m_db);
    domain::ExamOptions options;
    options.subjectId = s;
    options.questionCount = 2;
    domain::Exam exam;
    QVERIFY(exams.start(options, &exam).isOk());

    application::QuizService quiz(*m_db);
    answerAll(exams, exam, true, quiz); // 全对
    domain::ExamResult result;
    QVERIFY(exams.submit(exam.id, &result).isOk());
    QCOMPARE(result.status, domain::ExamStatus::Submitted);
    QCOMPARE(result.answeredCount, 2);
    QCOMPARE(result.correctCount, 2);
    QCOMPARE(result.score, 100);
    QVERIFY(result.withinTimeLimit);
    QVERIFY(result.summary.contains(QStringLiteral("得分 100")));
}

void TestExam::expireMarksTimeoutAndCountsUnansweredAsWrong()
{
    const qint64 s = newSubject(QStringLiteral("超时"));
    const qint64 k = addKnowledge(s, QStringLiteral("知识点"));
    addJudgeQuestion(s, k, true, 2);
    addJudgeQuestion(s, k, true, 3);
    application::ExamService exams(*m_db);
    domain::ExamOptions options;
    options.subjectId = s;
    options.questionCount = 2;
    domain::Exam exam;
    QVERIFY(exams.start(options, &exam).isOk());

    application::QuizService quiz(*m_db);
    // 只答 1 题（全对），另一题未答 → 未答算错。
    domain::Question question;
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral("SELECT question_ids FROM quiz_papers WHERE session_id=?"));
    q.addBindValue(exam.paperSessionId);
    QVERIFY(q.exec());
    QVERIFY(q.next());
    const QJsonDocument doc = QJsonDocument::fromJson(q.value(0).toString().toUtf8());
    const qint64 firstId = doc.array().at(0).toInt();
    QVERIFY(quiz.findQuestion(firstId, &question).isOk());
    QVERIFY(quiz.submitAnswer(exam.paperSessionId, firstId,
                              QStringLiteral("true"), 5, nullptr).isOk());
    q.finish();

    domain::ExamResult result;
    QVERIFY(exams.expire(exam.id, &result).isOk());
    QCOMPARE(result.status, domain::ExamStatus::Expired);
    QVERIFY(!result.withinTimeLimit);
    QCOMPARE(result.answeredCount, 1);
    QCOMPARE(result.questionCount, 2);
    QCOMPARE(result.score, 50); // 答对 1 / 总 2
}

void TestExam::finishedExamCannotBeSubmittedAgain()
{
    const qint64 s = newSubject(QStringLiteral("终态"));
    const qint64 k = addKnowledge(s, QStringLiteral("知识点"));
    addJudgeQuestion(s, k, true, 2);
    application::ExamService exams(*m_db);
    domain::ExamOptions options;
    options.subjectId = s;
    options.questionCount = 1;
    domain::Exam exam;
    QVERIFY(exams.start(options, &exam).isOk());
    domain::ExamResult result;
    QVERIFY(exams.submit(exam.id, &result).isOk());
    QVERIFY(!exams.submit(exam.id, &result).isOk()); // 已交卷不可再交
    QVERIFY(!exams.expire(exam.id, &result).isOk());
}

void TestExam::resultHasDifficultyAndKnowledgeBuckets()
{
    const qint64 s = newSubject(QStringLiteral("分桶"));
    const qint64 k1 = addKnowledge(s, QStringLiteral("知识点一"));
    const qint64 k2 = addKnowledge(s, QStringLiteral("知识点二"));
    addJudgeQuestion(s, k1, true, 1);
    addJudgeQuestion(s, k2, true, 5);
    application::ExamService exams(*m_db);
    domain::ExamOptions options;
    options.subjectId = s;
    options.questionCount = 2;
    domain::Exam exam;
    QVERIFY(exams.start(options, &exam).isOk());
    application::QuizService quiz(*m_db);
    answerAll(exams, exam, true, quiz);
    domain::ExamResult result;
    QVERIFY(exams.submit(exam.id, &result).isOk());
    QVERIFY(!result.byDifficulty.isEmpty());
    QVERIFY(!result.byKnowledge.isEmpty());
    int totalDifficulty = 0;
    for (const domain::ScoreBucket &bucket : result.byDifficulty)
        totalDifficulty += bucket.total;
    QCOMPARE(totalDifficulty, 2); // 两道题都进难度分桶
}

void TestExam::historyAndAnalyticsOverRealRecords()
{
    const qint64 s = newSubject(QStringLiteral("历史分析"));
    const qint64 k = addKnowledge(s, QStringLiteral("知识点"));
    addJudgeQuestion(s, k, true, 2);
    application::ExamService exams(*m_db);
    domain::ExamOptions options;
    options.subjectId = s;
    options.questionCount = 1;
    application::QuizService quiz(*m_db);

    for (int i = 0; i < 3; ++i)
    {
        domain::Exam exam;
        QVERIFY(exams.start(options, &exam).isOk());
        answerAll(exams, exam, true, quiz);
        domain::ExamResult result;
        QVERIFY(exams.submit(exam.id, &result).isOk());
    }
    QList<domain::ExamSummary> history;
    QVERIFY(exams.history(s, 0, &history).isOk());
    QCOMPARE(history.size(), 3);
    domain::ExamAnalytics analytics;
    QVERIFY(exams.analytics(s, &analytics).isOk());
    QCOMPARE(analytics.examCount, 3);
    QCOMPARE(analytics.averageScore, 100.0);
    QCOMPARE(analytics.bestScore, 100.0);
    QCOMPARE(analytics.worstScore, 100.0);
    QVERIFY(!analytics.insufficientData);
    QCOMPARE(analytics.scoreSeries.size(), 3);
}

void TestExam::analyticsInsufficientDataIsHonest()
{
    const qint64 s = newSubject(QStringLiteral("样本不足"));
    domain::ExamAnalytics analytics;
    QVERIFY(application::ExamService(*m_db).analytics(s, &analytics).isOk());
    QCOMPARE(analytics.examCount, 0);
    QVERIFY(analytics.insufficientData);
    QVERIFY(analytics.summary.contains(QStringLiteral("仅供参考")));
}

void TestExam::invalidParametersRejected()
{
    const qint64 s = newSubject(QStringLiteral("参数校验"));
    application::ExamService exams(*m_db);
    domain::ExamOptions options;
    options.subjectId = s;
    options.questionCount = 0;
    domain::Exam exam;
    QVERIFY(!exams.start(options, &exam).isOk());
    options.questionCount = 2;
    options.timeLimitMinutes = 0;
    QVERIFY(!exams.start(options, &exam).isOk());
}

void TestExam::archivedSubjectCannotStart()
{
    const qint64 s = newSubject(QStringLiteral("归档"));
    const qint64 k = addKnowledge(s, QStringLiteral("知识点"));
    addJudgeQuestion(s, k, true, 2);
    QVERIFY(m_subjects->archive(s).isOk());
    application::ExamService exams(*m_db);
    domain::ExamOptions options;
    options.subjectId = s;
    options.questionCount = 1;
    domain::Exam exam;
    QVERIFY(!exams.start(options, &exam).isOk());
}

void TestExam::cascadingDeleteRemovesExams()
{
    const qint64 s = newSubject(QStringLiteral("级联"));
    const qint64 k = addKnowledge(s, QStringLiteral("知识点"));
    addJudgeQuestion(s, k, true, 2);
    application::ExamService exams(*m_db);
    domain::ExamOptions options;
    options.subjectId = s;
    options.questionCount = 1;
    domain::Exam exam;
    QVERIFY(exams.start(options, &exam).isOk());
    QVERIFY(exam.id > 0);
    QVERIFY(m_subjects->remove(s).isOk());
    domain::ExamResult result;
    QVERIFY(!exams.result(exam.id, &result).isOk());
}

void TestExam::findAndPaperReturnExamQuestions()
{
    const qint64 s = newSubject(QStringLiteral("读取试卷"));
    const qint64 k = addKnowledge(s, QStringLiteral("知识点"));
    const qint64 q1 = addJudgeQuestion(s, k, true, 2);
    const qint64 q2 = addJudgeQuestion(s, k, false, 3);
    application::ExamService exams(*m_db);
    domain::ExamOptions options;
    options.subjectId = s;
    options.questionCount = 2;
    options.timeLimitMinutes = 15;
    domain::Exam exam;
    QVERIFY(exams.start(options, &exam).isOk());

    domain::Exam loaded;
    QVERIFY(exams.find(exam.id, &loaded).isOk());
    QCOMPARE(loaded.id, exam.id);
    QCOMPARE(loaded.paperSessionId, exam.paperSessionId);
    QCOMPARE(loaded.startedAt, exam.startedAt);
    QCOMPARE(loaded.timeLimitMinutes, 15);

    domain::ComposedPaper paper;
    QVERIFY(exams.paper(exam.id, &paper).isOk());
    QCOMPARE(paper.sessionId, exam.paperSessionId);
    QCOMPARE(paper.questions.size(), 2);
    QSet<qint64> ids;
    for (const domain::Question &question : paper.questions)
        ids.insert(question.id);
    QVERIFY(ids.contains(q1));
    QVERIFY(ids.contains(q2));
}

QTEST_GUILESS_MAIN(TestExam)
#include "test_exam.moc"
