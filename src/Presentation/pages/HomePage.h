#pragma once

#include <QList>
#include <QWidget>

#include <memory>

#include "Application/KnowledgeDiscoveryEngine.h"
#include "Domain/Llm.h"

class QCheckBox;
class QFrame;
class QLabel;
class QLineEdit;
class QListWidget;
class QProgressBar;
class QPushButton;
class QScrollArea;
class QSpinBox;
class QShowEvent;
class QTreeWidget;
class QVBoxLayout;

namespace kf
{
namespace application
{
class AcquisitionService;
class KnowledgeDiscoveryJob;
class KnowledgeService;
class LessonProgressService;
class SubjectService;
}
namespace infra
{
class Database;
}
}

namespace kf
{
namespace presentation
{

/**
 * @brief 首页 = 一步式知识发现入口。
 *
 * 输入主题后点击「查看课程」。C++ 默认直接读取内置讲义，其余主题或选择补充资料时执行：
 * 主题理解 → 领域包关键词计划 → 多来源检索 → 知识点抽取 → 知识树构建，用户核对后确认，
 * 并在同一页展示「发生了什么 / 得到什么 / 下一步做什么」。
 *
 * 数据库不可用时必须显示原因与重试入口，不得伪装成空数据（FIX-04 F-27）。
 */
struct QuickDiscoveryServices
{
    application::SubjectService *subjects = nullptr;
    application::KnowledgeService *knowledge = nullptr;
    application::AcquisitionService *acquisition = nullptr;
    /// E12-I：首页「继续学习」工作区（未接入时卡片如实显示不可用）。
    application::LessonProgressService *lessonProgress = nullptr;
    infra::Database *database = nullptr;
    application::DiscoverySourceCallbacks discoveryCallbacks;
    /// 可选 LLM 增强器（测试注入用；为空时由页面从本机 LLM 配置创建）。
    std::shared_ptr<domain::ISemanticEnhancer> enhancer;
};

class HomePage : public QWidget
{
    Q_OBJECT

public:
    /// 完整装配（MainWindow 使用）。
    explicit HomePage(const QuickDiscoveryServices &services, QWidget *parent = nullptr);
    /// 兼容旧签名（仅主题服务；一步式发现显示不可用但仍保留主题列表与入口）。
    explicit HomePage(application::SubjectService *subjectService, QWidget *parent = nullptr);

    /// 从 SubjectService 重新加载主题列表（数据变化时由 MainWindow 调用）。
    void refresh();

    /// 供 UI 测试/调用方直接触发一步式发现；返回是否已启动。
    bool generateKnowledgeSystem(const QString &topic);

    /// E12-R-B：课程内容编排过程的进度/完成反馈（由 MainWindow 收到编排 Job 信号后调用）。
    void showGenerationProgress(int percent, const QString &stage);
    void finishGeneration(bool ok, const QString &message);
    int studyDays() const;
    bool usingLocalSourcesOnly() const;
    qint64 currentSubjectId() const { return m_subjectId; }
    int dailyMinutes() const;

signals:
    void requestCreateSubject();
    /// 旧入口保留：打开「网络采集」高级工具页。
    void requestOpenDiscovery();
    void requestImport();
    /// 结果卡片「在知识体系中打开」：MainWindow 接回首主题。
    void requestOpenKnowledge(qint64 subjectId);
    /// 课程就绪后查看已有计划。
    void requestGeneratePlan(qint64 subjectId);
    /// 「开始今天的学习 →」：MainWindow 接到今日任务页并自动选中今天的第一个任务。
    void requestStartToday();
    /// E12-I：首页「继续学习」工作区选中的课时 → MainWindow 直达独立学习会话。
    void requestContinueLesson(qint64 lessonId);
    /// E12-R-B：用户确认知识点后，通知 MainWindow 启动课程内容生产唯一编排链。
    void courseGenerationReady(qint64 subjectId);
    /// FIX-04 F-27：读取失败时的「重试」入口（由 MainWindow 接回 refresh）。
    void requestRetry();

protected:
    void showEvent(QShowEvent *event) override;

private slots:
    void onGenerateClicked();
    void onChipClicked();
    void onContinueClicked();
    void onDiscoveryFinished(int errorCode, const QString &errorMessage,
                             const QString &stopReason, int nodesAdded, int nodesDuplicate,
                             int pagesFetched, int pagesFailed, int queriesExecuted,
                             int candidatesCreated);

private:
    void buildUi();
    void rebuildSubjects();
    /// E12-I：从真实课时进度中挑出「该接着学的那一节」，不编造进度。
    void rebuildContinueCard();
    void renderDataError(const QString &reason);
    void setStage(const QString &stage, const QString &detail, int percent);
    void showResult(const QString &topic, int uniqueSources,
                    const QString &stopReason);
    void refreshResultTree();
    void confirmAndGenerate();
    void setBusy(bool busy);

    QuickDiscoveryServices m_services;
    application::KnowledgeDiscoveryJob *m_job = nullptr;
    qint64 m_taskId = 0;
    qint64 m_subjectId = 0;

    QLineEdit *m_topicInput = nullptr;
    QPushButton *m_generateButton = nullptr;
    QFrame *m_progressCard = nullptr;
    QFrame *m_resultCard = nullptr;
    QLabel *m_stageLabel = nullptr;
    QLabel *m_detailLabel = nullptr;
    QLabel *m_domainLabel = nullptr;
    QLabel *m_resultTitle = nullptr;
    QLabel *m_resultSummary = nullptr;
    QProgressBar *m_progressBar = nullptr;
    QPushButton *m_cancelButton = nullptr;
    QPushButton *m_openKnowledgeButton = nullptr;
    QPushButton *m_studySelected = nullptr;
    QPushButton *m_goPlanButton = nullptr;
    QTreeWidget *m_resultTree = nullptr;
    QLabel *m_preview = nullptr;
    QLabel *m_previewTitle = nullptr;
    QLabel *m_previewMeta = nullptr;
    QLabel *m_structureStats = nullptr;
    QSpinBox *m_days = nullptr;
    QSpinBox *m_minutes = nullptr;
    bool m_courseReady = false;
    QCheckBox *m_localOnly = nullptr;
    QCheckBox *m_supplement = nullptr;
    QPushButton *m_selectAll = nullptr;
    int m_readableCount = 0;
    bool m_localRun = false;
    QScrollArea *m_scroll = nullptr;

    QVBoxLayout *m_contentLay = nullptr;
    QLabel *m_emptyLabel = nullptr;
    QLabel *m_errorState = nullptr;
    QPushButton *m_retryButton = nullptr;
    QPushButton *m_createButton = nullptr;
    QPushButton *m_advancedButton = nullptr;
    QPushButton *m_startTodayButton = nullptr;
    QListWidget *m_subjectList = nullptr;

    // E12-I：首页「继续学习」工作区
    QFrame *m_continueCard = nullptr;
    QLabel *m_continueTitle = nullptr;
    QLabel *m_continueMeta = nullptr;
    QLabel *m_continueSummary = nullptr;
    QPushButton *m_continueButton = nullptr;
    QListWidget *m_continueList = nullptr;
    qint64 m_continueLessonId = 0;
    QList<QPushButton *> m_chips;   ///< 示例主题按钮：生成期间必须一起禁用
    bool m_busy = false;            ///< 正在生成：挡住重复触发（processEvents 重入的替代）
};

} // namespace presentation
} // namespace kf
