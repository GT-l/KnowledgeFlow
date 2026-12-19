#pragma once

#include <QWidget>

class QComboBox;
class QLabel;
class QListWidget;
class QPushButton;
class QShowEvent;

namespace kf
{
namespace infra
{
class Database;
}
namespace application
{
class LearningService;
class LessonProgressService;
class StudyPlanService;
class SubjectService;
}
}

namespace kf
{
namespace presentation
{

/**
 * @brief B10 / E12-I「我的学习」页：课时进度 + 每日总结 + 真实学习记录时间线。
 *
 * 课时进度来自 lesson_progress（真实计时与掌握度），每日总结来自 daily_summaries，
 * 学习记录来自 study_records。没有记录就明确说明「还没有」，不伪造 0 分钟统计。
 * 「继续学习」按钮直接进入独立学习会话（requestOpenLesson）。
 */
class MyLearningPage : public QWidget
{
    Q_OBJECT

public:
    explicit MyLearningPage(application::SubjectService *subjects,
                            application::StudyPlanService *plans,
                            application::LearningService *learning,
                            application::LessonProgressService *lessonProgress,
                            infra::Database *database,
                            QWidget *parent = nullptr);

signals:
    /// E12-I：选中的课时 → MainWindow 打开独立学习会话。
    void requestOpenLesson(qint64 lessonId);

protected:
    void showEvent(QShowEvent *event) override;

private:
    void reloadSubjects();
    void reloadRecords();
    void reloadLessons();
    void reloadDailySummaries();
    qint64 selectedSubjectId() const;
    qint64 selectedLessonId() const;
    void updateContinueButton();

    application::SubjectService *m_subjects = nullptr;
    application::StudyPlanService *m_plans = nullptr;
    application::LearningService *m_learning = nullptr;
    application::LessonProgressService *m_lessonProgress = nullptr;
    infra::Database *m_database = nullptr;

    QComboBox *m_subjectCombo = nullptr;
    QLabel *m_summaryLabel = nullptr;
    QListWidget *m_recordList = nullptr;

    QLabel *m_progressSummary = nullptr;
    QLabel *m_progressNotice = nullptr;
    QListWidget *m_lessonList = nullptr;
    QPushButton *m_continueButton = nullptr;
    QLabel *m_dailySummaryLabel = nullptr;
    QListWidget *m_dailyList = nullptr;
};

} // namespace presentation
} // namespace kf
