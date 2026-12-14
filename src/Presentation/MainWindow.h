#pragma once

#include <QList>
#include <QMainWindow>
#include <QString>

#include <functional>

class QLabel;
class QPushButton;
class QStackedWidget;
class QVBoxLayout;

namespace kf
{
namespace application
{
class DependencyService;
class KnowledgeService;
class QuizCompositionService;
class QuizService;
class SubjectService;
}
}

namespace kf
{
namespace presentation
{

class DependencyPage;
class HomePage;
class KnowledgePage;
class QuizPage;
class SubjectsPage;

/**
 * @brief 主窗口（UI_UX_SPEC §2：左侧导航 + 顶部上下文栏 + 主内容区）。
 *
 * A03：骨架 + 导航 + 首页空状态 + 未实现页面的"开发中"占位（不伪装完成）。
 * A04：学习主题页接入真实 SubjectService。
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
        PageMyLearning, ///< A10
        PageKnowledge,  ///< A07/A08
        PageDependency, ///< B04 知识依赖图与 DAG
        PagePlan,       ///< A09
        PageToday,      ///< A10
        PageQuiz,       ///< B09 组卷测试
        PageWrong,      ///< A11/A12
        PageStats,      ///< A12
        PageSettings
    };

    /**
     * @param dataError  非空表示启动时数据层不可用（展示原因并禁用数据页面）
     * @param retry      重试回调：成功返回 true；失败时把新原因写入出参
     */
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

    /// 数据层当前是否可用（FIX-04 F-26，供 UI 测试断言）。
    bool isDataAvailable() const { return m_dataAvailable; }
    QString dataErrorMessage() const { return m_dataReason; }

signals:
    void subjectCreated(); ///< A04：主题新建/修改后，通知首页刷新
    void dataAvailabilityChanged(bool available);

private:
    QWidget *makeSidebar(QWidget *pageContainer);
    QWidget *makeErrorBanner(QWidget *parent);
    QPushButton *addNavButton(QVBoxLayout *lay, const QString &text, int pageIndex);
    void buildPages();
    void applyDataAvailability();
    void onRetryClicked();

    application::SubjectService *m_subjectService = nullptr;
    application::KnowledgeService *m_knowledgeService = nullptr;
    application::DependencyService *m_dependencyService = nullptr;
    application::QuizCompositionService *m_quizCompositionService = nullptr;
    application::QuizService *m_quizService = nullptr;
    std::function<bool(QString *)> m_retry;
    QString m_dataReason;
    bool m_dataAvailable = true;

    QStackedWidget *m_stack = nullptr;
    QWidget *m_banner = nullptr;
    QLabel *m_bannerText = nullptr;
    QPushButton *m_retryButton = nullptr;
    QList<QPushButton *> m_navButtons;
    HomePage *m_homePage = nullptr;
    SubjectsPage *m_subjectsPage = nullptr;
    KnowledgePage *m_knowledgePage = nullptr;
    DependencyPage *m_dependencyPage = nullptr;
    QuizPage *m_quizPage = nullptr;
};

} // namespace presentation
} // namespace kf
