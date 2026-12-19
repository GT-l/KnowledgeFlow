#include <QtTest/QtTest>

#include "TestUiUtils.h"

#include <QComboBox>
#include <QDateTime>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <memory>

#include "Application/ExamService.h"
#include "Application/KnowledgeService.h"
#include "Application/QuizService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Domain/Exam.h"
#include "Domain/QuizComposition.h"
#include "Infrastructure/Database.h"
#include "Presentation/MainWindow.h"
#include "Presentation/pages/ExamPage.h"

using namespace kf;

/**
 * @brief D04 限时考试界面测试（L3）。
 *
 * 验收口径：
 *  1. 「限时考试」页接入 C05 ExamService，作答提交走 QuizService（界面不判分）；
 *  2. 题库不足按实际题量开考并如实显示 shortfall；作答期间不泄露单题对错；
 *  3. 交卷按真实答题流水统计得分与难度/知识点分桶；历史与趋势来自服务层；
 *  4. 超时按「开始时间 + 时限」判定并调用 expire()，未作答算错；
 *  5. 归档主题开考被服务拒绝并显示原因；服务缺失时诚实提示不可用。
 */
class TestExamUi : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void examPageIsWiredAndNavigable();
    void examPageStatesUnavailable();
    void startExamReportsShortfallAndListsPaper();
    void submitAnswersAndFinishComputesScore();
    void expiredExamIsAutoFinalized();
    void openFinishedHistoryShowsResultAndActiveResumes();
    void archivedSubjectCannotStart();

private:
    qint64 newSubject(const QString &name);
    qint64 addKnowledge(qint64 subjectId, const QString &name);
    qint64 addJudgeQuestion(qint64 subjectId, qint64 knowledgeId, const QString &content,
                            bool answer, int difficulty);
    presentation::AppServices services();
    static QListWidgetItem *historyRow(QListWidget *list, qint64 examId);
    static QRadioButton *radioWithText(QWidget *root, const QString &text);

    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::SubjectService> m_subjects;
    std::unique_ptr<application::KnowledgeService> m_knowledge;
    std::unique_ptr<application::QuizService> m_quiz;
    std::unique_ptr<application::ExamService> m_exams;

    qint64 m_subjectId = 0;
    qint64 m_knowledgeId = 0;
    qint64 m_questionTrue = 0;
    qint64 m_questionFalse = 0;
    qint64 m_archivedSubjectId = 0;
};

void TestExamUi::initTestCase()
{
    QVERIFY(m_dir.isValid());
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>(QStringLiteral("kf-exam-ui-test"));
    QVERIFY2(m_db->open(m_dir.path() + QStringLiteral("/exam-ui-test.db")).isOk(),
             "test database must open");
    m_subjects = std::make_unique<application::SubjectService>(*m_db);
    m_knowledge = std::make_unique<application::KnowledgeService>(*m_db);
    m_quiz = std::make_unique<application::QuizService>(*m_db);
    m_exams = std::make_unique<application::ExamService>(*m_db);

    m_subjectId = newSubject(QStringLiteral("考试界面主题"));
    QVERIFY(m_subjectId > 0);
    m_knowledgeId = addKnowledge(m_subjectId, QStringLiteral("知识点甲"));
    QVERIFY(m_knowledgeId > 0);
    m_questionTrue = addJudgeQuestion(m_subjectId, m_knowledgeId,
                                      QStringLiteral("题干一：判断正确"), true, 2);
    m_questionFalse = addJudgeQuestion(m_subjectId, m_knowledgeId,
                                       QStringLiteral("题干二：判断错误"), false, 3);
    QVERIFY(m_questionTrue > 0 && m_questionFalse > 0);

    m_archivedSubjectId = newSubject(QStringLiteral("归档考试主题"));
    QVERIFY(m_archivedSubjectId > 0);
    const qint64 archivedKnowledge = addKnowledge(m_archivedSubjectId, QStringLiteral("归档知识点"));
    QVERIFY(addJudgeQuestion(m_archivedSubjectId, archivedKnowledge,
                             QStringLiteral("归档题"), true, 2) > 0);
    QVERIFY(m_subjects->archive(m_archivedSubjectId).isOk());
}

qint64 TestExamUi::newSubject(const QString &name)
{
    qint64 id = 0;
    return m_subjects->create(name, QString(), QString(), &id).isOk() ? id : 0;
}

qint64 TestExamUi::addKnowledge(qint64 subjectId, const QString &name)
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

qint64 TestExamUi::addJudgeQuestion(qint64 subjectId, qint64 knowledgeId,
                                    const QString &content, bool answer, int difficulty)
{
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO questions (subject_id,knowledge_id,question_type,content,answer_data,"
        "explanation,difficulty,verification_status,created_at,updated_at) "
        "VALUES (?,?,'judge',?,?,'',?,'verified',?,?)"));
    q.addBindValue(subjectId);
    q.addBindValue(knowledgeId > 0 ? QVariant(knowledgeId) : QVariant());
    q.addBindValue(content);
    q.addBindValue(QStringLiteral("{\"answer\":%1}").arg(answer ? QStringLiteral("true")
                                                                : QStringLiteral("false")));
    q.addBindValue(difficulty);
    q.addBindValue(infra::Database::nowIsoUtc());
    q.addBindValue(infra::Database::nowIsoUtc());
    return q.exec() ? q.lastInsertId().toLongLong() : 0;
}

presentation::AppServices TestExamUi::services()
{
    presentation::AppServices svc;
    svc.subjects = m_subjects.get();
    svc.knowledge = m_knowledge.get();
    svc.quiz = m_quiz.get();
    svc.exam = m_exams.get();
    return svc;
}

QListWidgetItem *TestExamUi::historyRow(QListWidget *list, qint64 examId)
{
    if (!list)
        return nullptr;
    for (int i = 0; i < list->count(); ++i)
    {
        QListWidgetItem *item = list->item(i);
        if (item->data(Qt::UserRole).toLongLong() == examId)
            return item;
    }
    return nullptr;
}

QRadioButton *TestExamUi::radioWithText(QWidget *root, const QString &text)
{
    if (!root)
        return nullptr;
    for (QRadioButton *radio : root->findChildren<QRadioButton *>())
    {
        if (radio->text() == text)
            return radio;
    }
    return nullptr;
}

void TestExamUi::examPageIsWiredAndNavigable()
{
    presentation::MainWindow win(services());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));

    const QList<QPushButton *> navButtons =
        win.findChildren<QPushButton *>(QStringLiteral("navItem"));
    QCOMPARE(navButtons.size(), 16);
    bool foundNav = false;
    for (QPushButton *btn : navButtons)
        if (btn->text() == QStringLiteral("限时考试"))
            foundNav = true;
    QVERIFY2(foundNav, "sidebar must offer 限时考试");

    win.navigateTo(presentation::MainWindow::PageExam);
    auto *page = win.findChild<presentation::ExamPage *>();
    QVERIFY2(page != nullptr, "exam page must be a real ExamPage");
    QVERIFY(win.findChild<QWidget *>(QStringLiteral("examPage")) != nullptr);
    QVERIFY(win.findChild<QLabel *>(QStringLiteral("examUnavailable")) == nullptr);

    auto *combo = win.findChild<QComboBox *>(QStringLiteral("examSubjectCombo"));
    QVERIFY(combo != nullptr);
    QVERIFY2(combo->findData(m_subjectId) >= 0, "exam page must list real subjects");
    QVERIFY(combo->findText(QStringLiteral("归档考试主题（已归档）")) >= 0);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("examStartButton")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("examSubmitButton")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("examFinishButton")) != nullptr);
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("examOpenButton")) != nullptr);
    QVERIFY(win.findChild<QListWidget *>(QStringLiteral("examPaperList")) != nullptr);
    QVERIFY(win.findChild<QListWidget *>(QStringLiteral("examHistoryList")) != nullptr);
    QVERIFY(win.findChild<QLabel *>(QStringLiteral("examTimerLabel")) != nullptr);
    QVERIFY(win.findChild<QLabel *>(QStringLiteral("examResult")) != nullptr);
}

void TestExamUi::examPageStatesUnavailable()
{
    presentation::MainWindow win(m_subjects.get());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageExam);

    QLabel *unavailable = win.findChild<QLabel *>(QStringLiteral("examUnavailable"));
    QVERIFY2(unavailable != nullptr, "missing exam service must be stated honestly");
    QVERIFY(unavailable->text().contains(QStringLiteral("不可用")));
    QVERIFY(win.findChild<QPushButton *>(QStringLiteral("examStartButton")) == nullptr);
}

void TestExamUi::startExamReportsShortfallAndListsPaper()
{
    presentation::MainWindow win(services());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageExam);
    auto *page = win.findChild<presentation::ExamPage *>();
    auto *combo = win.findChild<QComboBox *>(QStringLiteral("examSubjectCombo"));
    auto *countSpin = win.findChild<QSpinBox *>(QStringLiteral("examCountSpin"));
    auto *timeSpin = win.findChild<QSpinBox *>(QStringLiteral("examTimeLimitSpin"));
    auto *nameEdit = win.findChild<QLineEdit *>(QStringLiteral("examNameEdit"));
    auto *paperList = win.findChild<QListWidget *>(QStringLiteral("examPaperList"));
    auto *history = win.findChild<QListWidget *>(QStringLiteral("examHistoryList"));
    auto *status = win.findChild<QLabel *>(QStringLiteral("examStatus"));
    auto *timer = win.findChild<QLabel *>(QStringLiteral("examTimerLabel"));
    auto *finishButton = win.findChild<QPushButton *>(QStringLiteral("examFinishButton"));
    QVERIFY(page && combo && countSpin && timeSpin && nameEdit && paperList && history
            && status && timer && finishButton);

    combo->setCurrentIndex(combo->findData(m_subjectId));
    countSpin->setValue(5); // 题库只有 2 题 → 必须如实报告缺口
    timeSpin->setValue(20);
    nameEdit->setText(QStringLiteral("随堂限时"));
    const qint64 examId = page->startExam();
    QVERIFY2(examId > 0, qPrintable(status->text()));
    QVERIFY2(status->text().contains(QStringLiteral("题库不足")), qPrintable(status->text()));
    QVERIFY2(status->text().contains(QStringLiteral("按实际 2 题开考")), qPrintable(status->text()));

    QCOMPARE(paperList->count(), 2);
    QVERIFY(paperList->item(0)->text().contains(QStringLiteral("判断题")) ||
            paperList->item(0)->text().contains(QStringLiteral("题")));
    QVERIFY2(timer->text().contains(QStringLiteral("进行中")), qPrintable(timer->text()));
    QVERIFY(timer->text().contains(QStringLiteral("剩余")));
    QVERIFY2(finishButton->isEnabled(), "finish must be enabled while exam is active");

    QListWidgetItem *row = historyRow(history, examId);
    QVERIFY2(row != nullptr, "new exam must appear in history");
    QVERIFY2(row->text().contains(QStringLiteral("[进行中]")), qPrintable(row->text()));
    QVERIFY(row->text().contains(QStringLiteral("随堂限时")));
    QVERIFY(row->text().contains(QStringLiteral("0/2")));
}

void TestExamUi::submitAnswersAndFinishComputesScore()
{
    presentation::MainWindow win(services());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageExam);
    auto *page = win.findChild<presentation::ExamPage *>();
    auto *combo = win.findChild<QComboBox *>(QStringLiteral("examSubjectCombo"));
    auto *countSpin = win.findChild<QSpinBox *>(QStringLiteral("examCountSpin"));
    auto *paperList = win.findChild<QListWidget *>(QStringLiteral("examPaperList"));
    auto *result = win.findChild<QLabel *>(QStringLiteral("examResult"));
    auto *buckets = win.findChild<QLabel *>(QStringLiteral("examBuckets"));
    auto *feedback = win.findChild<QLabel *>(QStringLiteral("examFeedback"));
    auto *history = win.findChild<QListWidget *>(QStringLiteral("examHistoryList"));
    auto *analytics = win.findChild<QLabel *>(QStringLiteral("examAnalytics"));
    auto *status = win.findChild<QLabel *>(QStringLiteral("examStatus"));
    QVERIFY(page && combo && countSpin && paperList && result && buckets && feedback
            && history && analytics && status);

    combo->setCurrentIndex(combo->findData(m_subjectId));
    countSpin->setValue(2);
    const qint64 examId = page->startExam();
    QVERIFY2(examId > 0, qPrintable(status->text()));
    QCOMPARE(paperList->count(), 2);

    // 题 1（判断正确）：选「正确」并提交；作答期间不提示对错。
    QRadioButton *rightRadio = radioWithText(page, QStringLiteral("正确"));
    QVERIFY2(rightRadio != nullptr, "judge question must render radios");
    rightRadio->setChecked(true);
    QVERIFY(page->submitCurrent());
    QVERIFY2(feedback->text().contains(QStringLiteral("已作答")), qPrintable(feedback->text()));
    QVERIFY2(!feedback->text().contains(QStringLiteral("回答正确")),
             "exam must not reveal per-question correctness before finishing");
    QVERIFY2(paperList->item(0)->text().contains(QStringLiteral("[已答]")),
             qPrintable(paperList->item(0)->text()));
    QVERIFY2(result->text().contains(QStringLiteral("已答 1/2")), qPrintable(result->text()));

    // 题 2（判断错误）：故意选「正确」→ 错，最终 1/2 对 = 50 分。
    paperList->setCurrentRow(1);
    QRadioButton *wrongPick = radioWithText(page, QStringLiteral("正确"));
    QVERIFY(wrongPick != nullptr);
    wrongPick->setChecked(true);
    QVERIFY(page->submitCurrent());
    QVERIFY2(result->text().contains(QStringLiteral("已答 2/2")), qPrintable(result->text()));

    QVERIFY(page->finishExam());
    QVERIFY2(result->text().contains(QStringLiteral("[已交卷]")), qPrintable(result->text()));
    QVERIFY2(result->text().contains(QStringLiteral("正确 1")), qPrintable(result->text()));
    QVERIFY2(result->text().contains(QStringLiteral("得分 50")), qPrintable(result->text()));
    QVERIFY2(buckets->text().contains(QStringLiteral("按难度")), qPrintable(buckets->text()));
    QVERIFY2(buckets->text().contains(QStringLiteral("按知识点")), qPrintable(buckets->text()));
    QVERIFY2(buckets->text().contains(QStringLiteral("知识点甲")), qPrintable(buckets->text()));
    QVERIFY2(status->text().contains(QStringLiteral("已交卷")), qPrintable(status->text()));

    QListWidgetItem *row = historyRow(history, examId);
    QVERIFY(row != nullptr);
    QVERIFY2(row->text().contains(QStringLiteral("[已交卷]")), qPrintable(row->text()));
    QVERIFY(row->text().contains(QStringLiteral("得分 50")));

    // 少于 3 场必须如实说「仅供参考」。
    QVERIFY2(analytics->text().contains(QStringLiteral("少于 3 场")),
             qPrintable(analytics->text()));
    QVERIFY(analytics->text().contains(QStringLiteral("仅供参考")));

    // 终态不可重复交卷（由服务层拒绝，界面如实显示）。
    QVERIFY(!page->finishExam());
    QVERIFY2(status->text().contains(QStringLiteral("当前没有进行中的考试")),
             qPrintable(status->text()));
}

void TestExamUi::expiredExamIsAutoFinalized()
{
    presentation::MainWindow win(services());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageExam);
    auto *page = win.findChild<presentation::ExamPage *>();
    auto *combo = win.findChild<QComboBox *>(QStringLiteral("examSubjectCombo"));
    auto *countSpin = win.findChild<QSpinBox *>(QStringLiteral("examCountSpin"));
    auto *result = win.findChild<QLabel *>(QStringLiteral("examResult"));
    auto *status = win.findChild<QLabel *>(QStringLiteral("examStatus"));
    auto *history = win.findChild<QListWidget *>(QStringLiteral("examHistoryList"));
    auto *finishButton = win.findChild<QPushButton *>(QStringLiteral("examFinishButton"));
    QVERIFY(page && combo && countSpin && result && status && history && finishButton);

    combo->setCurrentIndex(combo->findData(m_subjectId));
    countSpin->setValue(2);
    const qint64 examId = page->startExam();
    QVERIFY2(examId > 0, qPrintable(status->text()));

    // 把开始时间改到 2 小时前（时限 30 分钟）→ 已到期。
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral("UPDATE exams SET started_at = ? WHERE id = ?"));
    q.addBindValue(QDateTime::currentDateTimeUtc()
                       .addSecs(-7200)
                       .toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss.zzzZ")));
    q.addBindValue(examId);
    QVERIFY(q.exec());

    QVERIFY2(page->checkTimeout(), "exam past its deadline must be expired");
    QVERIFY2(result->text().contains(QStringLiteral("[已超时]")), qPrintable(result->text()));
    QVERIFY2(result->text().contains(QStringLiteral("得分 0")), qPrintable(result->text()));
    QVERIFY2(result->text().contains(QStringLiteral("用时 0 秒")) ||
                 result->text().contains(QStringLiteral("超时")),
             qPrintable(result->text()));
    QVERIFY2(status->text().contains(QStringLiteral("已超时")), qPrintable(status->text()));
    QVERIFY2(!finishButton->isEnabled(), "expired exam cannot be finished again");

    QListWidgetItem *row = historyRow(history, examId);
    QVERIFY(row != nullptr);
    QVERIFY2(row->text().contains(QStringLiteral("[已超时]")), qPrintable(row->text()));

    domain::Exam stored;
    QVERIFY(m_exams->find(examId, &stored).isOk());
    QCOMPARE(stored.status, domain::ExamStatus::Expired);
}

void TestExamUi::openFinishedHistoryShowsResultAndActiveResumes()
{
    // 直接用服务层做一场满分考试（题 1 正确 true、题 2 错误 false）。
    domain::ExamOptions options;
    options.subjectId = m_subjectId;
    options.questionCount = 2;
    options.timeLimitMinutes = 30;
    options.name = QStringLiteral("历史满分");
    domain::Exam finished;
    QVERIFY(m_exams->start(options, &finished).isOk());
    domain::ComposedPaper paper;
    QVERIFY(m_exams->paper(finished.id, &paper).isOk());
    QCOMPARE(paper.questions.size(), 2);
    for (const domain::Question &question : paper.questions)
    {
        const bool correctAnswer = question.id == m_questionTrue; // q1 正确题 true，q2 错误题 false
        domain::QuestionRecord record;
        QVERIFY(m_quiz->submitAnswer(finished.paperSessionId, question.id,
                                     correctAnswer ? QStringLiteral("true")
                                                   : QStringLiteral("false"),
                                     5, &record).isOk());
    }
    domain::ExamResult serviceResult;
    QVERIFY(m_exams->submit(finished.id, &serviceResult).isOk());
    QCOMPARE(serviceResult.score, 100);

    presentation::MainWindow win(services());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageExam);
    auto *page = win.findChild<presentation::ExamPage *>();
    auto *combo = win.findChild<QComboBox *>(QStringLiteral("examSubjectCombo"));
    auto *history = win.findChild<QListWidget *>(QStringLiteral("examHistoryList"));
    auto *result = win.findChild<QLabel *>(QStringLiteral("examResult"));
    auto *stem = win.findChild<QLabel *>(QStringLiteral("examStem"));
    auto *submit = win.findChild<QPushButton *>(QStringLiteral("examSubmitButton"));
    QVERIFY(page && combo && history && result && stem && submit);

    combo->setCurrentIndex(combo->findData(m_subjectId));
    QListWidgetItem *finishedRow = historyRow(history, finished.id);
    QVERIFY(finishedRow != nullptr);
    history->setCurrentItem(finishedRow);
    QVERIFY(page->openSelectedExam());
    QVERIFY2(result->text().contains(QStringLiteral("[已交卷]")), qPrintable(result->text()));
    QVERIFY2(result->text().contains(QStringLiteral("得分 100")), qPrintable(result->text()));
    QVERIFY2(result->text().contains(QStringLiteral("正确 2")), qPrintable(result->text()));
    QVERIFY2(!submit->isEnabled(), "finished exam must not accept answers");
    QVERIFY2(stem->text().contains(QStringLiteral("已结束")), qPrintable(stem->text()));

    // 再进行中的考试：答一题后换新窗口恢复，应能接着答。
    auto *countSpin = win.findChild<QSpinBox *>(QStringLiteral("examCountSpin"));
    countSpin->setValue(2);
    const qint64 activeId = page->startExam();
    QVERIFY(activeId > 0);
    QRadioButton *rightRadio = radioWithText(page, QStringLiteral("正确"));
    QVERIFY(rightRadio != nullptr);
    rightRadio->setChecked(true);
    QVERIFY(page->submitCurrent());

    presentation::MainWindow second(services());
    second.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&second));
    second.navigateTo(presentation::MainWindow::PageExam);
    auto *secondPage = second.findChild<presentation::ExamPage *>();
    auto *secondCombo = second.findChild<QComboBox *>(QStringLiteral("examSubjectCombo"));
    auto *secondHistory = second.findChild<QListWidget *>(QStringLiteral("examHistoryList"));
    auto *secondResult = second.findChild<QLabel *>(QStringLiteral("examResult"));
    auto *secondPaper = second.findChild<QListWidget *>(QStringLiteral("examPaperList"));
    auto *secondTimer = second.findChild<QLabel *>(QStringLiteral("examTimerLabel"));
    QVERIFY(secondPage && secondCombo && secondHistory && secondResult && secondPaper
            && secondTimer);
    secondCombo->setCurrentIndex(secondCombo->findData(m_subjectId));
    QListWidgetItem *activeRow = historyRow(secondHistory, activeId);
    QVERIFY(activeRow != nullptr);
    QVERIFY2(activeRow->text().contains(QStringLiteral("[进行中]")),
             qPrintable(activeRow->text()));
    secondHistory->setCurrentItem(activeRow);
    QVERIFY(secondPage->openSelectedExam());
    QVERIFY2(secondResult->text().contains(QStringLiteral("已答 1/2")),
             qPrintable(secondResult->text()));
    QVERIFY2(secondPaper->item(0)->text().contains(QStringLiteral("[已答]")),
             qPrintable(secondPaper->item(0)->text()));
    QVERIFY(secondTimer->text().contains(QStringLiteral("进行中")));
    QVERIFY(secondPaper->currentRow() == 0);
}

void TestExamUi::archivedSubjectCannotStart()
{
    presentation::MainWindow win(services());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageExam);
    auto *page = win.findChild<presentation::ExamPage *>();
    auto *combo = win.findChild<QComboBox *>(QStringLiteral("examSubjectCombo"));
    auto *status = win.findChild<QLabel *>(QStringLiteral("examStatus"));
    auto *history = win.findChild<QListWidget *>(QStringLiteral("examHistoryList"));
    QVERIFY(page && combo && status && history);

    const int archivedIndex = combo->findData(m_archivedSubjectId);
    QVERIFY(archivedIndex >= 0);
    QVERIFY2(combo->itemText(archivedIndex).contains(QStringLiteral("已归档")),
             qPrintable(combo->itemText(archivedIndex)));
    combo->setCurrentIndex(archivedIndex);
    QVERIFY(!page->startExam());
    QVERIFY2(status->text().contains(QStringLiteral("开始考试失败")),
             qPrintable(status->text()));
    QVERIFY2(status->text().contains(QStringLiteral("archived")), qPrintable(status->text()));
    QCOMPARE(history->count(), 0);
    QVERIFY(!page->isExamActive());
}

QTEST_MAIN(TestExamUi)
#include "test_exam_ui.moc"
