#include "MainWindow.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QWidget>

#include "Theme.h"
#include "dialogs/CollectDialog.h"
#include "pages/HomePage.h"
#include "pages/PlaceholderPage.h"
#include "pages/SubjectsPage.h"

namespace kf
{
namespace presentation
{

namespace
{
QString pageBatch(int id)
{
    switch (id)
    {
    case MainWindow::PageMyLearning: return QStringLiteral("A10 · 每日学习与学习记录");
    case MainWindow::PageKnowledge:  return QStringLiteral("A07/A08 · 知识点与知识体系");
    case MainWindow::PagePlan:       return QStringLiteral("A09 · 学习计划生成");
    case MainWindow::PageToday:      return QStringLiteral("A10 · 今日任务");
    case MainWindow::PageWrong:      return QStringLiteral("A11/A12 · 错题本");
    case MainWindow::PageStats:      return QStringLiteral("A12 · 学习统计");
    case MainWindow::PageSettings:   return QStringLiteral("C07 · 设置与备份（外观/提醒/来源/备份）");
    default: return QString();
    }
}

QString placeholderTitle(int id)
{
    switch (id)
    {
    case MainWindow::PageMyLearning: return QStringLiteral("我的学习");
    case MainWindow::PageKnowledge:  return QStringLiteral("知识体系");
    case MainWindow::PagePlan:       return QStringLiteral("学习计划");
    case MainWindow::PageToday:      return QStringLiteral("今日任务");
    case MainWindow::PageWrong:      return QStringLiteral("错题本");
    case MainWindow::PageStats:      return QStringLiteral("学习统计");
    case MainWindow::PageSettings:   return QStringLiteral("设置");
    }
    return QString();
}
} // namespace

MainWindow::MainWindow(application::SubjectService *subjectService,
                       application::CollectService *collectService,
                       infra::ResourceRepository *repo,
                       QWidget *parent)
    : QMainWindow(parent), m_collectService(collectService), m_repo(repo)
{
    setWindowTitle(QStringLiteral("KnowledgeFlow"));
    resize(1280, 800);
    setMinimumSize(960, 600);

    auto *central = new QWidget(this);
    auto *lay = new QHBoxLayout(central);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);

    // ---- 主内容区（先建，sidebar 需要引用其作为联动容器） ----
    m_stack = new QStackedWidget(central);

    m_homePage = new HomePage(subjectService, m_stack);
    connect(m_homePage, &HomePage::requestCreateSubject, this, [this] {
        navigateTo(PageSubjects);
        if (m_subjectsPage)
            m_subjectsPage->openCreateDialog();
    });
    m_subjectsPage = new SubjectsPage(subjectService, m_stack);
    connect(m_subjectsPage, &SubjectsPage::dataChanged, this, [this] {
        m_homePage->refresh();
    });
    connect(m_subjectsPage, &SubjectsPage::requestCollect,
            this, &MainWindow::openCollectDialog);

    m_stack->addWidget(m_homePage);           // PageHome
    m_stack->addWidget(m_subjectsPage);       // PageSubjects
    for (int id = PageMyLearning; id <= PageSettings; ++id)
    {
        auto *ph = new PlaceholderPage(placeholderTitle(id), pageBatch(id), m_stack);
        m_stack->addWidget(ph);
    }

    lay->addWidget(makeSidebar(m_stack));
    lay->addWidget(m_stack, 1);
    setCentralWidget(central);
    navigateTo(PageHome);
}

QWidget *MainWindow::makeSidebar(QWidget *pageContainer)
{
    Q_UNUSED(pageContainer);
    auto *sidebar = new QWidget(this);
    sidebar->setFixedWidth(Theme::sidebarWidth());
    sidebar->setObjectName(QStringLiteral("sidebar"));

    auto *lay = new QVBoxLayout(sidebar);
    lay->setContentsMargins(12, 16, 12, 16);
    lay->setSpacing(4);

    const struct { const char *text; int page; } items[] = {
        {"首页", PageHome},
        {"学习主题", PageSubjects},
        {"我的学习", PageMyLearning},
        {"知识体系", PageKnowledge},
        {"学习计划", PagePlan},
        {"今日任务", PageToday},
        {"错题本", PageWrong},
        {"学习统计", PageStats},
    };
    for (const auto &it : items)
        addNavButton(lay, QString::fromUtf8(it.text), it.page);

    lay->addStretch(1);
    addNavButton(lay, QStringLiteral("设置"), PageSettings);

    return sidebar;
}

QPushButton *MainWindow::addNavButton(QVBoxLayout *lay, const QString &text, int pageIndex)
{
    auto *btn = new QPushButton(text, this);
    btn->setObjectName(QStringLiteral("navItem"));
    btn->setCheckable(true);
    btn->setCursor(Qt::PointingHandCursor);
    lay->addWidget(btn);
    m_navButtons.append(btn);

    connect(btn, &QPushButton::clicked, this, [this, pageIndex] { navigateTo(pageIndex); });
    return btn;
}

int MainWindow::currentPageIndex() const
{
    return m_stack->currentIndex();
}

void MainWindow::navigateTo(int pageIndex)
{
    if (pageIndex < 0 || pageIndex >= m_stack->count())
        return;
    m_stack->setCurrentIndex(pageIndex);
    for (int i = 0; i < m_navButtons.size(); ++i)
        m_navButtons[i]->setChecked(i == pageIndex);
}

void MainWindow::openCollectDialog(qint64 subjectId, const QString &subjectName,
                                   const QString &keyword)
{
    // 采集依赖未装配（如测试场景）时不打开，避免出现死对话框。
    if (!m_collectService || !m_repo)
        return;
    CollectDialog dlg(m_collectService, m_repo, subjectId, subjectName, keyword, this);
    dlg.exec();
}

} // namespace presentation
} // namespace kf
