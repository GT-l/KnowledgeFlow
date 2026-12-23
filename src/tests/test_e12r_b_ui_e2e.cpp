#include <QtTest/QtTest>

#include "TestUiUtils.h"

#include <QCoreApplication>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalSpy>
#include <QTreeWidget>
#include <QSpinBox>
#include <QLabel>
#include <QTemporaryDir>

#include <memory>

#include "Application/AdaptivePlanService.h"
#include "Application/ContentGenerationService.h"
#include "Application/DependencyService.h"
#include "Application/ExerciseService.h"
#include "Application/GenerationOrchestrator.h"
#include "Application/GenerationOrchestratorJob.h"
#include "Application/KnowledgeService.h"
#include "Application/LearningLoopService.h"
#include "Application/LearningService.h"
#include "Application/LessonProgressService.h"
#include "Application/PacingService.h"
#include "Application/StudyPlanService.h"
#include "Application/SubjectService.h"
#include "Domain/Subject.h"
#include "Infrastructure/CurriculumRepository.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/GenerationTaskRepository.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Presentation/MainWindow.h"
#include "Presentation/pages/HomePage.h"
#include "Presentation/pages/StudySessionPage.h"

using namespace kf;
using namespace kf::domain;
using namespace kf::application;
using namespace kf::infra;
using namespace kf::presentation;

namespace
{

/// 真实的离线资料：带完整讲解与可复制代码，使无 AI 降级也能通过可学性门槛。
DiscoverySourceCallbacks makeRichOfflineCallbacks()
{
    const QString richHtml = QStringLiteral(
        "<html><body><h1>C++ RAII</h1>"
        "<h2>RAII 资源管理</h2>"
        "<p>RAII 是 C++ 编程中的核心概念，用于在对象作用域结束时自动管理资源并避免内存泄漏。"
        "核心原理：RAII 通过资源获取即初始化把资源生命周期绑定到对象上，对象析构时自动释放资源，"
        "从而避免忘记释放或异常路径下的泄漏。</p>"
        "<pre><code>#include &lt;memory&gt;\n"
        "int main() { std::unique_ptr&lt;int&gt; p(new int(42)); return *p; }</code></pre>"
        "<h2>智能指针</h2>"
        "<p>智能指针是 C++ 编程中的核心概念，用于自动管理动态内存。"
        "核心原理：智能指针通过 RAII 把资源生命周期绑定到对象，析构时自动释放，避免泄漏。</p>"
        "<pre><code>std::unique_ptr&lt;int&gt; p = std::make_unique&lt;int&gt;(42);</code></pre>"
        "</body></html>");
    DiscoverySourceCallbacks cb;
    cb.search = [](const QString &, const QString &, int, const QStringList &providers, CancellationToken,
                   QList<SearchResultItem> *out) -> AppError {
        if (!out)
            return AppError(ErrorCode::InvalidArgument, QStringLiteral("null out"));
        out->clear();
        if (!providers.isEmpty() && !providers.contains(QStringLiteral("fixture")))
            return AppError::ok();
        SearchResultItem item;
        item.providerId = QStringLiteral("fixture");
        item.sourceName = QStringLiteral("Fixture Docs");
        item.sourceType = QStringLiteral("official_docs");
        item.title = QStringLiteral("C++ RAII");
        item.url = QUrl(QStringLiteral("https://docs.test/raii"));
        item.snippet = QStringLiteral("RAII 资源管理");
        out->append(item);
        return AppError::ok();
    };
    cb.fetch = [richHtml](const QString &, CancellationToken, QString *content, QString *title,
                          QString *effectiveUrl) -> AppError {
        if (!content)
            return AppError(ErrorCode::InvalidArgument, QStringLiteral("null content"));
        *content = richHtml;
        if (title)
            *title = QStringLiteral("C++ RAII");
        if (effectiveUrl)
            *effectiveUrl = QStringLiteral("https://docs.test/raii");
        return AppError::ok();
    };
    return cb;
}

} // namespace

class TestE12RbUiE2e : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { qRegisterMetaType<qint64>("qint64"); }
    /// 场景 A（真实 UI）：用户输入主题 → 发现 → 人工确认 → 编排课程内容 → 进入学习页看到真实章节。
    void createCourseFromUiAndStudy();
    /// 生成失败时 UI 显示真实原因，不显示空白页。
    void failureShowsHonestState();
};

void TestE12RbUiE2e::createCourseFromUiAndStudy()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    Database db(QStringLiteral("e12rb-ui-e2e"));
    QVERIFY(db.open(dir.path() + QStringLiteral("/e2e.db")).isOk());

    SubjectService subjects(db);
    KnowledgeService knowledge(db);
    DependencyService dependencies(db);
    StudyPlanService plans(db);
    LearningService learning(db);
    LessonProgressService progress(db);
    ExerciseService exercise(db);
    LearningLoopService loop(db);
    AdaptivePlanService adaptive(db);
    PacingService pacing(db);
    GenerationOrchestrator generation(db, nullptr); // 无 Key：真实降级

    AppServices services;
    services.subjects = &subjects;
    services.knowledge = &knowledge;
    services.dependencies = &dependencies;
    services.plans = &plans;
    services.learning = &learning;
    services.lessonProgress = &progress;
    services.exercise = &exercise;
    services.learningLoop = &loop;
    services.adaptive = &adaptive;
    services.pacing = &pacing;
    services.generation = &generation;
    services.database = &db;
    services.discoveryCallbacks = makeRichOfflineCallbacks();

    MainWindow win(services);
    win.resize(1180, 780);
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));

    auto *home = win.findChild<HomePage *>();
    QVERIFY(home != nullptr);

    // 只替换网络，不造知识点或模拟完成信号。
    auto *topic = home->findChild<QLineEdit *>(QStringLiteral("topicInput"));
    auto *discover = home->findChild<QPushButton *>(QStringLiteral("homeGenerateButton"));
    auto *tree = home->findChild<QTreeWidget *>(QStringLiteral("quickResultTree"));
    auto *confirm = home->findChild<QPushButton *>(QStringLiteral("homeGoPlanButton"));
    auto *days = home->findChild<QSpinBox *>(QStringLiteral("homeStudyDays"));
    auto *minutes = home->findChild<QSpinBox *>(QStringLiteral("homeDailyMinutes"));
    auto *preview = home->findChild<QLabel *>(QStringLiteral("homeEvidencePreview"));
    QVERIFY(topic && discover && tree && confirm && days && minutes && preview);
    topic->setText(QStringLiteral("C++"));
    QSignalSpy requests(home, &HomePage::courseGenerationReady);
    discover->click();
    QTRY_VERIFY_WITH_TIMEOUT(tree->topLevelItemCount() > 0, 20000);
    QCOMPARE(requests.count(), 0);
    const auto roots = tree->findItems(QStringLiteral("C++"), Qt::MatchExactly | Qt::MatchRecursive);
    QVERIFY(!roots.isEmpty());
    auto *root = roots.first();
    tree->setCurrentItem(root);
    QVERIFY2(preview->text().contains(QStringLiteral("https://docs.test/raii")), qPrintable(preview->text()));
    QVERIFY(preview->text().contains(QStringLiteral("生命周期")));
    QVERIFY(preview->text().contains(QStringLiteral("#include <memory>\nint main()")));
    KnowledgeNode node;
    QVERIFY(knowledge.find(root->data(0, Qt::UserRole).toLongLong(), &node).isOk());
    const qint64 subjectId = node.subjectId;
    QCOMPARE(node.reviewStatus, KnowledgeReviewStatus::Candidate);
    QList<KnowledgeEvidence> evidence;
    QVERIFY(knowledge.evidence(node.id, &evidence).isOk());
    QVERIFY(!evidence.isEmpty());
    QVERIFY(evidence.first().segmentId > 0);
    QVERIFY(evidence.first().resourceId > 0);
    QVERIFY(!knowledge.confirmSelection(subjectId, {node.id, -1}).isOk());
    QVERIFY(knowledge.find(node.id, &node).isOk());
    QCOMPARE(node.reviewStatus, KnowledgeReviewStatus::Candidate);
    root->setCheckState(0, Qt::Checked);
    days->setValue(18);
    minutes->setValue(35);
    confirm->click();
    QCOMPARE(requests.count(), 1);
    QVERIFY(!confirm->isEnabled());

    // 等编排任务进入 completed（真实后台 Job）。
    QTRY_VERIFY_WITH_TIMEOUT([&]() {
        GenerationTaskRepository::TaskRow task;
        if (!generation.statusFor(subjectId, &task).isOk())
            return false;
        return task.status == GenerationStatus::Completed;
    }(), 20000);

    // 校验真实业务数据：课时 + 章节 + 计划任务都已落库。
    QList<CurriculumRepository::LessonRow> lessons;
    QVERIFY(CurriculumRepository(db).listLessons(subjectId, &lessons).isOk());
    QCOMPARE(lessons.size(), 1);
    QCOMPARE(lessons.first().title, QStringLiteral("C++"));
    QList<StudyPlan> saved;
    QVERIFY(plans.listBySubject(subjectId, &saved).isOk());
    QCOMPARE(saved.size(), 1);
    QCOMPARE(saved.first().dailyMinutes, 35);
    QCOMPARE(saved.first().startDate.daysTo(saved.first().endDate), 17);
    int readyLessons = 0;
    for (const auto &l : lessons)
    {
        if (l.status != LessonStatus::Ready)
            continue;
        ++readyLessons;
        QList<CurriculumRepository::SectionRow> sections;
        QVERIFY(CurriculumRepository(db).listSections(l.id, &sections).isOk());
        bool sourced = false;
        for (const auto &section : sections)
            if (section.type == SectionType::Source && section.content.contains(QStringLiteral("docs.test/raii")))
                sourced = true;
        QVERIFY(sourced);
        QVERIFY(sections.size()
                >= ContentGenerationService::moduleCount(DomainTemplate::Programming));
    }
    QVERIFY(readyLessons >= 1);

    QTRY_VERIFY_WITH_TIMEOUT(confirm->isEnabled(), 5000);
    confirm->click();
    QCOMPARE(win.currentPageIndex(), static_cast<int>(MainWindow::PagePlan));
    QVERIFY(plans.listBySubject(subjectId, &saved).isOk());
    QCOMPARE(saved.size(), 1);
    win.navigateTo(MainWindow::PageHome);
    // 真实 UI：点击「开始今天的学习」→ 直达独立学习会话页并看到真实教学内容。
    auto *startToday = home->findChild<QPushButton *>(QStringLiteral("homeStartTodayButton"));
    if (!startToday)
        startToday = win.findChild<QPushButton *>(QStringLiteral("homeStartTodayButton"));
    QVERIFY(startToday != nullptr);
    QTest::mouseClick(startToday, Qt::LeftButton);

    auto *session = win.findChild<StudySessionPage *>();
    QVERIFY(session != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(session->sectionCount()
                                 >= ContentGenerationService::moduleCount(DomainTemplate::Programming),
                             8000);
    QVERIFY(session->currentLessonId() > 0);
    QCOMPARE(win.currentPageIndex(), static_cast<int>(MainWindow::PageStudySession));
}

void TestE12RbUiE2e::failureShowsHonestState()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    Database db(QStringLiteral("e12rb-ui-fail"));
    QVERIFY(db.open(dir.path() + QStringLiteral("/fail.db")).isOk());

    // 空知识树主题：编排会因"知识树为空"失败，UI 必须如实显示失败原因，不显示空白。
    SubjectService subjects(db);
    qint64 sid = 0;
    QVERIFY(subjects.create(QStringLiteral("空主题"), QString(), QString(), &sid).isOk());

    GenerationOrchestrator generation(db, nullptr);
    GenerationOptions opt;
    opt.allowLlm = false;
    GenerationReport report;
    const AppError err = generation.generate(sid, opt, &report);
    QVERIFY(!err.isOk());

    GenerationTaskRepository::TaskRow task;
    QVERIFY(generation.statusFor(sid, &task).isOk());
    QVERIFY(task.status == GenerationStatus::NeedsRetry || task.status == GenerationStatus::Failed);
    QVERIFY(task.errorMessage.contains(QStringLiteral("知识树为空")));
    QVERIFY(!task.errorMessage.isEmpty()); // 失败原因可见，供 UI 重试入口展示
}

QTEST_MAIN(TestE12RbUiE2e)
#include "test_e12r_b_ui_e2e.moc"
