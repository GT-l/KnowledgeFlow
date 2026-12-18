#include "Presentation/pages/QuizPage.h"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QScrollArea>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QRandomGenerator>
#include <QRadioButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include "Application/KnowledgeService.h"
#include "Application/QuizCompositionService.h"
#include "Application/QuizService.h"
#include "Application/SubjectService.h"
#include "Domain/Knowledge.h"
#include "Domain/Subject.h"
#include "Presentation/Theme.h"
#include "Presentation/UiKit.h"

namespace kf
{
namespace presentation
{

namespace
{

/// 正确答案的展示文本（**仅用于反馈提示**，判分仍由 QuizService 负责）。
QString correctAnswerText(const domain::Question &question)
{
    QJsonParseError error{};
    const QJsonDocument doc = QJsonDocument::fromJson(question.answerData.toUtf8(), &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject())
        return QStringLiteral("（答案数据无法解析）");
    const QJsonObject object = doc.object();
    const QJsonValue answer = object.value(QStringLiteral("answer"));

    if (question.questionType == domain::QuestionType::Single
        || question.questionType == domain::QuestionType::Multiple)
    {
        const QStringList options = domain::questionOptions(question);
        QStringList picked;
        if (answer.isArray())
        {
            for (const QJsonValue &value : answer.toArray())
            {
                const int index = static_cast<int>(value.toDouble(-1));
                if (index >= 0 && index < options.size())
                    picked.append(options.at(index));
            }
        }
        else if (answer.isDouble())
        {
            const int index = static_cast<int>(answer.toDouble(-1));
            if (index >= 0 && index < options.size())
                picked.append(options.at(index));
        }
        return picked.isEmpty() ? QStringLiteral("（选项数据缺失）")
                                : picked.join(QStringLiteral("、"));
    }
    if (question.questionType == domain::QuestionType::TrueFalse)
        return answer.toBool() ? QStringLiteral("正确") : QStringLiteral("错误");
    return answer.toString();
}

QString difficultyLabel(int difficulty)
{
    switch (difficulty)
    {
    case 1: return QStringLiteral("1 易");
    case 2: return QStringLiteral("2 较易");
    case 3: return QStringLiteral("3 中");
    case 4: return QStringLiteral("4 较难");
    default: return QStringLiteral("5 难");
    }
}

} // namespace

QuizPage::QuizPage(application::SubjectService *subjects,
                   application::KnowledgeService *knowledge,
                   application::QuizCompositionService *composition,
                   application::QuizService *quiz,
                   QWidget *parent)
    : QWidget(parent)
    , m_subjects(subjects)
    , m_knowledge(knowledge)
    , m_composition(composition)
    , m_quiz(quiz)
{
    setObjectName(QStringLiteral("quizPage"));
    // 整页放入滚动区：最小窗口（960×600）下控制条折行后页面仍可完整滚动查看，不被裁切。
    auto *pageOuter = new QVBoxLayout(this);
    pageOuter->setContentsMargins(0, 0, 0, 0);
    pageOuter->setSpacing(0);
    auto *scroll = new QScrollArea(this);
    scroll->setObjectName(QStringLiteral("quizScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->viewport()->setAutoFillBackground(false);
    auto *content = new QWidget(scroll);
    content->setObjectName(QStringLiteral("quizContent"));
    scroll->setWidget(content);
    pageOuter->addWidget(scroll);
    auto *outer = new QVBoxLayout(content);
    outer->setContentsMargins(24, 20, 24, 20);
    outer->setSpacing(12);

    auto *title = new QLabel(QStringLiteral("组卷测试"), this);
    title->setFont(Theme::fontTitle());
    outer->addWidget(title);

    auto *hint = new QLabel(
        QStringLiteral("专项 / 章节 / 综合 / 错题强化四种组卷方式；未审核题目默认不进卷，"
                       "题目不足或覆盖率不达标时会如实说明缺口。"),
        this);
    hint->setFont(Theme::fontSecondary());
    hint->setWordWrap(true);
    outer->addWidget(hint);

    if (!m_subjects || !m_composition || !m_quiz)
    {
        auto *unavailable = new QLabel(
            QStringLiteral("题库服务不可用：无法组卷或提交答案（请检查本地数据库是否正常打开）。"),
            this);
        unavailable->setObjectName(QStringLiteral("quizUnavailable"));
        unavailable->setWordWrap(true);
        unavailable->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::error().name()));
        outer->addWidget(unavailable);
        outer->addStretch(1);
        return;
    }

    outer->addWidget(makeControlBar());

    auto *body = new QWidget(this);
    auto *bodyLayout = new QHBoxLayout(body);
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    bodyLayout->setSpacing(16);
    bodyLayout->addWidget(makePaperPane(), 2);
    bodyLayout->addWidget(makeAnswerPane(), 3);
    outer->addWidget(body, 1);

    m_summaryLabel = new QLabel(QStringLiteral("尚未组卷。"), this);
    m_summaryLabel->setObjectName(QStringLiteral("quizSummary"));
    m_summaryLabel->setFont(Theme::fontSecondary());
    m_summaryLabel->setWordWrap(true);
    outer->addWidget(m_summaryLabel);

    reloadSubjects();
}

void QuizPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    reloadSubjects();
}

QWidget *QuizPage::makeControlBar()
{
    auto *bar = new QWidget(this);
    // 控件较多：使用可换行 FlowLayout，最小窗口（960×600）下自动折行而不是互相挤压截断。
    auto *lay = new FlowLayout(bar, 0, 8, 8);

    // 「标签 + 控件」成组放入同一个小容器，折行时标签不会和对应控件被拆到两行。
    const auto makeField = [bar](const QString &labelText,
                                 const QList<QWidget *> &controls) -> QWidget * {
        auto *field = new QWidget(bar);
        auto *row = new QHBoxLayout(field);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(6);
        auto *label = new QLabel(labelText, field);
        label->setFont(Theme::fontSecondary());
        row->addWidget(label);
        for (QWidget *control : controls)
            row->addWidget(control);
        return field;
    };

    m_subjectCombo = new QComboBox(bar);
    m_subjectCombo->setObjectName(QStringLiteral("quizSubjectCombo"));
    m_subjectCombo->setMinimumWidth(170);
    connect(m_subjectCombo, &QComboBox::currentIndexChanged, this,
            [this](int) { reloadRange(); });
    lay->addWidget(makeField(QStringLiteral("主题"), {m_subjectCombo}));

    m_modeCombo = new QComboBox(bar);
    m_modeCombo->setObjectName(QStringLiteral("quizModeCombo"));
    for (const domain::QuizMode mode : {domain::QuizMode::Topic, domain::QuizMode::Chapter,
                                        domain::QuizMode::Comprehensive,
                                        domain::QuizMode::WrongRetry})
    {
        m_modeCombo->addItem(domain::quizModeLabel(mode), static_cast<int>(mode));
    }
    connect(m_modeCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        if (m_rangeCombo)
            m_rangeCombo->setEnabled(m_modeCombo->currentData().toInt()
                                     == static_cast<int>(domain::QuizMode::Chapter));
    });
    lay->addWidget(makeField(QStringLiteral("模式"), {m_modeCombo}));

    m_rangeCombo = new QComboBox(bar);
    m_rangeCombo->setObjectName(QStringLiteral("quizRangeCombo"));
    m_rangeCombo->setMinimumWidth(170);
    m_rangeCombo->setEnabled(false);
    lay->addWidget(makeField(QStringLiteral("范围"), {m_rangeCombo}));

    m_countSpin = new QSpinBox(bar);
    m_countSpin->setObjectName(QStringLiteral("quizCountSpin"));
    m_countSpin->setRange(1, 50);
    m_countSpin->setValue(10);
    lay->addWidget(makeField(QStringLiteral("题量"), {m_countSpin}));

    m_minDifficultyCombo = new QComboBox(bar);
    m_minDifficultyCombo->setObjectName(QStringLiteral("quizMinDifficultyCombo"));
    for (int difficulty = 1; difficulty <= 5; ++difficulty)
        m_minDifficultyCombo->addItem(difficultyLabel(difficulty), difficulty);
    auto *dashLabel = new QLabel(QStringLiteral("–"), bar);
    dashLabel->setFont(Theme::fontSecondary());
    m_maxDifficultyCombo = new QComboBox(bar);
    m_maxDifficultyCombo->setObjectName(QStringLiteral("quizMaxDifficultyCombo"));
    for (int difficulty = 1; difficulty <= 5; ++difficulty)
        m_maxDifficultyCombo->addItem(difficultyLabel(difficulty), difficulty);
    m_maxDifficultyCombo->setCurrentIndex(4);
    lay->addWidget(makeField(QStringLiteral("难度"),
                             {m_minDifficultyCombo, dashLabel, m_maxDifficultyCombo}));

    m_seedSpin = new QSpinBox(bar);
    m_seedSpin->setObjectName(QStringLiteral("quizSeedSpin"));
    m_seedSpin->setRange(0, 999999);
    auto *randomButton = new QPushButton(QStringLiteral("随机"), bar);
    randomButton->setObjectName(QStringLiteral("quizRandomSeedButton"));
    connect(randomButton, &QPushButton::clicked, this, [this] {
        m_seedSpin->setValue(QRandomGenerator::global()->bounded(1000000));
    });
    lay->addWidget(makeField(QStringLiteral("种子"), {m_seedSpin, randomButton}));

    m_composeButton = new QPushButton(QStringLiteral("组卷"), bar);
    m_composeButton->setObjectName(QStringLiteral("quizComposeButton"));
    m_composeButton->setCursor(Qt::PointingHandCursor);
    connect(m_composeButton, &QPushButton::clicked, this, &QuizPage::composePaper);
    lay->addWidget(m_composeButton);

    return bar;
}

QWidget *QuizPage::makePaperPane()
{
    auto *pane = new QWidget(this);
    auto *lay = new QVBoxLayout(pane);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(8);

    auto *caption = new QLabel(QStringLiteral("卷面"), pane);
    caption->setFont(Theme::fontBody());
    lay->addWidget(caption);

    m_paperList = new QListWidget(pane);
    m_paperList->setObjectName(QStringLiteral("quizPaperList"));
    connect(m_paperList, &QListWidget::currentRowChanged, this,
            [this](int row) { showQuestion(row); });
    lay->addWidget(m_paperList, 1);
    return pane;
}

QWidget *QuizPage::makeAnswerPane()
{
    auto *pane = new QWidget(this);
    auto *lay = new QVBoxLayout(pane);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(8);

    m_stemLabel = new QLabel(QStringLiteral("选择左侧题目开始作答。"), pane);
    m_stemLabel->setObjectName(QStringLiteral("quizStem"));
    m_stemLabel->setFont(Theme::fontBody());
    m_stemLabel->setWordWrap(true);
    lay->addWidget(m_stemLabel);

    m_answerHost = new QWidget(pane);
    m_answerHost->setObjectName(QStringLiteral("quizAnswerHost"));
    m_answerLayout = new QVBoxLayout(m_answerHost);
    m_answerLayout->setContentsMargins(0, 0, 0, 0);
    m_answerLayout->setSpacing(6);
    lay->addWidget(m_answerHost);
    lay->addStretch(1);

    m_submitButton = new QPushButton(QStringLiteral("提交答案"), pane);
    m_submitButton->setObjectName(QStringLiteral("quizSubmitButton"));
    m_submitButton->setCursor(Qt::PointingHandCursor);
    m_submitButton->setEnabled(false);
    connect(m_submitButton, &QPushButton::clicked, this, &QuizPage::submitCurrent);
    lay->addWidget(m_submitButton);

    m_feedbackLabel = new QLabel(QString(), pane);
    m_feedbackLabel->setObjectName(QStringLiteral("quizFeedback"));
    m_feedbackLabel->setWordWrap(true);
    lay->addWidget(m_feedbackLabel);

    m_finishButton = new QPushButton(QStringLiteral("交卷统计"), pane);
    m_finishButton->setObjectName(QStringLiteral("quizFinishButton"));
    m_finishButton->setCursor(Qt::PointingHandCursor);
    m_finishButton->setEnabled(false);
    connect(m_finishButton, &QPushButton::clicked, this, &QuizPage::finishPaper);
    lay->addWidget(m_finishButton);

    m_resultLabel = new QLabel(QString(), pane);
    m_resultLabel->setObjectName(QStringLiteral("quizResult"));
    m_resultLabel->setWordWrap(true);
    lay->addWidget(m_resultLabel);

    return pane;
}

void QuizPage::reloadSubjects()
{
    if (!m_subjects || !m_subjectCombo)
        return;
    QList<domain::Subject> subjects;
    const domain::AppError err = m_subjects->list(&subjects);

    m_subjectCombo->blockSignals(true);
    m_subjectCombo->clear();
    if (!err.isOk())
    {
        m_subjectCombo->addItem(QStringLiteral("读取主题失败"), qint64(0));
        if (m_summaryLabel)
            m_summaryLabel->setText(QStringLiteral("读取学习主题失败：%1").arg(err.userMessage()));
    }
    else if (subjects.isEmpty())
    {
        m_subjectCombo->addItem(QStringLiteral("还没有学习主题"), qint64(0));
    }
    else
    {
        for (const domain::Subject &subject : subjects)
            m_subjectCombo->addItem(subject.name, subject.id);
    }
    m_subjectCombo->blockSignals(false);
    reloadRange();
}

void QuizPage::reloadRange()
{
    if (!m_rangeCombo)
        return;
    m_rangeCombo->clear();
    m_rangeCombo->addItem(QStringLiteral("整个主题"), qint64(0));
    if (!m_knowledge || !m_subjectCombo)
        return;
    const qint64 subjectId = m_subjectCombo->currentData().toLongLong();
    if (subjectId <= 0)
        return;
    QList<domain::KnowledgeNode> nodes;
    if (!m_knowledge->list(subjectId, &nodes).isOk())
        return;
    for (const domain::KnowledgeNode &node : nodes)
        m_rangeCombo->addItem(node.name, node.id);
}

void QuizPage::composePaper()
{
    if (!m_composition || !m_paperList || !m_summaryLabel)
        return;

    domain::QuizCompositionOptions options;
    options.subjectId = m_subjectCombo->currentData().toLongLong();
    if (options.subjectId <= 0)
    {
        m_summaryLabel->setText(QStringLiteral("请先创建并选择一个学习主题，再组卷。"));
        m_summaryLabel->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::error().name()));
        return;
    }
    options.mode = static_cast<domain::QuizMode>(m_modeCombo->currentData().toInt());
    options.knowledgeId = m_rangeCombo->currentData().toLongLong();
    options.count = m_countSpin->value();
    options.seed = m_seedSpin->value();
    options.minDifficulty = m_minDifficultyCombo->currentData().toInt();
    options.maxDifficulty = m_maxDifficultyCombo->currentData().toInt();
    if (options.mode == domain::QuizMode::Comprehensive)
    {
        // 综合卷的默认蓝图：易 40% / 中 40% / 难 20%（可被服务参数覆盖）。
        options.difficultyMix = {0.4, 0.0, 0.4, 0.0, 0.2};
    }
    if (options.mode == domain::QuizMode::Chapter && options.knowledgeId <= 0)
    {
        m_summaryLabel->setText(QStringLiteral("章节模式需要先在「范围」里选择一个章节。"));
        m_summaryLabel->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::error().name()));
        return;
    }

    domain::ComposedPaper paper;
    const domain::AppError err = m_composition->compose(options, &paper);
    if (!err.isOk())
    {
        m_paperList->clear();
        m_baseTexts.clear();
        m_paper = domain::ComposedPaper();
        m_answers.clear();
        m_correct.clear();
        m_currentIndex = -1;
        m_summaryLabel->setText(QStringLiteral("组卷失败：%1").arg(err.userMessage()));
        m_summaryLabel->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::error().name()));
        return;
    }

    m_paper = paper;
    m_answers.clear();
    m_correct.clear();
    m_currentIndex = -1;
    m_paperList->blockSignals(true);
    m_paperList->clear();
    m_baseTexts.clear();
    for (int i = 0; i < m_paper.questions.size(); ++i)
    {
        const domain::Question &question = m_paper.questions.at(i);
        const QString text = QStringLiteral("%1. [%2 · 难度%3] %4")
                                 .arg(i + 1)
                                 .arg(domain::questionTypeLabel(question.questionType))
                                 .arg(question.difficulty)
                                 .arg(question.content.left(40));
        m_baseTexts.append(text);
        m_paperList->addItem(text);
    }
    m_paperList->blockSignals(false);

    m_summaryLabel->setText(m_paper.explanation);
    const bool ok = m_paper.shortfall == domain::PaperShortfall::None;
    m_summaryLabel->setStyleSheet(QStringLiteral("color: %1;")
                                      .arg(ok ? Theme::textSecondary().name()
                                              : Theme::warning().name()));
    m_finishButton->setEnabled(!m_paper.questions.isEmpty());
    if (m_resultLabel)
        m_resultLabel->setText(QStringLiteral("试卷已保存（会话 %1）。").arg(m_paper.sessionId));
    if (m_paper.questions.isEmpty())
    {
        m_stemLabel->setText(QStringLiteral("这份卷子没有题目，原因见下方说明。"));
        m_submitButton->setEnabled(false);
        clearAnswerArea();
        return;
    }
    m_paperList->setCurrentRow(0);
}

void QuizPage::clearAnswerArea()
{
    if (!m_answerLayout)
        return;
    while (QLayoutItem *item = m_answerLayout->takeAt(0))
    {
        if (QWidget *widget = item->widget())
            delete widget;
        delete item;
    }
    m_radios.clear();
    m_checkBoxes.clear();
    m_blankEdit = nullptr;
}

void QuizPage::showQuestion(int index)
{
    if (index < 0 || index >= m_paper.questions.size())
    {
        m_currentIndex = -1;
        m_submitButton->setEnabled(false);
        return;
    }
    m_currentIndex = index;
    const domain::Question &question = m_paper.questions.at(index);

    m_stemLabel->setText(QStringLiteral("%1. [%2 · 难度%3] %4")
                             .arg(index + 1)
                             .arg(domain::questionTypeLabel(question.questionType))
                             .arg(question.difficulty)
                             .arg(question.content));
    clearAnswerArea();
    setFeedback(QString(), true);

    switch (question.questionType)
    {
    case domain::QuestionType::Single:
    {
        const QStringList options = domain::questionOptions(question);
        if (options.isEmpty())
        {
            m_answerLayout->addWidget(new QLabel(
                QStringLiteral("该题缺少可读选项，无法作答（提交时服务端会报解析错误）。"),
                m_answerHost));
            break;
        }
        for (const QString &option : options)
        {
            auto *radio = new QRadioButton(option, m_answerHost);
            m_answerLayout->addWidget(radio);
            m_radios.append(radio);
        }
        break;
    }
    case domain::QuestionType::Multiple:
    {
        const QStringList options = domain::questionOptions(question);
        if (options.isEmpty())
        {
            m_answerLayout->addWidget(new QLabel(
                QStringLiteral("该题缺少可读选项，无法作答。"), m_answerHost));
            break;
        }
        for (const QString &option : options)
        {
            auto *box = new QCheckBox(option, m_answerHost);
            m_answerLayout->addWidget(box);
            m_checkBoxes.append(box);
        }
        break;
    }
    case domain::QuestionType::TrueFalse:
    {
        auto *right = new QRadioButton(QStringLiteral("正确"), m_answerHost);
        auto *wrong = new QRadioButton(QStringLiteral("错误"), m_answerHost);
        m_answerLayout->addWidget(right);
        m_answerLayout->addWidget(wrong);
        m_radios.append(right);
        m_radios.append(wrong);
        break;
    }
    case domain::QuestionType::FillBlank:
    {
        m_blankEdit = new QLineEdit(m_answerHost);
        m_blankEdit->setPlaceholderText(QStringLiteral("填写答案"));
        m_answerLayout->addWidget(m_blankEdit);
        break;
    }
    }

    // 已作答的题目：回显作答、给出结论，并禁止重复提交（避免同一题重复记流水）。
    const auto answered = m_answers.constFind(index);
    if (answered != m_answers.constEnd())
    {
        const QString answer = answered.value();
        if (m_blankEdit)
        {
            m_blankEdit->setText(answer);
        }
        else if (!m_checkBoxes.isEmpty())
        {
            const QStringList parts = answer.split(QLatin1Char(','));
            for (const QString &part : parts)
            {
                const int position = part.toInt();
                if (position >= 0 && position < m_checkBoxes.size())
                    m_checkBoxes.at(position)->setChecked(true);
            }
        }
        else if (!m_radios.isEmpty())
        {
            if (question.questionType == domain::QuestionType::TrueFalse)
            {
                m_radios.at(answer == QStringLiteral("true") ? 0 : 1)->setChecked(true);
            }
            else
            {
                const int position = answer.toInt();
                if (position >= 0 && position < m_radios.size())
                    m_radios.at(position)->setChecked(true);
            }
        }
        const bool correct = m_correct.value(index, false);
        setFeedback(correct ? QStringLiteral("已作答：回答正确。")
                            : QStringLiteral("已作答：回答错误。正确答案：%1")
                                  .arg(correctAnswerText(question)),
                    correct);
        m_submitButton->setEnabled(false);
        return;
    }

    m_submitButton->setEnabled(true);
    m_questionTimer.restart();
}

QString QuizPage::currentAnswer() const
{
    if (m_blankEdit)
        return m_blankEdit->text().trimmed();
    if (!m_checkBoxes.isEmpty())
    {
        QStringList parts;
        for (int i = 0; i < m_checkBoxes.size(); ++i)
        {
            if (m_checkBoxes.at(i)->isChecked())
                parts.append(QString::number(i));
        }
        return parts.join(QLatin1Char(','));
    }
    if (!m_radios.isEmpty())
    {
        for (int i = 0; i < m_radios.size(); ++i)
        {
            if (!m_radios.at(i)->isChecked())
                continue;
            if (m_currentIndex >= 0 && m_currentIndex < m_paper.questions.size()
                && m_paper.questions.at(m_currentIndex).questionType
                       == domain::QuestionType::TrueFalse)
            {
                return i == 0 ? QStringLiteral("true") : QStringLiteral("false");
            }
            return QString::number(i);
        }
    }
    return QString();
}

void QuizPage::setFeedback(const QString &text, bool correct)
{
    if (!m_feedbackLabel)
        return;
    m_feedbackLabel->setText(text);
    m_feedbackLabel->setStyleSheet(
        text.isEmpty() ? QString()
                       : QStringLiteral("color: %1;")
                             .arg(correct ? Theme::success().name() : Theme::error().name()));
}

void QuizPage::submitCurrent()
{
    if (!m_quiz || m_currentIndex < 0 || m_currentIndex >= m_paper.questions.size())
        return;
    if (m_answers.contains(m_currentIndex))
        return;
    const QString answer = currentAnswer();
    if (answer.isEmpty())
    {
        setFeedback(QStringLiteral("请先作答，再提交。"), false);
        return;
    }

    const domain::Question &question = m_paper.questions.at(m_currentIndex);
    domain::QuestionRecord record;
    const domain::AppError err =
        m_quiz->submitAnswer(m_paper.sessionId, question.id, answer,
                             static_cast<int>(m_questionTimer.elapsed() / 1000), &record);
    if (!err.isOk())
    {
        setFeedback(QStringLiteral("提交失败：%1").arg(err.userMessage()), false);
        return;
    }

    m_answers.insert(m_currentIndex, answer);
    m_correct.insert(m_currentIndex, record.isCorrect);
    m_submitButton->setEnabled(false);
    setFeedback(record.isCorrect
                    ? QStringLiteral("回答正确。")
                    : QStringLiteral("回答错误。正确答案：%1").arg(correctAnswerText(question)),
                record.isCorrect);

    // 卷面列表加对错标记：界面结论只来自服务端返回的 isCorrect。
    if (m_currentIndex < m_paperList->count() && m_currentIndex < m_baseTexts.size())
    {
        m_paperList->item(m_currentIndex)
            ->setText(m_baseTexts.at(m_currentIndex)
                      + (record.isCorrect ? QStringLiteral("  ✓") : QStringLiteral("  ✗")));
    }
}

void QuizPage::finishPaper()
{
    if (!m_quiz || m_paper.sessionId.isEmpty())
        return;
    domain::QuizSession session;
    const domain::AppError err = m_quiz->getSession(m_paper.sessionId, &session);
    if (!err.isOk())
    {
        if (m_resultLabel)
            m_resultLabel->setText(QStringLiteral("读取答题记录失败：%1").arg(err.userMessage()));
        return;
    }
    if (m_resultLabel == nullptr)
        return;
    if (session.totalQuestions == 0)
    {
        m_resultLabel->setText(QStringLiteral("还没有作答记录：本次试卷共 %1 道题。")
                                   .arg(m_paper.questions.size()));
        return;
    }
    const double accuracy = 100.0 * session.correctCount / session.totalQuestions;
    m_resultLabel->setText(
        QStringLiteral("已答 %1/%2 道，正确 %3 道，正确率 %4%；累计用时 %5 秒。")
            .arg(session.totalQuestions)
            .arg(m_paper.questions.size())
            .arg(session.correctCount)
            .arg(QString::number(accuracy, 'f', 0))
            .arg(session.totalSeconds));
}

} // namespace presentation
} // namespace kf
