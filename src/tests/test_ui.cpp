#include <QtTest/QtTest>

#include "Application/SubjectService.h"
#include "Domain/AppPaths.h"
#include "Infrastructure/Database.h"
#include "Presentation/MainWindow.h"
#include "Presentation/Theme.h"

#include <QLabel>
#include <QPushButton>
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
    void placeholderPagesAreExplicit();
    void allNavButtonsNavigable();

    // ---- FIX-04 F-26/F-27：数据不可用必须可见、可重试、不得伪装空状态 ----
    void dataUnavailableDisablesDataPagesAndShowsRetry();
    void homeDistinguishesDataErrorFromEmptyState();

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
    QVERIFY(QTest::qWaitForWindowExposed(&win));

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

void TestUi::placeholderPagesAreExplicit()
{
    presentation::MainWindow win(m_service.get());
    win.show();
    QVERIFY(QTest::qWaitForWindowExposed(&win));

    const int pages[] = {
        presentation::MainWindow::PageMyLearning,
        // A08 知识体系页已接入真实 KnowledgePage，不再是占位页（见 test_knowledge）。
        // B04 知识依赖图页已接入真实 DependencyPage（见 test_dependency）。
        presentation::MainWindow::PagePlan,
        presentation::MainWindow::PageToday,
        presentation::MainWindow::PageWrong,
        presentation::MainWindow::PageStats,
        presentation::MainWindow::PageSettings,
    };
    for (int page : pages)
    {
        win.navigateTo(page);
        // 占位页必须包含"尚未实现"字样，不得伪装完成（README §5）
        const QString allText = [&] {
            QString s;
            const QList<QLabel *> labels = win.findChildren<QLabel *>();
            for (const QLabel *lb : labels)
                s += lb->text() + QLatin1Char('\n');
            return s;
        }();
        QVERIFY2(allText.contains(QStringLiteral("尚未实现")),
                 qPrintable(QStringLiteral("page %1 must state 未实现").arg(page)));
    }
}

void TestUi::allNavButtonsNavigable()
{
    presentation::MainWindow win(m_service.get());
    win.show();
    QVERIFY(QTest::qWaitForWindowExposed(&win));

    const QList<QPushButton *> navButtons =
        win.findChildren<QPushButton *>(QStringLiteral("navItem"));
    QCOMPARE(navButtons.size(), 10); // 9 主导航 + 设置（B04 新增「知识依赖图」）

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
    QVERIFY(QTest::qWaitForWindowExposed(&win));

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
    QCOMPARE(navButtons.size(), 10);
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
    QVERIFY(QTest::qWaitForWindowExposed(&okWin));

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
    QVERIFY(QTest::qWaitForWindowExposed(&badWin));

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

QTEST_MAIN(TestUi)
#include "test_ui.moc"
