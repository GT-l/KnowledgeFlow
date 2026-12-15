#include "Presentation/pages/DependencyPage.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QStringList>
#include <QVBoxLayout>
#include <QSplitter>

#include "Application/DependencyService.h"
#include "Application/SubjectService.h"
#include "Domain/Subject.h"
#include "Presentation/Theme.h"
#include "Presentation/pages/DependencyGraphView.h"

#include <QShowEvent>

namespace kf
{
namespace presentation
{

namespace
{

QString noteText(const domain::DependencyGraph &graph)
{
    if (graph.notes.isEmpty())
        return QString();
    QStringList lines;
    for (const QString &note : graph.notes)
        lines.append(QStringLiteral("· ") + note);
    return lines.join(QLatin1Char('\n'));
}

} // namespace

DependencyPage::DependencyPage(application::SubjectService *subjectService,
                               application::DependencyService *dependencyService,
                               QWidget *parent)
    : QWidget(parent)
    , m_subjectService(subjectService)
    , m_dependencyService(dependencyService)
{
    setObjectName(QStringLiteral("dependencyPage"));

    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(24, 20, 24, 20);
    lay->setSpacing(12);

    auto *title = new QLabel(QStringLiteral("知识依赖图"), this);
    title->setObjectName(QStringLiteral("pageTitle"));
    lay->addWidget(title);

    auto *subtitle = new QLabel(
        QStringLiteral("只把用户确认或确定性规则的前置/后续/包含关系当作学习顺序；"
                       "相似、对比、应用不表达先后，不会排进图里。"),
        this);
    subtitle->setObjectName(QStringLiteral("pageSubtitle"));
    subtitle->setWordWrap(true);
    lay->addWidget(subtitle);

    auto *top = new QHBoxLayout();
    top->addWidget(new QLabel(QStringLiteral("学习主题"), this));
    m_subjectCombo = new QComboBox(this);
    m_subjectCombo->setObjectName(QStringLiteral("dependencySubjectCombo"));
    m_subjectCombo->setMinimumWidth(220);
    top->addWidget(m_subjectCombo, 1);
    m_rebuildButton = new QPushButton(QStringLiteral("重建依赖图"), this);
    m_rebuildButton->setObjectName(QStringLiteral("dependencyRebuildButton"));
    top->addWidget(m_rebuildButton);
    lay->addLayout(top);

    m_summary = new QLabel(this);
    m_summary->setObjectName(QStringLiteral("dependencySummary"));
    m_summary->setWordWrap(true);
    lay->addWidget(m_summary);

    auto *split = new QSplitter(this);
    split->setChildrenCollapsible(false);

    m_canvasArea = new QScrollArea(split);
    m_canvasArea->setWidgetResizable(true);
    m_canvasArea->setFrameShape(QFrame::NoFrame);
    m_view = new DependencyGraphView(m_canvasArea);
    m_canvasArea->setWidget(m_view);

    auto *right = new QWidget(split);
    auto *rightLay = new QVBoxLayout(right);
    rightLay->setContentsMargins(12, 0, 0, 0);
    rightLay->setSpacing(8);
    rightLay->addWidget(new QLabel(QStringLiteral("学习顺序（可排序部分）"), right));
    m_orderList = new QListWidget(right);
    m_orderList->setObjectName(QStringLiteral("dependencyOrderList"));
    rightLay->addWidget(m_orderList, 1);

    m_conflict = new QLabel(right);
    m_conflict->setObjectName(QStringLiteral("dependencyConflict"));
    m_conflict->setWordWrap(true);
    rightLay->addWidget(m_conflict);

    m_excludeButton = new QPushButton(QStringLiteral("排除建议关系"), right);
    m_excludeButton->setObjectName(QStringLiteral("dependencyExcludeButton"));
    m_excludeButton->setEnabled(false);
    rightLay->addWidget(m_excludeButton);

    split->addWidget(m_canvasArea);
    split->addWidget(right);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 2);
    lay->addWidget(split, 1);

    m_notes = new QLabel(this);
    m_notes->setObjectName(QStringLiteral("dependencyNotes"));
    m_notes->setWordWrap(true);
    m_notes->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::textSecondary().name()));
    lay->addWidget(m_notes);

    connect(m_subjectCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &DependencyPage::onSubjectChanged);
    connect(m_rebuildButton, &QPushButton::clicked, this, &DependencyPage::onRebuildClicked);
    connect(m_excludeButton, &QPushButton::clicked, this, &DependencyPage::onExcludeClicked);
    connect(m_orderList, &QListWidget::itemSelectionChanged, this, [this] {
        // 选中顺序里的节点时把它的冲突信息高亮出来（没有冲突就别制造冲突）。
        const QListWidgetItem *item = m_orderList->currentItem();
        if (!item)
            return;
        const qint64 id = item->data(Qt::UserRole).toLongLong();
        for (const domain::DependencyNode &node : m_graph.nodes)
        {
            if (node.id != id)
                continue;
            if (node.onCycle || node.blockedByCycle)
                m_conflict->setText(QStringLiteral("%1 处在一个循环依赖里，无法确定学习顺序。")
                                        .arg(node.name));
            return;
        }
    });

    refresh();
}

void DependencyPage::setDependencyService(application::DependencyService *service)
{
    m_dependencyService = service;
    refresh();
}

void DependencyPage::refresh()
{
    reloadSubjects();
    rebuild();
}

void DependencyPage::reloadSubjects()
{
    if (!m_subjectService)
        return;
    const qint64 previous = selectedSubjectId();
    QList<domain::Subject> subjects;
    const domain::AppError err = m_subjectService->list(&subjects);
    m_subjectCombo->blockSignals(true);
    m_subjectCombo->clear();
    for (const domain::Subject &subject : subjects)
        m_subjectCombo->addItem(subject.name, subject.id);
    const int index = m_subjectCombo->findData(previous);
    m_subjectCombo->setCurrentIndex(index >= 0 ? index : (subjects.isEmpty() ? -1 : 0));
    m_subjectCombo->blockSignals(false);
    if (!err.isOk())
        renderError(err.userMessage());
}

qint64 DependencyPage::selectedSubjectId() const
{
    return m_subjectCombo && m_subjectCombo->currentIndex() >= 0
               ? m_subjectCombo->currentData().toLongLong()
               : 0;
}

void DependencyPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    // E06：与其余页面对齐——关系/候选变化后切回本页必须重建，不能显示旧图。
    refresh();
}

void DependencyPage::onSubjectChanged()
{
    rebuild();
}

void DependencyPage::onRebuildClicked()
{
    m_statusNote.clear();
    rebuild();
}

void DependencyPage::renderEmpty(const QString &reason)
{
    m_graph = domain::DependencyGraph{};
    m_view->setGraph(m_graph);
    m_orderList->clear();
    m_summary->setText(reason);
    m_conflict->setText(QString());
    m_excludeButton->setEnabled(false);
    m_notes->setText(QString());
}

void DependencyPage::renderError(const QString &reason)
{
    m_graph = domain::DependencyGraph{};
    m_view->setGraph(m_graph);
    m_orderList->clear();
    m_summary->setText(QStringLiteral("读取依赖图失败：%1").arg(reason));
    m_summary->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::error().name()));
    m_conflict->setText(QString());
    m_excludeButton->setEnabled(false);
    m_notes->setText(QString());
}

void DependencyPage::rebuild()
{
    m_summary->setStyleSheet(QString());
    const qint64 subjectId = selectedSubjectId();
    if (!m_subjectService)
    {
        renderEmpty(QStringLiteral("主题服务不可用，无法读取学习主题。"));
        return;
    }
    if (subjectId <= 0)
    {
        renderEmpty(QStringLiteral("还没有学习主题：先在学习主题页创建一个主题。"));
        return;
    }
    if (!m_dependencyService)
    {
        renderEmpty(QStringLiteral("依赖图服务不可用（数据层未就绪）。"));
        return;
    }

    domain::DependencyGraph graph;
    const domain::AppError err =
        m_dependencyService->build(subjectId, domain::DependencyOptions{}, &graph);
    if (!err.isOk())
    {
        renderError(err.userMessage());
        return;
    }
    m_graph = graph;
    m_view->setGraph(graph);

    QString summary = QStringLiteral("节点 %1 个 · 依赖边 %2 条 · 孤立 %3 个")
                          .arg(graph.nodeCount)
                          .arg(graph.edgeCount)
                          .arg(graph.isolatedCount);
    if (!graph.isAcyclic)
    {
        summary += QStringLiteral(" · 环 %1 个（%2 个节点无法排序）")
                       .arg(graph.cycles.size())
                       .arg(graph.cycleNodeCount);
    }
    if (!m_statusNote.isEmpty())
        summary += QStringLiteral(" · ") + m_statusNote;
    m_summary->setText(summary);

    m_orderList->clear();
    int step = 1;
    for (qint64 id : graph.topologicalOrder)
    {
        QString name;
        int level = 0;
        for (const domain::DependencyNode &node : graph.nodes)
        {
            if (node.id == id)
            {
                name = node.name;
                level = node.level;
                break;
            }
        }
        auto *item = new QListWidgetItem(
            QStringLiteral("%1. %2（第 %3 层）").arg(step).arg(name).arg(level), m_orderList);
        item->setData(Qt::UserRole, id);
        ++step;
    }
    if (graph.topologicalOrder.isEmpty() && !graph.nodes.isEmpty())
    {
        m_orderList->addItem(QStringLiteral("没有任何节点可以排序：先解决循环依赖"));
    }

    if (graph.cycles.isEmpty())
    {
        m_conflict->setText(graph.edgeCount > 0
                                ? QStringLiteral("没有循环依赖，学习顺序可排序。")
                                : QStringLiteral("还没有可用于排序的依赖关系。"));
        m_conflict->setStyleSheet(QStringLiteral("color: %1;")
                                      .arg(Theme::textSecondary().name()));
        m_excludeButton->setEnabled(false);
    }
    else
    {
        QStringList lines;
        for (const domain::DependencyCycle &cycle : graph.cycles)
            lines.append(cycle.explanation);
        if (graph.truncatedCycleCount > 0)
        {
            lines.append(QStringLiteral("另有 %1 个环未展开显示（超过上限）")
                             .arg(graph.truncatedCycleCount));
        }
        m_conflict->setText(lines.join(QLatin1Char('\n')));
        m_conflict->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::warning().name()));
        m_excludeButton->setEnabled(graph.cycles.first().suggestedRelationId > 0);
    }

    m_notes->setText(noteText(graph));
}

void DependencyPage::onExcludeClicked()
{
    if (!m_dependencyService || m_graph.cycles.isEmpty())
        return;
    const qint64 relationId = m_graph.cycles.first().suggestedRelationId;
    if (relationId <= 0)
        return;

    bool withdrawn = false;
    const domain::AppError err = m_dependencyService->excludeRelation(relationId, &withdrawn);
    if (!err.isOk())
    {
        m_conflict->setText(QStringLiteral("排除关系 #%1 失败：%2")
                                .arg(relationId)
                                .arg(err.userMessage()));
        m_conflict->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::error().name()));
        return;
    }
    m_statusNote = withdrawn
                       ? QStringLiteral("已取消确认并排除关系 #%1").arg(relationId)
                       : QStringLiteral("已排除关系 #%1").arg(relationId);
    rebuild();
}

QString DependencyPage::summaryText() const
{
    return m_summary ? m_summary->text() : QString();
}

QString DependencyPage::conflictText() const
{
    return m_conflict ? m_conflict->text() : QString();
}

} // namespace presentation
} // namespace kf
