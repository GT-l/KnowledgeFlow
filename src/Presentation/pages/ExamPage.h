#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QWidget>

#include "Domain/Exam.h"
#include "Domain/QuizComposition.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QRadioButton;
class QShowEvent;
class QSpinBox;
class QTimer;
class QVBoxLayout;

namespace kf
{
namespace application
{
class ExamService;
class KnowledgeService;
class QuizService;
class SubjectService;
}
}

namespace kf
{
namespace presentation
{

/**
 * @brief D04 限时考试页（C05 限时考试接入界面）。
 *
 * 口径：
 *  - 开考 / 交卷 / 超时 / 成绩 / 历史 / 趋势全部走 ExamService，
 *    逐题作答提交走 QuizService::submitAnswer（界面不自行判分）；
 *  - 限时是「记录时限 + 超时状态」：页面按 startedAt + timeLimitMinutes 以本地时钟
 *    显示剩余时间，到期自动调用 ExamService::expire()；它不是后台强制计时器，
 *    关闭应用期间不会判超时，下次打开按开始时间判定；
 *  - 作答期间不提示单题对错，交卷 / 超时后统一给出成绩与按难度 / 知识点分桶；
 *  - 题库不足按实际题量开考并如实显示 shortfall；归档主题开考被服务拒绝并显示原因；
 *  - 服务不可用时明说「不可用」且不建按钮。
 */
class ExamPage : public QWidget
{
    Q_OBJECT

public:
    ExamPage(application::ExamService *exams,
             application::SubjectService *subjects,
             application::QuizService *quiz,
             application::KnowledgeService *knowledge,
             QWidget *parent = nullptr);

    void reloadSubjects();
    void reloadHistory();

    /// 用当前界面参数开考（按钮与测试共用入口），返回考试 id（失败返回 0）。
    qint64 startExam();
    /// 提交当前题的作答（作答期间不显示对错）。
    bool submitCurrent();
    /// 交卷（status = submitted）。
    bool finishExam();
    /// 检查是否超时：到期则调用 expire() 并更新界面；返回 true 表示当前处于已超时结束态。
    bool checkTimeout();
    /// 打开所选历史考试：进行中则继续作答，已结束则展示成绩。
    bool openSelectedExam();

    qint64 currentExamId() const { return m_exam.id; }
    bool isExamActive() const
    {
        return m_exam.id > 0 && m_exam.status == domain::ExamStatus::Active;
    }

protected:
    void showEvent(QShowEvent *event) override;

private:
    QWidget *makeControlBar();
    QWidget *makePaperPane();
    QWidget *makeAnswerPane();

    void onSubjectChanged();
    bool loadPaperForCurrentExam();
    void showQuestion(int index);
    void clearAnswerArea();
    void showResult(const domain::ExamResult &result);
    void showAnalytics();
    void updateTimerLabel();
    void applyExamState();
    void setStatus(const QString &text, bool error);
    void setFeedback(const QString &text, bool error);
    QString currentAnswer() const;
    qint64 selectedSubjectId() const;

    application::ExamService *m_exams = nullptr;
    application::SubjectService *m_subjects = nullptr;
    application::QuizService *m_quiz = nullptr;
    application::KnowledgeService *m_knowledge = nullptr;

    QComboBox *m_subjectCombo = nullptr;
    QLineEdit *m_nameEdit = nullptr;
    QSpinBox *m_countSpin = nullptr;
    QSpinBox *m_timeLimitSpin = nullptr;
    QSpinBox *m_seedSpin = nullptr;
    QPushButton *m_startButton = nullptr;

    QLabel *m_timerLabel = nullptr;
    QListWidget *m_paperList = nullptr;
    QLabel *m_stemLabel = nullptr;
    QWidget *m_answerHost = nullptr;
    QVBoxLayout *m_answerLayout = nullptr;
    QPushButton *m_submitButton = nullptr;
    QPushButton *m_finishButton = nullptr;
    QLabel *m_feedbackLabel = nullptr;
    QLabel *m_resultLabel = nullptr;
    QLabel *m_bucketLabel = nullptr;

    QListWidget *m_historyList = nullptr;
    QPushButton *m_openButton = nullptr;
    QLabel *m_analyticsLabel = nullptr;
    QLabel *m_statusLabel = nullptr;

    QList<QRadioButton *> m_radios;
    QList<QCheckBox *> m_checkBoxes;
    QLineEdit *m_blankEdit = nullptr;

    domain::Exam m_exam;
    domain::ComposedPaper m_paper;
    QHash<qint64, QString> m_answers; ///< 题目 id → 已提交作答原文
    int m_currentIndex = -1;
    QElapsedTimer m_questionTimer;
    QTimer *m_tickTimer = nullptr;
};

} // namespace presentation
} // namespace kf
