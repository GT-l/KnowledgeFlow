#pragma once

#include <QList>
#include <QSet>
#include <QWidget>

#include "Domain/StudyPlan.h"

class QComboBox;
class QDateEdit;
class QLabel;
class QListWidget;
class QPushButton;
class QShowEvent;
class QSpinBox;

namespace kf
{
namespace application
{
class AdaptivePlanService;
class KnowledgeService;
class LearningContentService;
class LessonGenerationJob;
class StudyPlanService;
class SubjectService;
}
}

namespace kf
{
namespace presentation
{

class LearningContentPanel;

/**
 * @brief 学习计划页（A09 生成 / 重排保护 / B08 自适应重排入口）。
 *
 * 页面只做三件事：把用户设置交给 Service、把回执**原样**展示（含未排数与超载日期）、
 * 把错误原样展示。容量不足时不允许显示成「计划已全部安排」。
 * 任务列表以「标题 + 预计时间」呈现，选中后展示「标题 / 内容 / 示例」任务细节。
 */
class PlanPage : public QWidget
{
    Q_OBJECT

public:
    explicit PlanPage(application::SubjectService *subjects,
                      application::StudyPlanService *plans,
                      application::AdaptivePlanService *adaptive,
                      application::KnowledgeService *knowledge = nullptr,
                      application::LearningContentService *content = nullptr,
                      QWidget *parent = nullptr);

    /// 一步式发现完成后直达：选中指定主题并立即生成计划（无需用户再找主题/点按钮）。
    /// 返回是否成功启动生成。
    bool generateForSubject(qint64 subjectId, bool createPlan = true);

signals:
    /// 生成计划后直达「今日任务」页开始学习：携带主题与计划 id，
    /// MainWindow 负责导航并让今日任务页预选对应主题/计划。
    void requestStartLearning(qint64 subjectId, qint64 planId);

protected:
    void showEvent(QShowEvent *event) override;

private:
    void reloadSubjects();
    void reloadPlans();
    void generatePlan(bool regenerate);
    void cancelSelectedPlan();
    void deleteSelectedPlan();
    void deleteAllPlans();
    void goStudy();
    void previewAdaptive();
    void applyAdaptive();
    void renderResult(const domain::PlanGenerationResult &result);
    void renderTasks(const QList<domain::DailyTask> &tasks, const QString &title);
    void showContentForTask(qint64 taskId);
    QString taskTitle(const domain::DailyTask &task) const;
    /// E12-R-F：显示某计划最近的调整记录与原因（plan_revisions），让用户看懂计划为何变化。
    void showRevisionHistory(qint64 planId);
    void setNote(const QString &text, bool isError);
    qint64 selectedSubjectId() const;
    qint64 selectedPlanId() const;

    application::SubjectService *m_subjects = nullptr;
    application::StudyPlanService *m_plans = nullptr;
    application::AdaptivePlanService *m_adaptive = nullptr;
    application::KnowledgeService *m_knowledge = nullptr;
    application::LearningContentService *m_content = nullptr;

    QComboBox *m_subjectCombo = nullptr;
    QDateEdit *m_startDate = nullptr;
    QSpinBox *m_daysSpin = nullptr;
    QSpinBox *m_minutesSpin = nullptr;
    QComboBox *m_reviewCombo = nullptr;
    QSpinBox *m_maxNewSpin = nullptr;
    QPushButton *m_generateButton = nullptr;
    QPushButton *m_regenerateButton = nullptr;
    QPushButton *m_cancelButton = nullptr;
    QPushButton *m_deleteButton = nullptr;
    QPushButton *m_deleteAllButton = nullptr;
    QPushButton *m_goStudyButton = nullptr;
    QPushButton *m_previewButton = nullptr;
    QPushButton *m_applyButton = nullptr;
    QListWidget *m_planList = nullptr;
    QLabel *m_metricsLabel = nullptr;
    QLabel *m_revisionLabel = nullptr;
    QLabel *m_noteLabel = nullptr;
    QListWidget *m_taskList = nullptr;
    LearningContentPanel *m_contentPanel = nullptr;
    application::LessonGenerationJob *m_lessonJob = nullptr;
    QSet<qint64> m_lessonFailed;
    QList<domain::DailyTask> m_tasks;
    qint64 m_currentTaskId = 0;
};

} // namespace presentation
} // namespace kf
