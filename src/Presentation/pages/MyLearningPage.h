#pragma once

#include <QWidget>

class QComboBox;
class QLabel;
class QListWidget;
class QShowEvent;

namespace kf
{
namespace application
{
class LearningService;
class StudyPlanService;
class SubjectService;
}
}

namespace kf
{
namespace presentation
{

/**
 * @brief B10 「我的学习」页：学习记录时间线 + 学习摘要。
 *
 * 记录来自 study_records（真实流水）。无记录时明确说明「还没有学习记录」，
 * 不显示 0 分钟的平均值伪装成统计结果。
 */
class MyLearningPage : public QWidget
{
    Q_OBJECT

public:
    explicit MyLearningPage(application::SubjectService *subjects,
                            application::StudyPlanService *plans,
                            application::LearningService *learning,
                            QWidget *parent = nullptr);

protected:
    void showEvent(QShowEvent *event) override;

private:
    void reloadSubjects();
    void reloadRecords();
    qint64 selectedSubjectId() const;

    application::SubjectService *m_subjects = nullptr;
    application::StudyPlanService *m_plans = nullptr;
    application::LearningService *m_learning = nullptr;

    QComboBox *m_subjectCombo = nullptr;
    QLabel *m_summaryLabel = nullptr;
    QListWidget *m_recordList = nullptr;
};

} // namespace presentation
} // namespace kf
