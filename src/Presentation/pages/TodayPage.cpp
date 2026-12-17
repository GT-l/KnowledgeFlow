#include "Presentation/pages/TodayPage.h"

#include <QComboBox>
#include <QDate>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QShowEvent>
#include <QSpinBox>
#include <QVBoxLayout>

#include "Application/LearningService.h"
#include "Application/PacingService.h"
#include "Application/StudyPlanService.h"
#include "Application/SubjectService.h"
#include "Domain/Subject.h"
#include "Presentation/Theme.h"

namespace kf
{
namespace presentation
{

namespace
{

QString taskLabel(const domain::DailyTask &task)
{
    QString type;
    switch (task.taskType)
    {
    case domain::TaskType::New:    type = QStringLiteral("新学"); break;
    case domain::TaskType::Review: type = QStringLiteral("复习"); break;
    case domain::TaskType::Quiz:   type = QStringLiteral("测试"); break;
    }
    QString status;
    switch (task.status)
    {
    case domain::TaskStatus::Pending:    status = QStringLiteral("待开始"); break;
    case domain::TaskStatus::InProgress: status = QStringLiteral("进行中"); break;
    case domain::TaskStatus::Completed:  status = QStringLiteral("已完成"); break;
    case domain::TaskStatus::Skipped:    status = QStringLiteral("已跳过"); break;
    }
    return QStringLiteral("%1 · %2 · 知识点 #%3 · 预计 %4 分钟 · %5")
        .arg(task.date.toString(QStringLiteral("MM-dd")), type)
        .arg(task.knowledgeId)
        .arg(task.estimatedMinutes)
        .arg(status);
}

} // namespace

TodayPage::TodayPage(application::SubjectService *subjects,
                     application::StudyPlanService *plans,
                     application::LearningService *learning,
                     application::PacingService *pacing,
                     QWidget *parent)
    : QWidget(parent)
    , m_subjects(subjects)
    , m_plans(plans)
    , m_learning(learning)
    , m_pacing(pacing)
{
    setObjectName(QStringLiteral("todayPage"));
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(24, 20, 24, 20);
    outer->setSpacing(12);

    auto *title = new QLabel(QStringLiteral("今日任务"), this);
    title->setFont(Theme::fontTitle());
    outer->addWidget(title);

    auto *hint = new QLabel(
        QStringLiteral("只显示今天的任务；开始学习会创建学习记录，完成时写入实际耗时，"
                       "放弃会删除未完成的记录并把任务退回待开始。"),
        this);
    hint->setFont(Theme::fontSecondary());
    hint->setWordWrap(true);
    outer->addWidget(hint);

    if (!m_subjects || !m_plans || !m_learning)
    {
        auto *unavailable = new QLabel(
            QStringLiteral("学习服务不可用：读不到本地数据，无法查看或完成今日任务。"), this);
        unavailable->setObjectName(QStringLiteral("todayUnavailable"));
        unavailable->setProperty("state", QStringLiteral("error"));
        unavailable->setWordWrap(true);
        unavailable->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::error().name()));
        outer->addWidget(unavailable);
        outer->addStretch(1);
        return;
    }

    auto *controls = new QWidget(this);
    auto *controlLayout = new QHBoxLayout(controls);
    controlLayout->setContentsMargins(0, 0, 0, 0);
    controlLayout->setSpacing(8);

    m_subjectCombo = new QComboBox(controls);
    m_subjectCombo->setObjectName(QStringLiteral("todaySubjectCombo"));
    controlLayout->addWidget(m_subjectCombo);

    m_planCombo = new QComboBox(controls);
    m_planCombo->setObjectName(QStringLiteral("todayPlanCombo"));
    controlLayout->addWidget(m_planCombo);

    m_minutesSpin = new QSpinBox(controls);
    m_minutesSpin->setObjectName(QStringLiteral("todayMinutesSpin"));
    m_minutesSpin->setRange(1, 480);
    m_minutesSpin->setValue(20);
    m_minutesSpin->setSuffix(QStringLiteral(" 分钟"));
    controlLayout->addWidget(m_minutesSpin);

    m_startButton = new QPushButton(QStringLiteral("开始学习"), controls);
    m_startButton->setObjectName(QStringLiteral("todayStartButton"));
    controlLayout->addWidget(m_startButton);

    m_completeButton = new QPushButton(QStringLiteral("完成"), controls);
    m_completeButton->setObjectName(QStringLiteral("todayCompleteButton"));
    controlLayout->addWidget(m_completeButton);

    m_abandonButton = new QPushButton(QStringLiteral("放弃"), controls);
    m_abandonButton->setObjectName(QStringLiteral("todayAbandonButton"));
    controlLayout->addWidget(m_abandonButton);

    controlLayout->addStretch(1);
    outer->addWidget(controls);

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setObjectName(QStringLiteral("todaySummary"));
    m_summaryLabel->setFont(Theme::fontSecondary());
    outer->addWidget(m_summaryLabel);

    m_pacingBanner = new QLabel(this);
    m_pacingBanner->setObjectName(QStringLiteral("todayPacingBanner"));
    m_pacingBanner->setFont(Theme::fontSecondary());
    m_pacingBanner->setWordWrap(true);
    m_pacingBanner->setVisible(false);
    outer->addWidget(m_pacingBanner);

    m_pacingApply = new QPushButton(this);
    m_pacingApply->setObjectName(QStringLiteral("todayPacingApply"));
    m_pacingApply->setVisible(false);
    outer->addWidget(m_pacingApply);

    m_noteLabel = new QLabel(this);
    m_noteLabel->setObjectName(QStringLiteral("todayNote"));
    m_noteLabel->setFont(Theme::fontSecondary());
    m_noteLabel->setWordWrap(true);
    outer->addWidget(m_noteLabel);

    m_taskList = new QListWidget(this);
    m_taskList->setObjectName(QStringLiteral("todayTaskList"));
    outer->addWidget(m_taskList, 1);

    connect(m_subjectCombo, &QComboBox::currentIndexChanged, this,
            [this](int) { reloadPlans(); });
    connect(m_planCombo, &QComboBox::currentIndexChanged, this,
            [this](int) { reloadTasks(); });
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
    setNote(QStringLiteral("已载入所选计划的今日任务：选中一条后点「开始学习」即可记录。"), false);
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
    m_taskList->clear();

    const qint64 planId = selectedPlanId();
    if (planId <= 0)
    {
        m_summaryLabel->setText(QStringLiteral("没有进行中的学习计划。"));
        setNote(QStringLiteral("先在「学习计划」页生成一个进行中的计划。"), false);
        reloadPacing();
        return;
    }

    QList<domain::DailyTask> tasks;
    const domain::AppError err = m_plans->listTodayTasks(planId, &tasks);
    if (!err.isOk())
    {
        setNote(QStringLiteral("读取今日任务失败：%1").arg(err.userMessage()), true);
        reloadPacing();
        return;
    }

    int completed = 0;
    int minutes = 0;
    for (const domain::DailyTask &task : tasks)
    {
        auto *item = new QListWidgetItem(taskLabel(task), m_taskList);
        item->setData(Qt::UserRole, task.id);
        item->setData(Qt::UserRole + 1, static_cast<int>(task.status));
        minutes += task.estimatedMinutes;
        if (task.status == domain::TaskStatus::Completed)
            ++completed;
    }

    m_summaryLabel->setText(
        tasks.isEmpty()
            ? QStringLiteral("今天没有安排任务（计划里今日无任务，或计划区间已过）。")
            : QStringLiteral("今日 %1 项任务 · 已完成 %2 项 · 预计共 %3 分钟")
                  .arg(tasks.size())
                  .arg(completed)
                  .arg(minutes));
    if (!tasks.isEmpty() && m_taskList->currentRow() < 0)
        m_taskList->setCurrentRow(0);

    reloadPacing();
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
    lines += assessment.explanation;
    if (!assessment.adjustment.splitSuggestions.isEmpty())
    {
        lines.append(QStringLiteral("有 %1 个知识点反复答错，建议拆成 ≤10 分钟的小段；"
                                    "是否拆分由你确认，系统不会自动改知识点。")
                         .arg(assessment.adjustment.splitSuggestions.size()));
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
    setNote(QStringLiteral("已开始（学习记录 #%1）。完成后填写实际耗时。").arg(recordId), false);
    reloadTasks();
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
