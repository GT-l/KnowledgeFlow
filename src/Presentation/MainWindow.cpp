#include "MainWindow.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include "Application/GenerationOrchestrator.h"
#include "Application/GenerationOrchestratorJob.h"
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
#include "pages/StudySessionPage.h"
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
    , m_enhancer(services.enhancer)
{
    setObjectName(QStringLiteral("mainWindow"));
    setWindowTitle(QStringLiteral("KnowledgeFlow"));
    setWindowIcon(QIcon(QStringLiteral(":/icons/appicon.png")));
    resize(1280, 800);
    setMinimumSize(960, 600);

    auto *central = new QWidget(this);
    central->setObjectName(QStringLiteral("centralRoot"));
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

    // 侧栏滚动区已内置于 makeSidebar（小窗口下导航项可滚动、不堆叠）。
    m_sidebar = makeSidebar(m_stack);
    lay->addWidget(m_sidebar);

    // 右侧工作区：顶部上下文/快捷操作命令栏 + 页面栈（沉浸式学习会话时顶栏随侧栏一起隐藏）。
    auto *rightArea = new QWidget(body);
    auto *rightLay = new QVBoxLayout(rightArea);
    rightLay->setContentsMargins(0, 0, 0, 0);
    rightLay->setSpacing(0);
    m_topBar = new QFrame(rightArea);
    m_topBar->setObjectName(QStringLiteral("topCommandBar"));
    auto *topLay = new QHBoxLayout(m_topBar);
    topLay->setContentsMargins(22, 8, 22, 8);
    topLay->setSpacing(12);
    auto *crumbPath = new QLabel(QStringLiteral("WORKSPACE  /"), m_topBar);
    crumbPath->setObjectName(QStringLiteral("topCrumbPath"));
    m_crumbTitle = new QLabel(QStringLiteral("首页"), m_topBar);
    m_crumbTitle->setObjectName(QStringLiteral("topCrumbTitle"));
    topLay->addWidget(crumbPath);
    topLay->addWidget(m_crumbTitle);
    topLay->addStretch(1);
    m_themeBadge = new QLabel(m_topBar);
    m_themeBadge->setObjectName(QStringLiteral("topThemeBadge"));
    m_themeBadge->setText(QStringLiteral("跟随系统 · 自动深浅色"));
    topLay->addWidget(m_themeBadge);
    auto *topToday = new QPushButton(QStringLiteral("进入今日学习 →"), m_topBar);
    topToday->setObjectName(QStringLiteral("topQuickAction"));
    topToday->setCursor(Qt::PointingHandCursor);
    connect(topToday, &QPushButton::clicked, this, &MainWindow::startTodayLearning);
    topLay->addWidget(topToday);
    rightLay->addWidget(m_topBar);
    rightLay->addWidget(m_stack, 1);
    lay->addWidget(rightArea, 1);
    setCentralWidget(central);

    buildPages();
    applyDataAvailability();
    navigateTo(PageHome);
    // E12-R-B：事件循环启动后恢复未完成的课程内容生成任务（关闭软件重开可续跑）。
    QTimer::singleShot(0, this, &MainWindow::recoverGenerationTasks);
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
        live.learningContent = nullptr;
        live.stats = nullptr;
        live.review = nullptr;
        live.mastery = nullptr;
        live.analysis = nullptr;
        live.adaptive = nullptr;
        live.pacing = nullptr;
        live.backup = nullptr;
        live.lessonProgress = nullptr;
        live.exercise = nullptr;
        live.learningLoop = nullptr;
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
    m_studySessionPage = nullptr;

    QuickDiscoveryServices quick;
    quick.subjects = live.subjects;
    quick.knowledge = live.knowledge;
    quick.acquisition = live.acquisition;
    quick.database = live.database;
    quick.lessonProgress = live.lessonProgress;
    quick.discoveryCallbacks = live.discoveryCallbacks;
    m_homePage = new HomePage(quick, m_stack);
    connect(m_homePage, &HomePage::requestContinueLesson, this, &MainWindow::openStudySession);
    connect(m_homePage, &HomePage::requestCreateSubject, this, [this] {
        navigateTo(PageSubjects);
        if (m_subjectsPage)
            m_subjectsPage->openCreateDialog();
    });
    connect(m_homePage, &HomePage::requestRetry, this, &MainWindow::onRetryClicked);
    // 高级工具入口：手动选择来源与关键词（一步式发现不够用时）。
    connect(m_homePage, &HomePage::requestImport, this, [this] { navigateTo(PageImport); });
    connect(m_homePage, &HomePage::requestOpenDiscovery, this,
            [this] { navigateTo(PageAcquisition); });
    connect(m_homePage, &HomePage::requestOpenKnowledge, this, [this](qint64 subjectId) {
        navigateTo(PageKnowledge);
        if (m_knowledgePage)
            m_knowledgePage->focusSubject(subjectId);
    });
    // 课程编排已生成计划，此处只打开，不重复写入。
    connect(m_homePage, &HomePage::requestGeneratePlan, this, [this](qint64 subjectId) {
        navigateTo(PagePlan);
        if (m_planPage)
            m_planPage->generateForSubject(subjectId, false);
    });
    // 「开始今天的学习 →」：直达今日任务页，自动选中今天的第一个任务并展示学习内容。
    connect(m_homePage, &HomePage::requestStartToday, this, &MainWindow::startTodayLearning);
    // E12-R-B：知识体系生成完成 → 启动课程内容生产唯一编排链（后台 Job，UI 零阻塞）。
    connect(m_homePage, &HomePage::courseGenerationReady, this, [this](qint64 subjectId) {
        startCourseGeneration(subjectId, false);
    });
    // E12-R-B：编排 Job 创建（ enhancer 从 main.cpp 装配的编排服务获取，无 Key 时为空自动降级）。
    if (m_services.generation && m_services.database)
    {
        m_generationJob = new application::GenerationOrchestratorJob(*m_services.database,
                                                                     m_enhancer, this);
        connect(m_generationJob, &application::GenerationOrchestratorJob::progress,
                this, &MainWindow::onGenerationProgress);
        connect(m_generationJob, &application::GenerationOrchestratorJob::finished,
                this, &MainWindow::onGenerationFinished);
    }

    m_subjectsPage = new SubjectsPage(live.subjects, m_stack);
    connect(m_subjectsPage, &SubjectsPage::dataChanged, this, [this] {
        if (m_homePage)
            m_homePage->refresh();
    });

    m_importPage = new ImportPage(live.import, live.subjects, m_stack);
    m_acquisitionPage = new AcquisitionPage(live.acquisition, live.subjects, live.database,
                                            live.discoveryCallbacks, m_stack);
    m_myLearningPage = new MyLearningPage(live.subjects, live.plans, live.learning,
                                          live.lessonProgress, live.database, m_stack);
    connect(m_myLearningPage, &MyLearningPage::requestOpenLesson, this,
            &MainWindow::openStudySession);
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
    m_planPage = new PlanPage(live.subjects, live.plans, live.adaptive, live.knowledge,
                              live.learningContent, m_stack);
    // 计划页「开始今天的学习 →」：跳到今日任务页并预选刚生成的主题与计划，
    // 打通「生成计划 → 开始学习」的闭环。
    connect(m_planPage, &PlanPage::requestStartLearning, this,
            [this](qint64 subjectId, qint64 planId) {
                navigateTo(PageToday);
                if (m_todayPage)
                    m_todayPage->focusPlan(subjectId, planId);
            });
    m_todayPage = new TodayPage(live.subjects, live.plans, live.learning, live.pacing,
                                live.knowledge, live.learningContent, m_stack);
    // E12-F：今日任务「开始学习」直达独立学习会话（课时有 lessonId 时）。
    connect(m_todayPage, &TodayPage::requestOpenStudySession, this, &MainWindow::openStudySession);
    m_quizPage = new QuizPage(live.subjects, live.knowledge, live.quizComposition, live.quiz,
                              m_stack);
    m_examPage = new ExamPage(live.exam, live.subjects, live.quiz, live.knowledge, m_stack);
    m_wrongPage = new WrongPage(live.subjects, live.stats, m_stack);
    m_statsPage = new StatsPage(live.subjects, live.analysis, m_stack);
    m_reportPage = new ReportPage(live.report, live.subjects, m_stack);
    m_settingsPage = new SettingsPage(live.backup, live.databasePath, m_stack);
    m_studySessionPage = new StudySessionPage(live.lessonProgress, live.exercise,
                                              live.learningLoop, m_stack);
    connect(m_studySessionPage, &StudySessionPage::requestExit, this, [this]() {
        navigateTo(PageToday);
    });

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
    m_stack->addWidget(m_studySessionPage); // PageStudySession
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
    {
        if (m_navButtons[i])
            m_navButtons[i]->setEnabled(m_dataAvailable || i == PageSettings);
    }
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

void MainWindow::startTodayLearning()
{
    navigateTo(PageToday);
    if (m_todayPage)
    {
        m_todayPage->focusToday();
        // E12-F：今天第一个课时任务直接进入独立学习会话；没有课时任务时留在今日页。
        const qint64 lessonId = m_todayPage->firstTaskLessonId();
        if (lessonId > 0 && openStudySession(lessonId))
            return;
    }
}

bool MainWindow::openStudySession(qint64 lessonId)
{
    if (!m_dataAvailable || !m_studySessionPage || !m_services.lessonProgress)
        return false;
    if (!m_studySessionPage->loadLesson(lessonId))
        return false;
    navigateTo(PageStudySession);
    return true;
}

void MainWindow::startCourseGeneration(qint64 subjectId, bool resume)
{
    if (!m_generationJob || !m_services.database || subjectId <= 0 || m_generationJob->isRunning())
    {
        if (m_homePage && !resume)
            m_homePage->finishGeneration(false, QStringLiteral("课程服务暂不可用或正在处理其他主题。已保留确认结果，请稍后重试。"));
        return;
    }

    domain::GenerationOptions options;
    if (!resume && m_homePage)
    {
        options.dailyMinutes = m_homePage->dailyMinutes();
        options.days = m_homePage->studyDays();
    }
    options.allowLlm = !m_homePage || !m_homePage->usingLocalSourcesOnly(); // LlmConfigStore 无 Key/未启用时自动降级，不伪造 AI 完成。
    options.force = false;
    if (resume)
        m_generationJob->resume(subjectId, options);
    else
        m_generationJob->start(subjectId, options);
}

void MainWindow::onGenerationProgress(int percent, const QString &stage)
{
    if (m_homePage)
        m_homePage->showGenerationProgress(percent, stage);
}

void MainWindow::onGenerationFinished(qint64 subjectId, int errorCode, const QString &errorMessage,
                                       int lessonsReady, int sectionsWritten, int planId)
{
    Q_UNUSED(sectionsWritten);
    Q_UNUSED(planId);
    const bool ok = errorCode == 0 && lessonsReady > 0;
    const QString message = ok
        ? QStringLiteral("%1 课已就绪，可开始学习或查看计划。").arg(lessonsReady)
        : (errorMessage.isEmpty() ? QStringLiteral("课程内容生成失败，请重试。") : errorMessage);
    if (m_homePage && m_homePage->currentSubjectId() == subjectId)
        m_homePage->finishGeneration(ok, message);
    else if (m_homePage)
        m_homePage->refresh();

    // 课程/今日页在 showEvent 中从库重新取数，用户进入时即为最新内容，不会显示空白页。
    // 首页 finishGeneration 已触发 refresh()（继续学习卡片来自真实 lesson_progress）。

    // 重试入口：失败时在首页进度卡显示原因（finishGeneration 已处理）。
    if (!ok)
        qWarning("course generation failed subject=%lld code=%d: %s",
                 static_cast<long long>(subjectId), errorCode, qPrintable(errorMessage));
}

void MainWindow::recoverGenerationTasks()
{
    if (!m_services.generation)
        return;
    QList<qint64> subjects;
    const domain::AppError err = m_services.generation->recoverableSubjects(&subjects);
    if (!err.isOk())
        return;
    // 恢复单个主题（多条时逐个串行，Job 自带 isRunning 防重入）。
    if (!subjects.isEmpty())
        startCourseGeneration(subjects.first(), true);
}

bool MainWindow::isSidebarVisible() const
{
    // 用 isHidden（显式隐藏状态）而不是 isVisible（窗口未 show 时恒 false），
    // 便于测试在离屏环境下断言「会话页隐藏侧栏」。
    return m_sidebar && !m_sidebar->isHidden();
}

QWidget *MainWindow::makeSidebar(QWidget *pageContainer)
{
    Q_UNUSED(pageContainer);
    auto *sidebar = new QWidget(this);
    sidebar->setFixedWidth(Theme::sidebarWidth());
    sidebar->setObjectName(QStringLiteral("sidebar"));

    auto *sidebarOuter = new QVBoxLayout(sidebar);
    sidebarOuter->setContentsMargins(0, 0, 0, 0);
    sidebarOuter->setSpacing(0);

    // 导航项与分组标题放进滚动区：小窗口（960×600）下不会互相挤压堆叠。
    auto *scroll = new QScrollArea(sidebar);
    scroll->setObjectName(QStringLiteral("sidebarScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->viewport()->setAutoFillBackground(false);
    sidebarOuter->addWidget(scroll);

    auto *inner = new QWidget(scroll);
    inner->setObjectName(QStringLiteral("sidebarContent"));
    scroll->setWidget(inner);

    auto *lay = new QVBoxLayout(inner);
    lay->setSizeConstraint(QLayout::SetMinimumSize);
    lay->setContentsMargins(10, 12, 10, 12);
    lay->setSpacing(3);

    auto *brand = new QLabel(QStringLiteral("KnowledgeFlow"), inner);
    brand->setObjectName(QStringLiteral("appBrand"));
    lay->addWidget(brand);
    auto *brandSub = new QLabel(QStringLiteral("LOCAL KNOWLEDGE OS"), inner);
    brandSub->setObjectName(QStringLiteral("appBrandSub"));
    lay->addWidget(brandSub);
    // 按钮按 PageId 索引存放（导航顺序与页面索引解耦：主/次导航可按产品层重排，
    // 但 m_navButtons[PageId] 始终指向对应页面按钮）。
    m_navButtons = QList<QPushButton *>(PageStudySession, nullptr);

    // ---- E12-I：6 个主导航（覆盖普通用户 90% 的日常路径）----
    lay->addSpacing(12);
    auto *groupLabel = new QLabel(QStringLiteral("学习闭环"), inner);
    groupLabel->setObjectName(QStringLiteral("navGroupLabel"));
    lay->addWidget(groupLabel);
    addNavButton(lay, QStringLiteral("首页"), PageHome)->setProperty("primaryNav", true);
    addNavButton(lay, QStringLiteral("学习主题"), PageSubjects)->setProperty("primaryNav", true);
    addNavButton(lay, QStringLiteral("我的学习"), PageMyLearning)->setProperty("primaryNav", true);
    addNavButton(lay, QStringLiteral("今日任务"), PageToday)->setProperty("primaryNav", true);
    addNavButton(lay, QStringLiteral("练习与复习"), PageQuiz)->setProperty("primaryNav", true);
    addNavButton(lay, QStringLiteral("学习报告"), PageReport)->setProperty("primaryNav", true);

    // ---- 高级工具：二级区（默认收起，可展开；所有页面入口一个不丢）----
    m_advancedToggle = new QPushButton(QStringLiteral("高级工具 ▸"), inner);
    m_advancedToggle->setObjectName(QStringLiteral("advancedToolsToggle"));
    m_advancedToggle->setCursor(Qt::PointingHandCursor);
    m_advancedToggle->setProperty("expanded", false);
    lay->addWidget(m_advancedToggle);

    m_advancedPanel = new QWidget(inner);
    m_advancedPanel->setObjectName(QStringLiteral("advancedToolsPanel"));
    auto *advancedLay = new QVBoxLayout(m_advancedPanel);
    advancedLay->setContentsMargins(0, 0, 0, 0);
    advancedLay->setSpacing(3);
    auto addAdvanced = [this, advancedLay](const QString &text, int pageIndex) {
        QPushButton *btn = addNavButton(advancedLay, text, pageIndex);
        btn->setProperty("advancedNav", true);
    };
    addAdvanced(QStringLiteral("知识体系"), PageKnowledge);
    addAdvanced(QStringLiteral("知识依赖图"), PageDependency);
    addAdvanced(QStringLiteral("学习路径"), PageLearningPath);
    addAdvanced(QStringLiteral("学习计划"), PagePlan);
    addAdvanced(QStringLiteral("资料导入"), PageImport);
    addAdvanced(QStringLiteral("网络采集"), PageAcquisition);
    addAdvanced(QStringLiteral("限时考试"), PageExam);
    addAdvanced(QStringLiteral("错题本"), PageWrong);
    addAdvanced(QStringLiteral("学习统计"), PageStats);
    m_advancedPanel->setVisible(false);
    lay->addWidget(m_advancedPanel);

    connect(m_advancedToggle, &QPushButton::clicked, this, [this] {
        setAdvancedToolsExpanded(!isAdvancedToolsExpanded());
    });

    lay->addStretch(1);
    addNavButton(lay, QStringLiteral("设置"), PageSettings);
    auto *footerHint = new QLabel(QStringLiteral("数据仅存本机 · 跟随系统深浅色"), inner);
    footerHint->setObjectName(QStringLiteral("sidebarFooterHint"));
    lay->addWidget(footerHint);

    return sidebar;
}

bool MainWindow::isAdvancedToolsExpanded() const
{
    return m_advancedPanel && !m_advancedPanel->isHidden();
}

void MainWindow::setAdvancedToolsExpanded(bool expanded)
{
    if (m_advancedPanel)
        m_advancedPanel->setVisible(expanded);
    if (m_advancedToggle)
    {
        m_advancedToggle->setProperty("expanded", expanded);
        m_advancedToggle->setText(expanded ? QStringLiteral("高级工具 ▾")
                                           : QStringLiteral("高级工具 ▸"));
    }
}

QPushButton *MainWindow::addNavButton(QVBoxLayout *lay, const QString &text, int pageIndex)
{
    auto *btn = new QPushButton(text, this);
    btn->setObjectName(QStringLiteral("navItem"));
    btn->setMinimumHeight(36);
    btn->setCheckable(true);
    btn->setCursor(Qt::PointingHandCursor);
    if (pageIndex >= 0)
        btn->setProperty("pageIndex", pageIndex);
    lay->addWidget(btn);
    if (pageIndex >= 0 && pageIndex < m_navButtons.size())
        m_navButtons[pageIndex] = btn;
    else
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
    for (QPushButton *btn : m_navButtons)
    {
        if (btn)
            btn->setChecked(btn->property("pageIndex").toInt() == pageIndex);
    }
    if (m_crumbTitle)
    {
        static const char *const titles[] = {
            "首页 · 知识工作台", "学习主题", "资料导入", "网络采集", "我的学习",
            "知识体系", "知识依赖图", "学习路径", "学习计划", "今日任务",
            "练习与复习", "限时考试", "错题本", "学习统计", "学习报告", "设置", "学习会话"
        };
        if (pageIndex >= 0 && pageIndex < static_cast<int>(sizeof(titles) / sizeof(titles[0])))
            m_crumbTitle->setText(QString::fromUtf8(titles[pageIndex]));
    }
    if (m_themeBadge)
        m_themeBadge->setText(QStringLiteral("跟随系统 · 自动深浅色"));
    // E12-F：独立沉浸式学习会话隐藏侧栏与顶栏（专注模式）；切回其他页面恢复。
    if (m_sidebar)
        m_sidebar->setVisible(pageIndex != PageStudySession);
    if (m_topBar)
        m_topBar->setVisible(pageIndex != PageStudySession);
}

} // namespace presentation
} // namespace kf
