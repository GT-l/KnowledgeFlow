#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QWidget>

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
class QVBoxLayout;

namespace kf
{
namespace application
{
class KnowledgeService;
class QuizCompositionService;
class QuizService;
class SubjectService;
}
}

namespace kf
{
namespace presentation
{

/**
 * @brief B09 组卷与答题页（专项 / 章节 / 综合 / 错题强化）。
 *
 * 界面只做三件事：把参数交给 QuizCompositionService 组卷、把用户作答交给
 * QuizService 评分（评分逻辑唯一来源，界面不自行判分）、把缺口与服务端错误
 * 原样展示。**不**在界面里补任何业务规则（例如「没有题就随便给几道」）。
 */
class QuizPage : public QWidget
{
    Q_OBJECT

public:
    explicit QuizPage(application::SubjectService *subjects,
                      application::KnowledgeService *knowledge,
                      application::QuizCompositionService *composition,
                      application::QuizService *quiz,
                      QWidget *parent = nullptr);

protected:
    /// 每次进入本页都重读主题列表：别处新建的主题不该在这里「看不见」。
    void showEvent(QShowEvent *event) override;

private:
    QWidget *makeControlBar();
    QWidget *makePaperPane();
    QWidget *makeAnswerPane();

    void reloadSubjects();
    void reloadRange();
    void composePaper();
    void showQuestion(int index);
    void submitCurrent();
    void finishPaper();
    void clearAnswerArea();
    void setFeedback(const QString &text, bool correct);
    QString currentAnswer() const;

    application::SubjectService *m_subjects = nullptr;
    application::KnowledgeService *m_knowledge = nullptr;
    application::QuizCompositionService *m_composition = nullptr;
    application::QuizService *m_quiz = nullptr;

    QComboBox *m_subjectCombo = nullptr;
    QComboBox *m_modeCombo = nullptr;
    QComboBox *m_rangeCombo = nullptr;
    QSpinBox *m_countSpin = nullptr;
    QComboBox *m_minDifficultyCombo = nullptr;
    QComboBox *m_maxDifficultyCombo = nullptr;
    QSpinBox *m_seedSpin = nullptr;
    QPushButton *m_composeButton = nullptr;

    QListWidget *m_paperList = nullptr;
    QLabel *m_stemLabel = nullptr;
    QLabel *m_feedbackLabel = nullptr;
    QLabel *m_summaryLabel = nullptr;
    QLabel *m_resultLabel = nullptr;
    QWidget *m_answerHost = nullptr;
    QVBoxLayout *m_answerLayout = nullptr;
    QPushButton *m_submitButton = nullptr;
    QPushButton *m_finishButton = nullptr;

    QList<QRadioButton *> m_radios;
    QList<QCheckBox *> m_checkBoxes;
    QLineEdit *m_blankEdit = nullptr;

    domain::ComposedPaper m_paper;
    QList<QString> m_baseTexts;    ///< 卷面列表原始文案（未加对错标记）
    QHash<int, QString> m_answers; ///< 题号 → 已提交的作答原文
    QHash<int, bool> m_correct;    ///< 题号 → 判定结果（服务端返回，界面不推断）
    int m_currentIndex = -1;
    QElapsedTimer m_questionTimer;
};

} // namespace presentation
} // namespace kf
