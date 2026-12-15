#include "Presentation/pages/LearningPathPage.h"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSet>
#include <QShowEvent>
#include <QVBoxLayout>

#include "Application/KnowledgeService.h"
#include "Application/LearningPathService.h"
#include "Application/SubjectService.h"
#include "Domain/Knowledge.h"
#include "Domain/Subject.h"
#include "Presentation/Theme.h"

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

QString stepRowText(const domain::PathStep &step)
{
    QString text = QStringLiteral("%1. %2 [%3] · 约 %4 分钟 · 掌握度 %5")
                       .arg(step.order)
                       .arg(step.name)
                       .arg(domain::pathStepReasonLabel(step.reason))
                       .arg(step.estimatedMinutes)
                       .arg(QString::number(step.mastery, 'f', 2));
    if (step.masteryUncertain)
        text += QStringLiteral("（不确定）");
    if (step.skip)
        text += QStringLiteral(" · 不排入学习");
    if (!step.explain.isEmpty())
        text += QStringLiteral("\n    %1").arg(step.explain);
    return text;
}

QString savedRowText(const domain::LearningPath &path)
{
    const QString state = path.status == domain::PathStatus::Revoked
                              ? QStringLiteral("已撤销")
                              : QStringLiteral("进行中");
    QString text = QStringLiteral("#%1 [%2] %3 · %4 步 · %5")
                       .arg(path.id)
                       .arg(state)
                       .arg(path.name)
                       .arg(path.stepCount)
                       .arg(path.createdAt);
    if (!path.summary.isEmpty())
        text += QStringLiteral("\n    %1").arg(path.summary);
    return text;
}

} // namespace

LearningPathPage::LearningPathPage(application::LearningPathService *paths,
                                   application::SubjectService *subjects,
                                   application::KnowledgeService *knowledge,
                                   QWidget *parent)
    : QWidget(parent)
    , m_paths(paths)
    , m_subjects(subjects)
    , m_knowledge(knowledge)
{
    setObjectName(QStringLiteral("learningPathPage"));
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(24, 20, 24, 20);
    outer->setSpacing(10);

    auto *title = new QLabel(QStringLiteral("学习路径"), this);
    title->setFont(Theme::fontTitle());
    outer->addWidget(title);

    auto *hint = new QLabel(
        QStringLiteral("选目标 → 沿已确认依赖补齐前置 → 跳过已掌握 → 按拓扑序排出一条学习路线。"
                       "预览只计算不保存；保存后是生成时的快照，知识点改名或依赖变化不会自动更新。"
                       "依赖环会如实阻断并提示先去「知识依赖图」修复；只有已确认知识点进入路径。"),
        this);
    hint->setFont(Theme::fontSecondary());
    hint->setWordWrap(true);
    outer->addWidget(hint);

    if (!m_paths || !m_subjects || !m_knowledge)
    {
        auto *unavailable = new QLabel(
            QStringLiteral("学习路径服务不可用：读不到本地数据，无法生成或查看学习路径。"), this);
        unavailable->setObjectName(QStringLiteral("pathUnavailable"));
        unavailable->setProperty("state", QStringLiteral("error"));
        unavailable->setWordWrap(true);
        unavailable->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::error().name()));
        outer->addWidget(unavailable);
        outer->addStretch(1);
        return;
    }

    // ---- 主题与参数 ----
    auto *controls = new QWidget(this);
    auto *controlLayout = new QHBoxLayout(controls);
    controlLayout->setContentsMargins(0, 0, 0, 0);
    controlLayout->setSpacing(8);

    m_subjectCombo = new QComboBox(controls);
    m_subjectCombo->setObjectName(QStringLiteral("pathSubjectCombo"));
    controlLayout->addWidget(m_subjectCombo);

    m_prereqCheck = new QCheckBox(QStringLiteral("补齐前置"), controls);
    m_prereqCheck->setObjectName(QStringLiteral("pathPrereqCheck"));
    m_prereqCheck->setChecked(true);
    m_prereqCheck->setToolTip(
        QStringLiteral("沿严格依赖把目标所缺的前置知识点一并排进路径；取消后只排目标本身。"));
    controlLayout->addWidget(m_prereqCheck);

    m_nameEdit = new QLineEdit(controls);
    m_nameEdit->setObjectName(QStringLiteral("pathNameEdit"));
    m_nameEdit->setPlaceholderText(QStringLiteral("路径名称（可留空，默认「学习路径」）"));
    controlLayout->addWidget(m_nameEdit, 1);

    m_refreshButton = new QPushButton(QStringLiteral("刷新"), controls);
    m_refreshButton->setObjectName(QStringLiteral("pathRefreshButton"));
    controlLayout->addWidget(m_refreshButton);
    outer->addWidget(controls);

    // ---- 目标知识点（仅已确认） ----
    auto *targetLabel = new QLabel(
        QStringLiteral("目标知识点（勾选一个或多个；仅列出本主题已确认的知识点）"), this);
    targetLabel->setFont(Theme::fontSecondary());
    outer->addWidget(targetLabel);

    m_targetList = new QListWidget(this);
    m_targetList->setObjectName(QStringLiteral("pathTargetList"));
    m_targetList->setMaximumHeight(140);
    outer->addWidget(m_targetList);

    auto *actionRow = new QWidget(this);
    auto *actionLayout = new QHBoxLayout(actionRow);
    actionLayout->setContentsMargins(0, 0, 0, 0);
    actionLayout->setSpacing(8);
    m_previewButton = new QPushButton(QStringLiteral("预览路径"), actionRow);
    m_previewButton->setObjectName(QStringLiteral("pathPreviewButton"));
    actionLayout->addWidget(m_previewButton);
    m_applyButton = new QPushButton(QStringLiteral("应用并保存"), actionRow);
    m_applyButton->setObjectName(QStringLiteral("pathApplyButton"));
    actionLayout->addWidget(m_applyButton);
    actionLayout->addStretch(1);
    outer->addWidget(actionRow);

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setObjectName(QStringLiteral("pathSummary"));
    m_summaryLabel->setFont(Theme::fontSecondary());
    m_summaryLabel->setWordWrap(true);
    m_summaryLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    outer->addWidget(m_summaryLabel);

    m_stepList = new QListWidget(this);
    m_stepList->setObjectName(QStringLiteral("pathStepList"));
    m_stepList->setWordWrap(true);
    outer->addWidget(m_stepList, 1);

    m_notesLabel = new QLabel(this);
    m_notesLabel->setObjectName(QStringLiteral("pathNotes"));
    m_notesLabel->setFont(Theme::fontSecondary());
    m_notesLabel->setWordWrap(true);
    m_notesLabel->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::warning().name()));
    outer->addWidget(m_notesLabel);

    // ---- 已保存路径（快照） ----
    auto *savedLabel = new QLabel(
        QStringLiteral("已保存路径（生成时快照，可查看或撤销；撤销只改状态，历史保留）"), this);
    savedLabel->setFont(Theme::fontSecondary());
    outer->addWidget(savedLabel);

    m_savedList = new QListWidget(this);
    m_savedList->setObjectName(QStringLiteral("pathSavedList"));
    m_savedList->setWordWrap(true);
    m_savedList->setMaximumHeight(120);
    outer->addWidget(m_savedList);

    auto *savedRow = new QWidget(this);
    auto *savedLayout = new QHBoxLayout(savedRow);
    savedLayout->setContentsMargins(0, 0, 0, 0);
    savedLayout->setSpacing(8);
    m_loadButton = new QPushButton(QStringLiteral("查看所选快照"), savedRow);
    m_loadButton->setObjectName(QStringLiteral("pathLoadButton"));
    savedLayout->addWidget(m_loadButton);
    m_revokeButton = new QPushButton(QStringLiteral("撤销所选"), savedRow);
    m_revokeButton->setObjectName(QStringLiteral("pathRevokeButton"));
    savedLayout->addWidget(m_revokeButton);
    savedLayout->addStretch(1);
    outer->addWidget(savedRow);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("pathStatus"));
    m_statusLabel->setWordWrap(true);
    m_statusLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    outer->addWidget(m_statusLabel);

    connect(m_subjectCombo, &QComboBox::currentIndexChanged, this,
            [this](int) { onSubjectChanged(); });
    connect(m_refreshButton, &QPushButton::clicked, this, [this] {
        reloadSubjects();
        reloadPaths();
    });
    connect(m_previewButton, &QPushButton::clicked, this, [this] { previewSelected(); });
    connect(m_applyButton, &QPushButton::clicked, this, [this] { applySelected(); });
    connect(m_loadButton, &QPushButton::clicked, this, [this] { loadSelectedPath(); });
    connect(m_revokeButton, &QPushButton::clicked, this, [this] { revokeSelected(); });

    reloadSubjects();
}

void LearningPathPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    reloadSubjects();
    reloadPaths();
}

void LearningPathPage::onSubjectChanged()
{
    clearPreview();
    reloadTargets();
    reloadPaths();
}

void LearningPathPage::reloadSubjects()
{
    if (!m_subjects || !m_subjectCombo)
        return;
    const qint64 previous = selectedSubjectId();
    m_subjectCombo->blockSignals(true);
    m_subjectCombo->clear();
    QList<domain::Subject> list;
    int count = 0;
    const domain::AppError err = m_subjects->list(&count, &list);
    if (!err.isOk())
    {
        m_subjectCombo->blockSignals(false);
        setStatus(QStringLiteral("读取学习主题失败：%1").arg(describeError(err)), true);
        return;
    }
    for (const domain::Subject &subject : list)
    {
        QString name = subject.name;
        if (subject.status != domain::SubjectStatus::Active)
            name += QStringLiteral("（%1）").arg(
                subject.status == domain::SubjectStatus::Archived ? QStringLiteral("已归档")
                                                                  : QStringLiteral("已暂停"));
        m_subjectCombo->addItem(name, subject.id);
    }
    int selectIndex = m_subjectCombo->findData(previous);
    if (selectIndex < 0 && m_subjectCombo->count() > 0)
        selectIndex = 0;
    if (selectIndex >= 0)
        m_subjectCombo->setCurrentIndex(selectIndex);
    m_subjectCombo->blockSignals(false);

    reloadTargets();
    reloadPaths();
}

void LearningPathPage::reloadTargets()
{
    if (!m_knowledge || !m_targetList)
        return;
    QSet<qint64> wasChecked;
    for (int i = 0; i < m_targetList->count(); ++i)
    {
        QListWidgetItem *item = m_targetList->item(i);
        if (item->checkState() == Qt::Checked)
            wasChecked.insert(item->data(Qt::UserRole).toLongLong());
    }
    m_targetList->clear();

    const qint64 subjectId = selectedSubjectId();
    if (subjectId <= 0)
        return;
    QList<domain::KnowledgeNode> nodes;
    const domain::AppError err = m_knowledge->list(subjectId, &nodes);
    if (!err.isOk())
    {
        setStatus(QStringLiteral("读取知识点失败：%1").arg(describeError(err)), true);
        return;
    }
    int confirmed = 0;
    for (const domain::KnowledgeNode &node : nodes)
    {
        if (node.reviewStatus != domain::KnowledgeReviewStatus::Confirmed)
            continue;
        if (node.mergedIntoId > 0)
            continue;
        ++confirmed;
        const int minutes = node.estimatedMinutes > 0 ? node.estimatedMinutes : 15;
        auto *item = new QListWidgetItem(
            QStringLiteral("%1（约 %2 分钟）").arg(node.name).arg(minutes), m_targetList);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(wasChecked.contains(node.id) ? Qt::Checked : Qt::Unchecked);
        item->setData(Qt::UserRole, node.id);
    }
    if (confirmed == 0)
        setStatus(QStringLiteral("该主题还没有已确认的知识点：请先在「知识体系」确认候选知识点，"
                                 "再生成学习路径。"),
                  false);
}

void LearningPathPage::clearPreview()
{
    if (m_stepList)
        m_stepList->clear();
    if (m_summaryLabel)
        m_summaryLabel->clear();
    if (m_notesLabel)
        m_notesLabel->clear();
}

void LearningPathPage::showSteps(const QList<domain::PathStep> &steps)
{
    if (!m_stepList)
        return;
    m_stepList->clear();
    for (const domain::PathStep &step : steps)
    {
        auto *item = new QListWidgetItem(stepRowText(step), m_stepList);
        if (step.skip || step.reason == domain::PathStepReason::OnCycle)
            item->setForeground(Theme::textSecondary());
    }
}

QList<qint64> LearningPathPage::checkedTargetIds() const
{
    QList<qint64> ids;
    if (!m_targetList)
        return ids;
    for (int i = 0; i < m_targetList->count(); ++i)
    {
        const QListWidgetItem *item = m_targetList->item(i);
        if (item->checkState() == Qt::Checked)
            ids.append(item->data(Qt::UserRole).toLongLong());
    }
    return ids;
}

domain::PathOptions LearningPathPage::currentOptions() const
{
    domain::PathOptions options;
    options.includePrerequisites = m_prereqCheck != nullptr && m_prereqCheck->isChecked();
    options.includeMastered = false;
    return options;
}

bool LearningPathPage::previewSelected()
{
    if (!m_paths || !m_statusLabel)
        return false;
    const qint64 subjectId = selectedSubjectId();
    if (subjectId <= 0)
    {
        setStatus(QStringLiteral("请先选择学习主题。"), true);
        return false;
    }
    const QList<qint64> targets = checkedTargetIds();
    if (targets.isEmpty())
    {
        setStatus(QStringLiteral("请至少勾选一个目标知识点。"), true);
        return false;
    }
    domain::PathResult result;
    const domain::AppError err =
        m_paths->preview(subjectId, targets, currentOptions(), &result,
                         m_nameEdit ? m_nameEdit->text().trimmed() : QString(), QString());
    if (!err.isOk())
    {
        setStatus(QStringLiteral("预览失败：%1").arg(describeError(err)), true);
        return false;
    }
    showSteps(result.steps);
    if (m_summaryLabel)
        m_summaryLabel->setText(result.summary);
    if (m_notesLabel)
        m_notesLabel->setText(result.notes.join(QLatin1Char('\n')));
    setStatus(QStringLiteral("预览完成（尚未保存）：%1").arg(result.summary), false);
    return true;
}

qint64 LearningPathPage::applySelected()
{
    if (!m_paths || !m_statusLabel)
        return 0;
    const qint64 subjectId = selectedSubjectId();
    if (subjectId <= 0)
    {
        setStatus(QStringLiteral("请先选择学习主题。"), true);
        return 0;
    }
    const QList<qint64> targets = checkedTargetIds();
    if (targets.isEmpty())
    {
        setStatus(QStringLiteral("请至少勾选一个目标知识点。"), true);
        return 0;
    }
    domain::PathResult result;
    qint64 pathId = 0;
    const domain::AppError err =
        m_paths->apply(subjectId, targets, currentOptions(), &result, &pathId,
                       m_nameEdit ? m_nameEdit->text().trimmed() : QString(), QString());
    if (!err.isOk())
    {
        setStatus(QStringLiteral("保存路径失败：%1").arg(describeError(err)), true);
        return 0;
    }
    showSteps(result.steps);
    if (m_summaryLabel)
        m_summaryLabel->setText(result.summary);
    if (m_notesLabel)
        m_notesLabel->setText(result.notes.join(QLatin1Char('\n')));
    reloadPaths();
    if (m_savedList)
    {
        for (int i = 0; i < m_savedList->count(); ++i)
            if (m_savedList->item(i)->data(Qt::UserRole).toLongLong() == pathId)
                m_savedList->setCurrentRow(i);
    }
    setStatus(QStringLiteral("已保存学习路径 #%1：%2").arg(pathId).arg(result.summary), false);
    return pathId;
}

bool LearningPathPage::revokeSelected()
{
    if (!m_paths || !m_statusLabel)
        return false;
    const qint64 pathId = selectedSavedPathId();
    if (pathId <= 0)
    {
        setStatus(QStringLiteral("请先在「已保存路径」中选择一条路径。"), true);
        return false;
    }
    const domain::AppError err = m_paths->revoke(pathId);
    reloadPaths();
    if (!err.isOk())
    {
        setStatus(QStringLiteral("撤销路径 #%1 失败：%2").arg(pathId).arg(describeError(err)), true);
        return false;
    }
    if (m_savedList)
    {
        for (int i = 0; i < m_savedList->count(); ++i)
            if (m_savedList->item(i)->data(Qt::UserRole).toLongLong() == pathId)
                m_savedList->setCurrentRow(i);
    }
    setStatus(QStringLiteral("已撤销路径 #%1（历史保留，不删除）。").arg(pathId), false);
    return true;
}

bool LearningPathPage::loadSelectedPath()
{
    if (!m_paths || !m_statusLabel)
        return false;
    const qint64 pathId = selectedSavedPathId();
    if (pathId <= 0)
    {
        setStatus(QStringLiteral("请先在「已保存路径」中选择一条路径。"), true);
        return false;
    }
    domain::LearningPath path;
    const domain::AppError err = m_paths->find(pathId, &path);
    if (!err.isOk())
    {
        setStatus(QStringLiteral("读取路径 #%1 失败：%2").arg(pathId).arg(describeError(err)), true);
        return false;
    }
    showSteps(path.steps);
    if (m_summaryLabel)
        m_summaryLabel->setText(path.summary);
    if (m_notesLabel)
        m_notesLabel->setText(QStringLiteral("显示的是路径 #%1 的生成时快照（%2），不改当前预览。")
                                  .arg(path.id)
                                  .arg(path.createdAt));
    setStatus(QStringLiteral("已载入路径 #%1 的快照：%2").arg(path.id).arg(path.summary), false);
    return true;
}

void LearningPathPage::reloadPaths()
{
    if (!m_paths || !m_savedList)
        return;
    const qint64 previous = selectedSavedPathId();
    m_savedList->clear();
    const qint64 subjectId = selectedSubjectId();
    if (subjectId <= 0)
        return;
    QList<domain::LearningPath> paths;
    const domain::AppError err = m_paths->list(subjectId, &paths);
    if (!err.isOk())
    {
        setStatus(QStringLiteral("读取已保存路径失败：%1").arg(describeError(err)), true);
        return;
    }
    int selectIndex = -1;
    for (const domain::LearningPath &path : paths)
    {
        auto *item = new QListWidgetItem(savedRowText(path), m_savedList);
        item->setData(Qt::UserRole, path.id);
        if (path.id == previous)
            selectIndex = m_savedList->count() - 1;
    }
    if (selectIndex >= 0)
        m_savedList->setCurrentRow(selectIndex);
}

qint64 LearningPathPage::selectedSubjectId() const
{
    if (!m_subjectCombo || m_subjectCombo->currentIndex() < 0)
        return 0;
    return m_subjectCombo->currentData().toLongLong();
}

qint64 LearningPathPage::selectedSavedPathId() const
{
    if (!m_savedList || !m_savedList->currentItem())
        return 0;
    return m_savedList->currentItem()->data(Qt::UserRole).toLongLong();
}

void LearningPathPage::setStatus(const QString &text, bool error)
{
    if (!m_statusLabel)
        return;
    m_statusLabel->setText(text);
    m_statusLabel->setStyleSheet(QStringLiteral("color: %1;")
                                     .arg(error ? Theme::error().name() : Theme::textPrimary().name()));
}

} // namespace presentation
} // namespace kf
