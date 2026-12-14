#pragma once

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

/**
 * @brief B10 今日任务页（A10 每日学习：开始 / 完成 / 放弃）。
 *
 * 状态机由 LearningService 维护：界面只提交动作，不自行推断「完成了」。
 * 已完成任务不得放弃，耗时由用户填写的分钟数换算为秒后落库。
 */
class TodayPage : public QWidget
{
    Q_OBJECT

public:
    explicit TodayPage(application::SubjectService *subjects,
                       application::StudyPlanService *plans,
                       application::LearningService *learning,
                       application::PacingService *pacing = nullptr,
                       QWidget *parent = nullptr);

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
    qint64 selectedSubjectId() const;
    qint64 selectedPlanId() const;
    qint64 selectedTaskId() const;
    void setNote(const QString &text, bool isError);

    application::SubjectService *m_subjects = nullptr;
    application::StudyPlanService *m_plans = nullptr;
    application::LearningService *m_learning = nullptr;
    application::PacingService *m_pacing = nullptr;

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
    domain::PacingAssessment m_assessment;
};

} // namespace presentation
} // namespace kf
