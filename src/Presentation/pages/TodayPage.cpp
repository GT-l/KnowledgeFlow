#include "Presentation/pages/TodayPage.h"

#include <QComboBox>
#include <QDate>
#include <QDebug>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QShowEvent>
#include <QSpinBox>
#include <QVBoxLayout>

#include "Application/KnowledgeService.h"
#include "Application/LearningContentService.h"
#include "Application/LearningService.h"
#include "Application/LessonGenerationJob.h"
#include "Application/PacingService.h"
#include "Application/StudyPlanService.h"
#include "Application/SubjectService.h"
#include "Domain/Knowledge.h"
#include "Domain/Subject.h"
#include "Infrastructure/LlmConfigStore.h"
#include "Presentation/Theme.h"
#include "Presentation/UiKit.h"
#include "Presentation/widgets/LearningContentPanel.h"

namespace kf
{
namespace presentation
{

namespace
{

QString taskTypeLabel(domain::TaskType type)
{
    switch (type)
    {
    case domain::TaskType::New:      return QStringLiteral("新学");
    case domain::TaskType::Practice: return QStringLiteral("练习");
    case domain::TaskType::Quiz:     return QStringLiteral("测试");
    case domain::TaskType::Review:   return QStringLiteral("复习");
    case domain::TaskType::Summary:  return QStringLiteral("总结");
    }
    return QStringLiteral("学习");
}

QString taskStatusLabel(domain::TaskStatus status)
{
    switch (status)
    {
    case domain::TaskStatus::Pending:    return QStringLiteral("待开始");
    case domain::TaskStatus::InProgress: return QStringLiteral("进行中");
    case domain::TaskStatus::Completed:  return QStringLiteral("已完成");
    case domain::TaskStatus::Skipped:    return QStringLiteral("已跳过");
    }
    return QString();
}

/// 任务条目：标题 + 预计时间（副信息带类型与状态）。
QWidget *makeTaskItemWidget(const QString &title, const QString &meta, QWidget *parent)
{
    auto *widget = new QWidget(parent);
    widget->setObjectName(QStringLiteral("taskItemWidget"));
    widget->setAttribute(Qt::WA_TranslucentBackground);
    auto *lay = new QVBoxLayout(widget);
    lay->setContentsMargins(12, 8, 12, 8);
    lay->setSpacing(2);

    auto *titleLabel = new QLabel(title, widget);
    titleLabel->setObjectName(QStringLiteral("taskItemTitle"));
    titleLabel->setWordWrap(true);
    auto *metaLabel = new QLabel(meta, widget);
    metaLabel->setObjectName(QStringLiteral("taskItemMeta"));
    lay->addWidget(titleLabel);
    lay->addWidget(metaLabel);
    return widget;
}

} // namespace

TodayPage::TodayPage(application::SubjectService *subjects,
                     application::StudyPlanService *plans,
                     application::LearningService *learning,
                     application::PacingService *pacing,
                     application::KnowledgeService *knowledge,
                     application::LearningContentService *content,
                     QWidget *parent)
    : QWidget(parent)
    , m_subjects(subjects)
    , m_plans(plans)
    , m_learning(learning)
    , m_pacing(pacing)
    , m_knowledge(knowledge)
    , m_content(content)
{
    setObjectName(QStringLiteral("todayPage"));
    auto *pageOuter = new QVBoxLayout(this);
    pageOuter->setContentsMargins(0, 0, 0, 0);
    pageOuter->setSpacing(0);
    // 内容放进滚动区：小窗口下任务列表、学习内容与操作按钮不会被压扁重叠。
    auto *scroll = new QScrollArea(this);
    scroll->setObjectName(QStringLiteral("todayScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->viewport()->setAutoFillBackground(false);
    pageOuter->addWidget(scroll);
    auto *pageContent = new QWidget(scroll);
    pageContent->setObjectName(QStringLiteral("todayContent"));
    scroll->setWidget(pageContent);

    auto *outer = new QVBoxLayout(pageContent);
    outer->setContentsMargins(Theme::pageMargins());
    outer->setSpacing(10);

    outer->addWidget(makeTitle(QStringLiteral("今日任务"), pageContent));
    outer->addWidget(makeSubtitle(
        QStringLiteral("任务以「标题 + 预计时间」列出；选中任务后，下方给出要学的「标题 / 内容 / 示例」。"),
        pageContent));

    if (!m_subjects || !m_plans || !m_learning)
    {
        auto *unavailable = new QLabel(
            QStringLiteral("学习服务不可用：读不到本地数据，无法查看或完成今日任务。"), pageContent);
        unavailable->setObjectName(QStringLiteral("todayUnavailable"));
        unavailable->setWordWrap(true);
        setState(unavailable, QStringLiteral("error"));
        outer->addWidget(unavailable);
        outer->addStretch(1);
        return;
    }

    // ---- 主题 / 计划选择 ----
    auto *controls = new QWidget(pageContent);
    auto *controlLayout = new FlowLayout(controls, 0, 8, 8);

    m_subjectCombo = new QComboBox(controls);
    m_subjectCombo->setObjectName(QStringLiteral("todaySubjectCombo"));
    m_subjectCombo->setMinimumWidth(150);
    controlLayout->addWidget(m_subjectCombo);

    m_planCombo = new QComboBox(controls);
    m_planCombo->setObjectName(QStringLiteral("todayPlanCombo"));
    m_planCombo->setMinimumWidth(230);
    controlLayout->addWidget(m_planCombo);

    outer->addWidget(controls);

    m_summaryLabel = new QLabel(pageContent);
    m_summaryLabel->setObjectName(QStringLiteral("todaySummary"));
    m_summaryLabel->setWordWrap(true);
    outer->addWidget(m_summaryLabel);

    // ---- 今日任务列表：标题 + 预计时间 ----
    m_taskList = new QListWidget(pageContent);
    m_taskList->setObjectName(QStringLiteral("todayTaskList"));
    styleListView(m_taskList);
    m_taskList->setMinimumHeight(92);
    m_taskList->setMaximumHeight(196);
    outer->addWidget(m_taskList);

    // ---- 当前学习内容：标题 / 内容 / 示例 ----
    m_contentPanel = new LearningContentPanel(pageContent);
    m_contentPanel->setMinimumHeight(260);
    outer->addWidget(m_contentPanel, 1);

    // ---- 学习状态评估（有评估才显示，样本不足时只给一行提示） ----
    m_pacingBanner = new QLabel(pageContent);
    m_pacingBanner->setObjectName(QStringLiteral("todayPacingBanner"));
    m_pacingBanner->setWordWrap(true);
    m_pacingBanner->setVisible(false);
    outer->addWidget(m_pacingBanner);

    m_pacingApply = new QPushButton(pageContent);
    m_pacingApply->setObjectName(QStringLiteral("todayPacingApply"));
    m_pacingApply->setCursor(Qt::PointingHandCursor);
    m_pacingApply->setVisible(false);
    outer->addWidget(m_pacingApply, 0, Qt::AlignLeft);

    // ---- 学习动作：已学分钟数 / 开始 / 完成 / 放弃 ----
    auto *actionRow = new QWidget(pageContent);
    auto *actionLayout = new FlowLayout(actionRow, 0, 8, 8);

    m_minutesSpin = new QSpinBox(actionRow);
    m_minutesSpin->setObjectName(QStringLiteral("todayMinutesSpin"));
    m_minutesSpin->setRange(1, 480);
    m_minutesSpin->setValue(20);
    m_minutesSpin->setSuffix(QStringLiteral(" 分钟"));
    m_minutesSpin->setToolTip(QStringLiteral("实际学习时长：完成任务时写入学习记录"));
    actionLayout->addWidget(m_minutesSpin);

    m_startButton = new QPushButton(QStringLiteral("开始学习"), actionRow);
    m_startButton->setObjectName(QStringLiteral("todayStartButton"));
    m_startButton->setCursor(Qt::PointingHandCursor);
    actionLayout->addWidget(m_startButton);

    m_completeButton = new QPushButton(QStringLiteral("完成"), actionRow);
    m_completeButton->setObjectName(QStringLiteral("todayCompleteButton"));
    m_completeButton->setCursor(Qt::PointingHandCursor);
    actionLayout->addWidget(m_completeButton);

    m_abandonButton = new QPushButton(QStringLiteral("放弃"), actionRow);
    m_abandonButton->setObjectName(QStringLiteral("todayAbandonButton"));
    m_abandonButton->setCursor(Qt::PointingHandCursor);
    actionLayout->addWidget(m_abandonButton);

    outer->addWidget(actionRow);

    m_noteLabel = new QLabel(pageContent);
    m_noteLabel->setObjectName(QStringLiteral("todayNote"));
    m_noteLabel->setWordWrap(true);
    outer->addWidget(m_noteLabel);

    connect(m_subjectCombo, &QComboBox::currentIndexChanged, this,
            [this](int) { reloadPlans(); });
    connect(m_planCombo, &QComboBox::currentIndexChanged, this,
            [this](int) { reloadTasks(); });
    connect(m_taskList, &QListWidget::currentItemChanged, this,
            [this](QListWidgetItem *current, QListWidgetItem *) {
                if (!current)
                {
                    m_currentTaskId = 0;
                    m_contentPanel->showEmpty(QStringLiteral("选择一个任务后，这里会显示要学的内容（标题 / 内容 / 示例）。"));
                    updateTaskActions();
                    return;
                }
                m_currentTaskId = current->data(Qt::UserRole).toLongLong();
                showContentForTask(m_currentTaskId);
                updateTaskActions();
            });
    connect(m_startButton, &QPushButton::clicked, this, &TodayPage::startSelectedTask);
    connect(m_completeButton, &QPushButton::clicked, this, &TodayPage::completeSelectedTask);
    connect(m_abandonButton, &QPushButton::clicked, this, &TodayPage::abandonSelectedTask);
    connect(m_pacingApply, &QPushButton::clicked, this, &TodayPage::applyPacing);

    reloadSubjects();
}

void TodayPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    reloadSubjects();
}

void TodayPage::focusPlan(qint64 subjectId, qint64 planId)
{
    if (!m_subjectCombo || !m_planCombo)
        return;

    // 先定位主题（reloadPlans 会随 currentIndexChanged 触发），再定位计划。
    const int sIdx = subjectId > 0 ? m_subjectCombo->findData(subjectId) : -1;
    if (sIdx >= 0 && sIdx != m_subjectCombo->currentIndex())
    {
        m_subjectCombo->setCurrentIndex(sIdx);
    }
    else
    {
        // 主题已经是目标项时不会触发 currentIndexChanged，手动重建计划列表。
        reloadPlans();
    }

    const int pIdx = planId > 0 ? m_planCombo->findData(planId) : -1;
    if (pIdx >= 0)
        m_planCombo->setCurrentIndex(pIdx);

    reloadTasks();
    if (m_taskList && m_taskList->count() > 0)
        m_taskList->setCurrentRow(0);
    updateTaskActions();
    setNote(QStringLiteral("已载入所选计划的今日任务：选中一条后点「开始学习」即可记录。"), false);
}

void TodayPage::focusToday()
{
    reloadSubjects();
    if (m_taskList && m_taskList->count() > 0)
    {
        m_taskList->setCurrentRow(0);
        showContentForTask(selectedTaskId());
    }
    updateTaskActions();
    raise();
}

qint64 TodayPage::selectedSubjectId() const
{
    if (!m_subjectCombo || m_subjectCombo->currentIndex() < 0)
        return 0;
    return m_subjectCombo->currentData().toLongLong();
}

qint64 TodayPage::selectedPlanId() const
{
    if (!m_planCombo || m_planCombo->currentIndex() < 0)
        return 0;
    return m_planCombo->currentData().toLongLong();
}

qint64 TodayPage::selectedTaskId() const
{
    if (!m_taskList || m_taskList->currentItem() == nullptr)
        return 0;
    return m_taskList->currentItem()->data(Qt::UserRole).toLongLong();
}

const domain::DailyTask *TodayPage::findTask(qint64 taskId) const
{
    for (const domain::DailyTask &task : m_tasks)
    {
        if (task.id == taskId)
            return &task;
    }
    return nullptr;
}

void TodayPage::reloadSubjects()
{
    if (!m_subjects || !m_subjectCombo)
        return;

    const qint64 keep = selectedSubjectId();
    m_subjectCombo->blockSignals(true);
    m_subjectCombo->clear();

    QList<domain::Subject> subjects;
    const domain::AppError err = m_subjects->list(&subjects);
    if (!err.isOk())
    {
        setNote(QStringLiteral("读取学习主题失败：%1").arg(err.userMessage()), true);
        m_subjectCombo->blockSignals(false);
        return;
    }
    for (const domain::Subject &subject : subjects)
        m_subjectCombo->addItem(subject.name, subject.id);

    const int index = m_subjectCombo->findData(keep);
    m_subjectCombo->setCurrentIndex(index >= 0 ? index : (subjects.isEmpty() ? -1 : 0));
    m_subjectCombo->blockSignals(false);

    reloadPlans();
}

void TodayPage::reloadPlans()
{
    if (!m_planCombo || !m_plans)
        return;

    const qint64 keep = selectedPlanId();
    m_planCombo->blockSignals(true);
    m_planCombo->clear();

    const qint64 subjectId = selectedSubjectId();
    if (subjectId > 0)
    {
        QList<domain::StudyPlan> plans;
        const domain::AppError err = m_plans->listBySubject(subjectId, &plans);
        if (!err.isOk())
        {
            setNote(QStringLiteral("读取学习计划失败：%1").arg(err.userMessage()), true);
            m_planCombo->blockSignals(false);
            return;
        }
        for (const domain::StudyPlan &plan : plans)
        {
            if (plan.status != domain::PlanStatus::Active)
                continue; // 已完成/已取消计划不参与今日任务
            m_planCombo->addItem(
                QStringLiteral("计划 #%1（%2 → %3）")
                    .arg(plan.id)
                    .arg(plan.startDate.toString(QStringLiteral("MM-dd")),
                         plan.endDate.toString(QStringLiteral("MM-dd"))),
                plan.id);
        }
    }

    const int index = m_planCombo->findData(keep);
    m_planCombo->setCurrentIndex(index >= 0 ? index : (m_planCombo->count() > 0 ? 0 : -1));
    m_planCombo->blockSignals(false);

    reloadTasks();
}

void TodayPage::reloadTasks()
{
    if (!m_taskList || !m_plans)
        return;
    m_taskList->blockSignals(true);
    m_taskList->clear();
    m_tasks.clear();

    const qint64 keepTaskId = m_currentTaskId;
    const qint64 planId = selectedPlanId();
    if (planId <= 0)
    {
        m_taskList->blockSignals(false);
        m_summaryLabel->setText(QStringLiteral("今天还没有可执行的计划。"));
        setNote(QStringLiteral("先到「学习计划」页生成一个进行中的计划，再回来开始今天的学习。"), false);
        m_contentPanel->showEmpty(QStringLiteral(
            "还没有学习计划：先到「学习计划」页生成计划，今日任务与学习内容会出现在这里。"));
        updateTaskActions();
        reloadPacing();
        return;
    }

    QList<domain::DailyTask> tasks;
    const domain::AppError err = m_plans->listTodayTasks(planId, &tasks);
    if (!err.isOk())
    {
        m_taskList->blockSignals(false);
        setNote(QStringLiteral("读取今日任务失败：%1").arg(err.userMessage()), true);
        m_contentPanel->showEmpty(QStringLiteral("读取今日任务失败，暂时无法显示学习内容。"));
        updateTaskActions();
        reloadPacing();
        return;
    }
    m_tasks = tasks;

    int completed = 0;
    int minutes = 0;
    int selectRow = -1;
    for (int i = 0; i < tasks.size(); ++i)
    {
        const domain::DailyTask &task = tasks.at(i);
        QString title;
        // E12-R-D：课程任务显示具体课时（课程）标题，而不是回退到知识点标题。
        if (task.lessonId > 0 && m_plans)
        {
            QString lessonTitle;
            if (m_plans->lessonTitleFor(task.lessonId, &lessonTitle).isOk()
                && !lessonTitle.trimmed().isEmpty())
                title = lessonTitle.trimmed();
        }
        if (title.isEmpty() && m_content)
        {
            if (!m_content->titleFor(task.knowledgeId, &title).isOk() || title.trimmed().isEmpty())
                title.clear();
        }
        if (title.trimmed().isEmpty() && m_knowledge)
        {
            domain::KnowledgeNode node;
            if (m_knowledge->find(task.knowledgeId, &node).isOk() && !node.name.trimmed().isEmpty())
                title = node.name.trimmed();
        }
        if (title.trimmed().isEmpty())
            title = QStringLiteral("知识点 #%1").arg(task.knowledgeId);

        const QString meta = QStringLiteral("%1 · 预计 %2 分钟 · %3")
                                 .arg(taskTypeLabel(task.taskType))
                                 .arg(task.estimatedMinutes)
                                 .arg(taskStatusLabel(task.status));

        auto *item = new QListWidgetItem(m_taskList);
        item->setData(Qt::UserRole, task.id);
        item->setData(Qt::UserRole + 1, static_cast<int>(task.status));
        item->setData(Qt::UserRole + 2, title);
        auto *widget = makeTaskItemWidget(title, meta, m_taskList);
        item->setSizeHint(widget->sizeHint());
        m_taskList->setItemWidget(item, widget);

        minutes += task.estimatedMinutes;
        if (task.status == domain::TaskStatus::Completed)
            ++completed;
        if (task.id == keepTaskId)
            selectRow = i;
    }

    m_summaryLabel->setText(
        tasks.isEmpty()
            ? QStringLiteral("今天没有安排任务（计划里今日无任务，或计划区间已过）。")
            : QStringLiteral("今日 %1 项任务 · 已完成 %2 项 · 预计共 %3 分钟")
                  .arg(tasks.size())
                  .arg(completed)
                  .arg(minutes));

    m_taskList->blockSignals(false);
    // 列表高度随任务条数收缩：1 个任务时不再留一大块空白；超过 3 条内部滚动。
    m_taskList->setVisible(!tasks.isEmpty());
    if (!tasks.isEmpty())
        m_taskList->setFixedHeight(qBound(70, tasks.size() * 58 + 12, 190));
    if (tasks.isEmpty())
    {
        m_currentTaskId = 0;
        m_contentPanel->showEmpty(QStringLiteral(
            "今天没有安排学习任务。可以到「学习计划」页调整计划，或先到首页生成知识体系。"));
        updateTaskActions();
    }
    else
    {
        if (selectRow < 0)
            selectRow = 0;
        m_taskList->setCurrentRow(selectRow);
        const qint64 currentId = selectedTaskId();
        m_currentTaskId = currentId;
        showContentForTask(currentId);
        updateTaskActions();
    }

    reloadPacing();
}

void TodayPage::showContentForTask(qint64 taskId)
{
    if (!m_contentPanel)
        return;
    const domain::DailyTask *task = findTask(taskId);
    if (!task)
    {
        m_contentPanel->showEmpty(QStringLiteral("选择一个任务后，这里会显示要学的内容（标题 / 内容 / 示例）。"));
        return;
    }

    domain::LearningContent content;
    bool loaded = false;
    if (m_content)
    {
        loaded = m_content->forKnowledge(task->knowledgeId, &content).isOk();
    }
    if (!loaded && m_knowledge)
    {
        domain::KnowledgeNode node;
        if (m_knowledge->find(task->knowledgeId, &node).isOk())
        {
            content = application::LearningContentService::compose(node, QString(), {}, {});
            loaded = !content.title.trimmed().isEmpty();
        }
    }
    if (!loaded)
    {
        m_contentPanel->showEmpty(
            QStringLiteral("这个任务还没有可显示的学习内容（未连接知识服务，或知识点已不存在）。"));
        return;
    }

    // 兼容角色（E12-R-B）：LessonGenerationJob 仅服务"旧主题/知识点排课"任务（task.lessonId==0），
    // 为无正文的知识点按需补一节微课；新课程由 GenerationOrchestrator 统一生成课时章节，绝不走这里。
    if (task->lessonId > 0)
        return;
    if (m_content && m_knowledge)
    {
        domain::KnowledgeNode node;
        const bool hasNode = m_knowledge->find(task->knowledgeId, &node).isOk();
        if (hasNode && !application::LearningContentService::hasLessonContent(node)
            && !m_lessonFailed.contains(task->knowledgeId))
        {
            if (!m_lessonJob)
            {
                m_lessonJob = new application::LessonGenerationJob(m_content, this);
                connect(m_lessonJob, &application::LessonGenerationJob::finished, this,
                        [this](qint64 knowledgeId, bool ok, const QString &message) {
                            if (!ok)
                            {
                                m_lessonFailed.insert(knowledgeId);
                                qWarning().noquote()
                                    << "lesson generation failed:" << knowledgeId << message;
                            }
                            if (m_currentTaskId > 0)
                                showContentForTask(m_currentTaskId);
                        });
            }
            if (infra::LlmConfigStore::makeEnhancer() != nullptr)
            {
                if (!m_lessonJob->isRunning())
                    m_lessonJob->start(task->knowledgeId);
                m_contentPanel->showGenerating(
                    content.title,
                    QStringLiteral("正在为「%1」生成完整微课（讲解 / 示例 / 常见误区 / 自测）…\n\n"
                                   "首次生成约需 10–40 秒，完成后会保存在本机，下次打开即可直接阅读。")
                        .arg(content.title));
                return;
            }
        }
    }
    m_contentPanel->setContent(content);
}

void TodayPage::updateTaskActions()
{
    const domain::DailyTask *task = findTask(selectedTaskId());
    const bool hasTask = task != nullptr;
    const bool isPending = hasTask && task->status == domain::TaskStatus::Pending;
    const bool isCompleted = hasTask && task->status == domain::TaskStatus::Completed;
    if (m_startButton)
        m_startButton->setEnabled(isPending);
    if (m_completeButton)
        m_completeButton->setEnabled(hasTask && !isCompleted);
    if (m_abandonButton)
        m_abandonButton->setEnabled(hasTask && !isCompleted);
}

void TodayPage::reloadPacing()
{
    if (!m_pacingBanner)
        return;
    m_pacingBanner->setVisible(false);
    if (m_pacingApply)
        m_pacingApply->setVisible(false);
    m_assessment = domain::PacingAssessment();
    if (!m_pacing)
        return;

    const qint64 subjectId = selectedSubjectId();
    if (subjectId <= 0)
        return;

    domain::PacingAssessment assessment;
    const domain::AppError err = m_pacing->preview(subjectId, QDate::currentDate(), &assessment);
    if (!err.isOk())
    {
        // 评估失败不得阻断学习流程：退回普通计划，只说明「暂不可用」。
        m_pacingBanner->setText(QStringLiteral("学习状态评估暂不可用：%1（今日任务照常显示）。")
                                    .arg(err.userMessage()));
        m_pacingBanner->setVisible(true);
        return;
    }
    m_assessment = assessment;

    QStringList lines;
    lines.append(QStringLiteral("学习状态：%1（置信度 %2%3）")
                     .arg(domain::pacingStateLabel(assessment.state))
                     .arg(QString::number(assessment.confidence, 'f', 2))
                     .arg(assessment.lowConfidence ? QStringLiteral("，仅供参考")
                                                   : QString()));
    if (assessment.lowConfidence)
    {
        // 样本不足时不铺开 S1–S7 的原始明细：只告诉用户「继续学，评估会更准」。
        lines.append(QStringLiteral("样本还少，暂不调整计划；继续完成几天任务后评估会更准确。"));
    }
    else
    {
        for (int i = 0; i < assessment.explanation.size() && i < 3; ++i)
            lines.append(assessment.explanation.at(i));
        if (!assessment.adjustment.splitSuggestions.isEmpty())
        {
            lines.append(QStringLiteral("有 %1 个知识点反复答错，建议拆成 ≤10 分钟的小段；"
                                        "是否拆分由你确认，系统不会自动改知识点。")
                             .arg(assessment.adjustment.splitSuggestions.size()));
        }
    }
    m_pacingBanner->setText(lines.join(QStringLiteral("\n")));
    m_pacingBanner->setVisible(true);

    if (assessment.adjustment.empty() || assessment.adjustment.dailyMinutesFactor >= 1.0)
        return;
    int minutes = 0;
    if (!m_pacing->suggestDailyMinutes(selectedPlanId(), assessment, &minutes).isOk()
        || minutes <= 0)
        return;
    m_pacingApply->setText(
        QStringLiteral("采纳建议：每日计划改为 %1 分钟（不影响已完成任务与历史记录）")
            .arg(minutes));
    m_pacingApply->setVisible(true);
}

void TodayPage::applyPacing()
{
    if (!m_pacing)
        return;
    const qint64 subjectId = selectedSubjectId();
    const qint64 planId = selectedPlanId();
    if (subjectId <= 0 || planId <= 0)
    {
        setNote(QStringLiteral("先选择主题与计划，再采纳建议。"), true);
        return;
    }

    domain::PacingAssessment assessment;
    const domain::AppError assessed = m_pacing->assess(subjectId, QDate::currentDate(),
                                                       &assessment);
    if (!assessed.isOk())
    {
        setNote(QStringLiteral("评估失败：%1").arg(assessed.userMessage()), true);
        return;
    }
    int minutes = 0;
    const domain::AppError applied = m_pacing->applyDailyMinutes(planId, assessment, &minutes);
    if (!applied.isOk())
    {
        setNote(QStringLiteral("采纳建议失败：%1").arg(applied.userMessage()), true);
        return;
    }
    setNote(QStringLiteral("已采纳：每日计划改为 %1 分钟（评估 #%2 已留痕；已完成任务与历史记录不动）。")
                .arg(minutes)
                .arg(assessment.id),
            false);
    reloadPacing();
}

void TodayPage::startSelectedTask()
{
    const qint64 taskId = selectedTaskId();
    if (!m_learning || taskId <= 0)
    {
        setNote(QStringLiteral("先选中一个任务。"), true);
        return;
    }
    qint64 recordId = 0;
    const domain::AppError err = m_learning->startTask(taskId, &recordId);
    if (!err.isOk())
    {
        setNote(QStringLiteral("开始学习失败：%1").arg(err.userMessage()), true);
        return;
    }
    setNote(QStringLiteral("已开始（学习记录 #%1）。先阅读下方的「标题 / 内容 / 示例」，学完后填写实际耗时并点「完成」。")
                .arg(recordId),
            false);
    // E12-F：课时任务直达独立学习会话（真实计时/笔记/16 项章节）。
    const domain::DailyTask *task = findTask(taskId);
    const qint64 lessonId = task ? task->lessonId : 0;
    reloadTasks();
    showContentForTask(selectedTaskId());
    if (lessonId > 0)
        emit requestOpenStudySession(lessonId);
}

qint64 TodayPage::firstTaskLessonId() const
{
    for (const domain::DailyTask &t : m_tasks)
    {
        if (t.status == domain::TaskStatus::Pending || t.status == domain::TaskStatus::InProgress)
        {
            if (t.lessonId > 0)
                return t.lessonId;
        }
    }
    return 0;
}

void TodayPage::completeSelectedTask()
{
    const qint64 taskId = selectedTaskId();
    if (!m_learning || taskId <= 0)
    {
        setNote(QStringLiteral("先选中一个任务。"), true);
        return;
    }
    const int seconds = m_minutesSpin->value() * 60;
    const domain::AppError err = m_learning->completeTask(taskId, seconds, QString());
    if (!err.isOk())
    {
        setNote(QStringLiteral("完成任务失败：%1").arg(err.userMessage()), true);
        return;
    }
    setNote(QStringLiteral("任务已完成，记录 %1 分钟。").arg(m_minutesSpin->value()), false);
    reloadTasks();
    showContentForTask(selectedTaskId());
}

void TodayPage::abandonSelectedTask()
{
    const qint64 taskId = selectedTaskId();
    if (!m_learning || taskId <= 0)
    {
        setNote(QStringLiteral("先选中一个任务。"), true);
        return;
    }
    const domain::AppError err = m_learning->abandonTask(taskId);
    if (!err.isOk())
    {
        setNote(QStringLiteral("放弃任务失败：%1").arg(err.userMessage()), true);
        return;
    }
    setNote(QStringLiteral("已放弃：记录已删除，任务回到待开始（已完成任务不可放弃）。"), false);
    reloadTasks();
    showContentForTask(selectedTaskId());
}

void TodayPage::setNote(const QString &text, bool isError)
{
    m_noteLabel->setText(text);
    m_noteLabel->setStyleSheet(isError
                                   ? QStringLiteral("color: %1;").arg(Theme::error().name())
                                   : QStringLiteral("color: %1;").arg(Theme::textSecondary().name()));
}

} // namespace presentation
} // namespace kf
