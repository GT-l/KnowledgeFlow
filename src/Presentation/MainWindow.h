#pragma once

#include <QList>
#include <QMainWindow>
#include <QString>

#include <functional>
#include <memory>

#include "Application/KnowledgeDiscoveryEngine.h"
#include "Domain/Llm.h"

class QLabel;
class QPushButton;
class QStackedWidget;
class QVBoxLayout;

namespace kf
{
namespace infra
{
class Database;
}
namespace application
{
class AcquisitionService;
class AdaptivePlanService;
class AnalysisService;
class BackupService;
class DependencyService;
class ExamService;
class ExerciseService;
class GenerationOrchestrator;
class GenerationOrchestratorJob;
class ImportService;
class KnowledgeService;
class LearningContentService;
class LearningLoopService;
class LearningPathService;
class LearningService;
class LessonProgressService;
class MasteryService;
class PacingService;
class QuizCompositionService;
class ReportService;
class QuizService;
class ReviewService;
class StatsService;
class StudyPlanService;
class SubjectService;
}
}

namespace kf
{
namespace presentation
{

class AcquisitionPage;
class DependencyPage;
class ExamPage;
class HomePage;
class ImportPage;
class KnowledgePage;
class LearningPathPage;
class MyLearningPage;
class PlanPage;
class QuizPage;
class ReportPage;
class SettingsPage;
class StatsPage;
class StudySessionPage;
class SubjectsPage;
class TodayPage;
class WrongPage;

/**
 * @brief 主窗口可用的应用服务集合。
 *
 * 页面只持有自己需要的服务指针；数据层不可用时这里全部传 nullptr，
 * 页面必须渲染「读不到数据」，不得伪装成空数据（FIX-04 F-26/F-27 的延伸）。
 */
struct AppServices
{
    application::SubjectService *subjects = nullptr;
    application::KnowledgeService *knowledge = nullptr;
    application::DependencyService *dependencies = nullptr;
    application::QuizCompositionService *quizComposition = nullptr;
    application::QuizService *quiz = nullptr;
    application::StudyPlanService *plans = nullptr;
    application::LearningService *learning = nullptr;
    application::LearningContentService *learningContent = nullptr;
    application::StatsService *stats = nullptr;
    application::ReviewService *review = nullptr;
    application::MasteryService *mastery = nullptr;
    application::AnalysisService *analysis = nullptr;
    application::AdaptivePlanService *adaptive = nullptr;
    application::PacingService *pacing = nullptr;
    application::BackupService *backup = nullptr;
    application::ImportService *import = nullptr;
    application::AcquisitionService *acquisition = nullptr;
    application::LearningPathService *learningPath = nullptr;
    application::ExamService *exam = nullptr;
    application::ReportService *report = nullptr;
    /// E12-F：学习会话（真实计时/笔记/完成进度）。
    application::LessonProgressService *lessonProgress = nullptr;
    /// E12-G/J：练习与自测（判分/错因/推荐章节）。
    application::ExerciseService *exercise = nullptr;
    /// E12-H/J：掌握度、复习与自适应闭环（作答→掌握度→复习→每日总结）。
    application::LearningLoopService *learningLoop = nullptr;
    /// E12-R-B：课程内容生产唯一编排层（课程组织→内容→质量验证→计划）。
    application::GenerationOrchestrator *generation = nullptr;
    /// E12-R-B：编排层后台 Job（工作线程，UI 零阻塞）。
    application::GenerationOrchestratorJob *generationJob = nullptr;
    /// E12-R-B：本机 LLM 增强器（无 Key/未启用为空，编排层自动降级）。
    std::shared_ptr<domain::ISemanticEnhancer> enhancer;
    /// E11-J：知识发现后台任务/树预览/覆盖度评估使用（空则采集页显示知识发现不可用）。
    infra::Database *database = nullptr;
    application::DiscoverySourceCallbacks discoveryCallbacks;
    QString databasePath;      ///< 设置页展示/恢复提示用（空则显示未知）
};

/**
 * @brief 主窗口（UI_UX_SPEC §2：左侧导航 + 顶部上下文栏 + 主内容区）。
 *
 * A03：骨架 + 导航 + 首页空状态 + 未实现页面的"开发中"占位（不伪装完成）。
 * A04：学习主题页接入真实 SubjectService。
 * A07/A08：知识体系页；B04：依赖图页；B09：组卷测试页。
 * B10：我的学习 / 学习计划 / 今日任务 / 错题本 / 学习统计接入真实服务。
 * D01：设置页接入真实备份/恢复（C07），最后一个占位页清零。
 * D02：资料导入页接入 C01–C03 本地文件导入（TXT/MD/HTML/PDF/DOCX/EPUB）。
 * E04：网络采集页接入 E04 联网链路（Wikipedia 搜索 → 抓取所选 → 解析 → 候选）。
 * D03：学习路径页接入 C04 个性化学习路径（预览 / 保存快照 / 撤销 / 查看快照）。
 * D04：限时考试页接入 C05 有限时组卷与成绩统计。
 * D05：学习报告页接入 C06 学习报告预览与 CSV/PDF 导出。
 * FIX-04 F-26：数据库不可用时给出持续可见的错误横幅（原因 + 重试），
 * 并禁用数据相关导航/页面，禁止「按钮点了没反应」。
 */
class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    // 页面顺序即导航顺序（spec §2 布局；"学习主题"为 A04 验收所需的扩展项）
    enum PageId
    {
        PageHome = 0,
        PageSubjects,   ///< A04
        PageImport,     ///< D02 本地资料导入
        PageAcquisition, ///< E04 网络采集（搜索 → 抓取 → 解析 → 候选）
        PageMyLearning, ///< B10 学习记录
        PageKnowledge,  ///< A07/A08
        PageDependency, ///< B04 知识依赖图与 DAG
        PageLearningPath, ///< D03 个性化学习路径
        PagePlan,       ///< B10 学习计划
        PageToday,      ///< B10 今日任务
        PageQuiz,       ///< B09 组卷测试
        PageExam,       ///< D04 限时考试
        PageWrong,      ///< B10 错题本
        PageStats,      ///< B10 学习统计
        PageReport,     ///< D05 学习报告导出
        PageSettings,   ///< D01 设置与备份恢复
        PageStudySession ///< E12-F 独立沉浸式学习会话（隐藏侧栏，按课时进入）
    };

    explicit MainWindow(const AppServices &services,
                        const QString &dataError = QString(),
                        std::function<bool(QString *)> retry = nullptr,
                        QWidget *parent = nullptr);

    /// 兼容旧签名（A03/A04 起的测试只注入主题/知识服务）。
    explicit MainWindow(application::SubjectService *subjectService = nullptr,
                        application::KnowledgeService *knowledgeService = nullptr,
                        const QString &dataError = QString(),
                        std::function<bool(QString *)> retry = nullptr,
                        application::DependencyService *dependencyService = nullptr,
                        application::QuizCompositionService *quizCompositionService = nullptr,
                        application::QuizService *quizService = nullptr,
                        QWidget *parent = nullptr);

    int currentPageIndex() const;
    void navigateTo(int pageIndex);

    /// 自绘标题栏（与软件主题一致）：窗口无系统边框，最小化/最大化/关闭由标题栏按钮完成。
    bool isCustomTitleBar() const { return m_titleBar != nullptr; }

    /// 数据层当前是否可用（FIX-04 F-26，供 UI 测试断言）。
    bool isDataAvailable() const { return m_dataAvailable; }
    QString dataErrorMessage() const { return m_dataReason; }

    /// E12-F：打开独立学习会话（加载课时后进入隐藏侧栏的会话页）。
    /// 服务不可用/课时加载失败返回 false，不假装已进入。
    bool openStudySession(qint64 lessonId);
    bool isSidebarVisible() const;

    /// E12-I：高级工具二级区是否展开（默认收起，高级功能不丢、下沉二级）。
    bool isAdvancedToolsExpanded() const;
    void setAdvancedToolsExpanded(bool expanded);

signals:
    void subjectCreated(); ///< A04：主题新建/修改后，通知首页刷新
    void dataAvailabilityChanged(bool available);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void changeEvent(QEvent *event) override;
#ifdef Q_OS_WIN
    bool nativeEvent(const QByteArray &eventType, void *message, qintptr *result) override;
#endif

private:
    QWidget *makeTitleBar(QWidget *parent);
    QWidget *makeSidebar(QWidget *pageContainer);
    QWidget *makeErrorBanner(QWidget *parent);
    QPushButton *addNavButton(QVBoxLayout *lay, const QString &text, int pageIndex);
    void buildPages();
    void applyDataAvailability();
    void onRetryClicked();
    void toggleMaximized();
    void updateWindowButtons();
    void startTodayLearning();
    /// E12-R-B：课程生产链完成 → 刷新首页/计划/今日页，必要时直达学习页。
    void onGenerationFinished(qint64 subjectId, int errorCode, const QString &errorMessage,
                              int lessonsReady, int sectionsWritten, int planId);
    void onGenerationProgress(int percent, const QString &stage);
    /// E12-R-B：重启后恢复未完成的生成任务。
    void recoverGenerationTasks();
    /// E12-R-B：启动课程生产链（resume=true 表示重试/恢复，保留重试计数）。
    void startCourseGeneration(qint64 subjectId, bool resume);

    AppServices m_services;
    std::function<bool(QString *)> m_retry;
    QString m_dataReason;
    bool m_dataAvailable = true;

    QStackedWidget *m_stack = nullptr;
    QWidget *m_titleBar = nullptr;
    QPushButton *m_minButton = nullptr;
    QPushButton *m_maxButton = nullptr;
    QPushButton *m_closeButton = nullptr;
    QWidget *m_banner = nullptr;
    QLabel *m_topTitle = nullptr;
    QLabel *m_topSub = nullptr;
    QLabel *m_bannerText = nullptr;
    QPushButton *m_retryButton = nullptr;
    QList<QPushButton *> m_navButtons;
    QPoint m_dragOffset;
    bool m_dragging = false;
    HomePage *m_homePage = nullptr;
    application::GenerationOrchestratorJob *m_generationJob = nullptr;
    std::shared_ptr<domain::ISemanticEnhancer> m_enhancer;
    SubjectsPage *m_subjectsPage = nullptr;
    ImportPage *m_importPage = nullptr;
    AcquisitionPage *m_acquisitionPage = nullptr;
    MyLearningPage *m_myLearningPage = nullptr;
    KnowledgePage *m_knowledgePage = nullptr;
    DependencyPage *m_dependencyPage = nullptr;
    LearningPathPage *m_learningPathPage = nullptr;
    PlanPage *m_planPage = nullptr;
    TodayPage *m_todayPage = nullptr;
    QuizPage *m_quizPage = nullptr;
    ExamPage *m_examPage = nullptr;
    WrongPage *m_wrongPage = nullptr;
    StatsPage *m_statsPage = nullptr;
    ReportPage *m_reportPage = nullptr;
    SettingsPage *m_settingsPage = nullptr;
    StudySessionPage *m_studySessionPage = nullptr;
    QWidget *m_sidebar = nullptr;
    QWidget *m_advancedPanel = nullptr;
    QPushButton *m_advancedToggle = nullptr;
};

} // namespace presentation
} // namespace kf
