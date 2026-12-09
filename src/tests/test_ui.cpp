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
        presentation::MainWindow::PageKnowledge,
        presentation::MainWindow::PagePlan,
        presentation::MainWindow::PageToday,
        presentation::MainWindow::PageWrong,
        presentation::MainWindow::PageStats,
        presentation::MainWindow::PageSettings,
    };
    for (int page : pages)
    {
        win.navigateTo(page);
        QWidget *w = win.focusWidget();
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
    QCOMPARE(navButtons.size(), 9); // 8 主导航 + 设置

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

QTEST_MAIN(TestUi)
#include "test_ui.moc"
