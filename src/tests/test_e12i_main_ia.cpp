#include <QtTest/QtTest>

#include "TestUiUtils.h"

#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalSpy>
#include <QStyle>
#include <QTemporaryDir>

#include <memory>

#include "Application/CurriculumService.h"
#include "Application/LearningLoopService.h"
#include "Application/KnowledgeService.h"
#include "Application/LearningService.h"
#include "Application/LessonProgressService.h"
#include "Application/StudyPlanService.h"
#include "Application/SubjectService.h"
#include "Domain/Curriculum.h"
#include "Domain/Knowledge.h"
#include "Domain/LearningLoop.h"
#include "Domain/LessonProgress.h"
#include "Domain/Subject.h"
#include "Infrastructure/CurriculumRepository.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Presentation/MainWindow.h"
#include "Presentation/Theme.h"
#include "Presentation/pages/HomePage.h"
#include "Presentation/pages/MyLearningPage.h"

using namespace kf;
using namespace kf::domain;
using namespace kf::application;
using namespace kf::infra;
using namespace kf::presentation;

namespace
{

struct Fixture
{
    QTemporaryDir dir;
    std::unique_ptr<Database> db;
    std::unique_ptr<SubjectService> subjects;
    std::unique_ptr<KnowledgeService> knowledge;
    std::unique_ptr<StudyPlanService> plans;
    std::unique_ptr<LearningService> learning;
    std::unique_ptr<LessonProgressService> progress;
    std::unique_ptr<LearningLoopService> loop;

    bool open(const QString &tag)
    {
        if (!dir.isValid())
            return false;
        db = std::make_unique<Database>(QStringLiteral("e12i-%1").arg(tag));
        if (!db->open(dir.path() + QStringLiteral("/%1.db").arg(tag)).isOk())
            return false;
        subjects = std::make_unique<SubjectService>(*db);
        knowledge = std::make_unique<KnowledgeService>(*db);
        plans = std::make_unique<StudyPlanService>(*db);
        learning = std::make_unique<LearningService>(*db);
        progress = std::make_unique<LessonProgressService>(*db);
        loop = std::make_unique<LearningLoopService>(*db);
        return true;
    }
};

struct Course
{
    qint64 subjectId = 0;
    QList<qint64> lessonIds;
    QStringList titles;
};

Course prepareCourse(Fixture &f, const QString &subjectName, const QStringList &lessonTitles)
{
    Course course;
    if (!f.subjects->create(subjectName, QString(), QString(), &course.subjectId).isOk())
        return course;
    KnowledgeRepository repo(*f.db);
    for (const QString &title : lessonTitles)
    {
        KnowledgeCandidate candidate;
        candidate.name = title;
        candidate.summary = QStringLiteral("fixture 知识点：%1").arg(title);
        candidate.score = 0.5;
        candidate.confidence = 0.5;
        candidate.algorithm = QStringLiteral("fixture");
        candidate.algorithmVersion = QStringLiteral("v1");
        qint64 nodeId = 0;
        if (!repo.upsertCandidate(course.subjectId, candidate, nullptr, &nodeId).isOk())
            return Course{};
    }

    CurriculumService planner(*f.db);
    QList<ModuleDraft> modules;
    if (!planner.preview(course.subjectId, {}, &modules).isOk())
        return Course{};
    CurriculumRepository curriculum(*f.db);
    if (!curriculum.rebuildFromKnowledge(course.subjectId, modules,
                                         CurriculumService::algorithmVersion(),
                                         &course.lessonIds).isOk()
        || course.lessonIds.isEmpty())
        return Course{};

    for (qint64 lessonId : course.lessonIds)
    {
        QList<SectionDraft> sections;
        for (SectionType type : allSectionTypes())
        {
            SectionDraft draft;
            draft.type = type;
            draft.content = QStringLiteral("E12-I 测试章节「%1」的讲解内容。")
                                .arg(sectionTypeLabel(type));
            draft.origin = ContentOrigin::SystemSummary;
            sections.append(draft);
        }
        if (!curriculum.saveSections(lessonId, sections, QStringLiteral("fixture"),
                                     QStringLiteral("programming")).isOk())
            return Course{};
        if (!curriculum.setLessonStatus(lessonId, LessonStatus::Ready).isOk())
            return Course{};
        CurriculumRepository::LessonRow row;
        if (!curriculum.findLesson(lessonId, &row).isOk())
            return Course{};
        course.titles.append(row.title);
    }
    return course;
}

qint64 lessonIdByTitle(Fixture &f, qint64 subjectId, const QString &title)
{
    QList<CurriculumRepository::LessonRow> lessons;
    if (!CurriculumRepository(*f.db).listLessons(subjectId, &lessons).isOk())
        return 0;
    for (const auto &row : lessons)
    {
        if (row.title == title)
            return row.id;
    }
    return 0;
}

QPushButton *navButtonFor(MainWindow &win, int pageIndex)
{
    for (QPushButton *btn : win.findChildren<QPushButton *>(QStringLiteral("navItem")))
    {
        if (btn->property("pageIndex").toInt() == pageIndex)
            return btn;
    }
    return nullptr;
}

} // namespace

class TestE12IMainIa : public QObject
{
    Q_OBJECT

private slots:
    void primaryNavCollapsesAdvancedTools();
    void homeContinueCardShowsInProgressLesson();
    void homeContinueCardStartsFirstUnvisitedWhenNoProgress();
    void homeContinueCardPrefersNeedsReviewAndHandlesAllMastered();
    void homeContinueCardHonestEmptyAndUnavailableStates();
    void myLearningPageShowsProgressSummaryAndContinue();
    void myLearningPageUnavailableAndEmptyCourseStates();
    void homeContinueOpensStudySessionEndToEnd();
    void themeDefinesPrimaryNavAndContinueCardStyles();
};

void TestE12IMainIa::primaryNavCollapsesAdvancedTools()
{
    Fixture f;
    QVERIFY(f.open(QStringLiteral("nav")));
    AppServices services;
    services.subjects = f.subjects.get();
    services.knowledge = f.knowledge.get();
    services.plans = f.plans.get();
    services.learning = f.learning.get();
    services.lessonProgress = f.progress.get();
    services.database = f.db.get();

    MainWindow win(services);
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    QVERIFY(win.isDataAvailable());

    const QList<QPushButton *> navButtons =
        win.findChildren<QPushButton *>(QStringLiteral("navItem"));
    QCOMPARE(navButtons.size(), 16);
    int primary = 0;
    int advanced = 0;
    for (QPushButton *btn : navButtons)
    {
        if (btn->property("primaryNav").toBool())
            ++primary;
        if (btn->property("advancedNav").toBool())
            ++advanced;
    }
    QCOMPARE(primary, 6);
    QCOMPARE(advanced, 9);

    // 6 个主导航（首页/学习主题/我的学习/今日任务/练习与复习/学习报告）默认可见。
    const int primaryPages[] = {MainWindow::PageHome, MainWindow::PageSubjects,
                                MainWindow::PageMyLearning, MainWindow::PageToday,
                                MainWindow::PageQuiz, MainWindow::PageReport};
    for (int page : primaryPages)
    {
        QPushButton *btn = navButtonFor(win, page);
        QVERIFY2(btn != nullptr, qPrintable(QStringLiteral("缺少主导航页 %1").arg(page)));
        QVERIFY(btn->property("primaryNav").toBool());
        QVERIFY2(btn->isVisible(), qPrintable(QStringLiteral("主导航页 %1 应默认可见").arg(page)));
    }

    // 高级工具默认收起，但入口一个不丢（9 个高级页 + 设置）。
    QWidget *panel = win.findChild<QWidget *>(QStringLiteral("advancedToolsPanel"));
    QPushButton *toggle = win.findChild<QPushButton *>(QStringLiteral("advancedToolsToggle"));
    QVERIFY(panel != nullptr);
    QVERIFY(toggle != nullptr);
    QVERIFY(!win.isAdvancedToolsExpanded());
    QVERIFY2(!panel->isVisible(), "高级工具二级区默认应收起");
    QVERIFY(toggle->text().contains(QStringLiteral("高级工具")));
    QVERIFY(toggle->isVisible());
    QVERIFY(navButtonFor(win, MainWindow::PageKnowledge) != nullptr);
    QVERIFY(!navButtonFor(win, MainWindow::PageKnowledge)->property("primaryNav").toBool());
    QVERIFY(navButtonFor(win, MainWindow::PageKnowledge)->property("advancedNav").toBool());
    QVERIFY(!navButtonFor(win, MainWindow::PageKnowledge)->isVisible());

    // 点开关展开二级区，所有高级入口都可见可用。
    QTest::mouseClick(toggle, Qt::LeftButton);
    QVERIFY(win.isAdvancedToolsExpanded());
    QVERIFY(panel->isVisible());
    QVERIFY(toggle->text().contains(QStringLiteral("▾")));
    const int advancedPages[] = {
        MainWindow::PageKnowledge, MainWindow::PageDependency, MainWindow::PageLearningPath,
        MainWindow::PagePlan, MainWindow::PageImport, MainWindow::PageAcquisition,
        MainWindow::PageExam, MainWindow::PageWrong, MainWindow::PageStats};
    for (int page : advancedPages)
    {
        QPushButton *btn = navButtonFor(win, page);
        QVERIFY(btn != nullptr);
        QVERIFY(btn->property("advancedNav").toBool());
        QVERIFY2(btn->isVisible(), qPrintable(QStringLiteral("高级页 %1 展开后应可见").arg(page)));
    }

    // 高级入口点击仍能正常进入并保持唯一选中态。
    QPushButton *knowledgeBtn = navButtonFor(win, MainWindow::PageKnowledge);
    QTest::mouseClick(knowledgeBtn, Qt::LeftButton);
    QCOMPARE(win.currentPageIndex(), static_cast<int>(MainWindow::PageKnowledge));
    int checked = 0;
    for (QPushButton *btn : navButtons)
        if (btn->isChecked())
            ++checked;
    QCOMPARE(checked, 1);
    QVERIFY(knowledgeBtn->isChecked());

    // 设置入口独立保留，不随高级区收起而消失。
    QPushButton *settingsBtn = navButtonFor(win, MainWindow::PageSettings);
    QVERIFY(settingsBtn != nullptr);
    QVERIFY(!settingsBtn->property("primaryNav").toBool());
    QVERIFY(!settingsBtn->property("advancedNav").toBool());
    QVERIFY(settingsBtn->isVisible());

    win.setAdvancedToolsExpanded(false);
    QVERIFY(!win.isAdvancedToolsExpanded());
    QVERIFY(!panel->isVisible());
    QVERIFY(toggle->text().contains(QStringLiteral("▸")));
}

void TestE12IMainIa::homeContinueCardShowsInProgressLesson()
{
    Fixture f;
    QVERIFY(f.open(QStringLiteral("home-progress")));
    const Course course = prepareCourse(f, QStringLiteral("C++"), {QStringLiteral("智能指针"),
                                                                      QStringLiteral("RAII")});
    QVERIFY(course.lessonIds.size() >= 2);
    const qint64 firstLesson = lessonIdByTitle(f, course.subjectId, QStringLiteral("智能指针"));
    QVERIFY(firstLesson > 0);
    LessonProgressRecord record;
    QVERIFY(f.progress->start(firstLesson, &record).isOk());
    QVERIFY(f.progress->accumulateSeconds(firstLesson, 125, &record).isOk());
    QVERIFY(f.progress->setPosition(firstLesson, 3).isOk());

    QuickDiscoveryServices services;
    services.subjects = f.subjects.get();
    services.knowledge = f.knowledge.get();
    services.database = f.db.get();
    services.lessonProgress = f.progress.get();

    HomePage page(services);
    page.resize(1000, 760);
    page.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&page));

    auto *title = page.findChild<QLabel *>(QStringLiteral("continueLessonTitle"));
    auto *meta = page.findChild<QLabel *>(QStringLiteral("continueLessonMeta"));
    auto *summary = page.findChild<QLabel *>(QStringLiteral("continueSummary"));
    auto *button = page.findChild<QPushButton *>(QStringLiteral("homeContinueButton"));
    auto *list = page.findChild<QListWidget *>(QStringLiteral("homeContinueList"));
    QVERIFY(title && meta && summary && button && list);

    QCOMPARE(title->text(), QStringLiteral("智能指针"));
    QVERIFY2(meta->text().contains(QStringLiteral("学习中")), qPrintable(meta->text()));
    QVERIFY2(meta->text().contains(QStringLiteral("已累计 2 分钟")), qPrintable(meta->text()));
    QVERIFY2(meta->text().contains(QStringLiteral("上次停在第 4 节")), qPrintable(meta->text()));
    QVERIFY(summary->text().contains(QStringLiteral("共 2 课时")));
    QVERIFY(summary->text().contains(QStringLiteral("学习中 1")));
    QVERIFY2(button->isVisible(), "有未完成课时时必须给出继续学习入口");
    QCOMPARE(button->text(), QStringLiteral("继续学习 →"));
    QVERIFY(list->isVisible());
    QVERIFY(list->count() >= 1);
    QVERIFY(list->item(0)->text().contains(QStringLiteral("RAII")));

    QSignalSpy spy(&page, &HomePage::requestContinueLesson);
    QTest::mouseClick(button, Qt::LeftButton);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).toLongLong(), firstLesson);

    // 「接下来」条目点击也能直接进入对应课时。
    const qint64 secondLesson = lessonIdByTitle(f, course.subjectId, QStringLiteral("RAII"));
    QVERIFY(secondLesson > 0);
    list->itemClicked(list->item(0));
    QCOMPARE(spy.count(), 2);
    QCOMPARE(spy.at(1).at(0).toLongLong(), secondLesson);
}

void TestE12IMainIa::homeContinueCardStartsFirstUnvisitedWhenNoProgress()
{
    Fixture f;
    QVERIFY(f.open(QStringLiteral("home-unvisited")));
    const Course course = prepareCourse(f, QStringLiteral("Python"),
                                        {QStringLiteral("列表与元组"),
                                         QStringLiteral("字典与集合")});
    QVERIFY(course.lessonIds.size() >= 2);
    const qint64 firstId = lessonIdByTitle(f, course.subjectId, QStringLiteral("列表与元组"));
    QVERIFY(firstId > 0);

    QuickDiscoveryServices services;
    services.subjects = f.subjects.get();
    services.knowledge = f.knowledge.get();
    services.database = f.db.get();
    services.lessonProgress = f.progress.get();

    HomePage page(services);
    page.resize(1000, 760);
    page.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&page));

    auto *title = page.findChild<QLabel *>(QStringLiteral("continueLessonTitle"));
    auto *meta = page.findChild<QLabel *>(QStringLiteral("continueLessonMeta"));
    auto *button = page.findChild<QPushButton *>(QStringLiteral("homeContinueButton"));
    QVERIFY(title && meta && button);
    QCOMPARE(title->text(), QStringLiteral("列表与元组"));
    QVERIFY2(meta->text().contains(QStringLiteral("未开始")), qPrintable(meta->text()));
    // E12-R-D：估时取自知识点真实属性（默认 20 分钟），不再是统一写死的 15 分钟。
    QVERIFY2(meta->text().contains(QStringLiteral("预计 20 分钟")), qPrintable(meta->text()));
    QCOMPARE(button->text(), QStringLiteral("开始学习 →"));
    QVERIFY(button->isVisible());

    QSignalSpy spy(&page, &HomePage::requestContinueLesson);
    QTest::mouseClick(button, Qt::LeftButton);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).toLongLong(), firstId);
}

void TestE12IMainIa::homeContinueCardPrefersNeedsReviewAndHandlesAllMastered()
{
    Fixture f;
    QVERIFY(f.open(QStringLiteral("home-review")));
    const Course course = prepareCourse(f, QStringLiteral("机器学习"),
                                        {QStringLiteral("线性回归"),
                                         QStringLiteral("逻辑回归")});
    QVERIFY(course.lessonIds.size() >= 2);
    const qint64 weakLesson = lessonIdByTitle(f, course.subjectId, QStringLiteral("线性回归"));
    const qint64 strongLesson = lessonIdByTitle(f, course.subjectId, QStringLiteral("逻辑回归"));
    QVERIFY(weakLesson > 0 && strongLesson > 0);
    QVERIFY(f.progress->start(weakLesson).isOk());
    QVERIFY(f.progress->start(strongLesson).isOk());
    QVERIFY(f.progress->applyEvaluation(weakLesson,
                                        LessonProgressStatus::NeedsReview, 30.0).isOk());
    QVERIFY(f.progress->applyEvaluation(strongLesson,
                                        LessonProgressStatus::Mastered, 95.0).isOk());

    QuickDiscoveryServices services;
    services.subjects = f.subjects.get();
    services.knowledge = f.knowledge.get();
    services.database = f.db.get();
    services.lessonProgress = f.progress.get();

    HomePage page(services);
    page.resize(1000, 760);
    page.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&page));

    auto *title = page.findChild<QLabel *>(QStringLiteral("continueLessonTitle"));
    auto *meta = page.findChild<QLabel *>(QStringLiteral("continueLessonMeta"));
    auto *summary = page.findChild<QLabel *>(QStringLiteral("continueSummary"));
    auto *button = page.findChild<QPushButton *>(QStringLiteral("homeContinueButton"));
    QVERIFY(title && meta && summary && button);
    QCOMPARE(title->text(), QStringLiteral("线性回归"));
    QVERIFY2(meta->text().contains(QStringLiteral("需要复习巩固")), qPrintable(meta->text()));
    QVERIFY2(meta->text().contains(QStringLiteral("掌握度 30")), qPrintable(meta->text()));
    QVERIFY(summary->text().contains(QStringLiteral("已掌握 1")));
    QVERIFY(summary->text().contains(QStringLiteral("需复习 1")));
    QCOMPARE(button->text(), QStringLiteral("继续学习 →"));

    // 两个课时都掌握后如实告知，不再硬给「继续学习」按钮。
    QVERIFY(f.progress->applyEvaluation(weakLesson,
                                        LessonProgressStatus::Mastered, 96.0).isOk());
    page.refresh();
    QCOMPARE(title->text(), QStringLiteral("所有课时都已通过验证"));
    QVERIFY(!button->isVisible());
}

void TestE12IMainIa::homeContinueCardHonestEmptyAndUnavailableStates()
{
    // 1) 有主题但没有课程课时：诚实空态，不显示假进度。
    {
        Fixture f;
        QVERIFY(f.open(QStringLiteral("home-empty")));
        qint64 subjectId = 0;
        QVERIFY(f.subjects->create(QStringLiteral("空课程主题"), QString(), QString(),
                                   &subjectId).isOk());

        QuickDiscoveryServices services;
        services.subjects = f.subjects.get();
        services.knowledge = f.knowledge.get();
        services.database = f.db.get();
        services.lessonProgress = f.progress.get();

        HomePage page(services);
        page.resize(1000, 760);
        page.show();
        QVERIFY(kf::testutil::waitForWindowExposed(&page));

        auto *card = page.findChild<QWidget *>(QStringLiteral("homeContinueCard"));
        auto *title = page.findChild<QLabel *>(QStringLiteral("continueLessonTitle"));
        auto *button = page.findChild<QPushButton *>(QStringLiteral("homeContinueButton"));
        QVERIFY(card && title && button);
        QCOMPARE(title->text(), QStringLiteral("还没有可继续的课时"));
        QCOMPARE(card->property("state").toString(), QStringLiteral("empty"));
        QVERIFY(!button->isVisible());
    }

    // 2) 未注入课时进度服务：如实显示不可用，不伪装为空数据。
    {
        Fixture f;
        QVERIFY(f.open(QStringLiteral("home-unavailable")));
        QuickDiscoveryServices services;
        services.subjects = f.subjects.get();
        services.knowledge = f.knowledge.get();
        services.database = f.db.get();
        // lessonProgress 故意留空

        HomePage page(services);
        page.resize(1000, 760);
        page.show();
        QVERIFY(kf::testutil::waitForWindowExposed(&page));

        auto *card = page.findChild<QWidget *>(QStringLiteral("homeContinueCard"));
        auto *title = page.findChild<QLabel *>(QStringLiteral("continueLessonTitle"));
        auto *button = page.findChild<QPushButton *>(QStringLiteral("homeContinueButton"));
        QVERIFY(card && title && button);
        QVERIFY2(title->text().contains(QStringLiteral("暂未接入学习进度服务")),
                 qPrintable(title->text()));
        QCOMPARE(card->property("state").toString(), QStringLiteral("unavailable"));
        QVERIFY(!button->isVisible());
    }
}

void TestE12IMainIa::myLearningPageShowsProgressSummaryAndContinue()
{
    Fixture f;
    QVERIFY(f.open(QStringLiteral("mylearning")));
    const Course course = prepareCourse(f, QStringLiteral("C++"),
                                        {QStringLiteral("智能指针"),
                                         QStringLiteral("RAII")});
    QVERIFY(course.lessonIds.size() >= 2);
    const qint64 learningLesson = lessonIdByTitle(f, course.subjectId, QStringLiteral("智能指针"));
    const qint64 masteredLesson = lessonIdByTitle(f, course.subjectId, QStringLiteral("RAII"));
    QVERIFY(learningLesson > 0 && masteredLesson > 0);
    QVERIFY(f.progress->start(learningLesson).isOk());
    QVERIFY(f.progress->accumulateSeconds(learningLesson, 130).isOk());
    QVERIFY(f.progress->setPosition(learningLesson, 2).isOk());
    QVERIFY(f.progress->start(masteredLesson).isOk());
    QVERIFY(f.progress->accumulateSeconds(masteredLesson, 60).isOk());
    QVERIFY(f.progress->applyEvaluation(masteredLesson,
                                        LessonProgressStatus::Mastered, 92.0).isOk());

    const QDate today = QDate::currentDate();
    DailySummary summary;
    QVERIFY2(f.loop->summarizeDay(course.subjectId, today, &summary).isOk(),
             "每日总结必须能真实落库");

    MyLearningPage page(f.subjects.get(), f.plans.get(), f.learning.get(),
                        f.progress.get(), f.db.get());
    page.resize(980, 780);
    page.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&page));

    auto *combo = page.findChild<QComboBox *>(QStringLiteral("myLearningSubjectCombo"));
    auto *lessonList = page.findChild<QListWidget *>(QStringLiteral("myLearningLessonList"));
    auto *notice = page.findChild<QLabel *>(QStringLiteral("myLearningProgressNotice"));
    auto *continueButton = page.findChild<QPushButton *>(QStringLiteral("myLearningContinueButton"));
    auto *dailyNotice = page.findChild<QLabel *>(QStringLiteral("myLearningDailyNotice"));
    auto *dailyList = page.findChild<QListWidget *>(QStringLiteral("myLearningDailyList"));
    QVERIFY(combo && lessonList && notice && continueButton && dailyNotice && dailyList);
    QCOMPARE(combo->currentData().toLongLong(), course.subjectId);
    QCOMPARE(lessonList->count(), 2);
    QVERIFY(!notice->isVisible());

    bool foundLearning = false;
    bool foundMastered = false;
    for (int i = 0; i < lessonList->count(); ++i)
    {
        const QString text = lessonList->item(i)->text();
        if (text.contains(QStringLiteral("智能指针")))
        {
            QVERIFY2(text.contains(QStringLiteral("学习中")), qPrintable(text));
            QVERIFY2(text.contains(QStringLiteral("已学 2 分钟")), qPrintable(text));
            QVERIFY2(text.contains(QStringLiteral("上次停在第 3 节")), qPrintable(text));
            foundLearning = true;
        }
        if (text.contains(QStringLiteral("RAII")))
        {
            QVERIFY2(text.contains(QStringLiteral("已掌握")), qPrintable(text));
            QVERIFY2(text.contains(QStringLiteral("掌握度 92")), qPrintable(text));
            foundMastered = true;
        }
    }
    QVERIFY(foundLearning && foundMastered);

    QLabel *progressSummary = page.findChild<QLabel *>(QStringLiteral("continueSummary"));
    QVERIFY(progressSummary != nullptr);
    QVERIFY2(progressSummary->text().contains(QStringLiteral("共 2 课时")),
             qPrintable(progressSummary->text()));
    QVERIFY(progressSummary->text().contains(QStringLiteral("已掌握 1")));
    QVERIFY(progressSummary->text().contains(QStringLiteral("学习中 1")));

    // 默认选中「该接着学」的课时（学习中优先）。
    QVERIFY(continueButton->isVisible());
    QCOMPARE(continueButton->text(), QStringLiteral("继续学习 →"));
    QCOMPARE(lessonList->currentItem()->data(Qt::UserRole).toLongLong(), learningLesson);

    QSignalSpy spy(&page, &MyLearningPage::requestOpenLesson);
    QTest::mouseClick(continueButton, Qt::LeftButton);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).toLongLong(), learningLesson);

    // 每日总结：真实日期与真实计数（未答题如实写「当日无答题」）。
    QVERIFY(!dailyList->isHidden());
    QCOMPARE(dailyList->count(), 1);
    const QString dailyText = dailyList->item(0)->text();
    QVERIFY2(dailyText.contains(today.toString(Qt::ISODate)), qPrintable(dailyText));
    QVERIFY2(dailyText.contains(QStringLiteral("任务 0/0")), qPrintable(dailyText));
    QVERIFY2(dailyText.contains(QStringLiteral("当日无答题")), qPrintable(dailyText));
    QVERIFY2(dailyText.contains(QStringLiteral("建议：")), qPrintable(dailyText));
    QVERIFY(dailyNotice->text().contains(QStringLiteral("最近 1 天")));
}

void TestE12IMainIa::myLearningPageUnavailableAndEmptyCourseStates()
{
    Fixture f;
    QVERIFY(f.open(QStringLiteral("mylearning-empty")));
    qint64 subjectId = 0;
    QVERIFY(f.subjects->create(QStringLiteral("无课时主题"), QString(), QString(), &subjectId).isOk());

    // 有服务但该主题没有课程课时：空态如实说明。
    {
        MyLearningPage page(f.subjects.get(), f.plans.get(), f.learning.get(),
                            f.progress.get(), f.db.get());
        page.resize(900, 700);
        page.show();
        QVERIFY(kf::testutil::waitForWindowExposed(&page));

        auto *notice = page.findChild<QLabel *>(QStringLiteral("myLearningProgressNotice"));
        auto *continueButton = page.findChild<QPushButton *>(QStringLiteral("myLearningContinueButton"));
        auto *lessonList = page.findChild<QListWidget *>(QStringLiteral("myLearningLessonList"));
        auto *dailyNotice = page.findChild<QLabel *>(QStringLiteral("myLearningDailyNotice"));
        QVERIFY(notice && continueButton && lessonList && dailyNotice);
        QVERIFY(notice->isVisible());
        QVERIFY2(notice->text().contains(QStringLiteral("还没有课程课时")), qPrintable(notice->text()));
        QVERIFY(!continueButton->isVisible());
        QVERIFY(!lessonList->isVisible());
        QVERIFY2(dailyNotice->text().contains(QStringLiteral("还没有每日总结")),
                 qPrintable(dailyNotice->text()));
    }

    // 未注入课时进度/数据库：两个卡片都显示不可用，不伪装成空数据。
    {
        MyLearningPage page(f.subjects.get(), f.plans.get(), f.learning.get(), nullptr, nullptr);
        page.resize(900, 700);
        page.show();
        QVERIFY(kf::testutil::waitForWindowExposed(&page));

        auto *notice = page.findChild<QLabel *>(QStringLiteral("myLearningProgressNotice"));
        auto *continueButton = page.findChild<QPushButton *>(QStringLiteral("myLearningContinueButton"));
        auto *dailyNotice = page.findChild<QLabel *>(QStringLiteral("myLearningDailyNotice"));
        QVERIFY(notice && continueButton && dailyNotice);
        QVERIFY(notice->isVisible());
        QVERIFY2(notice->text().contains(QStringLiteral("课时进度服务不可用")), qPrintable(notice->text()));
        QVERIFY(!continueButton->isVisible());
        QVERIFY2(dailyNotice->text().contains(QStringLiteral("每日总结不可用")),
                 qPrintable(dailyNotice->text()));
    }

    // 核心学习服务都缺失时保留原有不可用提示。
    {
        MyLearningPage page(nullptr, nullptr, nullptr, nullptr, nullptr);
        QVERIFY(page.findChild<QLabel *>(QStringLiteral("myLearningUnavailable")) != nullptr);
    }
}

void TestE12IMainIa::homeContinueOpensStudySessionEndToEnd()
{
    Fixture f;
    QVERIFY(f.open(QStringLiteral("end-to-end")));
    const Course course = prepareCourse(f, QStringLiteral("C++"),
                                        {QStringLiteral("智能指针"),
                                         QStringLiteral("RAII")});
    QVERIFY(course.lessonIds.size() >= 2);
    const qint64 lessonId = lessonIdByTitle(f, course.subjectId, QStringLiteral("智能指针"));
    QVERIFY(lessonId > 0);
    QVERIFY(f.progress->start(lessonId).isOk());
    QVERIFY(f.progress->accumulateSeconds(lessonId, 90).isOk());

    AppServices services;
    services.subjects = f.subjects.get();
    services.knowledge = f.knowledge.get();
    services.plans = f.plans.get();
    services.learning = f.learning.get();
    services.lessonProgress = f.progress.get();
    services.database = f.db.get();

    MainWindow win(services);
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    QCOMPARE(win.currentPageIndex(), static_cast<int>(MainWindow::PageHome));

    // 第 1 步：首页一眼看到「继续学习」，第 2 步点它 → 直达独立学习会话。
    auto *continueButton = win.findChild<QPushButton *>(QStringLiteral("homeContinueButton"));
    QVERIFY(continueButton != nullptr);
    QVERIFY(continueButton->isVisible());
    if (auto *scroll = win.findChild<QScrollArea *>(QStringLiteral("homeScroll")))
    {
        scroll->ensureWidgetVisible(continueButton, 0, 12);
        QCoreApplication::processEvents();
    }
    QTest::mouseClick(continueButton, Qt::LeftButton);
    QCOMPARE(win.currentPageIndex(), static_cast<int>(MainWindow::PageStudySession));
    QVERIFY2(!win.isSidebarVisible(), "进入学习会话隐藏侧栏");

    // 离开会话后侧栏恢复；「我的学习」的继续学习按钮同样能直达会话。
    win.navigateTo(MainWindow::PageHome);
    QVERIFY(win.isSidebarVisible());
    win.navigateTo(MainWindow::PageMyLearning);
    QCOMPARE(win.currentPageIndex(), static_cast<int>(MainWindow::PageMyLearning));
    auto *myLearningButton =
        win.findChild<QPushButton *>(QStringLiteral("myLearningContinueButton"));
    QVERIFY(myLearningButton != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(myLearningButton->isVisible(), 2000);
    QTest::mouseClick(myLearningButton, Qt::LeftButton);
    QCOMPARE(win.currentPageIndex(), static_cast<int>(MainWindow::PageStudySession));
    QVERIFY(!win.isSidebarVisible());
}

void TestE12IMainIa::themeDefinesPrimaryNavAndContinueCardStyles()
{
    Theme::apply();
    const QString qss = qApp->styleSheet();
    QVERIFY2(qss.contains(QStringLiteral("advancedToolsToggle")), "主题必须为高级工具开关提供样式");
    QVERIFY2(qss.contains(QStringLiteral("advancedToolsPanel")), "主题必须覆盖高级工具二级区");
    QVERIFY2(qss.contains(QStringLiteral("primaryNav")), "主题必须区分主导航项");
    QVERIFY2(qss.contains(QStringLiteral("homeContinueCard")), "主题必须覆盖首页继续学习卡片");
    QVERIFY2(qss.contains(QStringLiteral("myLearningLessonList"))
                 || qss.contains(QStringLiteral("myLearningContinueButton")),
             "主题必须覆盖我的学习课时进度与继续学习按钮");
}

QTEST_MAIN(TestE12IMainIa)
#include "test_e12i_main_ia.moc"
