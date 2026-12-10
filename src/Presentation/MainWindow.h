#pragma once

#include <QList>
#include <QMainWindow>

class QPushButton;
class QStackedWidget;
class QVBoxLayout;

namespace kf
{
namespace application
{
class SubjectService;
class CollectService;
}
namespace infra
{
class ResourceRepository;
}
}

namespace kf
{
namespace presentation
{

class HomePage;
class SubjectsPage;

/**
 * @brief 主窗口（UI_UX_SPEC §2：左侧导航 + 顶部上下文栏 + 主内容区）。
 *
 * A03：骨架 + 导航 + 首页空状态 + 未实现页面的"开发中"占位（不伪装完成）。
 * A04：学习主题页接入真实 SubjectService。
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
        PagePlan,       ///< A09
        PageToday,      ///< A10
        PageWrong,      ///< A11/A12
        PageStats,      ///< A12
        PageSettings
    };

    /// subjectService 允许为空（A03 阶段），首页此时只渲染空状态。
    /// collectService/repo 为 A05 采集入口依赖，为空时"采集资料"按钮不显示。
    explicit MainWindow(application::SubjectService *subjectService = nullptr,
                        application::CollectService *collectService = nullptr,
                        infra::ResourceRepository *repo = nullptr,
                        QWidget *parent = nullptr);

    int currentPageIndex() const;
    void navigateTo(int pageIndex);

public slots:
    void openCollectDialog(qint64 subjectId, const QString &subjectName,
                           const QString &keyword);

signals:
    void subjectCreated(); ///< A04：主题新建/修改后，通知首页刷新

private:
    QWidget *makeSidebar(QWidget *pageContainer);
    QPushButton *addNavButton(QVBoxLayout *lay, const QString &text, int pageIndex);

    QStackedWidget *m_stack = nullptr;
    QList<QPushButton *> m_navButtons;
    HomePage *m_homePage = nullptr;
    SubjectsPage *m_subjectsPage = nullptr;
    application::CollectService *m_collectService = nullptr;
    infra::ResourceRepository *m_repo = nullptr;
};

} // namespace presentation
} // namespace kf
