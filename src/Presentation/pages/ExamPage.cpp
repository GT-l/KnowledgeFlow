#include "Presentation/pages/ExamPage.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QHBoxLayout>
#include <QScrollArea>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QRadioButton>
#include <QRandomGenerator>
#include <QShowEvent>
#include <QSpinBox>
#include <QTimeZone>
#include <QTimer>
#include <QVBoxLayout>

#include "Application/ExamService.h"
#include "Application/KnowledgeService.h"
#include "Application/QuizService.h"
#include "Application/SubjectService.h"
#include "Domain/Knowledge.h"
#include "Domain/Question.h"
#include "Domain/Subject.h"
#include "Presentation/Theme.h"
#include "Presentation/UiKit.h"

namespace kf
{
namespace presentation
{

namespace
{

QString describeError(const domain::AppError &err)
{
    if (err.message().isEmpty())
        return err.userMessage();
    return QStringLiteral("%1（%2）").arg(err.userMessage(), err.message());
}

QString examStatusLabel(domain::ExamStatus status)
{
    switch (status)
    {
    case domain::ExamStatus::Active:    return QStringLiteral("进行中");
    case domain::ExamStatus::Submitted: return QStringLiteral("已交卷");
    case domain::ExamStatus::Expired:   return QStringLiteral("已超时");
    }
    return QStringLiteral("进行中");
}

QDateTime parseStartedAt(const QString &text)
{
    QDateTime parsed = QDateTime::fromString(text, Qt::ISODateWithMs);
    if (!parsed.isValid())
        parsed = QDateTime::fromString(text, Qt::ISODate);
    if (parsed.isValid() && parsed.timeSpec() == Qt::LocalTime)
        parsed.setTimeZone(QTimeZone::UTC);
    return parsed;
}

/// 按「开始时间 + 时限」算出的剩余秒数（<= 0 表示已到期）。
int remainingSeconds(const domain::Exam &exam)
{
    const QDateTime started = parseStartedAt(exam.startedAt);
    if (!started.isValid())
        return 0;
    const QDateTime deadline = started.addSecs(static_cast<qint64>(exam.timeLimitMinutes) * 60);
    const qint64 left = QDateTime::currentDateTimeUtc().secsTo(deadline);
    return left > 0 ? static_cast<int>(left) : 0;
}

} // namespace

ExamPage::ExamPage(application::ExamService *exams,
                   application::SubjectService *subjects,
                   application::QuizService *quiz,
                   application::KnowledgeService *knowledge,
                   QWidget *parent)
    : QWidget(parent)
    , m_exams(exams)
    , m_subjects(subjects)
    , m_quiz(quiz)
    , m_knowledge(knowledge)
{
    setObjectName(QStringLiteral("examPage"));
    // 整页放入滚动区：最小窗口（960×600）下控制条折行后页面仍可完整滚动查看，不被裁切。
    auto *pageOuter = new QVBoxLayout(this);
    pageOuter->setContentsMargins(0, 0, 0, 0);
    pageOuter->setSpacing(0);
    auto *scroll = new QScrollArea(this);
    scroll->setObjectName(QStringLiteral("examScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->viewport()->setAutoFillBackground(false);
    auto *content = new QWidget(scroll);
    content->setObjectName(QStringLiteral("examContent"));
    scroll->setWidget(content);
    pageOuter->addWidget(scroll);
    auto *outer = new QVBoxLayout(content);
    outer->setContentsMargins(24, 20, 24, 20);
    outer->setSpacing(10);

    auto *title = new QLabel(QStringLiteral("限时考试"), this);
    title->setFont(Theme::fontTitle());
    outer->addWidget(title);

    auto *hint = new QLabel(
        QStringLiteral("从本主题已审核题库组卷并记录时限：开考 → 逐题作答 → 交卷。"
                       "限时是「开始时间 + 时限」的记录判定，到期页面自动按超时交卷（未作答算错），"
                       "不是后台强制计时器。题库不足按实际题量开考并如实标注；成绩在交卷后统一统计。"),
        this);
    hint->setFont(Theme::fontSecondary());
    hint->setWordWrap(true);
    outer->addWidget(hint);

    if (!m_exams || !m_subjects || !m_quiz)
    {
        auto *unavailable = new QLabel(
            QStringLiteral("限时考试服务不可用：无法组卷、判分或记录成绩（请检查本地数据库是否正常打开）。"),
            this);
        unavailable->setObjectName(QStringLiteral("examUnavailable"));
        unavailable->setWordWrap(true);
        unavailable->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::error().name()));
        outer->addWidget(unavailable);
        outer->addStretch(1);
        return;
    }

    outer->addWidget(makeControlBar());

    m_timerLabel = new QLabel(QStringLiteral("尚未开始考试。"), this);
    m_timerLabel->setObjectName(QStringLiteral("examTimerLabel"));
    m_timerLabel->setFont(Theme::fontSecondary());
    m_timerLabel->setWordWrap(true);
    outer->addWidget(m_timerLabel);

    auto *body = new QWidget(this);
    auto *bodyLayout = new QHBoxLayout(body);
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    bodyLayout->setSpacing(16);
    bodyLayout->addWidget(makePaperPane(), 2);
    bodyLayout->addWidget(makeAnswerPane(), 3);
    outer->addWidget(body, 1);

    m_analyticsLabel = new QLabel(this);
    m_analyticsLabel->setObjectName(QStringLiteral("examAnalytics"));
    m_analyticsLabel->setFont(Theme::fontSecondary());
    m_analyticsLabel->setWordWrap(true);
    outer->addWidget(m_analyticsLabel);

    auto *historyRow = new QWidget(this);
    auto *historyLayout = new QHBoxLayout(historyRow);
    historyLayout->setContentsMargins(0, 0, 0, 0);
    historyLayout->setSpacing(8);
    auto *historyCaption = new QLabel(QStringLiteral("考试历史（最近 30 场）"), historyRow);
    historyCaption->setFont(Theme::fontBody());
    historyLayout->addWidget(historyCaption);
    historyLayout->addStretch(1);
    m_openButton = new QPushButton(QStringLiteral("查看 / 继续所选"), historyRow);
    m_openButton->setObjectName(QStringLiteral("examOpenButton"));
    connect(m_openButton, &QPushButton::clicked, this, [this] { openSelectedExam(); });
    historyLayout->addWidget(m_openButton);
    outer->addWidget(historyRow);

    m_historyList = new QListWidget(this);
    m_historyList->setObjectName(QStringLiteral("examHistoryList"));
    m_historyList->setMaximumHeight(110);
    outer->addWidget(m_historyList);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("examStatus"));
    m_statusLabel->setWordWrap(true);
    m_statusLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    outer->addWidget(m_statusLabel);

    m_tickTimer = new QTimer(this);
    m_tickTimer->setInterval(1000);
    connect(m_tickTimer, &QTimer::timeout, this, [this] { updateTimerLabel(); });

    reloadSubjects();
}

QWidget *ExamPage::makeControlBar()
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
    m_subjectCombo->setObjectName(QStringLiteral("examSubjectCombo"));
    m_subjectCombo->setMinimumWidth(170);
    connect(m_subjectCombo, &QComboBox::currentIndexChanged, this,
            [this](int) { onSubjectChanged(); });
    lay->addWidget(makeField(QStringLiteral("主题"), {m_subjectCombo}));

    m_nameEdit = new QLineEdit(bar);
    m_nameEdit->setObjectName(QStringLiteral("examNameEdit"));
    m_nameEdit->setPlaceholderText(QStringLiteral("考试名称（可留空）"));
    m_nameEdit->setMinimumWidth(150);
    lay->addWidget(makeField(QStringLiteral("名称"), {m_nameEdit}));

    m_countSpin = new QSpinBox(bar);
    m_countSpin->setObjectName(QStringLiteral("examCountSpin"));
    m_countSpin->setRange(1, 100);
    m_countSpin->setValue(10);
    lay->addWidget(makeField(QStringLiteral("题量"), {m_countSpin}));

    m_timeLimitSpin = new QSpinBox(bar);
    m_timeLimitSpin->setObjectName(QStringLiteral("examTimeLimitSpin"));
    m_timeLimitSpin->setRange(1, 240);
    m_timeLimitSpin->setValue(30);
    m_timeLimitSpin->setSuffix(QStringLiteral(" 分钟"));
    lay->addWidget(makeField(QStringLiteral("时限"), {m_timeLimitSpin}));

    m_seedSpin = new QSpinBox(bar);
    m_seedSpin->setObjectName(QStringLiteral("examSeedSpin"));
    m_seedSpin->setRange(0, 999999);
    auto *randomButton = new QPushButton(QStringLiteral("随机"), bar);
    randomButton->setObjectName(QStringLiteral("examRandomSeedButton"));
    connect(randomButton, &QPushButton::clicked, this, [this] {
        m_seedSpin->setValue(QRandomGenerator::global()->bounded(1000000));
    });
    lay->addWidget(makeField(QStringLiteral("种子"), {m_seedSpin, randomButton}));

    m_startButton = new QPushButton(QStringLiteral("开始考试"), bar);
    m_startButton->setObjectName(QStringLiteral("examStartButton"));
    m_startButton->setCursor(Qt::PointingHandCursor);
    connect(m_startButton, &QPushButton::clicked, this, [this] { startExam(); });
    lay->addWidget(m_startButton);

    return bar;
}
QWidget *ExamPage::makePaperPane()
{
    auto *pane = new QWidget(this);
    auto *lay = new QVBoxLayout(pane);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(8);

    auto *caption = new QLabel(QStringLiteral("当前试卷"), pane);
    caption->setFont(Theme::fontBody());
    lay->addWidget(caption);

    m_paperList = new QListWidget(pane);
    m_paperList->setObjectName(QStringLiteral("examPaperList"));
    connect(m_paperList, &QListWidget::currentRowChanged, this,
            [this](int row) { showQuestion(row); });
    lay->addWidget(m_paperList, 1);
    return pane;
}

QWidget *ExamPage::makeAnswerPane()
{
    auto *pane = new QWidget(this);
    auto *lay = new QVBoxLayout(pane);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(8);

    m_stemLabel = new QLabel(QStringLiteral("选择左侧题目，或点「开始考试」。"), pane);
    m_stemLabel->setObjectName(QStringLiteral("examStem"));
    m_stemLabel->setFont(Theme::fontBody());
    m_stemLabel->setWordWrap(true);
    lay->addWidget(m_stemLabel);

    m_answerHost = new QWidget(pane);
    m_answerHost->setObjectName(QStringLiteral("examAnswerHost"));
    m_answerLayout = new QVBoxLayout(m_answerHost);
    m_answerLayout->setContentsMargins(0, 0, 0, 0);
    m_answerLayout->setSpacing(6);
    lay->addWidget(m_answerHost);
    lay->addStretch(1);

    m_submitButton = new QPushButton(QStringLiteral("提交答案"), pane);
    m_submitButton->setObjectName(QStringLiteral("examSubmitButton"));
    m_submitButton->setCursor(Qt::PointingHandCursor);
    m_submitButton->setEnabled(false);
    connect(m_submitButton, &QPushButton::clicked, this, [this] { submitCurrent(); });
    lay->addWidget(m_submitButton);

    m_feedbackLabel = new QLabel(QString(), pane);
    m_feedbackLabel->setObjectName(QStringLiteral("examFeedback"));
    m_feedbackLabel->setWordWrap(true);
    lay->addWidget(m_feedbackLabel);

    m_finishButton = new QPushButton(QStringLiteral("交卷"), pane);
    m_finishButton->setObjectName(QStringLiteral("examFinishButton"));
    m_finishButton->setCursor(Qt::PointingHandCursor);
    m_finishButton->setEnabled(false);
    connect(m_finishButton, &QPushButton::clicked, this, [this] { finishExam(); });
    lay->addWidget(m_finishButton);

    m_resultLabel = new QLabel(QString(), pane);
    m_resultLabel->setObjectName(QStringLiteral("examResult"));
    m_resultLabel->setWordWrap(true);
    m_resultLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    lay->addWidget(m_resultLabel);

    m_bucketLabel = new QLabel(QString(), pane);
    m_bucketLabel->setObjectName(QStringLiteral("examBuckets"));
    m_bucketLabel->setFont(Theme::fontSecondary());
    m_bucketLabel->setWordWrap(true);
    m_bucketLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    lay->addWidget(m_bucketLabel);

    return pane;
}

void ExamPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    reloadSubjects();
}

qint64 ExamPage::selectedSubjectId() const
{
    return m_subjectCombo ? m_subjectCombo->currentData().toLongLong() : 0;
}

void ExamPage::reloadSubjects()
{
    if (!m_subjects || !m_subjectCombo)
        return;
    const qint64 previous = m_subjectCombo->currentData().toLongLong();
    QList<domain::Subject> subjects;
    const domain::AppError err = m_subjects->list(&subjects);

    m_subjectCombo->blockSignals(true);
    m_subjectCombo->clear();
    if (!err.isOk())
    {
        m_subjectCombo->addItem(QStringLiteral("读取主题失败"), qint64(0));
        setStatus(QStringLiteral("读取学习主题失败：%1").arg(describeError(err)), true);
    }
    else if (subjects.isEmpty())
    {
        m_subjectCombo->addItem(QStringLiteral("还没有学习主题"), qint64(0));
    }
    else
    {
        for (const domain::Subject &subject : subjects)
        {
            QString text = subject.name;
            if (subject.status == domain::SubjectStatus::Archived)
                text += QStringLiteral("（已归档）");
            else if (subject.status == domain::SubjectStatus::Paused)
                text += QStringLiteral("（已暂停）");
            m_subjectCombo->addItem(text, subject.id);
        }
    }
    if (previous > 0)
    {
        const int index = m_subjectCombo->findData(previous);
        if (index >= 0)
            m_subjectCombo->setCurrentIndex(index);
    }
    m_subjectCombo->blockSignals(false);
    onSubjectChanged();
}

void ExamPage::onSubjectChanged()
{
    const bool hasSubject = selectedSubjectId() > 0;
    if (m_startButton)
        m_startButton->setEnabled(hasSubject);
    reloadHistory();
    showAnalytics();
}

void ExamPage::reloadHistory()
{
    if (!m_exams || !m_historyList)
        return;
    m_historyList->clear();
    const qint64 subjectId = selectedSubjectId();
    if (subjectId <= 0)
        return;
    QList<domain::ExamSummary> rows;
    const domain::AppError err = m_exams->history(subjectId, 30, &rows);
    if (!err.isOk())
    {
        setStatus(QStringLiteral("读取考试历史失败：%1").arg(describeError(err)), true);
        return;
    }
    for (const domain::ExamSummary &row : rows)
    {
        const QString text =
            QStringLiteral("#%1 [%2] %3 · 得分 %4 · 正确 %5/%6 题 · 开始 %7")
                .arg(row.id)
                .arg(examStatusLabel(row.status))
                .arg(row.name)
                .arg(row.score)
                .arg(row.correctCount)
                .arg(row.questionCount)
                .arg(row.startedAt);
        auto *item = new QListWidgetItem(text, m_historyList);
        item->setData(Qt::UserRole, row.id);
    }
}

void ExamPage::showAnalytics()
{
    if (!m_exams || !m_analyticsLabel)
        return;
    const qint64 subjectId = selectedSubjectId();
    if (subjectId <= 0)
    {
        m_analyticsLabel->clear();
        return;
    }
    domain::ExamAnalytics analytics;
    const domain::AppError err = m_exams->analytics(subjectId, &analytics);
    if (!err.isOk())
    {
        m_analyticsLabel->setText(QStringLiteral("读取考试趋势失败：%1").arg(describeError(err)));
        return;
    }
    m_analyticsLabel->setText(
        QStringLiteral("考试趋势：%1。成绩是绝对正确率（未作答算错），不同试卷难度不同，"
                       "不做跨场标准分比较。")
            .arg(analytics.summary));
}

qint64 ExamPage::startExam()
{
    if (!m_exams || !m_subjects)
        return 0;
    const qint64 subjectId = selectedSubjectId();
    if (subjectId <= 0)
    {
        setStatus(QStringLiteral("请先创建并选择一个学习主题，再开始考试。"), true);
        return 0;
    }

    domain::ExamOptions options;
    options.subjectId = subjectId;
    options.questionCount = m_countSpin ? m_countSpin->value() : 10;
    options.timeLimitMinutes = m_timeLimitSpin ? m_timeLimitSpin->value() : 30;
    options.seed = m_seedSpin ? m_seedSpin->value() : 0;
    options.name = m_nameEdit ? m_nameEdit->text().trimmed() : QString();

    domain::Exam exam;
    QString shortfall;
    const domain::AppError err = m_exams->start(options, &exam, &shortfall);
    if (!err.isOk())
    {
        if (m_tickTimer)
            m_tickTimer->stop();
        m_exam = domain::Exam();
        m_paper = domain::ComposedPaper();
        m_answers.clear();
        m_currentIndex = -1;
        if (m_paperList)
            m_paperList->clear();
        clearAnswerArea();
        applyExamState();
        setStatus(QStringLiteral("开始考试失败：%1").arg(describeError(err)), true);
        return 0;
    }

    m_exam = exam;
    m_answers.clear();
    m_paper = domain::ComposedPaper();
    m_currentIndex = -1;
    if (!loadPaperForCurrentExam())
        return 0;

    if (!shortfall.isEmpty() && shortfall != QStringLiteral("none"))
    {
        setStatus(QStringLiteral("题库不足：已按实际 %1 题开考（请求 %2 题；缺口：%3）。")
                      .arg(exam.questionCount)
                      .arg(options.questionCount)
                      .arg(shortfall),
                  true);
    }
    else
    {
        setStatus(QStringLiteral("已开考 #%1：%2 题，时限 %3 分钟。")
                      .arg(exam.id)
                      .arg(exam.questionCount)
                      .arg(exam.timeLimitMinutes),
                  false);
    }
    if (m_resultLabel)
        m_resultLabel->setText(QStringLiteral("尚未交卷：已答 %1/%2 题。")
                                   .arg(m_answers.size())
                                   .arg(m_paper.questions.size()));
    if (m_bucketLabel)
        m_bucketLabel->clear();
    applyExamState();
    if (m_tickTimer)
        m_tickTimer->start();
    updateTimerLabel();
    reloadHistory();
    showAnalytics();
    return exam.id;
}

bool ExamPage::loadPaperForCurrentExam()
{
    if (!m_exams || !m_quiz || m_exam.id <= 0)
        return false;
    domain::ComposedPaper paper;
    const domain::AppError err = m_exams->paper(m_exam.id, &paper);
    if (!err.isOk())
    {
        m_exam = domain::Exam();
        m_paper = domain::ComposedPaper();
        m_answers.clear();
        m_currentIndex = -1;
        if (m_paperList)
            m_paperList->clear();
        clearAnswerArea();
        applyExamState();
        setStatus(QStringLiteral("读取试卷失败：%1").arg(describeError(err)), true);
        return false;
    }

    m_paper = paper;
    m_answers.clear();
    m_currentIndex = -1;

    domain::QuizSession session;
    if (m_quiz->getSession(m_paper.sessionId, &session).isOk())
    {
        for (const domain::QuestionRecord &record : session.records)
            m_answers.insert(record.questionId, record.userAnswer);
    }

    m_paperList->blockSignals(true);
    m_paperList->clear();
    for (int i = 0; i < m_paper.questions.size(); ++i)
    {
        const domain::Question &question = m_paper.questions.at(i);
        QString text = QStringLiteral("%1. [%2 · 难度%3] %4")
                           .arg(i + 1)
                           .arg(domain::questionTypeLabel(question.questionType))
                           .arg(question.difficulty)
                           .arg(question.content.left(40));
        if (m_answers.contains(question.id))
            text += QStringLiteral("  [已答]");
        m_paperList->addItem(text);
    }
    m_paperList->blockSignals(false);

    if (m_paper.questions.isEmpty())
    {
        m_stemLabel->setText(QStringLiteral("这份试卷没有可作答的题目（原因见下方状态）。"));
        clearAnswerArea();
        applyExamState();
        return true;
    }
    m_paperList->setCurrentRow(0);
    return true;
}

void ExamPage::clearAnswerArea()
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

void ExamPage::showQuestion(int index)
{
    if (index < 0 || index >= m_paper.questions.size())
    {
        m_currentIndex = -1;
        if (m_submitButton)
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
    setFeedback(QString(), false);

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

    const auto answered = m_answers.constFind(question.id);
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
        setFeedback(QStringLiteral("已作答（交卷后统一统计正确率）。"), false);
        m_submitButton->setEnabled(false);
        return;
    }

    m_submitButton->setEnabled(isExamActive());
    if (!isExamActive())
        setFeedback(QStringLiteral("该场考试已结束，不能再作答。"), true);
    m_questionTimer.restart();
}

QString ExamPage::currentAnswer() const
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

void ExamPage::setStatus(const QString &text, bool error)
{
    if (!m_statusLabel)
        return;
    m_statusLabel->setText(text);
    m_statusLabel->setStyleSheet(
        text.isEmpty() ? QString()
                       : QStringLiteral("color: %1;")
                             .arg(error ? Theme::error().name() : Theme::textSecondary().name()));
}

void ExamPage::setFeedback(const QString &text, bool error)
{
    if (!m_feedbackLabel)
        return;
    m_feedbackLabel->setText(text);
    m_feedbackLabel->setStyleSheet(
        text.isEmpty() ? QString()
                       : QStringLiteral("color: %1;")
                             .arg(error ? Theme::error().name() : Theme::textSecondary().name()));
}

bool ExamPage::submitCurrent()
{
    if (!m_quiz || m_currentIndex < 0 || m_currentIndex >= m_paper.questions.size())
        return false;
    if (!isExamActive())
    {
        setFeedback(QStringLiteral("当前没有进行中的考试。"), true);
        return false;
    }
    const domain::Question &question = m_paper.questions.at(m_currentIndex);
    if (m_answers.contains(question.id))
    {
        setFeedback(QStringLiteral("本题已作答，不能重复提交。"), true);
        return false;
    }
    const QString answer = currentAnswer();
    if (answer.isEmpty())
    {
        setFeedback(QStringLiteral("请先作答，再提交。"), true);
        return false;
    }

    domain::QuestionRecord record;
    const domain::AppError err = m_quiz->submitAnswer(
        m_paper.sessionId, question.id, answer,
        static_cast<int>(m_questionTimer.elapsed() / 1000), &record);
    if (!err.isOk())
    {
        setFeedback(QStringLiteral("提交失败：%1").arg(describeError(err)), true);
        return false;
    }

    m_answers.insert(question.id, answer);
    if (m_currentIndex < m_paperList->count())
    {
        QListWidgetItem *item = m_paperList->item(m_currentIndex);
        item->setText(item->text() + QStringLiteral("  [已答]"));
    }
    m_submitButton->setEnabled(false);
    setFeedback(QStringLiteral("已作答（交卷后统一统计正确率）。"), false);
    m_resultLabel->setText(QStringLiteral("尚未交卷：已答 %1/%2 题。")
                               .arg(m_answers.size())
                               .arg(m_paper.questions.size()));
    return true;
}

void ExamPage::showResult(const domain::ExamResult &result)
{
    QString text = QStringLiteral("#%1 %2 [%3] %4")
                       .arg(result.examId)
                       .arg(result.examName)
                       .arg(examStatusLabel(result.status))
                       .arg(result.summary);
    if (!result.withinTimeLimit && !result.summary.contains(QStringLiteral("超时")))
        text += QStringLiteral("（超时交卷）");
    m_resultLabel->setText(text);

    QHash<qint64, QString> knowledgeNames;
    if (m_knowledge && m_exam.subjectId > 0)
    {
        QList<domain::KnowledgeNode> nodes;
        if (m_knowledge->list(m_exam.subjectId, &nodes).isOk())
        {
            for (const domain::KnowledgeNode &node : nodes)
                knowledgeNames.insert(node.id, node.name);
        }
    }

    const auto bucketText = [&knowledgeNames](const QString &title,
                                              const QList<domain::ScoreBucket> &buckets,
                                              bool mapKnowledge) {
        if (buckets.isEmpty())
            return QStringLiteral("%1：无已作答题目").arg(title);
        QStringList parts;
        for (const domain::ScoreBucket &bucket : buckets)
        {
            QString name = bucket.key;
            if (mapKnowledge && name.startsWith(QStringLiteral("kp_")))
            {
                bool ok = false;
                const qint64 knowledgeId =
                    name.mid(3).toLongLong(&ok);
                if (ok && knowledgeNames.contains(knowledgeId))
                    name = knowledgeNames.value(knowledgeId);
            }
            parts.append(QStringLiteral("%1 %2/%3（%4%）")
                             .arg(name)
                             .arg(bucket.correct)
                             .arg(bucket.total)
                             .arg(QString::number(bucket.correctRate * 100.0, 'f', 0)));
        }
        return QStringLiteral("%1：%2").arg(title, parts.join(QStringLiteral("；")));
    };
    m_bucketLabel->setText(
        bucketText(QStringLiteral("按难度"), result.byDifficulty, false)
        + QLatin1Char('\n')
        + bucketText(QStringLiteral("按知识点"), result.byKnowledge, true));
}

void ExamPage::updateTimerLabel()
{
    if (!m_timerLabel)
        return;
    if (m_exam.id <= 0)
    {
        m_timerLabel->setText(QStringLiteral("尚未开始考试。"));
        return;
    }
    if (m_exam.status != domain::ExamStatus::Active)
    {
        m_timerLabel->setText(QStringLiteral("考试 #%1（%2），开始于 %3。")
                                  .arg(m_exam.id)
                                  .arg(examStatusLabel(m_exam.status))
                                  .arg(m_exam.startedAt));
        return;
    }
    const int left = remainingSeconds(m_exam);
    if (left <= 0)
    {
        checkTimeout();
        return;
    }
    m_timerLabel->setText(
        QStringLiteral("考试 #%1 进行中 · 剩余 %2:%3（时限 %4 分钟；限时按开始时间 + 时限判定，"
                       "到期自动按超时交卷）")
            .arg(m_exam.id)
            .arg(left / 60, 2, 10, QLatin1Char('0'))
            .arg(left % 60, 2, 10, QLatin1Char('0'))
            .arg(m_exam.timeLimitMinutes));
}

void ExamPage::applyExamState()
{
    const bool active = isExamActive();
    if (m_finishButton)
        m_finishButton->setEnabled(active);
    if (m_submitButton)
        m_submitButton->setEnabled(active && m_currentIndex >= 0
                                   && m_currentIndex < m_paper.questions.size()
                                   && !m_answers.contains(m_paper.questions.at(m_currentIndex).id));
    if (!active && m_tickTimer)
        m_tickTimer->stop();
    if (m_startButton)
        m_startButton->setEnabled(selectedSubjectId() > 0);
}

bool ExamPage::finishExam()
{
    if (!m_exams)
        return false;
    if (!isExamActive())
    {
        setStatus(QStringLiteral("当前没有进行中的考试。"), true);
        return false;
    }
    domain::ExamResult result;
    const domain::AppError err = m_exams->submit(m_exam.id, &result);
    if (!err.isOk())
    {
        setStatus(QStringLiteral("交卷失败：%1").arg(describeError(err)), true);
        return false;
    }
    m_exam.status = result.status;
    if (m_tickTimer)
        m_tickTimer->stop();
    showResult(result);
    m_stemLabel->setText(QStringLiteral("考试已结束（已交卷），如需重考请点「开始考试」。"));
    clearAnswerArea();
    m_currentIndex = -1;
    setFeedback(QString(), false);
    setStatus(QStringLiteral("已交卷 #%1：%2").arg(m_exam.id).arg(result.summary), false);
    applyExamState();
    reloadHistory();
    showAnalytics();
    return true;
}

bool ExamPage::checkTimeout()
{
    if (!m_exams || m_exam.id <= 0)
        return false;
    if (m_exam.status != domain::ExamStatus::Active)
        return m_exam.status == domain::ExamStatus::Expired;

    // 以服务层落库记录为准：开始时间可能由历史加载/另一窗口写入。
    domain::Exam fresh;
    if (m_exams->find(m_exam.id, &fresh).isOk())
        m_exam = fresh;
    if (m_exam.status != domain::ExamStatus::Active)
    {
        if (m_tickTimer)
            m_tickTimer->stop();
        domain::ExamResult existing;
        if (m_exams->result(m_exam.id, &existing).isOk())
            showResult(existing);
        m_stemLabel->setText(QStringLiteral("该场考试已结束，如需重考请点「开始考试」。"));
        clearAnswerArea();
        m_currentIndex = -1;
        setFeedback(QString(), false);
        updateTimerLabel();
        applyExamState();
        reloadHistory();
        showAnalytics();
        return m_exam.status == domain::ExamStatus::Expired;
    }
    if (remainingSeconds(m_exam) > 0)
        return false;

    domain::ExamResult result;
    const domain::AppError err = m_exams->expire(m_exam.id, &result);
    if (!err.isOk())
    {
        setStatus(QStringLiteral("超时处理失败：%1").arg(describeError(err)), true);
        return false;
    }
    m_exam.status = result.status;
    if (m_tickTimer)
        m_tickTimer->stop();
    showResult(result);
    m_stemLabel->setText(QStringLiteral("考试已超时结束（未作答按错计），如需重考请点「开始考试」。"));
    clearAnswerArea();
    m_currentIndex = -1;
    setFeedback(QString(), false);
    setStatus(QStringLiteral("考试 #%1 已超时：按开始时间 + 时限判定，未作答题目按错计。")
                  .arg(m_exam.id),
              true);
    applyExamState();
    reloadHistory();
    showAnalytics();
    return true;
}

bool ExamPage::openSelectedExam()
{
    if (!m_exams)
        return false;
    if (!m_historyList || !m_historyList->currentItem())
    {
        setStatus(QStringLiteral("请先在下方考试历史中选中一场考试。"), true);
        return false;
    }
    const qint64 examId = m_historyList->currentItem()->data(Qt::UserRole).toLongLong();
    domain::Exam exam;
    const domain::AppError err = m_exams->find(examId, &exam);
    if (!err.isOk())
    {
        setStatus(QStringLiteral("读取考试失败：%1").arg(describeError(err)), true);
        return false;
    }
    m_exam = exam;
    m_answers.clear();
    m_paper = domain::ComposedPaper();
    m_currentIndex = -1;
    if (m_tickTimer)
        m_tickTimer->stop();
    if (!loadPaperForCurrentExam())
        return false;

    if (m_exam.status == domain::ExamStatus::Active)
    {
        m_resultLabel->setText(QStringLiteral("尚未交卷：已答 %1/%2 题。")
                                   .arg(m_answers.size())
                                   .arg(m_paper.questions.size()));
        m_bucketLabel->clear();
        setStatus(QStringLiteral("继续考试 #%1（进行中）。").arg(m_exam.id), false);
        if (m_tickTimer)
            m_tickTimer->start();
        updateTimerLabel();
        applyExamState();
        return true;
    }

    domain::ExamResult result;
    const domain::AppError resErr = m_exams->result(m_exam.id, &result);
    if (!resErr.isOk())
    {
        setStatus(QStringLiteral("读取成绩失败：%1").arg(describeError(resErr)), true);
        return false;
    }
    showResult(result);
    m_stemLabel->setText(QStringLiteral("该场考试已结束（%1），左列为原卷题目；如需重考请点「开始考试」。")
                             .arg(examStatusLabel(m_exam.status)));
    clearAnswerArea();
    m_currentIndex = -1;
    setFeedback(QString(), false);
    setStatus(QStringLiteral("已载入历史考试 #%1（%2）。")
                  .arg(m_exam.id)
                  .arg(examStatusLabel(m_exam.status)),
              false);
    updateTimerLabel();
    applyExamState();
    return true;
}

} // namespace presentation
} // namespace kf
