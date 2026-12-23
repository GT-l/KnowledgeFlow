#include "Presentation/pages/PlanPage.h"

#include <QComboBox>
#include <QDateEdit>
#include <QDebug>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QShowEvent>
#include <QSpinBox>
#include <QVBoxLayout>

#include "Application/AdaptivePlanService.h"
#include "Application/KnowledgeService.h"
#include "Application/LearningContentService.h"
#include "Application/LessonGenerationJob.h"
#include "Application/StudyPlanService.h"
#include "Application/SubjectService.h"
#include "Domain/AdaptivePlan.h"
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
    return QString();
}

QString planStatusLabel(domain::PlanStatus status)
{
    switch (status)
    {
    case domain::PlanStatus::Active:    return QStringLiteral("进行中");
    case domain::PlanStatus::Finished:  return QStringLiteral("已完成");
    case domain::PlanStatus::Cancelled: return QStringLiteral("已取消");
    }
    return QString();
}

QString weekdayLabel(const QDate &date)
{
    static const char *const names[] = {"周一", "周二", "周三", "周四", "周五", "周六", "周日"};
    return QString::fromUtf8(names[qBound(1, date.dayOfWeek(), 7) - 1]);
}

/// 任务条目：标题 + 预计时间（副信息带日期、类型与状态）。
QWidget *makePlanTaskItemWidget(const QString &title, const QString &meta, QWidget *parent)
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

PlanPage::PlanPage(application::SubjectService *subjects,
                   application::StudyPlanService *plans,
                   application::AdaptivePlanService *adaptive,
                   application::KnowledgeService *knowledge,
                   application::LearningContentService *content,
                   QWidget *parent)
    : QWidget(parent)
    , m_subjects(subjects)
    , m_plans(plans)
    , m_adaptive(adaptive)
    , m_knowledge(knowledge)
    , m_content(content)
{
    setObjectName(QStringLiteral("planPage"));
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    // 页面内容较多（设置 + 计划列表 + 每日任务 + 任务详情），放进滚动区：
    // 960×600 最小窗口下也能滚动看全，不会把控件挤出可视区域。
    auto *scroll = new QScrollArea(this);
    scroll->setObjectName(QStringLiteral("planScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->viewport()->setAutoFillBackground(false);
    outer->addWidget(scroll);

    auto *contentWidget = new QWidget(scroll);
    contentWidget->setObjectName(QStringLiteral("planContent"));
    scroll->setWidget(contentWidget);

    auto *inner = new QVBoxLayout(contentWidget);
    inner->setContentsMargins(Theme::pageMargins());
    inner->setSpacing(12);

    inner->addWidget(makeTitle(QStringLiteral("学习计划"), contentWidget));
    inner->addWidget(makeSubtitle(
        QStringLiteral("按已确认知识点的重要性与预计时长排课；每天的任务以「标题 + 预计时间」列出，"
                       "选中任务可查看「标题 / 内容 / 示例」细节。"),
        contentWidget));

    if (!m_subjects || !m_plans)
    {
        auto *unavailable = new QLabel(
            QStringLiteral("计划服务不可用：读不到本地数据，无法生成或查看学习计划。"), contentWidget);
        unavailable->setObjectName(QStringLiteral("planUnavailable"));
        unavailable->setWordWrap(true);
        setState(unavailable, QStringLiteral("error"));
        inner->addWidget(unavailable);
        inner->addStretch(1);
        return;
    }

    // ---- 设置栏：自动折行，窄窗口不裁切控件 ----
    auto *controls = new QWidget(contentWidget);
    auto *controlLayout = new FlowLayout(controls, 0, 8, 8);

    m_subjectCombo = new QComboBox(controls);
    m_subjectCombo->setObjectName(QStringLiteral("planSubjectCombo"));
    m_subjectCombo->setMinimumWidth(130);
    controlLayout->addWidget(m_subjectCombo);

    m_startDate = new QDateEdit(QDate::currentDate(), controls);
    m_startDate->setObjectName(QStringLiteral("planStartDate"));
    m_startDate->setCalendarPopup(true);
    m_startDate->setDisplayFormat(QStringLiteral("yyyy-MM-dd"));
    m_startDate->setMinimumWidth(132);
    controlLayout->addWidget(m_startDate);

    m_daysSpin = new QSpinBox(controls);
    m_daysSpin->setObjectName(QStringLiteral("planDaysSpin"));
    m_daysSpin->setRange(1, 365);
    m_daysSpin->setValue(30);
    m_daysSpin->setSuffix(QStringLiteral(" 天"));
    m_daysSpin->setMinimumWidth(96);
    controlLayout->addWidget(m_daysSpin);

    m_minutesSpin = new QSpinBox(controls);
    m_minutesSpin->setObjectName(QStringLiteral("planMinutesSpin"));
    m_minutesSpin->setRange(5, 480);
    m_minutesSpin->setValue(45);
    m_minutesSpin->setSuffix(QStringLiteral(" 分/天"));
    m_minutesSpin->setMinimumWidth(112);
    controlLayout->addWidget(m_minutesSpin);

    m_reviewCombo = new QComboBox(controls);
    m_reviewCombo->setObjectName(QStringLiteral("planReviewCombo"));
    const int ratios[] = {0, 10, 20, 30, 40, 50};
    for (int ratio : ratios)
        m_reviewCombo->addItem(QStringLiteral("复习 %1%").arg(ratio), ratio);
    m_reviewCombo->setCurrentIndex(3);
    m_reviewCombo->setMinimumWidth(104);
    controlLayout->addWidget(m_reviewCombo);

    m_maxNewSpin = new QSpinBox(controls);
    m_maxNewSpin->setObjectName(QStringLiteral("planMaxNewSpin"));
    m_maxNewSpin->setRange(0, 50);
    m_maxNewSpin->setSuffix(QStringLiteral(" 个新知识/天"));
    m_maxNewSpin->setSpecialValueText(QStringLiteral("不限新知识数"));
    m_maxNewSpin->setMinimumWidth(140);
    controlLayout->addWidget(m_maxNewSpin);

    m_generateButton = new QPushButton(QStringLiteral("生成计划"), controls);
    m_generateButton->setObjectName(QStringLiteral("planGenerateButton"));
    m_generateButton->setCursor(Qt::PointingHandCursor);
    controlLayout->addWidget(m_generateButton);

    inner->addWidget(controls);

    // ---- 计划列表 + 动作（横向自动折行，避免竖排按钮把计划区撑得过高） ----
    m_planList = new QListWidget(contentWidget);
    m_planList->setObjectName(QStringLiteral("planList"));
    styleListView(m_planList);
    m_planList->setMaximumHeight(110);
    inner->addWidget(m_planList);

    auto *actions = new QWidget(contentWidget);
    auto *actionLayout = new FlowLayout(actions, 0, 8, 8);

    // 闭环入口：生成计划后从这里直达「今日任务」开始学习（此前完全没有下一步入口）。
    m_goStudyButton = new QPushButton(QStringLiteral("开始今天的学习 →"), actions);
    m_goStudyButton->setObjectName(QStringLiteral("planGoStudyButton"));
    m_goStudyButton->setCursor(Qt::PointingHandCursor);
    m_goStudyButton->setEnabled(false);
    m_goStudyButton->setToolTip(QStringLiteral("先生成一个计划，再到这里开始今天的学习"));
    actionLayout->addWidget(m_goStudyButton);

    m_regenerateButton = new QPushButton(QStringLiteral("重新生成"), actions);
    m_regenerateButton->setObjectName(QStringLiteral("planRegenerateButton"));
    m_regenerateButton->setCursor(Qt::PointingHandCursor);
    actionLayout->addWidget(m_regenerateButton);

    m_cancelButton = new QPushButton(QStringLiteral("取消计划"), actions);
    m_cancelButton->setObjectName(QStringLiteral("planCancelButton"));
    m_cancelButton->setCursor(Qt::PointingHandCursor);
    actionLayout->addWidget(m_cancelButton);

    m_deleteButton = new QPushButton(QStringLiteral("删除所选计划"), actions);
    m_deleteButton->setObjectName(QStringLiteral("planDeleteButton"));
    actionLayout->addWidget(m_deleteButton);

    m_deleteAllButton = new QPushButton(QStringLiteral("清空该主题全部计划"), actions);
    m_deleteAllButton->setObjectName(QStringLiteral("planDeleteAllButton"));
    actionLayout->addWidget(m_deleteAllButton);

    m_previewButton = new QPushButton(QStringLiteral("预览重排"), actions);
    m_previewButton->setObjectName(QStringLiteral("planPreviewButton"));
    m_previewButton->setCursor(Qt::PointingHandCursor);
    actionLayout->addWidget(m_previewButton);

    m_applyButton = new QPushButton(QStringLiteral("应用重排"), actions);
    m_applyButton->setObjectName(QStringLiteral("planApplyButton"));
    m_applyButton->setCursor(Qt::PointingHandCursor);
    actionLayout->addWidget(m_applyButton);

    if (!m_adaptive)
    {
        m_previewButton->setEnabled(false);
        m_applyButton->setEnabled(false);
        m_previewButton->setToolTip(QStringLiteral("自适应重排服务不可用"));
        m_applyButton->setToolTip(QStringLiteral("自适应重排服务不可用"));
    }

    inner->addWidget(actions);

    m_metricsLabel = new QLabel(contentWidget);
    m_metricsLabel->setObjectName(QStringLiteral("planMetrics"));
    m_metricsLabel->setWordWrap(true);
    inner->addWidget(m_metricsLabel);

    // E12-R-F：调整记录与原因（自适应重排 / 顺延 / 重新生成都在 plan_revisions 留痕）。
    m_revisionLabel = new QLabel(QStringLiteral("调整记录（原因）：暂无"), contentWidget);
    m_revisionLabel->setObjectName(QStringLiteral("planRevisionLabel"));
    m_revisionLabel->setWordWrap(true);
    m_revisionLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_revisionLabel->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::textSecondary().name()));
    inner->addWidget(m_revisionLabel);

    m_noteLabel = new QLabel(contentWidget);
    m_noteLabel->setObjectName(QStringLiteral("planNote"));
    m_noteLabel->setWordWrap(true);
    inner->addWidget(m_noteLabel);

    auto *taskHeader = new QLabel(QStringLiteral("每天的任务"), contentWidget);
    taskHeader->setObjectName(QStringLiteral("sectionTitle"));
    inner->addWidget(taskHeader);

    m_taskList = new QListWidget(contentWidget);
    m_taskList->setObjectName(QStringLiteral("planTaskList"));
    styleListView(m_taskList);
    m_taskList->setMinimumHeight(96);
    m_taskList->setMaximumHeight(200);
    inner->addWidget(m_taskList);

    m_contentPanel = new LearningContentPanel(contentWidget);
    m_contentPanel->setMinimumHeight(300);
    inner->addWidget(m_contentPanel, 1);

    connect(m_subjectCombo, &QComboBox::currentIndexChanged, this,
            [this](int) { reloadPlans(); });
    connect(m_taskList, &QListWidget::currentItemChanged, this,
            [this](QListWidgetItem *current, QListWidgetItem *) {
                if (!current)
                {
                    m_currentTaskId = 0;
                    m_contentPanel->showEmpty(QStringLiteral("选中一个任务后，这里会显示它的「标题 / 内容 / 示例」。"));
                    return;
                }
                m_currentTaskId = current->data(Qt::UserRole).toLongLong();
                showContentForTask(m_currentTaskId);
            });

    connect(m_generateButton, &QPushButton::clicked, this, [this] { generatePlan(false); });
    connect(m_regenerateButton, &QPushButton::clicked, this, [this] { generatePlan(true); });
    connect(m_cancelButton, &QPushButton::clicked, this, &PlanPage::cancelSelectedPlan);
    connect(m_deleteButton, &QPushButton::clicked, this, &PlanPage::deleteSelectedPlan);
    connect(m_deleteAllButton, &QPushButton::clicked, this, &PlanPage::deleteAllPlans);
    connect(m_goStudyButton, &QPushButton::clicked, this, &PlanPage::goStudy);
    connect(m_previewButton, &QPushButton::clicked, this, &PlanPage::previewAdaptive);
    connect(m_applyButton, &QPushButton::clicked, this, &PlanPage::applyAdaptive);
    connect(m_planList, &QListWidget::currentRowChanged, this, [this](int) {
        const qint64 planId = selectedPlanId();
        if (planId <= 0 || !m_plans)
            return;
        QList<domain::DailyTask> tasks;
        if (m_plans->listTasks(planId, &tasks).isOk())
            renderTasks(tasks, QStringLiteral("计划任务"));
        domain::StudyPlan plan;
        if (m_plans->find(planId, &plan).isOk())
        {
            m_daysSpin->setValue(static_cast<int>(plan.startDate.daysTo(plan.endDate)) + 1);
            m_minutesSpin->setValue(plan.dailyMinutes);
        }
        showRevisionHistory(planId);
    });

    reloadSubjects();
}

void PlanPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    reloadSubjects();
}

qint64 PlanPage::selectedSubjectId() const
{
    if (!m_subjectCombo || m_subjectCombo->currentIndex() < 0)
        return 0;
    return m_subjectCombo->currentData().toLongLong();
}

qint64 PlanPage::selectedPlanId() const
{
    if (!m_planList || m_planList->currentItem() == nullptr)
        return 0;
    return m_planList->currentItem()->data(Qt::UserRole).toLongLong();
}

void PlanPage::reloadSubjects()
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

void PlanPage::reloadPlans()
{
    if (!m_planList || !m_plans)
        return;
    m_planList->blockSignals(true);
    m_planList->clear();

    const qint64 subjectId = selectedSubjectId();
    if (subjectId <= 0)
    {
        m_planList->blockSignals(false);
        setNote(QStringLiteral("还没有学习主题：先到「学习主题」创建主题，或回首页输入主题生成知识体系。"), false);
        m_taskList->clear();
        m_tasks.clear();
        m_contentPanel->showEmpty(QStringLiteral("还没有学习计划，暂时没有任务细节。"));
        return;
    }

    QList<domain::StudyPlan> plans;
    const domain::AppError err = m_plans->listBySubject(subjectId, &plans);
    if (!err.isOk())
    {
        m_planList->blockSignals(false);
        setNote(QStringLiteral("读取学习计划失败：%1").arg(err.userMessage()), true);
        return;
    }
    for (const domain::StudyPlan &plan : plans)
    {
        auto *item = new QListWidgetItem(
            QStringLiteral("#%1 %2 → %3 · %4 分/天 · %5")
                .arg(plan.id)
                .arg(plan.startDate.toString(QStringLiteral("MM-dd")),
                     plan.endDate.toString(QStringLiteral("MM-dd")))
                .arg(plan.dailyMinutes)
                .arg(planStatusLabel(plan.status)),
            m_planList);
        item->setData(Qt::UserRole, plan.id);
    }
    m_planList->blockSignals(false);
    m_planList->setVisible(!plans.isEmpty());
    if (!plans.isEmpty())
        m_planList->setFixedHeight(qBound(48, plans.size() * 32 + 14, 110));
    // 有可学习（active）计划时开放「开始今天的学习」入口。
    bool hasActive = false;
    for (const domain::StudyPlan &plan : plans)
    {
        if (plan.status == domain::PlanStatus::Active)
        {
            hasActive = true;
            break;
        }
    }
    if (m_goStudyButton)
        m_goStudyButton->setEnabled(hasActive);
    if (plans.isEmpty())
    {
        setNote(QStringLiteral("该主题还没有学习计划。设置天数与每日时长后点「生成计划」。"), false);
        m_taskList->clear();
        m_tasks.clear();
        m_contentPanel->showEmpty(QStringLiteral("生成计划后，这里会显示每天的任务与「标题 / 内容 / 示例」。"));
    }
    else if (m_planList->currentRow() < 0)
    {
        m_planList->setCurrentRow(0);
    }
    else
    {
        const qint64 planId = selectedPlanId();
        QList<domain::DailyTask> tasks;
        if (planId > 0 && m_plans->listTasks(planId, &tasks).isOk())
            renderTasks(tasks, QStringLiteral("计划任务"));
    }
}

bool PlanPage::generateForSubject(qint64 subjectId, bool createPlan)
{
    if (!m_subjects || !m_plans || subjectId <= 0)
        return false;
    // 先刷新主题下拉框再选中目标主题（一步式发现刚创建的主题可能还没进列表）。
    reloadSubjects();
    if (!m_subjectCombo)
        return false;
    const int idx = m_subjectCombo->findData(subjectId);
    if (idx < 0)
    {
        setNote(QStringLiteral("找不到刚生成知识体系的主题，请在下拉框里手动选择后重试。"), true);
        return false;
    }
    m_subjectCombo->setCurrentIndex(idx);
    if (createPlan)
        generatePlan(false);
    return true;
}

void PlanPage::generatePlan(bool regenerate)
{
    if (!m_plans)
        return;

    const qint64 subjectId = selectedSubjectId();
    const qint64 existingPlan = regenerate ? selectedPlanId() : 0;
    if (regenerate && existingPlan <= 0)
    {
        setNote(QStringLiteral("先在列表里选一个计划，再点「重新生成」。"), true);
        return;
    }
    if (subjectId <= 0)
    {
        setNote(QStringLiteral("还没有可用的学习主题。"), true);
        return;
    }

    domain::PlanConfig config;
    config.subjectId = subjectId;
    config.startDate = m_startDate->date();
    config.days = m_daysSpin->value();
    config.dailyMinutes = m_minutesSpin->value();
    config.reviewRatio = m_reviewCombo->currentData().toInt() / 100.0;
    config.maxNewPerDay = m_maxNewSpin->value();

    domain::PlanGenerationResult result;
    // 重新生成必须带上界面上的新设置：旧入口只读回计划旧值，改天数/时长再点重新生成毫无变化。
    const domain::AppError err = regenerate ? m_plans->regenerate(existingPlan, config, &result)
                                            : m_plans->generate(config, &result);
    if (!err.isOk())
    {
        setNote(QStringLiteral("%1失败：%2").arg(regenerate ? QStringLiteral("重新生成")
                                                           : QStringLiteral("生成计划"),
                                                 err.userMessage()),
                true);
        return;
    }

    renderResult(result);
    reloadPlans();

    if (result.planId > 0)
    {
        for (int i = 0; i < m_planList->count(); ++i)
        {
            if (m_planList->item(i)->data(Qt::UserRole).toLongLong() == result.planId)
            {
                if (m_planList->currentRow() != i)
                    m_planList->setCurrentRow(i);
                break;
            }
        }
    }
}

void PlanPage::cancelSelectedPlan()
{
    const qint64 planId = selectedPlanId();
    if (!m_plans || planId <= 0)
    {
        setNote(QStringLiteral("先在列表里选一个计划。"), true);
        return;
    }
    const domain::AppError err = m_plans->cancelPlan(planId);
    if (!err.isOk())
    {
        setNote(QStringLiteral("取消计划失败：%1").arg(err.userMessage()), true);
        return;
    }
    setNote(QStringLiteral("计划 #%1 已取消（已完成的学习记录不会删除）。").arg(planId), false);
    reloadPlans();
}

void PlanPage::deleteSelectedPlan()
{
    const qint64 planId = selectedPlanId();
    if (!m_plans || planId <= 0)
    {
        setNote(QStringLiteral("先在列表里选一个计划，再点「删除所选计划」。"), true);
        return;
    }

    auto *dialog = new QMessageBox(QMessageBox::Question,
                                   QStringLiteral("删除计划"),
                                   QStringLiteral("确定删除计划 #%1 吗？\n\n"
                                                  "将同时删除该计划下未完成的任务；"
                                                  "已完成任务的学习记录会保留。此操作不可撤销。")
                                       .arg(planId),
                                   QMessageBox::Yes | QMessageBox::No, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    if (dialog->exec() != QMessageBox::Yes)
        return;

    const domain::AppError err = m_plans->deletePlan(planId);
    if (!err.isOk())
    {
        setNote(QStringLiteral("删除计划失败：%1").arg(err.userMessage()), true);
        return;
    }
    setNote(QStringLiteral("计划 #%1 及其未完成任务已删除；已完成学习记录保留。").arg(planId),
            false);
    m_taskList->clear();
    m_metricsLabel->clear();
    reloadPlans();
}

void PlanPage::deleteAllPlans()
{
    const qint64 subjectId = selectedSubjectId();
    if (!m_plans || subjectId <= 0)
    {
        setNote(QStringLiteral("先选择一个学习主题，再清空它的计划。"), true);
        return;
    }

    auto *dialog = new QMessageBox(QMessageBox::Warning,
                                   QStringLiteral("清空全部计划"),
                                   QStringLiteral("确定删除当前主题下的全部学习计划吗？\n\n"
                                                  "将同时删除这些计划下未完成的任务；"
                                                  "已完成任务的学习记录会保留。此操作不可撤销。"),
                                   QMessageBox::Yes | QMessageBox::No, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    if (dialog->exec() != QMessageBox::Yes)
        return;

    int deleted = 0;
    const domain::AppError err = m_plans->deleteAllForSubject(subjectId, &deleted);
    if (!err.isOk())
    {
        setNote(QStringLiteral("清空计划失败：%1").arg(err.userMessage()), true);
        return;
    }
    setNote(QStringLiteral("已清空该主题下 %1 个计划；已完成学习记录保留。").arg(deleted), false);
    m_taskList->clear();
    m_metricsLabel->clear();
    reloadPlans();
}

void PlanPage::goStudy()
{
    const qint64 subjectId = selectedSubjectId();
    const qint64 planId = selectedPlanId();
    if (planId <= 0)
    {
        setNote(QStringLiteral("先在列表里选一个计划，再开始学习。"), true);
        return;
    }
    emit requestStartLearning(subjectId, planId);
}

void PlanPage::renderResult(const domain::PlanGenerationResult &result)
{
    if (!result.errorMessage.isEmpty())
    {
        setNote(QStringLiteral("未生成任务：该主题还没有已确认的知识点。请先在「知识体系」页确认候选知识点，或直接回首页重新生成一次知识体系。"),
                true);
        m_metricsLabel->setText(QStringLiteral("⚠ 没有可排课的知识点"));
        m_taskList->clear();
        m_tasks.clear();
        m_contentPanel->showEmpty(QStringLiteral("没有可排课的知识点，暂时没有任务细节。"));
        return;
    }

    QString metrics = QStringLiteral("计划 #%1：已排 %2 项，未排 %3 项")
                          .arg(result.planId)
                          .arg(result.scheduledCount)
                          .arg(result.skippedCount);
    if (result.preservedCompletedCount > 0)
        metrics += QStringLiteral("，保留已完成 %1 项").arg(result.preservedCompletedCount);
    if (result.hasOverload)
    {
        QStringList dates;
        for (const QDate &date : result.overloadedDates)
            dates.append(date.toString(QStringLiteral("MM-dd")));
        metrics += QStringLiteral("；超载日期：%1").arg(dates.join(QStringLiteral("、")));
    }
    else
    {
        metrics += QStringLiteral("；无超载日期");
    }
    if (result.skippedCount > 0)
    {
        metrics += QStringLiteral("。按当前设置无法在给定区间内排完：预计延长 %1 天，"
                                  "或不延长则需 %2 分钟/天。")
                       .arg(result.extendedDays)
                       .arg(result.dailyMinutesNeeded);
    }
    m_metricsLabel->setText(metrics);
    setNote(QStringLiteral("✓ 计划已生成并保存：下方任务按「标题 + 预计时间」列出，点击任一任务可查看「标题 / 内容 / 示例」；点「开始今天的学习 →」直接进入今日学习。已完成任务不会被覆盖。"), false);

    if (result.tasks.isEmpty())
    {
        m_taskList->clear();
        m_tasks.clear();
        m_contentPanel->showEmpty(QStringLiteral("本次没有生成任务。"));
    }
    else
    {
        renderTasks(result.tasks, QStringLiteral("本次生成的任务"));
    }
}

QString PlanPage::taskTitle(const domain::DailyTask &task) const
{
    QString title;
    // E12-R-D：课程任务显示具体课时（课程）标题，而不是知识点标题。
    if (task.lessonId > 0 && m_plans)
    {
        QString lessonTitle;
        if (m_plans->lessonTitleFor(task.lessonId, &lessonTitle).isOk()
            && !lessonTitle.trimmed().isEmpty())
            return lessonTitle.trimmed();
    }
    if (m_content)
    {
        if (m_content->titleFor(task.knowledgeId, &title).isOk() && !title.trimmed().isEmpty())
            return title.trimmed();
    }
    if (m_knowledge)
    {
        domain::KnowledgeNode node;
        if (m_knowledge->find(task.knowledgeId, &node).isOk() && !node.name.trimmed().isEmpty())
            return node.name.trimmed();
    }
    return QStringLiteral("知识点 #%1").arg(task.knowledgeId);
}

void PlanPage::renderTasks(const QList<domain::DailyTask> &tasks, const QString &title)
{
    m_taskList->blockSignals(true);
    m_taskList->clear();
    m_taskList->setToolTip(title);
    m_tasks = tasks;
    const qint64 keepTaskId = m_currentTaskId;
    int selectRow = -1;
    for (int i = 0; i < tasks.size(); ++i)
    {
        const domain::DailyTask &task = tasks.at(i);
        const QString name = taskTitle(task);
        const QString meta = QStringLiteral("%1 %2 · %3 · 预计 %4 分钟 · %5%6")
                                 .arg(task.date.toString(QStringLiteral("MM-dd")), weekdayLabel(task.date),
                                      taskTypeLabel(task.taskType))
                                 .arg(task.estimatedMinutes)
                                 .arg(taskStatusLabel(task.status),
                                      task.lockedByUser ? QStringLiteral(" · 已锁定") : QString());
        auto *item = new QListWidgetItem(m_taskList);
        item->setData(Qt::UserRole, task.id);
        item->setData(Qt::UserRole + 1, name);
        auto *widget = makePlanTaskItemWidget(name, meta, m_taskList);
        item->setSizeHint(widget->sizeHint());
        m_taskList->setItemWidget(item, widget);
        if (task.id == keepTaskId)
            selectRow = i;
    }
    m_taskList->blockSignals(false);
    m_taskList->setVisible(!tasks.isEmpty());
    if (!tasks.isEmpty())
        m_taskList->setFixedHeight(qBound(76, tasks.size() * 58 + 12, 200));

    if (tasks.isEmpty())
    {
        m_currentTaskId = 0;
        m_contentPanel->showEmpty(QStringLiteral("这个计划还没有任务。"));
        return;
    }
    if (selectRow < 0)
        selectRow = 0;
    m_taskList->setCurrentRow(selectRow);
    const qint64 currentId = m_taskList->currentItem()
                                 ? m_taskList->currentItem()->data(Qt::UserRole).toLongLong()
                                 : 0;
    m_currentTaskId = currentId;
    showContentForTask(currentId);
}

void PlanPage::showContentForTask(qint64 taskId)
{
    if (!m_contentPanel)
        return;
    const domain::DailyTask *task = nullptr;
    for (const domain::DailyTask &t : m_tasks)
    {
        if (t.id == taskId)
        {
            task = &t;
            break;
        }
    }
    if (!task)
    {
        m_contentPanel->showEmpty(QStringLiteral("选中一个任务后，这里会显示它的「标题 / 内容 / 示例」。"));
        return;
    }

    domain::LearningContent content;
    bool loaded = false;
    if (m_content)
        loaded = m_content->forKnowledge(task->knowledgeId, &content).isOk();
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
        m_contentPanel->showEmpty(QStringLiteral("这个任务还没有可显示的学习内容。"));
        return;
    }

    // 兼容角色（E12-R-B）：LessonGenerationJob 仅服务"旧主题/知识点排课"任务（task.lessonId==0），
    // 为无正文的知识点按需补一节微课；新课程由 GenerationOrchestrator 统一生成课时章节，绝不走这里。
    if (task->lessonId > 0)
    {
        // 课时任务由独立学习会话承载，不在旧三栏面板补微课，避免两套内容生成系统并存。
        return;
    }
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

void PlanPage::previewAdaptive()
{
    const qint64 planId = selectedPlanId();
    if (!m_adaptive || planId <= 0)
    {
        setNote(QStringLiteral("先在列表里选一个计划，再预览重排。"), true);
        return;
    }
    domain::AdaptivePlanResult result;
    const domain::AppError err = m_adaptive->preview(planId, domain::AdaptivePlanOptions(), &result);
    if (!err.isOk())
    {
        setNote(QStringLiteral("预览重排失败：%1").arg(err.userMessage()), true);
        return;
    }
    setNote(QStringLiteral("重排预览（未写入）：新增 %1 / 移除 %2 / 改期 %3 / 保留已完成 %4 / "
                           "保留锁定 %5；新学排不下 %6 项，复习排不下 %7 项。")
                .arg(result.diff.added)
                .arg(result.diff.removed)
                .arg(result.diff.moved)
                .arg(result.diff.keptCompleted)
                .arg(result.diff.keptLocked)
                .arg(result.unscheduledNew)
                .arg(result.unscheduledReviews),
            false);
}

void PlanPage::showRevisionHistory(qint64 planId)
{
    if (!m_revisionLabel)
        return;
    if (!m_adaptive || planId <= 0)
    {
        m_revisionLabel->setText(QStringLiteral("调整记录（原因）：暂无"));
        return;
    }
    QList<domain::PlanRevision> revisions;
    if (!m_adaptive->listRevisions(planId, &revisions).isOk() || revisions.isEmpty())
    {
        m_revisionLabel->setText(QStringLiteral("调整记录（原因）：暂无（首次生成或尚未调整）"));
        return;
    }
    QStringList lines;
    for (int i = 0; i < revisions.size() && i < 3; ++i)
    {
        const domain::PlanRevision &rev = revisions.at(i);
        QString when = rev.createdAt;
        if (when.size() >= 16)
            when = when.mid(5, 11).replace(QLatin1Char('T'), QLatin1Char(' '));
        lines << QStringLiteral("#%1 %2 %3").arg(rev.id).arg(when, rev.summary);
    }
    if (revisions.size() > 3)
        lines << QStringLiteral("…共 %1 条记录").arg(revisions.size());
    m_revisionLabel->setText(QStringLiteral("调整记录（原因）：\n· %1")
                                 .arg(lines.join(QStringLiteral("\n· "))));
}

void PlanPage::applyAdaptive()
{
    const qint64 planId = selectedPlanId();
    if (!m_adaptive || planId <= 0)
    {
        setNote(QStringLiteral("先在列表里选一个计划，再应用重排。"), true);
        return;
    }
    domain::AdaptivePlanResult result;
    qint64 revisionId = 0;
    const domain::AppError err =
        m_adaptive->apply(planId, domain::AdaptivePlanOptions(), &result, &revisionId);
    if (!err.isOk())
    {
        setNote(QStringLiteral("应用重排失败：%1").arg(err.userMessage()), true);
        return;
    }
    setNote(QStringLiteral("重排已应用（版本 #%1）：新增 %2 / 移除 %3 / 改期 %4，"
                           "已完成与锁定任务均保留。%5")
                .arg(revisionId)
                .arg(result.diff.added)
                .arg(result.diff.removed)
                .arg(result.diff.moved)
                .arg(result.summary.isEmpty() ? QString()
                                              : QStringLiteral("原因：%1").arg(result.summary)),
            false);
    reloadPlans();
    showRevisionHistory(planId);
}

void PlanPage::setNote(const QString &text, bool isError)
{
    m_noteLabel->setText(text);
    m_noteLabel->setStyleSheet(isError
                                   ? QStringLiteral("color: %1;").arg(Theme::error().name())
                                   : QStringLiteral("color: %1;").arg(Theme::textSecondary().name()));
}

} // namespace presentation
} // namespace kf
