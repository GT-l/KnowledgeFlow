#include "Presentation/pages/StudySessionPage.h"

#include <QCheckBox>
#include <QDate>
#include <QFrame>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

#include "Application/ExerciseService.h"
#include "Application/LearningLoopService.h"
#include "Application/LessonProgressService.h"
#include "Domain/LearningLoop.h"
#include "Domain/Exercise.h"
#include "Presentation/Theme.h"
#include "Presentation/widgets/SectionCard.h"

namespace kf
{
namespace presentation
{

using domain::LessonProgressStatus;
using domain::LessonSessionView;
using domain::LessonSectionView;
using domain::SectionType;
using domain::lessonProgressStatusFrom;
using domain::sectionTypeLabel;

namespace
{

QString progressStatusLabel(LessonProgressStatus status)
{
    switch (status)
    {
    case LessonProgressStatus::Unvisited:   return QStringLiteral("未开始");
    case LessonProgressStatus::Learning:    return QStringLiteral("学习中");
    case LessonProgressStatus::Completed:   return QStringLiteral("已学完（不等于掌握）");
    case LessonProgressStatus::Verified:    return QStringLiteral("已通过自测");
    case LessonProgressStatus::Mastered:    return QStringLiteral("已掌握");
    case LessonProgressStatus::NeedsReview: return QStringLiteral("需要重学");
    }
    return QStringLiteral("未开始");
}

} // namespace

StudySessionPage::StudySessionPage(application::LessonProgressService *progress,
                                   application::ExerciseService *exercises,
                                   application::LearningLoopService *loop,
                                   QWidget *parent)
    : QWidget(parent), m_service(progress), m_exercises(exercises), m_loop(loop)
{
    setObjectName(QStringLiteral("studySessionPage"));
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(Theme::pageMargins());
    outer->setSpacing(12);

    // ---- 顶部：标题 + 状态 + 计时 + 动作 ----
    auto *header = new QHBoxLayout();
    header->setSpacing(10);
    m_titleLabel = new QLabel(QStringLiteral("学习会话"), this);
    m_titleLabel->setObjectName(QStringLiteral("sessionTitle"));
    m_titleLabel->setFont(Theme::fontTitle());
    auto *identity = new QVBoxLayout();
    identity->setSpacing(3);
    m_titleLabel->setWordWrap(true);
    identity->addWidget(m_titleLabel);
    header->addLayout(identity, 1);

    m_metaLabel = new QLabel(this);
    m_metaLabel->setObjectName(QStringLiteral("sessionMetaLabel"));
    m_metaLabel->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::textSecondary().name()));
    m_metaLabel->setWordWrap(true);
    identity->addWidget(m_metaLabel);

    m_timeLabel = new QLabel(QStringLiteral("已学 0 分 0 秒"), this);
    m_timeLabel->setObjectName(QStringLiteral("sessionTimeLabel"));
    auto *clock = new QVBoxLayout();
    clock->addWidget(m_timeLabel);

    // E12-R-E：预计剩余时间（按课时估时与真实已学时长计算）。
    m_remainingLabel = new QLabel(this);
    m_remainingLabel->setObjectName(QStringLiteral("sessionRemainingLabel"));
    m_remainingLabel->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::textSecondary().name()));
    clock->addWidget(m_remainingLabel);
    header->addLayout(clock);

    m_pauseButton = new QPushButton(QStringLiteral("暂停"), this);
    m_pauseButton->setObjectName(QStringLiteral("sessionPauseButton"));
    m_pauseButton->setCursor(Qt::PointingHandCursor);
    connect(m_pauseButton, &QPushButton::clicked, this, [this]() {
        if (m_paused)
            resumeLearning();
        else
            pauseLearning();
    });
    header->addWidget(m_pauseButton);

    m_completeButton = new QPushButton(QStringLiteral("完成本课"), this);
    m_completeButton->setObjectName(QStringLiteral("sessionCompleteButton"));
    m_completeButton->setCursor(Qt::PointingHandCursor);
    connect(m_completeButton, &QPushButton::clicked, this, &StudySessionPage::completeLesson);
    header->addWidget(m_completeButton);

    m_practiceButton = new QPushButton(QStringLiteral("练习与自测"), this);
    m_practiceButton->setObjectName(QStringLiteral("sessionPracticeButton"));
    m_practiceButton->setCursor(Qt::PointingHandCursor);
    connect(m_practiceButton, &QPushButton::clicked, this, [this]() {
        if (m_practiceOpen)
            closePractice();
        else
            openPractice();
    });
    m_practiceButton->setVisible(m_exercises != nullptr);
    header->addWidget(m_practiceButton);

    m_exitButton = new QPushButton(QStringLiteral("返回"), this);
    m_exitButton->setObjectName(QStringLiteral("sessionExitButton"));
    m_exitButton->setCursor(Qt::PointingHandCursor);
    connect(m_exitButton, &QPushButton::clicked, this, [this]() {
        flushSeconds();
        emit requestExit();
    });
    header->addWidget(m_exitButton);
    outer->addLayout(header);

    // ---- 进度条 ----
    auto *progressRow = new QHBoxLayout();
    progressRow->setSpacing(10);
    m_progress = new QProgressBar(this);
    m_progress->setObjectName(QStringLiteral("sessionProgressBar"));
    m_progress->setTextVisible(false);
    m_progress->setFixedHeight(8);
    progressRow->addWidget(m_progress, 1);
    m_progressLabel = new QLabel(QStringLiteral("0 / 0"), this);
    m_progressLabel->setObjectName(QStringLiteral("sessionProgressLabel"));
    progressRow->addWidget(m_progressLabel);
    outer->addLayout(progressRow);

    m_messageLabel = new QLabel(this);
    m_messageLabel->setObjectName(QStringLiteral("sessionMessageLabel"));
    m_messageLabel->setWordWrap(true);
    m_messageLabel->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::error().name()));
    m_messageLabel->hide();
    outer->addWidget(m_messageLabel);

    // ---- 主体：左章节导航 + 右内容卡片 ----
    auto *body = new QHBoxLayout();
    body->setSpacing(14);

    m_sectionList = new QListWidget(this);
    m_sectionList->setObjectName(QStringLiteral("sessionSectionList"));
    m_sectionList->setFixedWidth(190);
    connect(m_sectionList, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row >= 0 && row != m_currentSection)
            showSection(row);
    });
    body->addWidget(m_sectionList);

    auto *right = new QVBoxLayout();
    right->setSpacing(8);
    m_emptyLabel = new QLabel(QStringLiteral("从今日任务或课程里选择一个课时开始学习。"), this);
    m_emptyLabel->setObjectName(QStringLiteral("sessionEmptyLabel"));
    m_emptyLabel->setWordWrap(true);
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::textSecondary().name()));
    right->addWidget(m_emptyLabel, 1);

    m_sectionScroll = new QScrollArea(this);
    m_sectionScroll->setObjectName(QStringLiteral("sessionScroll"));
    m_sectionScroll->setWidgetResizable(true);
    m_sectionScroll->setFrameShape(QFrame::NoFrame);
    m_card = new SectionCard(this);
    m_sectionScroll->setWidget(m_card);
    right->addWidget(m_sectionScroll, 1);

    auto *nav = new QHBoxLayout();
    nav->setSpacing(8);
    m_prevButton = new QPushButton(QStringLiteral("上一节"), this);
    m_prevButton->setObjectName(QStringLiteral("sessionPrevButton"));
    m_prevButton->setCursor(Qt::PointingHandCursor);
    connect(m_prevButton, &QPushButton::clicked, this, [this]() {
        showSection(m_currentSection - 1);
    });
    nav->addWidget(m_prevButton);

    // E12-R-E：底部「标记本节重点 / 完成当前部分」。
    m_markKeyButton = new QPushButton(QStringLiteral("标记本节重点"), this);
    m_markKeyButton->setObjectName(QStringLiteral("sessionMarkKeyButton"));
    m_markKeyButton->setCursor(Qt::PointingHandCursor);
    connect(m_markKeyButton, &QPushButton::clicked, this, &StudySessionPage::toggleCurrentKeyPoint);
    nav->addWidget(m_markKeyButton);

    m_completeSectionButton = new QPushButton(QStringLiteral("完成本节"), this);
    m_completeSectionButton->setObjectName(QStringLiteral("sessionCompleteSectionButton"));
    m_completeSectionButton->setCursor(Qt::PointingHandCursor);
    connect(m_completeSectionButton, &QPushButton::clicked, this,
            &StudySessionPage::completeCurrentSection);
    nav->addWidget(m_completeSectionButton);

    m_nextButton = new QPushButton(QStringLiteral("下一节"), this);
    m_nextButton->setObjectName(QStringLiteral("sessionNextButton"));
    m_nextButton->setCursor(Qt::PointingHandCursor);
    connect(m_nextButton, &QPushButton::clicked, this, [this]() {
        showSection(m_currentSection + 1);
    });
    nav->addWidget(m_nextButton);
    nav->addStretch(1);
    auto *notes = new QPushButton(QStringLiteral("笔记"), this);
    notes->setObjectName(QStringLiteral("sessionNotesToggle"));
    notes->setCheckable(true);
    nav->addWidget(notes);
    right->addLayout(nav);

    // ---- E12-G/J：练习与自测（与章节内容共用右侧区域，点击「练习与自测」切换）----
    m_practiceCard = new QFrame(this);
    m_practiceCard->setObjectName(QStringLiteral("sessionPracticeCard"));
    auto *practiceLay = new QVBoxLayout(m_practiceCard);
    practiceLay->setContentsMargins(18, 14, 18, 14);
    practiceLay->setSpacing(8);
    auto *practiceHeader = new QHBoxLayout();
    practiceHeader->setSpacing(8);
    m_practiceMeta = new QLabel(QStringLiteral("练习与自测"), m_practiceCard);
    m_practiceMeta->setObjectName(QStringLiteral("sessionPracticeMeta"));
    practiceHeader->addWidget(m_practiceMeta, 1);
    auto *practiceClose = new QPushButton(QStringLiteral("返回章节"), m_practiceCard);
    practiceClose->setObjectName(QStringLiteral("sessionPracticeCloseButton"));
    practiceClose->setCursor(Qt::PointingHandCursor);
    connect(practiceClose, &QPushButton::clicked, this, &StudySessionPage::closePractice);
    practiceHeader->addWidget(practiceClose);
    practiceLay->addLayout(practiceHeader);

    m_practiceStem = new QLabel(m_practiceCard);
    m_practiceStem->setObjectName(QStringLiteral("sessionPracticeStem"));
    m_practiceStem->setWordWrap(true);
    m_practiceStem->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    practiceLay->addWidget(m_practiceStem);

    m_practiceAnswerHost = new QWidget(m_practiceCard);
    m_practiceAnswerHost->setObjectName(QStringLiteral("sessionPracticeAnswerHost"));
    m_practiceAnswerLay = new QVBoxLayout(m_practiceAnswerHost);
    m_practiceAnswerLay->setContentsMargins(0, 0, 0, 0);
    m_practiceAnswerLay->setSpacing(6);
    practiceLay->addWidget(m_practiceAnswerHost);

    auto *practiceActions = new QHBoxLayout();
    practiceActions->setSpacing(8);
    m_practiceSubmit = new QPushButton(QStringLiteral("提交答案"), m_practiceCard);
    m_practiceSubmit->setObjectName(QStringLiteral("sessionPracticeSubmitButton"));
    m_practiceSubmit->setCursor(Qt::PointingHandCursor);
    connect(m_practiceSubmit, &QPushButton::clicked, this, &StudySessionPage::submitPractice);
    practiceActions->addWidget(m_practiceSubmit);
    m_practiceNext = new QPushButton(QStringLiteral("下一题"), m_practiceCard);
    m_practiceNext->setObjectName(QStringLiteral("sessionPracticeNextButton"));
    m_practiceNext->setCursor(Qt::PointingHandCursor);
    connect(m_practiceNext, &QPushButton::clicked, this, &StudySessionPage::nextPractice);
    practiceActions->addWidget(m_practiceNext);
    practiceActions->addStretch(1);
    practiceLay->addLayout(practiceActions);

    m_practiceFeedback = new QLabel(m_practiceCard);
    m_practiceFeedback->setObjectName(QStringLiteral("sessionPracticeFeedback"));
    m_practiceFeedback->setWordWrap(true);
    m_practiceFeedback->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_practiceFeedback->hide();
    practiceLay->addWidget(m_practiceFeedback);
    practiceLay->addStretch(1);
    m_practiceCard->hide();
    right->addWidget(m_practiceCard, 1);

    // ---- 笔记与重点 ----
    auto *noteRow = new QHBoxLayout();
    noteRow->setSpacing(8);
    m_noteEdit = new QPlainTextEdit(this);
    m_noteEdit->setObjectName(QStringLiteral("sessionNoteEdit"));
    m_noteEdit->setPlaceholderText(QStringLiteral("记下这一节的重点、疑问或自己的例子…"));
    m_noteEdit->setFixedHeight(56);
    noteRow->addWidget(m_noteEdit, 1);
    m_noteKey = new QCheckBox(QStringLiteral("标为重点"), this);
    m_noteKey->setObjectName(QStringLiteral("sessionNoteKey"));
    noteRow->addWidget(m_noteKey);
    m_noteSave = new QPushButton(QStringLiteral("保存笔记"), this);
    m_noteSave->setObjectName(QStringLiteral("sessionNoteSave"));
    m_noteSave->setCursor(Qt::PointingHandCursor);
    connect(m_noteSave, &QPushButton::clicked, this, &StudySessionPage::saveNote);
    noteRow->addWidget(m_noteSave);
    right->addLayout(noteRow);

    m_noteList = new QListWidget(this);
    m_noteList->setObjectName(QStringLiteral("sessionNoteList"));
    m_noteList->setFixedHeight(76);
    right->addWidget(m_noteList);
    for (QWidget *field : QList<QWidget *>{m_noteEdit, m_noteKey, m_noteSave, m_noteList})
    {
        field->hide();
        connect(notes, &QPushButton::toggled, field, &QWidget::setVisible);
    }

    body->addLayout(right, 1);
    outer->addLayout(body, 1);

    // 每秒刷新计时显示（真实秒数仍以 elapsed 计算为准）。
    auto *ticker = new QTimer(this);
    ticker->setInterval(1000);
    connect(ticker, &QTimer::timeout, this, [this]() { updateTimeLabel(); });
    ticker->start();

    m_sectionScroll->hide();
    m_prevButton->hide();
    m_nextButton->hide();
    m_pauseButton->setEnabled(false);
    m_completeButton->setEnabled(false);
}

bool StudySessionPage::loadLesson(qint64 lessonId)
{
    flushSeconds();
    m_messageLabel->hide();
    if (!m_service)
    {
        setMessage(QStringLiteral("学习服务不可用（数据库未打开）。"), true);
        return false;
    }
    if (lessonId <= 0)
    {
        setMessage(QStringLiteral("课时 ID 非法，无法开始学习。"), true);
        return false;
    }

    LessonSessionView session;
    const domain::AppError loadErr = m_service->loadSession(lessonId, &session);
    if (!loadErr.isOk())
    {
        setMessage(QStringLiteral("加载课时失败：%1").arg(loadErr.userMessage()), true);
        return false;
    }
    if (session.sections.isEmpty())
    {
        setMessage(QStringLiteral("该课时还没有生成教学内容（章节为空），请先生成课程内容。"), true);
        return false;
    }

    // 开始/继续学习：未开始 → learning；已完成保持完成，不降级。
    domain::LessonProgressRecord record;
    const domain::AppError startErr = m_service->start(lessonId, &record);
    if (!startErr.isOk())
    {
        setMessage(QStringLiteral("开始学习失败：%1").arg(startErr.userMessage()), true);
        return false;
    }
    session.progress = record;
    m_session = session;
    m_lessonId = lessonId;
    m_sectionCount = session.sections.size();
    m_accumulatedSeconds = record.accumulatedSeconds;
    m_completed = record.status == LessonProgressStatus::Completed
                  || record.status == LessonProgressStatus::Verified
                  || record.status == LessonProgressStatus::Mastered;
    m_timing = record.status == LessonProgressStatus::Learning;
    m_paused = false;
    m_clock.restart();

    m_titleLabel->setText(session.title);
    const QString modulePrefix = session.moduleTitle.trimmed().isEmpty()
                                     ? QStringLiteral("课程内容")
                                     : QStringLiteral("模块：%1").arg(session.moduleTitle.trimmed());
    m_metaLabel->setText(QStringLiteral("%1 · 预计 %2 分钟 · %3")
                             .arg(modulePrefix)
                             .arg(session.estimatedMinutes)
                             .arg(progressStatusLabel(record.status)));
    m_completeButton->setEnabled(!m_completed);
    m_completeButton->setText(m_completed ? QStringLiteral("已完成") : QStringLiteral("完成本课"));
    m_pauseButton->setEnabled(m_timing);
    m_pauseButton->setText(QStringLiteral("暂停"));

    // 章节导航：16 项教学结构。
    {
        QSignalBlocker block(m_sectionList);
        m_sectionList->clear();
        for (const LessonSectionView &section : session.sections)
            m_sectionList->addItem(sectionTypeLabel(section.type));
    }
    reloadNotes();

    m_emptyLabel->hide();
    m_sectionScroll->show();
    m_prevButton->show();
    m_nextButton->show();
    if (m_markKeyButton)
        m_markKeyButton->show();
    if (m_completeSectionButton)
        m_completeSectionButton->show();

    // 断点续学：恢复上次停留章节。
    int startIndex = qBound(0, record.lastPosition, m_sectionCount - 1);
    m_currentSection = -1;
    showSection(startIndex);
    updateTimeLabel();

    // E12-J：切换课时时重置练习面板（不同课时的题目不能串）。
    m_practiceOpen = false;
    m_exerciseList.clear();
    m_exerciseIndex = 0;
    m_exerciseAnswered = 0;
    m_exerciseCorrect = 0;
    m_exerciseSubmitted = false;
    if (m_practiceCard)
    {
        m_practiceCard->hide();
        m_practiceFeedback->hide();
    }
    if (m_sectionScroll)
        m_sectionScroll->show();
    if (m_practiceButton)
    {
        m_practiceButton->setText(QStringLiteral("练习与自测"));
        m_practiceButton->setEnabled(m_exercises != nullptr && m_lessonId > 0);
    }
    return true;
}

void StudySessionPage::showSection(int index)
{
    if (m_sectionCount <= 0)
        return;
    const int clamped = qBound(0, index, m_sectionCount - 1);
    if (clamped == m_currentSection)
        return;
    m_currentSection = clamped;
    {
        QSignalBlocker block(m_sectionList);
        m_sectionList->setCurrentRow(clamped);
    }
    const LessonSectionView &section = m_session.sections.at(clamped);
    m_card->setSection(section.type, section.content);
    m_card->show();
    updateProgressUi();
    updateSectionStateUi();
    if (m_service && m_lessonId > 0)
        (void)m_service->setPosition(m_lessonId, clamped);
}

void StudySessionPage::updateSectionStateUi()
{
    if (!m_sectionList || m_session.sections.isEmpty())
        return;
    // 章节导航上的完成/重点标记（按章节类型键恢复，重生成内容后仍能对上）。
    {
        QSignalBlocker block(m_sectionList);
        const int count = qMin(m_sectionList->count(), m_session.sections.size());
        for (int i = 0; i < count; ++i)
        {
            const LessonSectionView &s = m_session.sections.at(i);
            const QString key = domain::toString(s.type);
            QString label = sectionTypeLabel(s.type);
            if (m_session.progress.completedSections.contains(key))
                label = QStringLiteral("✓ ") + label;
            for (const domain::LessonNote &n : m_session.notes)
            {
                if (n.isKeyPoint && n.sectionId == s.id)
                {
                    label = QStringLiteral("★ ") + label;
                    break;
                }
            }
            QListWidgetItem *item = m_sectionList->item(i);
            if (item && item->text() != label)
                item->setText(label);
        }
    }
    const bool valid = m_currentSection >= 0 && m_currentSection < m_session.sections.size();
    const bool done = valid
                      && m_session.progress.completedSections.contains(
                          domain::toString(m_session.sections.at(m_currentSection).type));
    if (m_completeSectionButton)
        m_completeSectionButton->setText(done ? QStringLiteral("本节已完成 ✓")
                                              : QStringLiteral("完成本节"));
    if (m_markKeyButton)
        m_markKeyButton->setText(currentSectionIsKeyPoint() ? QStringLiteral("取消本节重点")
                                                            : QStringLiteral("标记本节重点"));
}

int StudySessionPage::completedSectionCount() const
{
    int count = 0;
    for (const LessonSectionView &s : m_session.sections)
        if (m_session.progress.completedSections.contains(domain::toString(s.type)))
            ++count;
    return count;
}

bool StudySessionPage::currentSectionIsKeyPoint() const
{
    if (m_currentSection < 0 || m_currentSection >= m_session.sections.size())
        return false;
    const qint64 sectionId = m_session.sections.at(m_currentSection).id;
    for (const domain::LessonNote &n : m_session.notes)
        if (n.isKeyPoint && n.sectionId == sectionId)
            return true;
    return false;
}

void StudySessionPage::completeCurrentSection()
{
    if (!m_service || m_lessonId <= 0 || m_currentSection < 0
        || m_currentSection >= m_session.sections.size())
        return;
    const QString key = domain::toString(m_session.sections.at(m_currentSection).type);
    const bool markDone = !m_session.progress.completedSections.contains(key);
    domain::LessonProgressRecord record;
    const domain::AppError err =
        m_service->completeSection(m_lessonId, key, markDone, &record);
    if (!err.isOk())
    {
        setMessage(QStringLiteral("更新本节完成状态失败：%1").arg(err.userMessage()), true);
        return;
    }
    m_session.progress = record;
    updateSectionStateUi();
    const int doneCount = completedSectionCount();
    if (doneCount >= m_session.sections.size())
        setMessage(QStringLiteral("已完成全部 %1 个教学模块。可点击「完成本课」继续练习与自测。")
                       .arg(m_session.sections.size()),
                   false);
    else
        setMessage(QStringLiteral("已完成本节（%1 / %2 个教学模块）。")
                       .arg(doneCount)
                       .arg(m_session.sections.size()),
                   false);
}

void StudySessionPage::toggleCurrentKeyPoint()
{
    if (!m_service || m_lessonId <= 0 || m_currentSection < 0
        || m_currentSection >= m_session.sections.size())
        return;
    const LessonSectionView &section = m_session.sections.at(m_currentSection);
    qint64 existingNoteId = 0;
    for (const domain::LessonNote &n : m_session.notes)
    {
        if (n.isKeyPoint && n.sectionId == section.id)
        {
            existingNoteId = n.id;
            break;
        }
    }
    if (existingNoteId > 0)
    {
        const domain::AppError err = m_service->removeNote(existingNoteId);
        if (!err.isOk())
        {
            setMessage(QStringLiteral("取消重点标记失败：%1").arg(err.userMessage()), true);
            return;
        }
    }
    else
    {
        const domain::AppError err = m_service->addNote(
            m_lessonId,
            QStringLiteral("重点：%1").arg(sectionTypeLabel(section.type)),
            true, section.id, 0);
        if (!err.isOk())
        {
            setMessage(QStringLiteral("标记重点失败：%1").arg(err.userMessage()), true);
            return;
        }
    }
    m_session.notes.clear();
    (void)m_service->listNotes(m_lessonId, &m_session.notes);
    reloadNotes();
    updateSectionStateUi();
}

void StudySessionPage::updateProgressUi()
{
    if (m_sectionCount <= 0)
        return;
    m_progress->setRange(0, m_sectionCount);
    m_progress->setValue(m_currentSection + 1);
    m_progressLabel->setText(QStringLiteral("%1 / %2")
                                 .arg(m_currentSection + 1)
                                 .arg(m_sectionCount));
    m_prevButton->setEnabled(m_currentSection > 0);
    m_nextButton->setEnabled(m_currentSection < m_sectionCount - 1);
}

void StudySessionPage::updateTimeLabel()
{
    int seconds = m_accumulatedSeconds;
    if (m_timing && !m_paused)
        seconds += static_cast<int>(m_clock.elapsed() / 1000);
    m_timeLabel->setText(QStringLiteral("已学 %1 分 %2 秒").arg(seconds / 60).arg(seconds % 60));
    if (m_remainingLabel)
    {
        if (m_session.lessonId > 0 && m_session.estimatedMinutes > 0)
        {
            const int totalSeconds = m_session.estimatedMinutes * 60;
            if (seconds < totalSeconds)
            {
                const int remainingMinutes = qMax(1, (totalSeconds - seconds + 59) / 60);
                m_remainingLabel->setText(QStringLiteral("预计还需 %1 分钟").arg(remainingMinutes));
            }
            else
            {
                m_remainingLabel->setText(QStringLiteral("已超过预计时长 %1 分钟")
                                              .arg((seconds - totalSeconds) / 60));
            }
        }
        else
        {
            m_remainingLabel->clear();
        }
    }
}

void StudySessionPage::flushSeconds()
{
    if (!m_service || m_lessonId <= 0 || !m_timing || m_paused)
        return;
    const int seconds = static_cast<int>(m_clock.elapsed() / 1000);
    if (seconds <= 0)
        return;
    domain::LessonProgressRecord record;
    const domain::AppError err = m_service->accumulateSeconds(m_lessonId, seconds, &record);
    if (!err.isOk())
    {
        setMessage(QStringLiteral("保存学习时长失败：%1").arg(err.userMessage()), true);
        m_clock.restart();
        return;
    }
    m_accumulatedSeconds = record.accumulatedSeconds;
    m_clock.restart();
    updateTimeLabel();
    emit secondsPersisted(m_lessonId, seconds);
}

void StudySessionPage::pauseLearning()
{
    if (m_paused || !m_timing)
        return;
    flushSeconds();
    m_paused = true;
    m_pauseButton->setText(QStringLiteral("继续"));
    if (m_metaLabel && !m_session.title.isEmpty())
    {
        const QString modulePrefix = m_session.moduleTitle.trimmed().isEmpty()
                                         ? QStringLiteral("课程内容")
                                         : QStringLiteral("模块：%1").arg(m_session.moduleTitle.trimmed());
        m_metaLabel->setText(QStringLiteral("%1 · 预计 %2 分钟 · 已暂停")
                                 .arg(modulePrefix)
                                 .arg(m_session.estimatedMinutes));
    }
}

void StudySessionPage::resumeLearning()
{
    if (!m_paused)
        return;
    m_paused = false;
    m_clock.restart();
    m_pauseButton->setText(QStringLiteral("暂停"));
    if (m_metaLabel && !m_session.title.isEmpty())
    {
        const QString modulePrefix = m_session.moduleTitle.trimmed().isEmpty()
                                         ? QStringLiteral("课程内容")
                                         : QStringLiteral("模块：%1").arg(m_session.moduleTitle.trimmed());
        m_metaLabel->setText(QStringLiteral("%1 · 预计 %2 分钟 · 学习中")
                                 .arg(modulePrefix)
                                 .arg(m_session.estimatedMinutes));
    }
}

void StudySessionPage::completeLesson()
{
    if (!m_service || m_lessonId <= 0)
        return;
    flushSeconds();
    domain::LessonProgressRecord record;
    record.accumulatedSeconds = m_accumulatedSeconds;
    domain::LoopEvaluation eval;
    bool usedLoop = false;
    QString reviewNote;
    domain::AppError err;
    if (m_loop)
    {
        int enrolled = 0;
        err = m_loop->finishLesson(m_lessonId, QDate::currentDate(), &enrolled, &eval);
        usedLoop = err.isOk();
        if (usedLoop)
        {
            domain::LessonProgressRecord refreshed;
            if (m_service->progressFor(m_lessonId, &refreshed).isOk())
                record = refreshed;
            if (enrolled > 0 || !eval.reviewDueDate.isEmpty())
                reviewNote = QStringLiteral(" 已自动安排下次复习（%1）。")
                                 .arg(eval.reviewDueDate.isEmpty()
                                          ? QStringLiteral("次日")
                                          : eval.reviewDueDate);
        }
    }
    else
    {
        err = m_service->complete(m_lessonId, &record);
    }
    if (!err.isOk())
    {
        setMessage(QStringLiteral("完成课时失败：%1").arg(err.userMessage()), true);
        return;
    }
    m_completed = true;
    m_timing = false;
    m_paused = false;
    m_accumulatedSeconds = record.accumulatedSeconds;
    m_completeButton->setEnabled(false);
    m_completeButton->setText(QStringLiteral("已完成"));
    m_pauseButton->setEnabled(false);
    if (usedLoop)
    {
        setMessage(QStringLiteral("已完成本课（累计 %1 分 %2 秒 · 掌握度 %3 · %4）。"
                                  "完成不等于掌握——接下来用练习和自测验证。%5")
                       .arg(record.accumulatedSeconds / 60)
                       .arg(record.accumulatedSeconds % 60)
                       .arg(static_cast<int>(qRound(eval.masteryScore)))
                       .arg(progressStatusLabel(eval.status))
                       .arg(reviewNote),
                   false);
    }
    else
    {
        setMessage(QStringLiteral("已完成本课（累计 %1 分 %2 秒）。完成不等于掌握——接下来用练习和自测验证。")
                       .arg(record.accumulatedSeconds / 60)
                       .arg(record.accumulatedSeconds % 60),
                   false);
    }
    updateTimeLabel();
    emit lessonFinished(m_lessonId);
}

void StudySessionPage::hideEvent(QHideEvent *event)
{
    flushSeconds();
    QWidget::hideEvent(event);
}

void StudySessionPage::reloadNotes()
{
    m_noteList->clear();
    for (const domain::LessonNote &note : m_session.notes)
    {
        m_noteList->addItem(note.isKeyPoint ? QStringLiteral("★ %1").arg(note.content)
                                            : note.content);
    }
}

void StudySessionPage::saveNote()
{
    if (!m_service || m_lessonId <= 0)
        return;
    const QString content = m_noteEdit->toPlainText().trimmed();
    if (content.isEmpty())
    {
        setMessage(QStringLiteral("笔记内容不能为空。"), true);
        return;
    }
    qint64 sectionId = 0;
    if (m_currentSection >= 0 && m_currentSection < m_session.sections.size())
        sectionId = m_session.sections.at(m_currentSection).id;
    const domain::AppError err = m_service->addNote(m_lessonId, content, m_noteKey->isChecked(),
                                                    sectionId, 0);
    if (!err.isOk())
    {
        setMessage(QStringLiteral("保存笔记失败：%1").arg(err.userMessage()), true);
        return;
    }
    m_noteEdit->clear();
    m_noteKey->setChecked(false);
    m_session.notes.clear();
    (void)m_service->listNotes(m_lessonId, &m_session.notes);
    reloadNotes();
    m_messageLabel->hide();
    emit noteSaved(m_lessonId);
}

void StudySessionPage::setMessage(const QString &text, bool error)
{
    m_messageLabel->setText(text);
    m_messageLabel->setStyleSheet(
        QStringLiteral("color: %1;").arg((error ? Theme::error() : Theme::success()).name()));
    m_messageLabel->show();
}

void StudySessionPage::openPractice()
{
    if (!m_exercises || !m_service || m_lessonId <= 0)
    {
        setMessage(QStringLiteral("练习服务不可用或尚未加载课时。"), true);
        return;
    }
    if (!m_practiceOpen)
    {
        m_practiceOpen = true;
        m_sectionScroll->hide();
        m_prevButton->hide();
        m_nextButton->hide();
        if (m_markKeyButton)
            m_markKeyButton->hide();
        if (m_completeSectionButton)
            m_completeSectionButton->hide();
        m_card->hide();
        m_practiceCard->show();
        m_practiceButton->setText(QStringLiteral("返回章节"));
    }

    if (m_exerciseList.isEmpty())
    {
        const domain::AppError listErr =
            m_exercises->listForLesson(m_lessonId, false, &m_exerciseList);
        if (!listErr.isOk())
        {
            m_practiceMeta->setText(QStringLiteral("练习与自测"));
            m_practiceStem->setText(QStringLiteral("读取练习题失败：%1").arg(listErr.userMessage()));
            m_practiceSubmit->hide();
            m_practiceNext->hide();
            return;
        }
        if (m_exerciseList.isEmpty())
        {
            const domain::AppError genErr = m_exercises->generateForLesson(m_lessonId);
            if (!genErr.isOk())
            {
                m_practiceMeta->setText(QStringLiteral("练习与自测"));
                m_practiceStem->setText(
                    QStringLiteral("生成练习题失败：%1").arg(genErr.userMessage()));
                m_practiceSubmit->hide();
                m_practiceNext->hide();
                return;
            }
            const domain::AppError again =
                m_exercises->listForLesson(m_lessonId, false, &m_exerciseList);
            if (!again.isOk())
            {
                m_practiceMeta->setText(QStringLiteral("练习与自测"));
                m_practiceStem->setText(
                    QStringLiteral("读取练习题失败：%1").arg(again.userMessage()));
                m_practiceSubmit->hide();
                m_practiceNext->hide();
                return;
            }
        }
    }
    m_exerciseIndex = qBound(0, m_exerciseIndex, qMax(0, m_exerciseList.size() - 1));
    renderPractice();
}

void StudySessionPage::closePractice()
{
    m_practiceOpen = false;
    if (m_practiceCard)
        m_practiceCard->hide();
    if (m_sectionScroll)
        m_sectionScroll->show();
    if (m_prevButton)
        m_prevButton->show();
    if (m_nextButton)
        m_nextButton->show();
    if (m_markKeyButton)
        m_markKeyButton->show();
    if (m_completeSectionButton)
        m_completeSectionButton->show();
    if (m_practiceButton)
        m_practiceButton->setText(QStringLiteral("练习与自测"));
    if (m_card)
        m_card->show();
}

void StudySessionPage::setPracticeFeedback(const QString &text, bool error)
{
    if (!m_practiceFeedback)
        return;
    m_practiceFeedback->setText(text);
    m_practiceFeedback->setProperty("state", error ? QStringLiteral("error")
                                                   : QStringLiteral("ok"));
    m_practiceFeedback->setStyleSheet(
        QStringLiteral("color: %1;").arg((error ? Theme::error() : Theme::success()).name()));
    m_practiceFeedback->setVisible(!text.isEmpty());
    m_practiceFeedback->style()->unpolish(m_practiceFeedback);
    m_practiceFeedback->style()->polish(m_practiceFeedback);
}

void StudySessionPage::renderPractice()
{
    if (!m_practiceCard || !m_practiceAnswerLay)
        return;
    m_exerciseSubmitted = false;
    m_practiceFeedback->hide();
    while (QLayoutItem *item = m_practiceAnswerLay->takeAt(0))
    {
        if (QWidget *w = item->widget())
            w->deleteLater();
        delete item;
    }
    m_practiceAnswerHost->setEnabled(true);

    if (m_exerciseList.isEmpty())
    {
        m_practiceMeta->setText(QStringLiteral("练习与自测"));
        m_practiceStem->setText(QStringLiteral("本课时内容不足，暂无练习题（不会用占位题凑数）。"));
        m_practiceSubmit->hide();
        m_practiceNext->hide();
        return;
    }

    const domain::Exercise &exercise = m_exerciseList.at(m_exerciseIndex);
    m_practiceMeta->setText(QStringLiteral("%1 · 第 %2 / %3 题 · 已答 %4 题（答对 %5）")
                                .arg(domain::exerciseTypeLabel(exercise.type))
                                .arg(m_exerciseIndex + 1)
                                .arg(m_exerciseList.size())
                                .arg(m_exerciseAnswered)
                                .arg(m_exerciseCorrect));
    m_practiceStem->setText(exercise.stem);
    m_practiceSubmit->show();
    m_practiceSubmit->setEnabled(true);
    m_practiceNext->show();
    m_practiceNext->setEnabled(false);
    m_practiceNext->setText(m_exerciseIndex + 1 < m_exerciseList.size()
                                ? QStringLiteral("下一题")
                                : QStringLiteral("已是最后一题"));

    switch (exercise.type)
    {
    case domain::ExerciseType::Single:
    {
        for (int i = 0; i < exercise.options.size(); ++i)
        {
            auto *radio = new QRadioButton(
                QStringLiteral("%1. %2").arg(QChar(QLatin1Char('A' + i))).arg(exercise.options.at(i)),
                m_practiceAnswerHost);
            radio->setObjectName(QStringLiteral("sessionPracticeOption%1").arg(i));
            radio->setProperty("optionIndex", i);
            m_practiceAnswerLay->addWidget(radio);
        }
        break;
    }
    case domain::ExerciseType::Multiple:
    {
        for (int i = 0; i < exercise.options.size(); ++i)
        {
            auto *check = new QCheckBox(
                QStringLiteral("%1. %2").arg(QChar(QLatin1Char('A' + i))).arg(exercise.options.at(i)),
                m_practiceAnswerHost);
            check->setObjectName(QStringLiteral("sessionPracticeCheck%1").arg(i));
            check->setProperty("optionIndex", i);
            m_practiceAnswerLay->addWidget(check);
        }
        break;
    }
    case domain::ExerciseType::Judge:
    {
        auto *trueRadio = new QRadioButton(QStringLiteral("正确"), m_practiceAnswerHost);
        trueRadio->setObjectName(QStringLiteral("sessionPracticeOption0"));
        trueRadio->setProperty("answerValue", true);
        m_practiceAnswerLay->addWidget(trueRadio);
        auto *falseRadio = new QRadioButton(QStringLiteral("错误"), m_practiceAnswerHost);
        falseRadio->setObjectName(QStringLiteral("sessionPracticeOption1"));
        falseRadio->setProperty("answerValue", false);
        m_practiceAnswerLay->addWidget(falseRadio);
        break;
    }
    case domain::ExerciseType::Blank:
    {
        auto *edit = new QLineEdit(m_practiceAnswerHost);
        edit->setObjectName(QStringLiteral("sessionPracticeText"));
        edit->setPlaceholderText(QStringLiteral("输入答案"));
        m_practiceAnswerLay->addWidget(edit);
        break;
    }
    case domain::ExerciseType::ShortAnswer:
    case domain::ExerciseType::Coding:
    {
        auto *edit = new QPlainTextEdit(m_practiceAnswerHost);
        edit->setObjectName(QStringLiteral("sessionPracticeText"));
        edit->setPlaceholderText(exercise.type == domain::ExerciseType::Coding
                                     ? QStringLiteral("写出代码（按示例结构判定，不编译执行）")
                                     : QStringLiteral("用要点作答（关键词覆盖判分）"));
        edit->setFixedHeight(exercise.type == domain::ExerciseType::Coding ? 110 : 72);
        m_practiceAnswerLay->addWidget(edit);
        break;
    }
    }
}

QString StudySessionPage::buildPracticeResponseJson(bool *ok)
{
    if (ok)
        *ok = false;
    if (m_exerciseIndex < 0 || m_exerciseIndex >= m_exerciseList.size())
        return QString();
    const domain::Exercise &exercise = m_exerciseList.at(m_exerciseIndex);
    QJsonObject obj;
    switch (exercise.type)
    {
    case domain::ExerciseType::Single:
    case domain::ExerciseType::Judge:
    {
        QRadioButton *checked = nullptr;
        for (QRadioButton *radio : m_practiceAnswerHost->findChildren<QRadioButton *>())
        {
            if (radio->isChecked())
            {
                checked = radio;
                break;
            }
        }
        if (!checked)
        {
            setPracticeFeedback(exercise.type == domain::ExerciseType::Judge
                                    ? QStringLiteral("请先选择「正确」或「错误」。")
                                    : QStringLiteral("请先选择一个选项。"),
                                true);
            return QString();
        }
        if (exercise.type == domain::ExerciseType::Judge)
            obj.insert(QStringLiteral("value"), checked->property("answerValue").toBool());
        else
            obj.insert(QStringLiteral("options"),
                       QJsonArray{checked->property("optionIndex").toInt()});
        break;
    }
    case domain::ExerciseType::Multiple:
    {
        QJsonArray arr;
        const QList<QCheckBox *> checks = m_practiceAnswerHost->findChildren<QCheckBox *>();
        for (int i = 0; i < checks.size(); ++i)
        {
            if (checks.at(i)->isChecked())
                arr.append(checks.at(i)->property("optionIndex").toInt());
        }
        if (arr.isEmpty())
        {
            setPracticeFeedback(QStringLiteral("多选题请至少选择一项。"), true);
            return QString();
        }
        obj.insert(QStringLiteral("options"), arr);
        break;
    }
    case domain::ExerciseType::Blank:
    case domain::ExerciseType::ShortAnswer:
    {
        QString text;
        if (auto *lineEdit = m_practiceAnswerHost->findChild<QLineEdit *>(
                QStringLiteral("sessionPracticeText")))
        {
            text = lineEdit->text();
        }
        else if (auto *plainEdit = m_practiceAnswerHost->findChild<QPlainTextEdit *>(
                     QStringLiteral("sessionPracticeText")))
        {
            text = plainEdit->toPlainText();
        }
        if (text.trimmed().isEmpty())
        {
            setPracticeFeedback(QStringLiteral("请先填写答案。"), true);
            return QString();
        }
        obj.insert(QStringLiteral("text"), text.trimmed());
        break;
    }
    case domain::ExerciseType::Coding:
    {
        auto *edit = m_practiceAnswerHost->findChild<QPlainTextEdit *>(
            QStringLiteral("sessionPracticeText"));
        const QString code = edit ? edit->toPlainText() : QString();
        if (code.trimmed().isEmpty())
        {
            setPracticeFeedback(QStringLiteral("请先写出代码。"), true);
            return QString();
        }
        obj.insert(QStringLiteral("code"), code);
        break;
    }
    }
    if (ok)
        *ok = true;
    return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
}

void StudySessionPage::submitPractice()
{
    if (!m_exercises || m_exerciseIndex < 0 || m_exerciseIndex >= m_exerciseList.size())
        return;
    if (m_exerciseSubmitted)
        return;
    bool ok = false;
    const QString responseJson = buildPracticeResponseJson(&ok);
    if (!ok)
        return;

    const domain::Exercise &exercise = m_exerciseList.at(m_exerciseIndex);
    domain::ExerciseResult result;
    domain::LoopEvaluation eval;
    domain::AppError err;
    bool usedLoop = false;
    if (m_loop)
    {
        err = m_loop->recordAttempt(m_lessonId, exercise.id, responseJson,
                                    QDate::currentDate(), &result, &eval);
        usedLoop = err.isOk();
    }
    else
    {
        err = m_exercises->submitAnswer(exercise.id, responseJson, &result);
    }
    if (!err.isOk())
    {
        setPracticeFeedback(QStringLiteral("提交失败：%1").arg(err.userMessage()), true);
        return;
    }

    m_exerciseSubmitted = true;
    ++m_exerciseAnswered;
    if (result.correct)
        ++m_exerciseCorrect;

    QString msg;
    if (result.correct)
        msg = QStringLiteral("✓ 回答正确（%1 分）").arg(result.score);
    else if (result.partial)
        msg = QStringLiteral("部分正确（%1 分）").arg(result.score);
    else
        msg = QStringLiteral("回答错误（%1 分）").arg(result.score);
    if (!result.wrongReason.isEmpty())
        msg += QStringLiteral(" · 错因：%1").arg(result.wrongReason);
    if (!result.feedback.isEmpty())
        msg += QStringLiteral("\n%1").arg(result.feedback);
    if (!result.correctAnswerText.isEmpty())
        msg += QStringLiteral("\n参考答案：%1").arg(result.correctAnswerText);
    if (!result.explanation.isEmpty())
        msg += QStringLiteral("\n解析：%1").arg(result.explanation);
    if (!result.recommendedSections.isEmpty())
        msg += QStringLiteral("\n建议重学：%1").arg(result.recommendedSections.join(QStringLiteral("、")));
    if (usedLoop)
    {
        msg += QStringLiteral("\n课时状态：%1 · 掌握度 %2 · %3")
                   .arg(progressStatusLabel(eval.status))
                   .arg(static_cast<int>(qRound(eval.masteryScore)))
                   .arg(eval.reason);
        if (!m_paused && !m_completed && !m_session.title.isEmpty())
            m_metaLabel->setText(QStringLiteral("课程内容 · 预计 %1 分钟 · %2")
                                     .arg(m_session.estimatedMinutes)
                                     .arg(progressStatusLabel(eval.status)));
    }
    setPracticeFeedback(msg, !result.correct && !result.partial);

    m_practiceAnswerHost->setEnabled(false);
    m_practiceSubmit->setEnabled(false);
    m_practiceNext->setEnabled(m_exerciseIndex + 1 < m_exerciseList.size());
    m_practiceMeta->setText(QStringLiteral("%1 · 第 %2 / %3 题 · 已答 %4 题（答对 %5）")
                                .arg(domain::exerciseTypeLabel(exercise.type))
                                .arg(m_exerciseIndex + 1)
                                .arg(m_exerciseList.size())
                                .arg(m_exerciseAnswered)
                                .arg(m_exerciseCorrect));
}

void StudySessionPage::nextPractice()
{
    if (m_exerciseIndex + 1 >= m_exerciseList.size())
        return;
    ++m_exerciseIndex;
    renderPractice();
}

} // namespace presentation
} // namespace kf
