#pragma once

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
class StudyPlanService;
class SubjectService;
}
}

namespace kf
{
namespace presentation
{

/**
 * @brief B10 学习计划页（A09 生成 / 重排保护 / B08 自适应重排入口）。
 *
 * 页面只做三件事：把用户设置交给 Service、把回执**原样**展示（含未排数与超载日期）、
 * 把错误原样展示。容量不足时不允许显示成「计划已全部安排」。
 */
class PlanPage : public QWidget
{
    Q_OBJECT

public:
    explicit PlanPage(application::SubjectService *subjects,
                      application::StudyPlanService *plans,
                      application::AdaptivePlanService *adaptive,
                      QWidget *parent = nullptr);

    /// 一步式发现完成后直达：选中指定主题并立即生成计划（无需用户再找主题/点按钮）。
    /// 返回是否成功启动生成。
    bool generateForSubject(qint64 subjectId);

protected:
    void showEvent(QShowEvent *event) override;

private:
    void reloadSubjects();
    void reloadPlans();
    void generatePlan(bool regenerate);
    void cancelSelectedPlan();
    void previewAdaptive();
    void applyAdaptive();
    void renderResult(const domain::PlanGenerationResult &result);
    void renderTasks(const QList<domain::DailyTask> &tasks, const QString &title);
    void setNote(const QString &text, bool isError);
    qint64 selectedSubjectId() const;
    qint64 selectedPlanId() const;

    application::SubjectService *m_subjects = nullptr;
    application::StudyPlanService *m_plans = nullptr;
    application::AdaptivePlanService *m_adaptive = nullptr;

    QComboBox *m_subjectCombo = nullptr;
    QDateEdit *m_startDate = nullptr;
    QSpinBox *m_daysSpin = nullptr;
    QSpinBox *m_minutesSpin = nullptr;
    QComboBox *m_reviewCombo = nullptr;
    QSpinBox *m_maxNewSpin = nullptr;
    QPushButton *m_generateButton = nullptr;
    QPushButton *m_regenerateButton = nullptr;
    QPushButton *m_cancelButton = nullptr;
    QPushButton *m_previewButton = nullptr;
    QPushButton *m_applyButton = nullptr;
    QListWidget *m_planList = nullptr;
    QLabel *m_metricsLabel = nullptr;
    QLabel *m_noteLabel = nullptr;
    QListWidget *m_taskList = nullptr;
};

} // namespace presentation
} // namespace kf
