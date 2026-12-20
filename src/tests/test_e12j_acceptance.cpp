#include <QtTest/QtTest>

#include "TestUiUtils.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QDate>
#include <QFrame>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSet>
#include <QSignalSpy>
#include <QSqlQuery>
#include <QTemporaryDir>

#include <memory>

#include "Application/ContentGenerationService.h"
#include "Application/CurriculumService.h"
#include "Application/ExerciseService.h"
#include "Application/KnowledgeService.h"
#include "Application/LearningLoopService.h"
#include "Application/LearningService.h"
#include "Application/LessonProgressService.h"
#include "Application/ReviewService.h"
#include "Application/StudyPlanService.h"
#include "Application/SubjectService.h"
#include "Domain/AdaptivePlan.h"
#include "Domain/Curriculum.h"
#include "Domain/Exercise.h"
#include "Domain/LearningLoop.h"
#include "Domain/LessonProgress.h"
#include "Domain/StudyPlan.h"
#include "Domain/Subject.h"
#include "Infrastructure/CurriculumRepository.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Presentation/MainWindow.h"
#include "Presentation/pages/HomePage.h"
#include "Presentation/pages/StudySessionPage.h"
#include "Presentation/widgets/SectionCard.h"

using namespace kf;
using namespace kf::domain;
using namespace kf::application;
using namespace kf::infra;
using namespace kf::presentation;

namespace
{

QJsonObject parseObj(const QString &json)
{
    return QJsonDocument::fromJson(json.toUtf8()).object();
}

QString toJson(const QJsonObject &obj)
{
    return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
}

/// 无 LLM、仅规则+资料时编程领域也能通过可学性门槛的真实资料（含示例代码围栏）。
QString richProgrammingContent(const QString &title)
{
    return QStringLiteral(
               "%1 是 C++ 编程中的核心概念，用于在对象作用域结束时自动管理资源并避免内存泄漏。\n"
               "核心原理：%1 通过 RAII（资源获取即初始化）把资源生命周期绑定到对象上，"
               "对象析构时自动释放持有的资源，从而避免忘记释放或异常路径下的泄漏。\n"
               "```cpp\n#include <memory>\nint main() { std::unique_ptr<int> p(new int(42)); return *p; }\n```\n"
               "使用时注意：不要手动释放同一资源；传入函数时留意所有权是否转移；多线程共享时保证访问安全。")
        .arg(title);
}

struct Fx
{
    QTemporaryDir dir;
    std::unique_ptr<Database> db;

    bool open(const QString &tag)
    {
        if (!dir.isValid())
            return false;
        db = std::make_unique<Database>(QStringLiteral("e12j-%1").arg(tag));
        return db->open(dir.path() + QStringLiteral("/%1.db").arg(tag)).isOk();
    }

    qint64 newSubject(const QString &name)
    {
        qint64 id = 0;
        if (!SubjectService(*db).create(name, QString(), QString(), &id).isOk())
            return 0;
        return id;
    }

    qint64 addNode(qint64 subjectId, const QString &name, const QString &description,
                   const QString &content)
    {
        KnowledgeCandidate candidate;
        candidate.name = name;
        candidate.summary = description;
        candidate.score = 0.5;
        candidate.confidence = 0.5;
        candidate.algorithm = QStringLiteral("fixture");
        candidate.algorithmVersion = QStringLiteral("v1");
        qint64 id = 0;
        if (!KnowledgeRepository(*db).upsertCandidate(subjectId, candidate, nullptr, &id).isOk())
            return 0;
        QSqlQuery q(db->acquireForCurrentThread());
        if (!q.prepare(QStringLiteral("UPDATE knowledge_points SET description=?,content=? WHERE id=?")))
            return 0;
        q.addBindValue(description);
        q.addBindValue(content);
        q.addBindValue(id);
        if (!q.exec())
            return 0;
        if (!KnowledgeService(*db).confirm(id).isOk())
            return 0;
        return id;
    }

    qint64 addEvidence(qint64 knowledgeId, const QString &text)
    {
        QSqlQuery q(db->acquireForCurrentThread());
        if (!q.prepare(QStringLiteral(
                "INSERT INTO knowledge_sources(knowledge_id,evidence_text,relation_type) VALUES(?,?,?)")))
            return 0;
        q.addBindValue(knowledgeId);
        q.addBindValue(text);
        q.addBindValue(QStringLiteral("evidence"));
        if (!q.exec())
            return 0;
        return q.lastInsertId().toLongLong();
    }

    bool buildCourse(qint64 subjectId, QList<qint64> *lessonIds)
    {
        CurriculumService service(*db);
        QList<ModuleDraft> modules;
        if (!service.preview(subjectId, {}, &modules).isOk())
            return false;
        CurriculumRepository repo(*db);
        return repo.rebuildFromKnowledge(subjectId, modules, CurriculumService::algorithmVersion(),
                                         lessonIds)
            .isOk();
    }
};

struct Chain
{
    qint64 subjectId = 0;
    qint64 lessonId = 0;
    QList<qint64> lessonIds;
};

/// 真实服务链：主题 → 知识点（含证据）→ 课程构建 → 内容生成（16 项章节）→ 可学课时。
Chain prepareReadyCourse(Fx &fx, const QString &subjectName, const QStringList &nodeNames,
                         int *outReadyCount = nullptr)
{
    Chain c;
    c.subjectId = fx.newSubject(subjectName);
    if (c.subjectId <= 0)
        return Chain{};
    for (const QString &name : nodeNames)
    {
        const qint64 nodeId = fx.addNode(c.subjectId, name,
                                         QStringLiteral("C++ 核心机制：%1").arg(name),
                                         richProgrammingContent(name));
        if (nodeId <= 0)
            return Chain{};
        if (fx.addEvidence(nodeId, QStringLiteral("%1 通过 RAII 在离开作用域时自动释放资源。").arg(name)) <= 0)
            return Chain{};
    }
    if (!fx.buildCourse(c.subjectId, &c.lessonIds) || c.lessonIds.isEmpty())
        return Chain{};

    ContentGenerationService content(*fx.db);
    ContentGenerationOptions opt;
    opt.days = 30;
    opt.maxLessons = static_cast<int>(c.lessonIds.size());
    ContentGenerationReport report;
    if (!content.generateForSubject(c.subjectId, opt, &report).isOk())
        return Chain{};
    if (outReadyCount)
        *outReadyCount = report.lessonsReady;
    if (report.lessonsReady < 1)
        return Chain{};

    QList<CurriculumRepository::LessonRow> rows;
    if (!CurriculumRepository(*fx.db).listLessons(c.subjectId, &rows).isOk())
        return Chain{};
    for (const CurriculumRepository::LessonRow &row : rows)
    {
        if (row.status == LessonStatus::Ready)
        {
            c.lessonId = row.id;
            break;
        }
    }
    return c;
}

/// 以真实正确答案/错误答案构造提交 JSON（用于闭环模拟，不走界面）。
QString responseFor(const Exercise &e, bool correct)
{
    const QJsonObject ans = parseObj(e.answerJson);
    QJsonObject resp;
    switch (e.type)
    {
    case ExerciseType::Single:
    {
        const int correctIdx = ans.value(QStringLiteral("answers")).toArray().at(0).toInt();
        const int idx = correct ? correctIdx : (correctIdx + 1) % qMax(1, e.options.size());
        resp.insert(QStringLiteral("options"), QJsonArray{ idx });
        break;
    }
    case ExerciseType::Multiple:
    {
        QJsonArray arr;
        const QJsonArray expected = ans.value(QStringLiteral("answers")).toArray();
        if (correct)
        {
            for (const QJsonValue &v : expected)
                arr.append(v.toInt());
        }
        else
        {
            bool added = false;
            for (int i = 0; i < e.options.size() && !added; ++i)
            {
                bool isCorrect = false;
                for (const QJsonValue &v : expected)
                    if (v.toInt() == i)
                        isCorrect = true;
                if (!isCorrect)
                {
                    arr.append(i);
                    added = true;
                }
            }
            // 没有全错选项时只选一个正确项 → 部分正确（仍不算答对）。
            if (!added && expected.size() > 1)
                arr.append(expected.at(0).toInt());
        }
        resp.insert(QStringLiteral("options"), arr);
        break;
    }
    case ExerciseType::Judge:
    {
        const bool value = ans.value(QStringLiteral("answer")).toBool();
        resp.insert(QStringLiteral("value"), correct ? value : !value);
        break;
    }
    case ExerciseType::Blank:
        resp.insert(QStringLiteral("text"),
                    correct ? ans.value(QStringLiteral("answers")).toArray().at(0).toString()
                            : QStringLiteral("错误术语"));
        break;
    case ExerciseType::ShortAnswer:
        resp.insert(QStringLiteral("text"),
                    correct ? ans.value(QStringLiteral("reference")).toString()
                            : QStringLiteral("完全无关的回答"));
        break;
    case ExerciseType::Coding:
        resp.insert(QStringLiteral("code"),
                    correct ? ans.value(QStringLiteral("reference")).toString()
                            : QStringLiteral("int x;"));
        break;
    }
    return toJson(resp);
}

/// 按题型驱动 StudySessionPage 练习面板的作答控件（六种题型各自的控件）。
bool fillAnswer(QWidget *host, const Exercise &e, bool correct)
{
    if (!host)
        return false;
    const QJsonObject ans = parseObj(e.answerJson);
    switch (e.type)
    {
    case ExerciseType::Single:
    {
        const QJsonArray arr = ans.value(QStringLiteral("answers")).toArray();
        if (arr.isEmpty() || e.options.isEmpty())
            return false;
        const int correctIdx = arr.at(0).toInt();
        const int idx = correct ? correctIdx : (correctIdx + 1) % e.options.size();
        auto *radio =
            host->findChild<QRadioButton *>(QStringLiteral("sessionPracticeOption%1").arg(idx));
        if (!radio)
            return false;
        radio->setChecked(true);
        return true;
    }
    case ExerciseType::Multiple:
    {
        const QJsonArray arr = ans.value(QStringLiteral("answers")).toArray();
        if (arr.isEmpty())
            return false;
        QList<int> answers;
        for (const QJsonValue &v : arr)
            answers.append(v.toInt());
        QList<int> pick;
        if (correct)
        {
            pick = answers;
        }
        else if (answers.size() > 1)
        {
            pick = answers.mid(0, answers.size() - 1);
        }
        else
        {
            int wrong = -1;
            for (int i = 0; i < e.options.size(); ++i)
            {
                if (!answers.contains(i))
                {
                    wrong = i;
                    break;
                }
            }
            if (wrong < 0)
                return false;
            pick.append(wrong);
        }
        for (int idx : pick)
        {
            auto *check =
                host->findChild<QCheckBox *>(QStringLiteral("sessionPracticeCheck%1").arg(idx));
            if (!check)
                return false;
            check->setChecked(true);
        }
        return true;
    }
    case ExerciseType::Judge:
    {
        const bool value = ans.value(QStringLiteral("answer")).toBool();
        const bool chosen = correct ? value : !value;
        const QList<QRadioButton *> radios = host->findChildren<QRadioButton *>();
        for (QRadioButton *radio : radios)
        {
            if (radio->property("answerValue").isValid()
                && radio->property("answerValue").toBool() == chosen)
            {
                radio->setChecked(true);
                return true;
            }
        }
        return false;
    }
    case ExerciseType::Blank:
    {
        auto *edit = host->findChild<QLineEdit *>(QStringLiteral("sessionPracticeText"));
        const QJsonArray arr = ans.value(QStringLiteral("answers")).toArray();
        if (!edit || arr.isEmpty())
            return false;
        edit->setText(correct ? arr.at(0).toString() : QStringLiteral("错误术语"));
        return true;
    }
    case ExerciseType::ShortAnswer:
    {
        auto *edit = host->findChild<QPlainTextEdit *>(QStringLiteral("sessionPracticeText"));
        const QString ref = ans.value(QStringLiteral("reference")).toString();
        if (!edit || ref.isEmpty())
            return false;
        edit->setPlainText(correct ? ref : QStringLiteral("完全无关的回答内容"));
        return true;
    }
    case ExerciseType::Coding:
    {
        auto *edit = host->findChild<QPlainTextEdit *>(QStringLiteral("sessionPracticeText"));
        const QString ref = ans.value(QStringLiteral("reference")).toString();
        if (!edit || ref.isEmpty())
            return false;
        edit->setPlainText(correct ? ref : QStringLiteral("int x;"));
        return true;
    }
    }
    return false;
}

} // namespace

class TestE12JAcceptance : public QObject
{
    Q_OBJECT

private slots:
    void endToEndLessonToPracticeToHome();
    void wrongAnswersLandInNeedsReviewWithReviewQueue();
    void thirtyDaySimulation();
    void compactViewportOfflineDegradeAndNoLlm();
    void practicePanelHonestWithoutLoopService();
};

/// 未注入闭环服务时：练习面板仍可判分（回退 ExerciseService::submitAnswer），
/// 但不冒充已写入作答流水/掌握度；未注入练习服务时按钮隐藏，不报错。
void TestE12JAcceptance::practicePanelHonestWithoutLoopService()
{
    Fx fx;
    QVERIFY(fx.open(QStringLiteral("fallback")));
    const Chain chain = prepareReadyCourse(fx, QStringLiteral("C++ 无闭环降级"),
                                           { QStringLiteral("智能指针") });
    QVERIFY(chain.lessonId > 0);

    LessonProgressService progress(*fx.db);
    ExerciseService exercises(*fx.db);
    QVERIFY(exercises.generateForLesson(chain.lessonId).isOk());

    {
        // 只注入进度服务：练习按钮隐藏，不会假装可用
        StudySessionPage page(&progress);
        QVERIFY(page.loadLesson(chain.lessonId));
        auto *practiceButton =
            page.findChild<QPushButton *>(QStringLiteral("sessionPracticeButton"));
        QVERIFY(practiceButton != nullptr);
        QVERIFY(!practiceButton->isVisible());
        page.openPractice();
        QVERIFY(!page.isPracticeOpen());
    }

    {
        // 有练习服务但无闭环服务：能判分、给反馈，但不写 exercise_attempts
        StudySessionPage page(&progress, &exercises, nullptr);
        page.resize(1100, 720);
        page.show();
        QVERIFY(kf::testutil::waitForWindowExposed(&page));
        QVERIFY(page.loadLesson(chain.lessonId));
        page.openPractice();
        QVERIFY(page.isPracticeOpen());
        QVERIFY(page.exerciseCount() >= 1);
        QList<Exercise> list;
        QVERIFY(exercises.listForLesson(chain.lessonId, true, &list).isOk());
        QCOMPARE(list.size(), page.exerciseCount());
        QWidget *host = page.findChild<QWidget *>(QStringLiteral("sessionPracticeAnswerHost"));
        QVERIFY(host != nullptr);
        QVERIFY(fillAnswer(host, list.first(), true));
        auto *submit =
            page.findChild<QPushButton *>(QStringLiteral("sessionPracticeSubmitButton"));
        QVERIFY(submit != nullptr);
        QTest::mouseClick(submit, Qt::LeftButton);
        auto *feedback = page.findChild<QLabel *>(QStringLiteral("sessionPracticeFeedback"));
        QVERIFY(feedback != nullptr);
        QVERIFY(feedback->isVisible());
        QVERIFY2(feedback->text().contains(QStringLiteral("回答正确")), qPrintable(feedback->text()));
        QVERIFY2(!feedback->text().contains(QStringLiteral("课时状态")),
                 "无闭环服务时不得伪报掌握度/状态更新");

        QSqlQuery q(fx.db->acquireForCurrentThread());
        QVERIFY(q.exec(QStringLiteral("SELECT COUNT(*) FROM exercise_attempts WHERE lesson_id=%1")
                           .arg(chain.lessonId)));
        QVERIFY(q.next());
        QCOMPARE(q.value(0).toInt(), 0);
    }
}

/// 场景 D（正向全链路）：主题 → 课程 → 16 项讲解 → 六题型练习/自测/判分 →
/// 真实计时 → 完成（finishLesson 自动排次日复习）→ 掌握度/状态 → 每日总结 →
/// 首页「继续学习」与「我的学习」显示，全程在真实页面与服务上完成。
void TestE12JAcceptance::endToEndLessonToPracticeToHome()
{
    Fx fx;
    QVERIFY(fx.open(QStringLiteral("e2e")));
    int readyCount = 0;
    const Chain chain = prepareReadyCourse(
        fx, QStringLiteral("C++ 端到端全链路"),
        { QStringLiteral("智能指针"), QStringLiteral("移动语义") }, &readyCount);
    QVERIFY(chain.subjectId > 0);
    QVERIFY2(readyCount >= 1, "无 LLM 模式下真实内容生成也必须产出可学课时");
    QVERIFY(chain.lessonId > 0);

    CurriculumRepository curriculum(*fx.db);
    QList<CurriculumRepository::SectionRow> rows;
    QVERIFY(curriculum.listSections(chain.lessonId, &rows).isOk());
    QCOMPARE(rows.size(), ContentGenerationService::moduleCount(DomainTemplate::Programming));

    LessonProgressService progress(*fx.db);
    ExerciseService exercises(*fx.db);
    LearningLoopService loop(*fx.db);

    StudySessionPage page(&progress, &exercises, &loop);
    page.resize(1180, 780);
    page.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&page));
    QVERIFY(page.loadLesson(chain.lessonId));
    QCOMPARE(page.sectionCount(), ContentGenerationService::moduleCount(DomainTemplate::Programming));
    QCOMPARE(page.currentSectionIndex(), 0);

    // 讲解：进入下一节（真实计时同步推进）
    auto *nextSection = page.findChild<QPushButton *>(QStringLiteral("sessionNextButton"));
    QVERIFY(nextSection != nullptr);
    QTest::mouseClick(nextSection, Qt::LeftButton);
    QCOMPARE(page.currentSectionIndex(), 1);
    QTest::qWait(1100);
    // 暂停即把真实计时秒数落库（不接受手填时长）
    page.pauseLearning();
    page.resumeLearning();

    // 练习与自测：点开即按需生成/读取题目，不手动跳页
    auto *practiceButton = page.findChild<QPushButton *>(QStringLiteral("sessionPracticeButton"));
    QVERIFY(practiceButton != nullptr);
    QVERIFY(practiceButton->isVisible());
    QTest::mouseClick(practiceButton, Qt::LeftButton);
    QVERIFY(page.isPracticeOpen());

    auto *meta = page.findChild<QLabel *>(QStringLiteral("sessionPracticeMeta"));
    auto *host = page.findChild<QWidget *>(QStringLiteral("sessionPracticeAnswerHost"));
    auto *submit = page.findChild<QPushButton *>(QStringLiteral("sessionPracticeSubmitButton"));
    auto *nextExercise = page.findChild<QPushButton *>(QStringLiteral("sessionPracticeNextButton"));
    auto *feedback = page.findChild<QLabel *>(QStringLiteral("sessionPracticeFeedback"));
    QVERIFY(meta && host && submit && nextExercise && feedback);

    const int total = page.exerciseCount();
    QVERIFY2(total >= 3, qPrintable(QStringLiteral("真实内容生成的练习题过少：%1").arg(total)));
    QList<Exercise> withAnswers;
    QVERIFY(exercises.listForLesson(chain.lessonId, true, &withAnswers).isOk());
    QCOMPARE(withAnswers.size(), total);

    int answered = 0;
    QSet<int> seenTypes;
    for (int i = 0; i < total; ++i)
    {
        QCOMPARE(page.exerciseIndex(), i);
        const Exercise &ex = withAnswers.at(i);
        seenTypes.insert(static_cast<int>(ex.type));
        QVERIFY2(fillAnswer(host, ex, true),
                 qPrintable(QStringLiteral("第 %1 题（%2）缺少作答控件")
                                .arg(i + 1)
                                .arg(exerciseTypeLabel(ex.type))));
        QTest::mouseClick(submit, Qt::LeftButton);
        ++answered;
        QVERIFY2(feedback->isVisible(), "提交后必须显示判分反馈");
        QVERIFY2(feedback->text().contains(QStringLiteral("回答正确")),
                 qPrintable(QStringLiteral("第 %1 题反馈：%2").arg(i + 1).arg(feedback->text())));
        QVERIFY2(meta->text().contains(QStringLiteral("已答 %1 题").arg(answered)),
                 qPrintable(meta->text()));
        if (i + 1 < total)
        {
            QVERIFY(nextExercise->isEnabled());
            QTest::mouseClick(nextExercise, Qt::LeftButton);
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            QCOMPARE(page.exerciseIndex(), i + 1);
        }
    }
    QVERIFY2(seenTypes.size() >= 3, "真实内容生成的练习应覆盖至少 3 种题型");
    QVERIFY(!nextExercise->isEnabled());
    QVERIFY2(meta->text().contains(QStringLiteral("已答 %1 题（答对 %1）").arg(total)),
             qPrintable(meta->text()));

    // 作答流水真实落库
    {
        QSqlQuery q(fx.db->acquireForCurrentThread());
        q.prepare(QStringLiteral(
            "SELECT COUNT(*), COALESCE(SUM(correct),0) FROM exercise_attempts WHERE lesson_id=?"));
        q.addBindValue(chain.lessonId);
        QVERIFY(q.exec());
        QVERIFY(q.next());
        QCOMPARE(q.value(0).toInt(), total);
        QCOMPARE(q.value(1).toInt(), total);
    }

    // 完成前：未完成课时状态不高于学习中，掌握度封顶 60（不虚增）
    LessonProgressRecord record;
    QVERIFY(progress.progressFor(chain.lessonId, &record).isOk());
    QCOMPARE(static_cast<int>(record.status), static_cast<int>(LessonProgressStatus::Learning));
    QVERIFY2(record.masteryScore <= 60.0, "未完成课时掌握度不得虚高超过 60");
    QVERIFY(record.accumulatedSeconds >= 1);

    // 完成本课 → finishLesson：自动安排次日复习 + 按已有作答重评掌握度
    auto *completeButton = page.findChild<QPushButton *>(QStringLiteral("sessionCompleteButton"));
    QVERIFY(completeButton != nullptr);
    QSignalSpy finishedSpy(&page, &StudySessionPage::lessonFinished);
    QTest::mouseClick(completeButton, Qt::LeftButton);
    QVERIFY(page.isCompleted());
    QCOMPARE(finishedSpy.size(), 1);
    QVERIFY(progress.progressFor(chain.lessonId, &record).isOk());
    QVERIFY(!record.completedAt.isEmpty());
    if (total >= 3)
    {
        QVERIFY2(record.status == LessonProgressStatus::Verified
                     || record.status == LessonProgressStatus::Mastered,
                 qPrintable(QStringLiteral("全部答对且 ≥3 题后状态应升级，实际 %1")
                                .arg(static_cast<int>(record.status))));
        QVERIFY(record.masteryScore >= 70.0);
    }

    // 自动排复习：知识点次日到期（SM-2 初始间隔）
    QList<qint64> knowledgeIds;
    QVERIFY(curriculum.listLessonKnowledgeIds(chain.lessonId, &knowledgeIds).isOk());
    QVERIFY(!knowledgeIds.isEmpty());
    ReviewService reviews(*fx.db);
    ReviewState reviewState;
    bool reviewFound = false;
    QVERIFY(reviews.state(knowledgeIds.first(), &reviewState, &reviewFound).isOk());
    QVERIFY(reviewFound);
    QCOMPARE(reviewState.dueDate, QDate::currentDate().addDays(1).toString(Qt::ISODate));

    // 每日总结落库（真实计数，无假数据）
    DailySummary summary;
    QVERIFY(loop.summarizeDay(chain.subjectId, QDate::currentDate(), &summary).isOk());
    QCOMPARE(summary.attemptCount, total);
    QCOMPARE(summary.correctAttempts, total);
    QVERIFY(summary.hasAttempts);
    QCOMPARE(summary.accuracyPercent, 100);
    QCOMPARE(summary.lessonsCompleted, 1);
    // 首次复习按 SM-2 排在次日：当日到期/逾期如实为 0（不伪造「今日到期」）
    QCOMPARE(summary.dueReviews, 0);
    QCOMPARE(summary.overdueReviews, 0);
    QVERIFY(!summary.recommendations.isEmpty());
    QVERIFY(summary.payloadJson.contains(QStringLiteral("e12h-learning-loop-v1")));

    // 主界面：首页「继续学习」读到真实进度，一键进入独立学习界面（隐藏侧栏）
    SubjectService subjects(*fx.db);
    KnowledgeService knowledge(*fx.db);
    StudyPlanService plans(*fx.db);
    LearningService learning(*fx.db);
    AppServices services;
    services.subjects = &subjects;
    services.knowledge = &knowledge;
    services.plans = &plans;
    services.learning = &learning;
    services.lessonProgress = &progress;
    services.database = fx.db.get();
    services.exercise = &exercises;
    services.learningLoop = &loop;

    MainWindow win(services);
    win.resize(1180, 780);
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    QCOMPARE(win.currentPageIndex(), static_cast<int>(MainWindow::PageHome));

    auto *homePage = win.findChild<HomePage *>();
    QVERIFY(homePage != nullptr);
    auto *continueSummary = homePage->findChild<QLabel *>(QStringLiteral("continueSummary"));
    QVERIFY(continueSummary != nullptr);
    QVERIFY2(continueSummary->text().contains(QStringLiteral("已学完 1")),
             qPrintable(continueSummary->text()));
    auto *homeContinue = homePage->findChild<QPushButton *>(QStringLiteral("homeContinueButton"));
    QVERIFY(homeContinue != nullptr);
    QVERIFY(homeContinue->isVisible());
    if (auto *scroll = win.findChild<QScrollArea *>(QStringLiteral("homeScroll")))
    {
        scroll->ensureWidgetVisible(homeContinue, 0, 12);
        QCoreApplication::processEvents();
    }
    QTest::mouseClick(homeContinue, Qt::LeftButton);
    QCOMPARE(win.currentPageIndex(), static_cast<int>(MainWindow::PageStudySession));
    QVERIFY2(!win.isSidebarVisible(), "进入独立学习界面必须隐藏侧栏");

    // 主窗口装配的会话页也能直接打开练习与自测（服务已注入）
    auto *sessionPage = win.findChild<StudySessionPage *>();
    QVERIFY(sessionPage != nullptr);
    auto *winPractice = sessionPage->findChild<QPushButton *>(QStringLiteral("sessionPracticeButton"));
    QVERIFY(winPractice != nullptr);
    QVERIFY(winPractice->isVisible());
    QTest::mouseClick(winPractice, Qt::LeftButton);
    QVERIFY(sessionPage->isPracticeOpen());
    QVERIFY(sessionPage->exerciseCount() >= 1);
    auto *winCard = sessionPage->findChild<QFrame *>(QStringLiteral("sessionPracticeCard"));
    QVERIFY(winCard != nullptr);
    QVERIFY(winCard->isVisible());

    // 「我的学习」每日总结卡片展示刚生成的真实总结
    win.navigateTo(MainWindow::PageMyLearning);
    QCOMPARE(win.currentPageIndex(), static_cast<int>(MainWindow::PageMyLearning));
    auto *dailyList = win.findChild<QListWidget *>(QStringLiteral("myLearningDailyList"));
    QVERIFY(dailyList != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(dailyList->count() >= 1, 2000);
    const QString dailyText = dailyList->item(0)->text();
    QVERIFY2(dailyText.contains(QStringLiteral("答题正确率 100%")), qPrintable(dailyText));
    QVERIFY2(dailyText.contains(QStringLiteral("完成课时 1")), qPrintable(dailyText));
}

/// 场景 D（错题闭环）：连续 3 次未答对 → 需重学 + 掌握度封顶 + SM-2 q=1 复习流水。
void TestE12JAcceptance::wrongAnswersLandInNeedsReviewWithReviewQueue()
{
    Fx fx;
    QVERIFY(fx.open(QStringLiteral("wrong")));
    const Chain chain =
        prepareReadyCourse(fx, QStringLiteral("C++ 错题闭环"), { QStringLiteral("智能指针") });
    QVERIFY(chain.lessonId > 0);
    const QDate today = QDate::currentDate();

    LessonProgressService progress(*fx.db);
    ExerciseService exercises(*fx.db);
    LearningLoopService loop(*fx.db);
    // 完成课时（完成 ≠ 掌握），后续状态全靠真实作答推动
    QVERIFY(loop.finishLesson(chain.lessonId, today).isOk());

    QList<Exercise> withAnswers;
    QVERIFY(exercises.generateForLesson(chain.lessonId).isOk());
    QVERIFY(exercises.listForLesson(chain.lessonId, true, &withAnswers).isOk());
    QVERIFY(!withAnswers.isEmpty());
    const Exercise first = withAnswers.first();

    StudySessionPage page(&progress, &exercises, &loop);
    page.resize(1180, 780);
    page.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&page));
    auto *feedback = page.findChild<QLabel *>(QStringLiteral("sessionPracticeFeedback"));
    QVERIFY(feedback != nullptr);

    for (int k = 0; k < 3; ++k)
    {
        QVERIFY(page.loadLesson(chain.lessonId));
        page.openPractice();
        QVERIFY(page.isPracticeOpen());
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCOMPARE(page.exerciseIndex(), 0);
        auto *host = page.findChild<QWidget *>(QStringLiteral("sessionPracticeAnswerHost"));
        auto *submit =
            page.findChild<QPushButton *>(QStringLiteral("sessionPracticeSubmitButton"));
        QVERIFY(host && submit);
        QVERIFY(fillAnswer(host, first, false));
        QTest::mouseClick(submit, Qt::LeftButton);
        QVERIFY2(feedback->isVisible(), "答错后必须给出判分反馈");
        QVERIFY2(!feedback->text().contains(QStringLiteral("回答正确")),
                 qPrintable(feedback->text()));
        QVERIFY2(feedback->text().contains(QStringLiteral("参考答案")),
                 qPrintable(feedback->text()));
        QVERIFY2(feedback->text().contains(QStringLiteral("解析")), qPrintable(feedback->text()));
    }

    // 连续第 3 次未答对：需重学 + 掌握度封顶 35
    LessonProgressRecord record;
    QVERIFY(progress.progressFor(chain.lessonId, &record).isOk());
    QCOMPARE(static_cast<int>(record.status),
             static_cast<int>(LessonProgressStatus::NeedsReview));
    QVERIFY2(record.masteryScore <= 35.0, qPrintable(QStringLiteral("掌握度 %1 应 ≤35").arg(record.masteryScore)));
    QVERIFY2(feedback->text().contains(QStringLiteral("需要重学")), qPrintable(feedback->text()));

    // 复习状态存在且次日到期；每次答错按 SM-2 q=1 写入复习流水
    QList<qint64> knowledgeIds;
    QVERIFY(CurriculumRepository(*fx.db).listLessonKnowledgeIds(chain.lessonId, &knowledgeIds).isOk());
    QVERIFY(!knowledgeIds.isEmpty());
    ReviewService reviews(*fx.db);
    ReviewState state;
    bool found = false;
    QVERIFY(reviews.state(knowledgeIds.first(), &state, &found).isOk());
    QVERIFY(found);
    QCOMPARE(state.dueDate, today.addDays(1).toString(Qt::ISODate));

    QSqlQuery q(fx.db->acquireForCurrentThread());
    QVERIFY(q.exec(QStringLiteral("SELECT COUNT(*), MIN(quality) FROM review_records WHERE knowledge_id=%1")
                       .arg(knowledgeIds.first())));
    QVERIFY(q.next());
    QVERIFY2(q.value(0).toInt() >= 3, "每次答错都必须写入复习流水");
    QCOMPARE(q.value(1).toInt(), 1);
}

/// 场景 E：30 天长期模拟——按真实计划推进每日任务（新学/练习/复习/测试）、
/// 作答、复习衰减、自适应重排（留痕）与每日总结；第 5 天模拟薄弱日（答错）。
/// 真实数据校验：30 条 daily_summaries、≥5 条 plan_revisions、作答/复习落库、
/// 已完成任务在重排后仍保留完成状态。
void TestE12JAcceptance::thirtyDaySimulation()
{
    Fx fx;
    QVERIFY(fx.open(QStringLiteral("30d")));
    const QStringList nodes = { QStringLiteral("智能指针"), QStringLiteral("移动语义"),
                                QStringLiteral("模板与泛型"), QStringLiteral("并发与线程"),
                                QStringLiteral("RAII 资源管理") };
    int readyCount = 0;
    const Chain chain =
        prepareReadyCourse(fx, QStringLiteral("C++ 30 天冲刺"), nodes, &readyCount);
    QVERIFY(chain.subjectId > 0);
    QVERIFY2(readyCount >= 1, "真实内容生成必须产出可学课时");

    LessonProgressService progress(*fx.db);
    ExerciseService exercises(*fx.db);
    LearningLoopService loop(*fx.db);
    StudyPlanService plans(*fx.db);

    // 每个 ready 课时预生成练习（来自真实章节内容）
    QList<qint64> readyLessons;
    QList<CurriculumRepository::LessonRow> lessonRows;
    QVERIFY(CurriculumRepository(*fx.db).listLessons(chain.subjectId, &lessonRows).isOk());
    for (const CurriculumRepository::LessonRow &row : lessonRows)
    {
        if (row.status != LessonStatus::Ready)
            continue;
        const AppError exErr = exercises.generateForLesson(row.id);
        QVERIFY2(exErr.isOk(), qPrintable(QStringLiteral("课时 %1 生成练习失败：%2")
                                              .arg(row.id)
                                              .arg(exErr.message())));
        QList<Exercise> list;
        QVERIFY(exercises.listForLesson(row.id, true, &list).isOk());
        if (!list.isEmpty())
            readyLessons.append(row.id);
    }
    QVERIFY2(!readyLessons.isEmpty(), "可学课时必须能生成练习题，否则无法模拟作答");

    PlanGenerationResult gen;
    const AppError genErr = plans.generateSimplified(chain.subjectId, 45, 30, &gen);
    QVERIFY2(genErr.isOk(), qPrintable(genErr.message()));
    QVERIFY(gen.planId > 0);
    QVERIFY2(gen.usedCurriculum, "有 ready 课时时排课必须走课时级课程排课");
    QVERIFY(!gen.tasks.isEmpty());
    StudyPlan plan;
    QVERIFY(plans.find(gen.planId, &plan).isOk());
    const QDate start = QDate::currentDate();
    QCOMPARE(plan.startDate, start);

    QSet<qint64> completedLessonIds;
    QSet<qint64> completedTaskIds;
    int summaries = 0;
    int attempts = 0;
    int revisions = 0;
    int decayHits = 0;
    int tasksDone = 0;

    for (int day = 0; day < 30; ++day)
    {
        const QDate date = start.addDays(day);
        QList<DailyTask> tasks;
        QVERIFY(plans.listTasks(gen.planId, &tasks).isOk());
        QList<DailyTask> todayTasks;
        for (const DailyTask &t : tasks)
            if (t.date == date && t.status == TaskStatus::Pending)
                todayTasks.append(t);

        for (const DailyTask &task : todayTasks)
        {
            if (task.lessonId > 0 && readyLessons.contains(task.lessonId))
            {
                QList<Exercise> list;
                if (exercises.listForLesson(task.lessonId, true, &list).isOk() && !list.isEmpty())
                {
                    if (task.taskType == TaskType::New && !completedLessonIds.contains(task.lessonId))
                    {
                        LessonProgressRecord rec;
                        const AppError startErr = progress.start(task.lessonId, &rec);
                        QVERIFY2(startErr.isOk(), qPrintable(startErr.message()));
                        QVERIFY(progress.accumulateSeconds(task.lessonId, 300, &rec).isOk());
                        LoopEvaluation eval;
                        int enrolled = 0;
                        const AppError finErr = loop.finishLesson(task.lessonId, date, &enrolled, &eval);
                        QVERIFY2(finErr.isOk(),
                                 qPrintable(QStringLiteral("第 %1 天完成课时失败：%2")
                                                .arg(day + 1)
                                                .arg(finErr.message())));
                        completedLessonIds.insert(task.lessonId);
                    }
                    const Exercise &e = list.first();
                    const bool correct = (day % 5 != 4); // 每 5 天模拟一次薄弱日
                    ExerciseResult result;
                    LoopEvaluation eval;
                    const AppError attErr = loop.recordAttempt(task.lessonId, e.id,
                                                               responseFor(e, correct), date,
                                                               &result, &eval);
                    QVERIFY2(attErr.isOk(),
                             qPrintable(QStringLiteral("第 %1 天作答失败：%2")
                                            .arg(day + 1)
                                            .arg(attErr.message())));
                    ++attempts;
                }
            }
            const AppError doneErr = plans.completeTask(task.id);
            QVERIFY2(doneErr.isOk(), qPrintable(QStringLiteral("第 %1 天完成任务失败：%2")
                                                    .arg(day + 1)
                                                    .arg(doneErr.message())));
            completedTaskIds.insert(task.id);
            ++tasksDone;
        }

        int decayed = 0;
        QVERIFY(loop.applyReviewDecay(chain.subjectId, date, &decayed).isOk());
        decayHits += decayed;

        // 每 5 天自适应重排一次（保留已完成、顺延未完成、薄弱加练，写 plan_revisions 留痕）
        if (day % 5 == 4 && day < 25)
        {
            AdaptivePlanOptions options;
            AdaptivePlanResult result;
            qint64 revisionId = 0;
            const AppError resErr = loop.reschedulePlan(gen.planId, options, &result, &revisionId);
            QVERIFY2(resErr.isOk(),
                     qPrintable(QStringLiteral("第 %1 天重排失败：%2")
                                    .arg(day + 1)
                                    .arg(resErr.message())));
            QVERIFY(revisionId > 0);
            ++revisions;
        }

        DailySummary summary;
        const AppError sumErr = loop.summarizeDay(chain.subjectId, date, &summary);
        QVERIFY2(sumErr.isOk(), qPrintable(QStringLiteral("第 %1 天总结失败：%2")
                                               .arg(day + 1)
                                               .arg(sumErr.message())));
        QVERIFY(summary.payloadJson.contains(QStringLiteral("e12h-learning-loop-v1")));
        ++summaries;
    }

    QCOMPARE(summaries, 30);
    QVERIFY2(attempts > 0, "30 天模拟必须产生真实作答");
    QVERIFY2(tasksDone > 0, "30 天模拟必须完成真实任务");
    QVERIFY2(revisions >= 5, "30 天内应完成至少 5 次自适应重排并留痕");
    QVERIFY2(!completedLessonIds.isEmpty(), "30 天内应至少学完 1 个课时");

    // 30 条每日总结（同主题同日期唯一）
    {
        QSqlQuery q(fx.db->acquireForCurrentThread());
        QVERIFY(q.exec(QStringLiteral("SELECT COUNT(*) FROM daily_summaries WHERE subject_id=%1")
                           .arg(chain.subjectId)));
        QVERIFY(q.next());
        QCOMPARE(q.value(0).toInt(), 30);
    }
    // 修改留痕：自适应重排写入 plan_revisions 且带算法标识（建计划本身的初始留痕不计入）
    {
        QSqlQuery q(fx.db->acquireForCurrentThread());
        QVERIFY(q.exec(QStringLiteral(
            "SELECT COUNT(*) FROM plan_revisions WHERE plan_id=%1 AND algorithm_version='b08-adaptive-v1'")
                           .arg(gen.planId)));
        QVERIFY(q.next());
        QCOMPARE(q.value(0).toInt(), revisions);
    }
    // 作答、复习状态真实落库
    {
        QSqlQuery q(fx.db->acquireForCurrentThread());
        QVERIFY(q.exec(QStringLiteral("SELECT COUNT(*) FROM exercise_attempts")));
        QVERIFY(q.next());
        QCOMPARE(q.value(0).toInt(), attempts);
        QSqlQuery r(fx.db->acquireForCurrentThread());
        QVERIFY(r.exec(QStringLiteral("SELECT COUNT(*) FROM review_states")));
        QVERIFY(r.next());
        QVERIFY(r.value(0).toInt() >= 1);
    }

    // 多次自适应重排后：已完成任务仍保留完成状态（不丢已完成的学习记录）
    QList<DailyTask> finalTasks;
    QVERIFY(plans.listTasks(gen.planId, &finalTasks).isOk());
    QHash<qint64, TaskStatus> statusById;
    for (const DailyTask &t : finalTasks)
        statusById.insert(t.id, t.status);
    int keptCompleted = 0;
    for (qint64 id : completedTaskIds)
        if (statusById.value(id, TaskStatus::Pending) == TaskStatus::Completed)
            ++keptCompleted;
    QCOMPARE(keptCompleted, completedTaskIds.size());
    Q_UNUSED(decayHits);
}

/// 场景 F（部分）：960×600 紧凑窗口 + 无 LLM/断网降级（注入空增强器）仍可讲解/练习/判分。
void TestE12JAcceptance::compactViewportOfflineDegradeAndNoLlm()
{
    Fx fx;
    QVERIFY(fx.open(QStringLiteral("ui")));
    const Chain chain = prepareReadyCourse(fx, QStringLiteral("C++ 界面体验"),
                                           { QStringLiteral("长代码与低分辨率") });
    QVERIFY(chain.lessonId > 0);

    // 无 LLM（未注入增强器 = 无 Key/断网）：规则+资料降级，仍产出 16 项章节并可学
    ContentGenerationService content(*fx.db);
    ContentGenerationOptions copt;
    copt.force = true;
    copt.allowLlm = false;
    copt.maxLessons = 1;
    ContentGenerationReport rep;
    QVERIFY(content.generateForSubject(chain.subjectId, copt, &rep).isOk());
    QCOMPARE(rep.llmUsed, 0);
    QCOMPARE(rep.domainTemplate, QStringLiteral("programming"));
    QVERIFY(rep.sectionsWritten >= ContentGenerationService::moduleCount(DomainTemplate::Programming));

    LessonProgressService progress(*fx.db);
    ExerciseService exercises(*fx.db);
    LearningLoopService loop(*fx.db);
    StudySessionPage page(&progress, &exercises, &loop);
    page.resize(960, 600);
    page.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&page));
    QCOMPARE(page.width(), 960);
    QCOMPARE(page.height(), 600);
    QVERIFY(page.loadLesson(chain.lessonId));
    QCOMPARE(page.sectionCount(), ContentGenerationService::moduleCount(DomainTemplate::Programming));

    // 16 章节全部可翻页（含长文与示例代码），示例章节有可复制代码块
    auto *nextSection = page.findChild<QPushButton *>(QStringLiteral("sessionNextButton"));
    auto *card = page.findChild<SectionCard *>();
    QVERIFY(nextSection && card);
    const int exampleIndex =
        ContentGenerationService::moduleTypes(DomainTemplate::Programming).indexOf(SectionType::Example);
    for (int i = 1; i < page.sectionCount(); ++i)
    {
        QVERIFY(nextSection->isEnabled());
        QTest::mouseClick(nextSection, Qt::LeftButton);
        if (i == exampleIndex)
        {
            QVERIFY2(!card->codeBlocks().isEmpty(), "示例章节必须渲染围栏代码块");
            QVERIFY2(card->codeBlocks().first().contains(QStringLiteral("unique_ptr")),
                     "代码块内容来自真实示例资料");
        }
    }
    QCOMPARE(page.currentSectionIndex(), page.sectionCount() - 1);

    // 紧凑窗口下打开练习面板：卡片不超窗，可作答并得到判分反馈
    auto *practiceButton = page.findChild<QPushButton *>(QStringLiteral("sessionPracticeButton"));
    QVERIFY(practiceButton != nullptr);
    QVERIFY(practiceButton->isVisible());
    QTest::mouseClick(practiceButton, Qt::LeftButton);
    QVERIFY(page.isPracticeOpen());
    auto *practiceCard = page.findChild<QFrame *>(QStringLiteral("sessionPracticeCard"));
    QVERIFY(practiceCard != nullptr);
    QVERIFY(practiceCard->isVisible());
    QVERIFY2(practiceCard->width() <= page.width(),
             qPrintable(QStringLiteral("练习卡片宽 %1 超出窗口 %2")
                            .arg(practiceCard->width())
                            .arg(page.width())));
    QVERIFY2(practiceCard->height() <= page.height(),
             qPrintable(QStringLiteral("练习卡片高 %1 超出窗口 %2")
                            .arg(practiceCard->height())
                            .arg(page.height())));

    QList<Exercise> list;
    QVERIFY(exercises.listForLesson(chain.lessonId, true, &list).isOk());
    QVERIFY(!list.isEmpty());
    QCOMPARE(list.size(), page.exerciseCount());
    QWidget *host = page.findChild<QWidget *>(QStringLiteral("sessionPracticeAnswerHost"));
    QVERIFY(host != nullptr);
    QVERIFY(fillAnswer(host, list.first(), true));
    auto *submit = page.findChild<QPushButton *>(QStringLiteral("sessionPracticeSubmitButton"));
    QVERIFY(submit != nullptr);
    QTest::mouseClick(submit, Qt::LeftButton);
    auto *feedback = page.findChild<QLabel *>(QStringLiteral("sessionPracticeFeedback"));
    QVERIFY(feedback != nullptr);
    QVERIFY(feedback->isVisible());
    QVERIFY2(feedback->text().contains(QStringLiteral("回答正确")), qPrintable(feedback->text()));
}

QTEST_MAIN(TestE12JAcceptance)
#include "test_e12j_acceptance.moc"
