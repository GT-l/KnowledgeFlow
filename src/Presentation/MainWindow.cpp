#include "MainWindow.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QShowEvent>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QWidget>

#include <QWindow>

#if defined(Q_OS_WIN)
#include <dwmapi.h>
#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#endif

#include "Theme.h"
#include "pages/AcquisitionPage.h"
#include "pages/DependencyPage.h"
#include "pages/ExamPage.h"
#include "pages/HomePage.h"
#include "pages/ImportPage.h"
#include "pages/KnowledgePage.h"
#include "pages/LearningPathPage.h"
#include "pages/MyLearningPage.h"
#include "pages/PlanPage.h"
#include "pages/QuizPage.h"
#include "pages/ReportPage.h"
#include "pages/SettingsPage.h"
#include "pages/StatsPage.h"
#include "pages/SubjectsPage.h"
#include "pages/TodayPage.h"
#include "pages/WrongPage.h"

namespace kf
{
namespace presentation
{


MainWindow::MainWindow(const AppServices &services, const QString &dataError,
                       std::function<bool(QString *)> retry, QWidget *parent)
    : QMainWindow(parent)
    , m_services(services)
    , m_retry(std::move(retry))
    , m_dataReason(dataError)
    , m_dataAvailable(dataError.isEmpty() && services.subjects != nullptr)
{
    setWindowTitle(QStringLiteral("KnowledgeFlow"));
    setWindowIcon(QIcon(QStringLiteral(":/icons/appicon.png")));
    resize(1280, 800);
    setMinimumSize(960, 600);

    auto *central = new QWidget(this);
    auto *outer = new QVBoxLayout(central);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    // FIX-04 F-26：数据层不可用时的持续可见横幅（含失败原因与「重试」）。
    m_banner = makeErrorBanner(central);
    outer->addWidget(m_banner);

    // ---- 顶部上下文栏：始终说明「现在在哪 / 这页能做什么」 ----
    auto *topBar = new QWidget(central);
    topBar->setObjectName(QStringLiteral("topBar"));
    topBar->setFixedHeight(58);
    auto *topLay = new QHBoxLayout(topBar);
    topLay->setContentsMargins(28, 8, 28, 8);
    topLay->setSpacing(12);
    m_topTitle = new QLabel(topBar);
    m_topTitle->setObjectName(QStringLiteral("topBarTitle"));
    m_topSub = new QLabel(topBar);
    m_topSub->setObjectName(QStringLiteral("topBarSub"));
    topLay->addWidget(m_topTitle);
    topLay->addSpacing(12);
    topLay->addWidget(m_topSub, 1);
    outer->addWidget(topBar);

    auto *body = new QWidget(central);
    auto *lay = new QHBoxLayout(body);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);
    outer->addWidget(body, 1);

    // ---- 主内容区（先建，sidebar 需要引用其作为联动容器） ----
    m_stack = new QStackedWidget(body);

    // UX 修复：16 个导航项 + 6 个分组标题在 960x600 最小窗口下会超出侧栏高度，
    // 底部「设置」项被裁剪且无法点击。用无边框 QScrollArea 承载侧栏，空间不足时可滚动，
    // 正常尺寸下与原来完全一致（widgetResizable 让侧栏铺满可视宽度，无滚动条出现）。
    auto *sidebarScroll = new QScrollArea(body);
    sidebarScroll->setObjectName(QStringLiteral("sidebarScroll"));
    sidebarScroll->setFixedWidth(Theme::sidebarWidth());
    sidebarScroll->setWidget(makeSidebar(m_stack));
    sidebarScroll->setWidgetResizable(true);
    sidebarScroll->setFrameShape(QFrame::NoFrame);
    sidebarScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    sidebarScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    lay->addWidget(sidebarScroll);
    lay->addWidget(m_stack, 1);
    setCentralWidget(central);

    buildPages();
    applyDataAvailability();
    navigateTo(PageHome);
}

MainWindow::MainWindow(application::SubjectService *subjectService,
                       application::KnowledgeService *knowledgeService,
                       const QString &dataError,
                       std::function<bool(QString *)> retry,
                       application::DependencyService *dependencyService,
                       application::QuizCompositionService *quizCompositionService,
                       application::QuizService *quizService,
                       QWidget *parent)
    : MainWindow([&] {
          AppServices services;
          services.subjects = subjectService;
          services.knowledge = knowledgeService;
          services.dependencies = dependencyService;
          services.quizComposition = quizCompositionService;
          services.quiz = quizService;
          return services;
      }(),
      dataError, std::move(retry), parent)
{
}

void MainWindow::showEvent(QShowEvent *event)
{
    QMainWindow::showEvent(event);
    applyLightTitleBar();
}

void MainWindow::applyLightTitleBar()
{
#if defined(Q_OS_WIN)
    // 系统原生标题栏默认跟随 Windows 深色模式，会与应用浅色主题割裂。
    // DWMWA_USE_IMMERSIVE_DARK_MODE=FALSE 强制浅色标题栏，保留原生拖动/贴靠/系统菜单。
    // winId() 触发原生窗口句柄创建；showEvent 后调用确保句柄就绪。失败则不阻断（保持系统默认）。
    const WId hwnd = winId();
    if (hwnd)
    {
        const BOOL useLight = FALSE;
        DwmSetWindowAttribute(reinterpret_cast<HWND>(hwnd),
                              DWMWA_USE_IMMERSIVE_DARK_MODE,
                              &useLight, sizeof(useLight));
    }
#else
    // macOS / Linux：标题栏由系统外观管理，无需处理。
#endif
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
    AppServices live = m_services;
    if (!m_dataAvailable)
    {
        live.subjects = nullptr;
        live.knowledge = nullptr;
        live.dependencies = nullptr;
        live.quizComposition = nullptr;
        live.quiz = nullptr;
        live.plans = nullptr;
        live.learning = nullptr;
        live.stats = nullptr;
        live.review = nullptr;
        live.mastery = nullptr;
        live.analysis = nullptr;
        live.adaptive = nullptr;
        live.pacing = nullptr;
        live.backup = nullptr;
        live.import = nullptr;
        live.acquisition = nullptr;
        live.learningPath = nullptr;
        live.database = nullptr;
        live.discoveryCallbacks = application::DiscoverySourceCallbacks();
        live.exam = nullptr;
        live.report = nullptr;
    }

    while (m_stack->count() > 0)
    {
        QWidget *w = m_stack->widget(0);
        m_stack->removeWidget(w);
        w->deleteLater();
    }
    m_homePage = nullptr;
    m_subjectsPage = nullptr;
    m_importPage = nullptr;
    m_acquisitionPage = nullptr;
    m_myLearningPage = nullptr;
    m_knowledgePage = nullptr;
    m_dependencyPage = nullptr;
    m_learningPathPage = nullptr;
    m_planPage = nullptr;
    m_todayPage = nullptr;
    m_quizPage = nullptr;
    m_examPage = nullptr;
    m_wrongPage = nullptr;
    m_statsPage = nullptr;
    m_reportPage = nullptr;
    m_settingsPage = nullptr;

    QuickDiscoveryServices quick;
    quick.subjects = live.subjects;
    quick.knowledge = live.knowledge;
    quick.acquisition = live.acquisition;
    quick.database = live.database;
    quick.discoveryCallbacks = live.discoveryCallbacks;
    m_homePage = new HomePage(quick, m_stack);
    connect(m_homePage, &HomePage::requestCreateSubject, this, [this] {
        navigateTo(PageSubjects);
        if (m_subjectsPage)
            m_subjectsPage->openCreateDialog();
    });
    connect(m_homePage, &HomePage::requestRetry, this, &MainWindow::onRetryClicked);
    // 高级工具入口：手动选择来源与关键词（一步式发现不够用时）。
    connect(m_homePage, &HomePage::requestOpenDiscovery, this,
            [this] { navigateTo(PageAcquisition); });
    connect(m_homePage, &HomePage::requestOpenKnowledge, this, [this](qint64 subjectId) {
        navigateTo(PageKnowledge);
        if (m_knowledgePage)
            m_knowledgePage->focusSubject(subjectId);
    });
    // 一步式发现「生成学习计划 →」：跳到计划页并立即为刚生成的主题生成计划。
    connect(m_homePage, &HomePage::requestGeneratePlan, this, [this](qint64 subjectId) {
        navigateTo(PagePlan);
        if (m_planPage)
            m_planPage->generateForSubject(subjectId);
    });

    m_subjectsPage = new SubjectsPage(live.subjects, m_stack);
    connect(m_subjectsPage, &SubjectsPage::dataChanged, this, [this] {
        if (m_homePage)
            m_homePage->refresh();
    });

    m_importPage = new ImportPage(live.import, live.subjects, m_stack);
    m_acquisitionPage = new AcquisitionPage(live.acquisition, live.subjects, live.database,
                                            live.discoveryCallbacks, m_stack);
    m_myLearningPage = new MyLearningPage(live.subjects, live.plans, live.learning, m_stack);
    m_knowledgePage = new KnowledgePage(live.subjects, live.knowledge, m_stack);
    // E06：采集产生候选后，把知识体系页的主题切到刚采集的主题。
    // 修掉「采集页选主题 A、知识页默认显示主题 B，用户以为候选没生成」的错位；
    // 页面内容本身仍由 KnowledgePage::showEvent 在切换时重新取数。
    connect(m_acquisitionPage, &AcquisitionPage::candidatesReady, this,
            [this](qint64 subjectId) {
                if (m_knowledgePage)
                    m_knowledgePage->focusSubject(subjectId);
            });
    m_dependencyPage = new DependencyPage(live.subjects, live.dependencies, m_stack);
    m_learningPathPage = new LearningPathPage(live.learningPath, live.subjects, live.knowledge,
                                              m_stack);
    m_planPage = new PlanPage(live.subjects, live.plans, live.adaptive, m_stack);
    // 计划页「开始今天的学习 →」：跳到今日任务页并预选刚生成的主题与计划，
    // 打通「生成计划 → 开始学习」的闭环（此前生成后没有任何下一步入口）。
    connect(m_planPage, &PlanPage::requestStartLearning, this,
            [this](qint64 subjectId, qint64 planId) {
                navigateTo(PageToday);
                if (m_todayPage)
                    m_todayPage->focusPlan(subjectId, planId);
            });
    m_todayPage = new TodayPage(live.subjects, live.plans, live.learning, live.pacing, m_stack);
    m_quizPage = new QuizPage(live.subjects, live.knowledge, live.quizComposition, live.quiz,
                              m_stack);
    m_examPage = new ExamPage(live.exam, live.subjects, live.quiz, live.knowledge, m_stack);
    m_wrongPage = new WrongPage(live.subjects, live.stats, m_stack);
    m_statsPage = new StatsPage(live.subjects, live.analysis, m_stack);
    m_reportPage = new ReportPage(live.report, live.subjects, m_stack);
    m_settingsPage = new SettingsPage(live.backup, live.databasePath, m_stack);

    // 顺序必须与 PageId 一致（PageHome … PageSettings）。
    m_stack->addWidget(m_homePage);        // PageHome
    m_stack->addWidget(m_subjectsPage);    // PageSubjects
    m_stack->addWidget(m_importPage);      // PageImport
    m_stack->addWidget(m_acquisitionPage); // PageAcquisition
    m_stack->addWidget(m_myLearningPage);  // PageMyLearning
    m_stack->addWidget(m_knowledgePage);   // PageKnowledge
    m_stack->addWidget(m_dependencyPage);  // PageDependency
    m_stack->addWidget(m_learningPathPage); // PageLearningPath
    m_stack->addWidget(m_planPage);        // PagePlan
    m_stack->addWidget(m_todayPage);       // PageToday
    m_stack->addWidget(m_quizPage);        // PageQuiz
    m_stack->addWidget(m_examPage);        // PageExam
    m_stack->addWidget(m_wrongPage);       // PageWrong
    m_stack->addWidget(m_statsPage);       // PageStats
    m_stack->addWidget(m_reportPage);      // PageReport
    m_stack->addWidget(m_settingsPage);    // PageSettings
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
    lay->setContentsMargins(10, 14, 10, 14);
    lay->setSpacing(3);

    auto *brand = new QLabel(QStringLiteral("KnowledgeFlow"), sidebar);
    brand->setObjectName(QStringLiteral("appBrand"));
    lay->addWidget(brand);
    auto *brandSub = new QLabel(QStringLiteral("把主题变成知识体系"), sidebar);
    brandSub->setObjectName(QStringLiteral("appBrandSub"));
    lay->addWidget(brandSub);

    // 分组标题只做视觉分层，不参与导航；导航按钮数量/顺序仍与 PageId 一一对应。
    auto addNavSection = [lay, sidebar](const QString &text) {
        auto *label = new QLabel(text, sidebar);
        label->setObjectName(QStringLiteral("navSection"));
        lay->addWidget(label);
    };

    addNavSection(QStringLiteral("开始"));
    addNavButton(lay, QStringLiteral("首页"), PageHome);

    addNavSection(QStringLiteral("输入"));
    addNavButton(lay, QStringLiteral("学习主题"), PageSubjects);
    addNavButton(lay, QStringLiteral("资料导入"), PageImport);
    addNavButton(lay, QStringLiteral("网络采集"), PageAcquisition);

    addNavSection(QStringLiteral("组织"));
    addNavButton(lay, QStringLiteral("我的学习"), PageMyLearning);
    addNavButton(lay, QStringLiteral("知识体系"), PageKnowledge);
    addNavButton(lay, QStringLiteral("知识依赖图"), PageDependency);
    addNavButton(lay, QStringLiteral("学习路径"), PageLearningPath);

    addNavSection(QStringLiteral("学习与练习"));
    addNavButton(lay, QStringLiteral("学习计划"), PagePlan);
    addNavButton(lay, QStringLiteral("今日任务"), PageToday);
    addNavButton(lay, QStringLiteral("组卷测试"), PageQuiz);
    addNavButton(lay, QStringLiteral("限时考试"), PageExam);
    addNavButton(lay, QStringLiteral("错题本"), PageWrong);

    addNavSection(QStringLiteral("复盘"));
    addNavButton(lay, QStringLiteral("学习统计"), PageStats);
    addNavButton(lay, QStringLiteral("学习报告"), PageReport);

    lay->addStretch(1);
    addNavSection(QStringLiteral("系统"));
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

    const struct { const char *title; const char *sub; } context[] = {
        {"知识发现", "输入一个主题，自动生成知识体系"},
        {"学习主题", "管理你要长期跟进的主题"},
        {"资料导入", "从本地文件补充资料"},
        {"网络采集", "高级采集工具：手动选择来源与关键词"},
        {"我的学习", "查看已掌握与待学内容"},
        {"知识体系", "整理、确认与浏览知识点"},
        {"知识依赖图", "查看知识点之间的先后关系"},
        {"学习路径", "按目标组织学习顺序"},
        {"学习计划", "安排每天学什么"},
        {"今日任务", "今天要完成的学习"},
        {"组卷测试", "按知识点组卷练习"},
        {"限时考试", "模拟真实考试节奏"},
        {"错题本", "只复习错过的内容"},
        {"学习统计", "用真实数据回顾进度"},
        {"学习报告", "导出学习总结"},
        {"设置", "备份、恢复与数据存储"},
    };
    if (pageIndex >= 0 && pageIndex < static_cast<int>(sizeof(context) / sizeof(context[0])))
    {
        if (m_topTitle)
            m_topTitle->setText(QString::fromUtf8(context[pageIndex].title));
        if (m_topSub)
            m_topSub->setText(QString::fromUtf8(context[pageIndex].sub));
    }
}

} // namespace presentation
} // namespace kf
