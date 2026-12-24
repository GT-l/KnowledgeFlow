#include <QtTest/QtTest>

#include "TestUiUtils.h"

#include "Application/KnowledgeService.h"
#include "Application/QuizCompositionService.h"
#include "Application/QuizService.h"
#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Infrastructure/Database.h"
#include "Presentation/MainWindow.h"
#include "Presentation/Theme.h"

#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSpinBox>
#include <QSqlQuery>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <memory>

using namespace kf;

/**
 * @brief A03 主窗口与导航测试：窗口结构、导航切换、首页空状态入口、占位页诚实性。
 * 使用临时目录 AppPaths override + 临时数据库，不污染真实用户数据。
 */
class TestUi : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void windowStructureAndTitle();
    void navigationSwitchesPages();
    void homeEmptyStateNavigatesToSubjects();
    void noPlaceholderPagesRemain();
    void allNavButtonsNavigable();

    // ---- FIX-04 F-26/F-27：数据不可用必须可见、可重试、不得伪装空状态 ----
    void dataUnavailableDisablesDataPagesAndShowsRetry();
    void homeDistinguishesDataErrorFromEmptyState();
    void nativeTitleBarAndSidebarScroll();
    void themeFollowsSystemColorScheme();

    // ---- B09：组卷页在服务缺失时必须明说「不可用」，不得伪装成空卷 ----
    void quizPageStatesServiceUnavailable();
    void quizPageComposesAndGradesAnswers();

private:
    QTemporaryDir m_dir;
    std::unique_ptr<infra::Database> m_db;
    std::unique_ptr<application::SubjectService> m_service;
};

void TestUi::initTestCase()
{
    domain::AppPaths::setOverrideRoot(m_dir.path());
    m_db = std::make_unique<infra::Database>();
    QVERIFY(m_db->open(m_dir.path() + QStringLiteral("/ui-test.db")).isOk());
    m_service = std::make_unique<application::SubjectService>(*m_db);
}

void TestUi::windowStructureAndTitle()
{
    presentation::MainWindow win(m_service.get());
    win.resize(1280, 800);
    QCOMPARE(win.windowTitle(), QStringLiteral("KnowledgeFlow"));
    QCOMPARE(win.currentPageIndex(), presentation::MainWindow::PageHome);
}

void TestUi::navigationSwitchesPages()
{
    presentation::MainWindow win(m_service.get());
    win.navigateTo(presentation::MainWindow::PageSubjects);
    QCOMPARE(win.currentPageIndex(), presentation::MainWindow::PageSubjects);
    win.navigateTo(presentation::MainWindow::PageSettings);
    QCOMPARE(win.currentPageIndex(), presentation::MainWindow::PageSettings);
    win.navigateTo(presentation::MainWindow::PageHome);
    QCOMPARE(win.currentPageIndex(), presentation::MainWindow::PageHome);
}

void TestUi::homeEmptyStateNavigatesToSubjects()
{
    presentation::MainWindow win(m_service.get());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));

    // 空库 → 首页必须提供"创建学习主题"入口（UI_UX_SPEC §4.1）
    QList<QPushButton *> btns = win.findChildren<QPushButton *>();
    QPushButton *createBtn = nullptr;
    for (QPushButton *b : btns)
    {
        if (b->text() == QStringLiteral("创建学习主题"))
            createBtn = b;
    }
    QVERIFY2(createBtn != nullptr, "home must offer a create-subject entry");

    // 入口点击会同步打开模态对话框（exec 内嵌事件循环）。
    // 预约一个 0ms 定时器在模态循环内关闭对话框，否则测试挂死。
    QTimer::singleShot(0, this, [] {
        if (QWidget *modal = QApplication::activeModalWidget())
            modal->close();
    });
    QTest::mouseClick(createBtn, Qt::LeftButton);

    QCOMPARE(win.currentPageIndex(), presentation::MainWindow::PageSubjects);
}

void TestUi::noPlaceholderPagesRemain()
{
    // D01：最后一个占位页（设置）接入真实 SettingsPage 后，导航中不应再有「尚未实现」页面。
    presentation::MainWindow win(m_service.get());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));

    QStackedWidget *stack = win.findChild<QStackedWidget *>();
    QVERIFY(stack != nullptr);
    for (int page = 0; page < stack->count(); ++page)
    {
        win.navigateTo(page);
        QString allText;
        const QList<QLabel *> labels = win.findChildren<QLabel *>();
        for (const QLabel *lb : labels)
            allText += lb->text() + QLatin1Char('\n');
        QVERIFY2(!allText.contains(QStringLiteral("尚未实现")),
                 qPrintable(QStringLiteral("page %1 still shows placeholder text").arg(page)));
    }

    // 未注入备份服务时设置页必须如实说「不可用」，但页面本身仍可进入。
    win.navigateTo(presentation::MainWindow::PageSettings);
    QLabel *unavailable = win.findChild<QLabel *>(QStringLiteral("settingsUnavailable"));
    QVERIFY2(unavailable != nullptr, "settings must state backup service unavailable");
    QVERIFY(unavailable->text().contains(QStringLiteral("不可用")));
}

void TestUi::allNavButtonsNavigable()
{
    presentation::MainWindow win(m_service.get());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));

    const QList<QPushButton *> navButtons =
        win.findChildren<QPushButton *>(QStringLiteral("navItem"));
    QCOMPARE(navButtons.size(), 16); // 15 主导航 + 设置（B04 依赖图、B09 组卷测试、D02 资料导入、D03 学习路径、D04 限时考试/学习报告、E04 网络采集）

    for (QPushButton *btn : navButtons)
    {
        QTest::mouseClick(btn, Qt::LeftButton);
        QVERIFY(win.currentPageIndex() >= 0);
        QVERIFY(btn->isChecked());
        // 只有当前页对应按钮处于选中态
        int checked = 0;
        for (QPushButton *b : navButtons)
            if (b->isChecked()) ++checked;
        QCOMPARE(checked, 1);
    }
}

void TestUi::nativeTitleBarAndSidebarScroll()
{
    presentation::MainWindow win(m_service.get());
    win.resize(960, 600);
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));

    // E12-I：高级工具默认收起（6 个主导航 + 设置一屏可见），展开后仍需可滚动。
    QVERIFY(!win.isAdvancedToolsExpanded());
    win.setAdvancedToolsExpanded(true);
    QTest::qWait(20);

    QCOMPARE(win.windowTitle(), QStringLiteral("KnowledgeFlow"));

    // 侧栏放进滚动区：960×600 最小窗口下导航项不会与分组标题挤压堆叠。
    auto *sidebarScroll = win.findChild<QScrollArea *>(QStringLiteral("sidebarScroll"));
    QVERIFY(sidebarScroll != nullptr);
    auto *content = sidebarScroll->widget();
    QVERIFY(content != nullptr);

    // 平台字号不同：macOS 下展开后内容可能刚好放得进 600px 视口，Windows 下则可能超出。
    // 真正要保证的不变量是「内容绝不被压缩」：内容高度不小于布局最小高度，
    // 且当最小高度超过视口时滚动条必须提供足够的滚动范围。
    QTRY_VERIFY_WITH_TIMEOUT(content->height() >= content->minimumSizeHint().height(), 3000);
    const int viewportH = sidebarScroll->viewport()->height();
    const int contentMinH = content->minimumSizeHint().height();
    const int scrollMax = sidebarScroll->verticalScrollBar()->maximum();
    const QString geom = QStringLiteral("window=%1x%2 viewportH=%3 contentH=%4 contentMinH=%5 scrollMax=%6")
                             .arg(win.width()).arg(win.height()).arg(viewportH)
                             .arg(content->height()).arg(contentMinH).arg(scrollMax);
    QVERIFY2(content->height() >= contentMinH,
             qPrintable(QStringLiteral("展开高级工具后侧栏内容被压缩：") + geom));
    const int expectedMinScroll = qMax(0, contentMinH - viewportH);
    QVERIFY2(scrollMax >= expectedMinScroll - 1,
             qPrintable(QStringLiteral("侧栏滚动范围不足：") + geom));
    if (expectedMinScroll > 0)
        QTRY_VERIFY_WITH_TIMEOUT(sidebarScroll->verticalScrollBar()->maximum() > 0, 3000);
    else
        QCOMPARE(scrollMax, 0);

    // 收起高级工具后回到紧凑态（不需要滚动）。
    win.setAdvancedToolsExpanded(false);
    QTRY_COMPARE_WITH_TIMEOUT(sidebarScroll->verticalScrollBar()->maximum(), 0, 3000);

    QVERIFY(!win.windowFlags().testFlag(Qt::FramelessWindowHint));
    QVERIFY(!win.findChild<QWidget *>(QStringLiteral("titleBar")));
    QVERIFY(win.close());
    QVERIFY(!win.isVisible());
}

void TestUi::themeFollowsSystemColorScheme()
{
    const QByteArray original = qgetenv("KF_THEME");
    qputenv("KF_THEME", "light");
    presentation::Theme::apply();
    QVERIFY(!presentation::Theme::isDark());
    QVERIFY(qApp->styleSheet().contains(QStringLiteral("#F2F6FC")));

    qputenv("KF_THEME", "dark");
    presentation::Theme::apply();
    QVERIFY(presentation::Theme::isDark());
    QVERIFY(qApp->styleSheet().contains(QStringLiteral("#0A1220")));
    QVERIFY(qApp->styleSheet().contains(QStringLiteral("chevron-down-dark.png")));
    QVERIFY(presentation::Theme::accent().lightness() > 100);

    if (original.isNull())
        qunsetenv("KF_THEME");
    else
        qputenv("KF_THEME", original);
    presentation::Theme::apply();
}

void TestUi::dataUnavailableDisablesDataPagesAndShowsRetry()
{
    // FIX-04 F-26：数据库打不开时，必须给出常驻错误横幅（原因 + 重试），
    // 并禁用数据相关页面——不允许按钮「点了没反应」。
    bool retried = false;
    presentation::MainWindow win(m_service.get(), nullptr,
                                 QStringLiteral("无法打开本地数据库：磁盘只读"),
                                 [&retried](QString *) {
                                     retried = true;
                                     return true;
                                 });
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));

    QVERIFY(!win.isDataAvailable());
    QWidget *banner = win.findChild<QWidget *>(QStringLiteral("dataErrorBanner"));
    QVERIFY2(banner != nullptr, "persistent error banner is required");
    QVERIFY(banner->isVisible());

    QLabel *bannerText = win.findChild<QLabel *>(QStringLiteral("dataErrorBannerText"));
    QVERIFY(bannerText != nullptr);
    QVERIFY2(bannerText->text().contains(QStringLiteral("磁盘只读")),
             "banner must state the failure reason");

    QPushButton *retryBtn = win.findChild<QPushButton *>(QStringLiteral("dataErrorRetryButton"));
    QVERIFY2(retryBtn != nullptr, "banner must offer a retry action");

    const QList<QPushButton *> navButtons =
        win.findChildren<QPushButton *>(QStringLiteral("navItem"));
    QCOMPARE(navButtons.size(), 16);
    QVERIFY2(!navButtons.at(presentation::MainWindow::PageHome)->isEnabled(),
             "data pages must be disabled while the database is unavailable");
    QVERIFY2(navButtons.at(presentation::MainWindow::PageSettings)->isEnabled(),
             "settings page does not depend on the database");

    // 禁用状态下导航不得切页（避免空白页冒充「没有数据」）。
    win.navigateTo(presentation::MainWindow::PageSubjects);
    QCOMPARE(win.currentPageIndex(), presentation::MainWindow::PageHome);

    // 重试成功 → 横幅消失、导航恢复、页面可用。
    QTest::mouseClick(retryBtn, Qt::LeftButton);
    QVERIFY(retried);
    QVERIFY(win.isDataAvailable());
    QVERIFY(!banner->isVisible());
    QVERIFY(navButtons.at(presentation::MainWindow::PageHome)->isEnabled());
}

void TestUi::homeDistinguishesDataErrorFromEmptyState()
{
    // FIX-04 F-27：旧实现丢弃 list() 返回值，数据库故障被显示成「还没有学习主题」。
    presentation::MainWindow okWin(m_service.get());
    okWin.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&okWin));

    QLabel *emptyState = nullptr;
    for (QLabel *label : okWin.findChildren<QLabel *>())
    {
        if (label->property("state").toString() == QStringLiteral("empty"))
            emptyState = label;
    }
    QVERIFY2(emptyState != nullptr, "empty database must render the empty state");
    QVERIFY(emptyState->text().contains(QStringLiteral("还没有学习主题")));
    QVERIFY(okWin.findChild<QLabel *>(QStringLiteral("dataErrorState")) == nullptr);

    presentation::MainWindow badWin(m_service.get(), nullptr,
                                    QStringLiteral("database is locked"));
    badWin.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&badWin));

    QLabel *errorState = badWin.findChild<QLabel *>(QStringLiteral("dataErrorState"));
    QVERIFY2(errorState != nullptr, "data failure must render an explicit error state");
    QVERIFY(errorState->text().contains(QStringLiteral("读取学习主题失败")));
    QVERIFY2(!errorState->text().contains(QStringLiteral("还没有学习主题")),
             "failure text must not be confused with an empty state");

    bool sawEmptyState = false;
    for (QLabel *label : badWin.findChildren<QLabel *>())
    {
        if (label->property("state").toString() == QStringLiteral("empty"))
            sawEmptyState = true;
    }
    QVERIFY2(!sawEmptyState, "failure must never degrade into the empty state");
}

void TestUi::quizPageStatesServiceUnavailable()
{
    // 只传主题服务、不给组卷/答题服务：组卷页必须说明原因并禁用组卷动作。
    presentation::MainWindow win(m_service.get());
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageQuiz);
    QCOMPARE(win.currentPageIndex(), presentation::MainWindow::PageQuiz);

    QLabel *unavailable = win.findChild<QLabel *>(QStringLiteral("quizUnavailable"));
    QVERIFY2(unavailable != nullptr, "组卷页在服务缺失时必须给出明确说明");
    QVERIFY(unavailable->text().contains(QStringLiteral("题库服务不可用")));
    QVERIFY2(win.findChild<QPushButton *>(QStringLiteral("quizComposeButton")) == nullptr,
             "服务不可用时不应提供可点的「组卷」按钮");
}

void TestUi::quizPageComposesAndGradesAnswers()
{
    // B09 端到端：组卷 → 作答 → 判分 → 交卷统计，全部走真实服务与真实数据库。
    QSqlQuery q(m_db->connection());
    q.prepare(QStringLiteral(
        "INSERT INTO subjects (name,keyword,description,status,created_at,updated_at) "
        "VALUES ('UI组卷','','','active',?,?)"));
    q.addBindValue(infra::Database::nowIsoUtc());
    q.addBindValue(infra::Database::nowIsoUtc());
    QVERIFY(q.exec());
    const qint64 subjectId = q.lastInsertId().toLongLong();

    q.prepare(QStringLiteral(
        "INSERT INTO knowledge_points (subject_id,parent_id,name,description,content,difficulty,"
        "estimated_minutes,importance,review_status,keywords,algorithm,algorithm_version,score,"
        "confidence,source_type,sort_order,created_at,updated_at) "
        "VALUES (?,NULL,'UI知识点','','',2,15,2,'confirmed','','manual','',0,0,'user',0,?,?)"));
    q.addBindValue(subjectId);
    q.addBindValue(infra::Database::nowIsoUtc());
    q.addBindValue(infra::Database::nowIsoUtc());
    QVERIFY(q.exec());
    const qint64 knowledgeId = q.lastInsertId().toLongLong();

    q.prepare(QStringLiteral(
        "INSERT INTO questions (subject_id,knowledge_id,question_type,content,answer_data,"
        "explanation,difficulty,verification_status,created_at,updated_at) "
        "VALUES (?,?,'judge','组卷测试题目','{\"answer\":true}','',2,'verified',?,?)"));
    q.addBindValue(subjectId);
    q.addBindValue(knowledgeId);
    q.addBindValue(infra::Database::nowIsoUtc());
    q.addBindValue(infra::Database::nowIsoUtc());
    QVERIFY(q.exec());

    application::KnowledgeService knowledge(*m_db);
    application::QuizCompositionService composition(*m_db);
    application::QuizService quiz(*m_db);
    presentation::MainWindow win(m_service.get(), &knowledge, QString(), nullptr, nullptr,
                                 &composition, &quiz);
    win.show();
    QVERIFY(kf::testutil::waitForWindowExposed(&win));
    win.navigateTo(presentation::MainWindow::PageQuiz);

    QPushButton *composeBtn = win.findChild<QPushButton *>(QStringLiteral("quizComposeButton"));
    QVERIFY2(composeBtn != nullptr, "服务可用时必须提供组卷按钮");
    QSpinBox *countSpin = win.findChild<QSpinBox *>(QStringLiteral("quizCountSpin"));
    QVERIFY(countSpin != nullptr);
    countSpin->setValue(1);
    QTest::mouseClick(composeBtn, Qt::LeftButton);

    QListWidget *paper = win.findChild<QListWidget *>(QStringLiteral("quizPaperList"));
    QVERIFY(paper != nullptr);
    QCOMPARE(paper->count(), 1);
    QVERIFY(paper->item(0)->text().contains(QStringLiteral("组卷测试题目")));

    // 判断题：点「正确」→ 提交 → 服务端判对（界面不自行判分）。
    QRadioButton *right = nullptr;
    for (QRadioButton *radio : win.findChildren<QRadioButton *>())
    {
        if (radio->text() == QStringLiteral("正确"))
            right = radio;
    }
    QVERIFY2(right != nullptr, "判断题必须给出「正确 / 错误」选项");
    right->setChecked(true);

    QPushButton *submitBtn = win.findChild<QPushButton *>(QStringLiteral("quizSubmitButton"));
    QVERIFY(submitBtn != nullptr && submitBtn->isEnabled());
    QTest::mouseClick(submitBtn, Qt::LeftButton);

    QLabel *feedback = win.findChild<QLabel *>(QStringLiteral("quizFeedback"));
    QVERIFY(feedback != nullptr);
    QVERIFY2(feedback->text().contains(QStringLiteral("回答正确")), qPrintable(feedback->text()));
    QVERIFY2(!submitBtn->isEnabled(), "同一题不得重复提交（避免重复流水）");

    QPushButton *finishBtn = win.findChild<QPushButton *>(QStringLiteral("quizFinishButton"));
    QVERIFY(finishBtn != nullptr && finishBtn->isEnabled());
    QTest::mouseClick(finishBtn, Qt::LeftButton);
    QLabel *result = win.findChild<QLabel *>(QStringLiteral("quizResult"));
    QVERIFY(result != nullptr);
    QVERIFY2(result->text().contains(QStringLiteral("已答 1/1")), qPrintable(result->text()));
}

QTEST_MAIN(TestUi)
#include "test_ui.moc"
