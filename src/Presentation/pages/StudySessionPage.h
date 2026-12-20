#pragma once

#include <QElapsedTimer>
#include <QList>
#include <QWidget>

#include "Domain/Exercise.h"
#include "Domain/LessonProgress.h"

class QCheckBox;
class QFrame;
class QLabel;
class QListWidget;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QScrollArea;
class QVBoxLayout;

namespace kf
{
namespace application
{
class ExerciseService;
class LearningLoopService;
class LessonProgressService;
}

namespace presentation
{

class SectionCard;

/**
 * @brief E12-F 独立沉浸式学习界面（StudySessionPage）。
 *
 *  - 左侧 16 项章节导航（概念卡/目标/原理/公式/步骤/示例/对比/误区/关联/练习/自测/总结/延伸/来源），
 *    右侧按章节类型渲染不同组件（SectionCard），支持上一节/下一节；
 *  - 顶部课时标题、进度条（n / 16）、真实计时（QElapsedTimer 测量「活跃学习秒数」，
 *    暂停/切页/完成时把秒数提交给 LessonProgressService，不接受手填分钟）；
 *  - 笔记与重点标记：写入 lesson_notes，按课时展示；
 *  - 暂停/继续：暂停时停止计时并落库，继续后从当前章节接着学（断点续学 lastPosition）；
 *  - 完成课时只把进度置为 Completed（完成 ≠ 掌握），掌握由 E12-H 闭环推动。
 */
class StudySessionPage : public QWidget
{
    Q_OBJECT

public:
    explicit StudySessionPage(application::LessonProgressService *progress,
                              application::ExerciseService *exercises = nullptr,
                              application::LearningLoopService *loop = nullptr,
                              QWidget *parent = nullptr);

    /// 加载一个课时进入学习会话；无法加载时显示明确错误并返回 false。
    bool loadLesson(qint64 lessonId);

    qint64 currentLessonId() const { return m_lessonId; }
    int currentSectionIndex() const { return m_currentSection; }
    int sectionCount() const { return m_sectionCount; }
    bool isPaused() const { return m_paused; }
    bool isCompleted() const { return m_completed; }
    int accumulatedSeconds() const { return m_accumulatedSeconds; }
    int lessonCount() const { return m_sectionCount; }

    void pauseLearning();
    void resumeLearning();
    void completeLesson();
    void showSection(int index);

    /// E12-R-E：完成/取消当前教学模块（持久化，重启可恢复）与标记/取消本节重点。
    void completeCurrentSection();
    void toggleCurrentKeyPoint();
    int completedSectionCount() const;
    bool currentSectionIsKeyPoint() const;

    /// E12-G/J：练习与自测面板（打开即自动取题/按需生成；提交后判分并写入闭环）。
    void openPractice();
    void submitPractice();
    void nextPractice();
    void closePractice();
    bool isPracticeOpen() const { return m_practiceOpen; }
    int exerciseCount() const { return m_exerciseList.size(); }
    int exerciseIndex() const { return m_exerciseIndex; }

public slots:
    /// 把当前活跃计时区间写入进度（暂停/完成/隐藏时自动调用）。
    void flushSeconds();

signals:
    void requestExit();
    void lessonFinished(qint64 lessonId);
    void secondsPersisted(qint64 lessonId, int seconds);
    void noteSaved(qint64 lessonId);

protected:
    void hideEvent(QHideEvent *event) override;

private:
    void reloadNotes();
    void updateTimeLabel();
    void updateProgressUi();
    void setMessage(const QString &text, bool error);
    void renderPractice();
    void setPracticeFeedback(const QString &text, bool error);
    QString buildPracticeResponseJson(bool *ok);
    void saveNote();
    void updateSectionStateUi();

    application::LessonProgressService *m_service = nullptr;
    application::ExerciseService *m_exercises = nullptr;
    application::LearningLoopService *m_loop = nullptr;
    domain::LessonSessionView m_session;

    qint64 m_lessonId = 0;
    int m_currentSection = 0;
    int m_sectionCount = 0;
    int m_accumulatedSeconds = 0;
    bool m_timing = false;
    bool m_paused = false;
    bool m_completed = false;
    QElapsedTimer m_clock;

    QLabel *m_titleLabel = nullptr;
    QLabel *m_metaLabel = nullptr;
    QLabel *m_remainingLabel = nullptr;
    QLabel *m_timeLabel = nullptr;
    QLabel *m_messageLabel = nullptr;
    QLabel *m_emptyLabel = nullptr;
    QProgressBar *m_progress = nullptr;
    QLabel *m_progressLabel = nullptr;
    QListWidget *m_sectionList = nullptr;
    QScrollArea *m_sectionScroll = nullptr;
    SectionCard *m_card = nullptr;
    QPushButton *m_prevButton = nullptr;
    QPushButton *m_nextButton = nullptr;
    QPushButton *m_markKeyButton = nullptr;
    QPushButton *m_completeSectionButton = nullptr;
    QPushButton *m_pauseButton = nullptr;
    QPushButton *m_completeButton = nullptr;
    QPushButton *m_exitButton = nullptr;
    QPlainTextEdit *m_noteEdit = nullptr;
    QCheckBox *m_noteKey = nullptr;
    QPushButton *m_noteSave = nullptr;
    QListWidget *m_noteList = nullptr;

    // E12-G/J：练习与自测面板
    QPushButton *m_practiceButton = nullptr;
    QFrame *m_practiceCard = nullptr;
    QLabel *m_practiceMeta = nullptr;
    QLabel *m_practiceStem = nullptr;
    QLabel *m_practiceFeedback = nullptr;
    QWidget *m_practiceAnswerHost = nullptr;
    QVBoxLayout *m_practiceAnswerLay = nullptr;
    QPushButton *m_practiceSubmit = nullptr;
    QPushButton *m_practiceNext = nullptr;
    QList<domain::Exercise> m_exerciseList;
    int m_exerciseIndex = 0;
    int m_exerciseAnswered = 0;
    int m_exerciseCorrect = 0;
    bool m_exerciseSubmitted = false;
    bool m_practiceOpen = false;
};

} // namespace presentation
} // namespace kf
