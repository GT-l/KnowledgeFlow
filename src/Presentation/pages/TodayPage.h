#pragma once

#include <QList>
#include <QSet>
#include <QWidget>

#include "Domain/Pacing.h"
#include "Domain/StudyPlan.h"

class QComboBox;
class QLabel;
class QListWidget;
class QPushButton;
class QShowEvent;
class QSpinBox;

namespace kf
{
namespace application
{
class KnowledgeService;
class LearningContentService;
class LessonGenerationJob;
class LearningService;
class PacingService;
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
 * @brief 今日任务页（A10 每日学习：开始 / 完成 / 放弃 + 当前学习内容）。
 *
 * 任务列表以「标题 + 预计时间」呈现；选中任务后在下方展示「标题 / 内容 / 示例」，
 * 用户不必再猜「知识点 #175」到底是什么。状态机由 LearningService 维护：
 * 界面只提交动作，不自行推断「完成了」。
 */
class TodayPage : public QWidget
{
    Q_OBJECT

public:
    explicit TodayPage(application::SubjectService *subjects,
                       application::StudyPlanService *plans,
                       application::LearningService *learning,
                       application::PacingService *pacing = nullptr,
                       application::KnowledgeService *knowledge = nullptr,
                       application::LearningContentService *content = nullptr,
                       QWidget *parent = nullptr);

    /// 学习计划页「开始今天的学习」直达：预选主题与计划并加载今日任务，
    /// 让点击后立刻进入可「开始学习」的状态，无需用户重新找下拉框。
    void focusPlan(qint64 subjectId, qint64 planId);

    /// 从「开始今天的学习」等入口进入时调用：刷新并自动选中今天的第一个任务。
    void focusToday();

    /// E12-F：今日待学任务中第一个带课时的 lessonId（0 = 没有课时任务）。
    qint64 firstTaskLessonId() const;

signals:
    /// E12-F：点击「开始学习」后请求进入独立学习会话（课时任务）。
    void requestOpenStudySession(qint64 lessonId);

protected:
    void showEvent(QShowEvent *event) override;

private:
    void reloadSubjects();
    void reloadPlans();
    void reloadTasks();
    void reloadPacing();
    void applyPacing();
    void startSelectedTask();
    void completeSelectedTask();
    void abandonSelectedTask();
    void showContentForTask(qint64 taskId);
    void updateTaskActions();
    qint64 selectedSubjectId() const;
    qint64 selectedPlanId() const;
    qint64 selectedTaskId() const;
    const domain::DailyTask *findTask(qint64 taskId) const;
    void setNote(const QString &text, bool isError);

    application::SubjectService *m_subjects = nullptr;
    application::StudyPlanService *m_plans = nullptr;
    application::LearningService *m_learning = nullptr;
    application::PacingService *m_pacing = nullptr;
    application::KnowledgeService *m_knowledge = nullptr;
    application::LearningContentService *m_content = nullptr;

    QComboBox *m_subjectCombo = nullptr;
    QComboBox *m_planCombo = nullptr;
    QSpinBox *m_minutesSpin = nullptr;
    QPushButton *m_startButton = nullptr;
    QPushButton *m_completeButton = nullptr;
    QPushButton *m_abandonButton = nullptr;
    QLabel *m_summaryLabel = nullptr;
    QLabel *m_noteLabel = nullptr;
    QLabel *m_pacingBanner = nullptr;
    QPushButton *m_pacingApply = nullptr;
    QListWidget *m_taskList = nullptr;
    LearningContentPanel *m_contentPanel = nullptr;
    application::LessonGenerationJob *m_lessonJob = nullptr;
    QSet<qint64> m_lessonFailed;
    QList<domain::DailyTask> m_tasks;
    qint64 m_currentTaskId = 0;
    domain::PacingAssessment m_assessment;
};

} // namespace presentation
} // namespace kf
