#include "Presentation/pages/StudySessionPage.h"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QLabel>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>

#include "Application/LessonProgressService.h"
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

StudySessionPage::StudySessionPage(application::LessonProgressService *progress, QWidget *parent)
    : QWidget(parent), m_service(progress)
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
    header->addWidget(m_titleLabel, 1);

    m_metaLabel = new QLabel(this);
    m_metaLabel->setObjectName(QStringLiteral("sessionMetaLabel"));
    m_metaLabel->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::textSecondary().name()));
    header->addWidget(m_metaLabel);

    m_timeLabel = new QLabel(QStringLiteral("已学 0 分 0 秒"), this);
    m_timeLabel->setObjectName(QStringLiteral("sessionTimeLabel"));
    header->addWidget(m_timeLabel);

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
    m_nextButton = new QPushButton(QStringLiteral("下一节"), this);
    m_nextButton->setObjectName(QStringLiteral("sessionNextButton"));
    m_nextButton->setCursor(Qt::PointingHandCursor);
    connect(m_nextButton, &QPushButton::clicked, this, [this]() {
        showSection(m_currentSection + 1);
    });
    nav->addWidget(m_nextButton);
    nav->addStretch(1);
    right->addLayout(nav);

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
    m_metaLabel->setText(QStringLiteral("课程内容 · 预计 %1 分钟 · %2")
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

    // 断点续学：恢复上次停留章节。
    int startIndex = qBound(0, record.lastPosition, m_sectionCount - 1);
    m_currentSection = -1;
    showSection(startIndex);
    updateTimeLabel();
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
    if (m_service && m_lessonId > 0)
        (void)m_service->setPosition(m_lessonId, clamped);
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
        m_metaLabel->setText(QStringLiteral("课程内容 · 预计 %1 分钟 · 已暂停")
                                 .arg(m_session.estimatedMinutes));
}

void StudySessionPage::resumeLearning()
{
    if (!m_paused)
        return;
    m_paused = false;
    m_clock.restart();
    m_pauseButton->setText(QStringLiteral("暂停"));
    if (m_metaLabel && !m_session.title.isEmpty())
        m_metaLabel->setText(QStringLiteral("课程内容 · 预计 %1 分钟 · 学习中")
                                 .arg(m_session.estimatedMinutes));
}

void StudySessionPage::completeLesson()
{
    if (!m_service || m_lessonId <= 0)
        return;
    flushSeconds();
    domain::LessonProgressRecord record;
    const domain::AppError err = m_service->complete(m_lessonId, &record);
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
    setMessage(QStringLiteral("已完成本课（累计 %1 分 %2 秒）。完成不等于掌握——接下来用练习和自测验证。")
                   .arg(record.accumulatedSeconds / 60)
                   .arg(record.accumulatedSeconds % 60),
               false);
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

} // namespace presentation
} // namespace kf
