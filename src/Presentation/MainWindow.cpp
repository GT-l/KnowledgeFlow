#include "MainWindow.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QWidget>

#include "Theme.h"
#include "pages/DependencyPage.h"
#include "pages/HomePage.h"
#include "pages/KnowledgePage.h"
#include "pages/PlaceholderPage.h"
#include "pages/QuizPage.h"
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
    case MainWindow::PageDependency: return QStringLiteral("B04 · 知识依赖图与 DAG");
    case MainWindow::PagePlan:       return QStringLiteral("A09 · 学习计划生成");
    case MainWindow::PageToday:      return QStringLiteral("A10 · 今日任务");
    case MainWindow::PageQuiz:       return QStringLiteral("B09 · 组卷测试");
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
    case MainWindow::PageDependency: return QStringLiteral("知识依赖图");
    case MainWindow::PagePlan:       return QStringLiteral("学习计划");
    case MainWindow::PageToday:      return QStringLiteral("今日任务");
    case MainWindow::PageQuiz:       return QStringLiteral("组卷测试");
    case MainWindow::PageWrong:      return QStringLiteral("错题本");
    case MainWindow::PageStats:      return QStringLiteral("学习统计");
    case MainWindow::PageSettings:   return QStringLiteral("设置");
    }
    return QString();
}
} // namespace

MainWindow::MainWindow(application::SubjectService *subjectService,
                       application::KnowledgeService *knowledgeService,
                       const QString &dataError,
                       std::function<bool(QString *)> retry,
                       application::DependencyService *dependencyService,
                       application::QuizCompositionService *quizCompositionService,
                       application::QuizService *quizService,
                       QWidget *parent)
    : QMainWindow(parent)
    , m_subjectService(subjectService)
    , m_knowledgeService(knowledgeService)
    , m_dependencyService(dependencyService)
    , m_quizCompositionService(quizCompositionService)
    , m_quizService(quizService)
    , m_retry(std::move(retry))
    , m_dataReason(dataError)
    , m_dataAvailable(dataError.isEmpty() && subjectService != nullptr)
{
    setWindowTitle(QStringLiteral("KnowledgeFlow"));
    resize(1280, 800);
    setMinimumSize(960, 600);

    auto *central = new QWidget(this);
    auto *outer = new QVBoxLayout(central);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    // FIX-04 F-26：数据层不可用时的持续可见横幅（含失败原因与「重试」）。
    m_banner = makeErrorBanner(central);
    outer->addWidget(m_banner);

    auto *body = new QWidget(central);
    auto *lay = new QHBoxLayout(body);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);
    outer->addWidget(body, 1);

    // ---- 主内容区（先建，sidebar 需要引用其作为联动容器） ----
    m_stack = new QStackedWidget(body);

    lay->addWidget(makeSidebar(m_stack));
    lay->addWidget(m_stack, 1);
    setCentralWidget(central);

    buildPages();
    applyDataAvailability();
    navigateTo(PageHome);
}

QWidget *MainWindow::makeErrorBanner(QWidget *parent)
{
    auto *banner = new QWidget(parent);
    banner->setObjectName(QStringLiteral("dataErrorBanner"));
    auto *lay = new QHBoxLayout(banner);
    lay->setContentsMargins(16, 10, 16, 10);
    lay->setSpacing(12);

    m_bannerText = new QLabel(banner);
    m_bannerText->setObjectName(QStringLiteral("dataErrorBannerText"));
    m_bannerText->setWordWrap(true);
    m_bannerText->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::error().name()));
    lay->addWidget(m_bannerText, 1);

    m_retryButton = new QPushButton(QStringLiteral("重试"), banner);
    m_retryButton->setObjectName(QStringLiteral("dataErrorRetryButton"));
    m_retryButton->setCursor(Qt::PointingHandCursor);
    connect(m_retryButton, &QPushButton::clicked, this, &MainWindow::onRetryClicked);
    lay->addWidget(m_retryButton);

    banner->hide();
    return banner;
}

void MainWindow::buildPages()
{
    // 数据不可用时页面拿到 nullptr：各页面必须显示「读不到数据」而不是假装空数据。
    application::SubjectService *subjects = m_dataAvailable ? m_subjectService : nullptr;
    application::KnowledgeService *knowledge = m_dataAvailable ? m_knowledgeService : nullptr;

    while (m_stack->count() > 0)
    {
        QWidget *w = m_stack->widget(0);
        m_stack->removeWidget(w);
        w->deleteLater();
    }
    m_homePage = nullptr;
    m_subjectsPage = nullptr;
    m_knowledgePage = nullptr;
    m_dependencyPage = nullptr;
    m_quizPage = nullptr;

    m_homePage = new HomePage(subjects, m_stack);
    connect(m_homePage, &HomePage::requestCreateSubject, this, [this] {
        navigateTo(PageSubjects);
        if (m_subjectsPage)
            m_subjectsPage->openCreateDialog();
    });
    connect(m_homePage, &HomePage::requestRetry, this, &MainWindow::onRetryClicked);

    m_subjectsPage = new SubjectsPage(subjects, m_stack);
    connect(m_subjectsPage, &SubjectsPage::dataChanged, this, [this] {
        if (m_homePage)
            m_homePage->refresh();
    });

    m_stack->addWidget(m_homePage);           // PageHome
    m_stack->addWidget(m_subjectsPage);       // PageSubjects
    for (int id = PageMyLearning; id <= PageSettings; ++id)
    {
        if (id == PageKnowledge)
        {
            // A08：真实知识体系页（候选整理 / 知识树 / 来源查看）。
            m_knowledgePage = new KnowledgePage(subjects, knowledge, m_stack);
            m_stack->addWidget(m_knowledgePage);
            continue;
        }
        if (id == PageQuiz)
        {
            // B09：真实组卷与答题页（四种模式 / 难度区间 / 种子 / 覆盖与缺口）。
            m_quizPage = new QuizPage(subjects,
                                      knowledge,
                                      m_dataAvailable ? m_quizCompositionService : nullptr,
                                      m_dataAvailable ? m_quizService : nullptr,
                                      m_stack);
            m_stack->addWidget(m_quizPage);
            continue;
        }
        if (id == PageDependency)
        {
            // B04：真实依赖图页（分层 DAG / 学习顺序 / 环冲突与修复入口）。
            m_dependencyPage = new DependencyPage(subjects,
                                                  m_dataAvailable ? m_dependencyService : nullptr,
                                                  m_stack);
            m_stack->addWidget(m_dependencyPage);
            continue;
        }
        auto *ph = new PlaceholderPage(placeholderTitle(id), pageBatch(id), m_stack);
        m_stack->addWidget(ph);
    }
}

void MainWindow::applyDataAvailability()
{
    if (m_banner)
    {
        m_banner->setVisible(!m_dataAvailable);
        if (m_bannerText)
        {
            m_bannerText->setText(m_dataAvailable || m_dataReason.isEmpty()
                                      ? QStringLiteral("数据不可用：本地数据库未打开。")
                                      : QStringLiteral("数据不可用：%1").arg(m_dataReason));
        }
        if (m_retryButton)
            m_retryButton->setVisible(static_cast<bool>(m_retry));
    }
    // 设置页不依赖数据库，保持可用；其余数据页面禁用（点了必有反馈）。
    for (int i = 0; i < m_navButtons.size(); ++i)
        m_navButtons[i]->setEnabled(m_dataAvailable || i == PageSettings);
}

void MainWindow::onRetryClicked()
{
    if (!m_retry)
        return;
    QString reason;
    if (m_retry(&reason))
    {
        m_dataAvailable = true;
        m_dataReason.clear();
        buildPages();
        applyDataAvailability();
        navigateTo(PageHome);
        emit dataAvailabilityChanged(true);
        return;
    }
    if (!reason.isEmpty())
        m_dataReason = reason;
    m_dataAvailable = false;
    applyDataAvailability();
    emit dataAvailabilityChanged(false);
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
        {"知识依赖图", PageDependency},
        {"学习计划", PagePlan},
        {"今日任务", PageToday},
        {"组卷测试", PageQuiz},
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
    if (pageIndex >= 0 && pageIndex < PageSettings)
        btn->setProperty("pageIndex", pageIndex);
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
    // 数据不可用时不允许进入数据页面（避免空白页伪装成「没有数据」）。
    if (!m_dataAvailable && pageIndex != PageSettings)
        return;
    m_stack->setCurrentIndex(pageIndex);
    for (int i = 0; i < m_navButtons.size(); ++i)
        m_navButtons[i]->setChecked(i == pageIndex);
}

} // namespace presentation
} // namespace kf
