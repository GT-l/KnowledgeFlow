#include "KnowledgePage.h"

#include "../Theme.h"
#include "../../Application/KnowledgeService.h"
#include "../../Application/SubjectService.h"
#include "../../Domain/Subject.h"

#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSet>
#include <QShowEvent>
#include <QSpinBox>
#include <QScrollArea>
#include <QSplitter>
#include <QTextBrowser>
#include <QTimer>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>

namespace kf
{
namespace presentation
{

KnowledgePage::KnowledgePage(application::SubjectService *subjects,
                             application::KnowledgeService *knowledge, QWidget *parent)
    : QWidget(parent), m_subjects(subjects), m_knowledge(knowledge)
{
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(32, 28, 32, 28);
    lay->setSpacing(Theme::spacingUnit() * 2);

    auto *title = new QLabel(QStringLiteral("知识体系"), this);
    title->setObjectName(QStringLiteral("pageTitle"));
    title->setFont(Theme::fontTitle());
    lay->addWidget(title);

    auto *subtitle = new QLabel(
        QStringLiteral("确认算法候选，整理分类与来源证据；用户确认结果不会被自动算法覆盖。"),
        this);
    subtitle->setObjectName(QStringLiteral("pageSubtitle"));
    lay->addWidget(subtitle);

    auto *top = new QHBoxLayout();
    top->addWidget(new QLabel(QStringLiteral("学习主题"), this));
    m_subjectCombo = new QComboBox(this);
    m_subjectCombo->setObjectName(QStringLiteral("knowledgeSubjectCombo"));
    m_subjectCombo->setMinimumWidth(220);
    top->addWidget(m_subjectCombo, 1);
    lay->addLayout(top);

    auto *split = new QSplitter(this);
    split->setChildrenCollapsible(false);

    // ---- 左：知识树 ----
    auto *left = new QWidget(split);
    auto *leftLay = new QVBoxLayout(left);
    leftLay->setContentsMargins(0, 0, 0, 0);
    m_filter = new QLineEdit(left);
    m_filter->setObjectName(QStringLiteral("knowledgeFilter"));
    m_filter->setPlaceholderText(QStringLiteral("搜索知识点"));
    leftLay->addWidget(m_filter);

    m_tree = new QTreeWidget(left);
    m_tree->setObjectName(QStringLiteral("knowledgeTree"));
    m_tree->setColumnCount(2);
    m_tree->setHeaderLabels({QStringLiteral("知识点"), QStringLiteral("状态")});
    m_tree->setRootIsDecorated(true);
    leftLay->addWidget(m_tree, 1);

    auto *treeBtns = new QHBoxLayout();
    m_upBtn = new QPushButton(QStringLiteral("上移"), left);
    m_downBtn = new QPushButton(QStringLiteral("下移"), left);
    treeBtns->addWidget(m_upBtn);
    treeBtns->addWidget(m_downBtn);
    treeBtns->addStretch(1);
    leftLay->addLayout(treeBtns);
    split->addWidget(left);

    // ---- 右：详情、结构、证据 ----
    // 详情表单行数多，最小窗口（960×600）下必须可滚动：否则 QFormLayout 被压扁，
    // 标签与输入框互相重叠。
    auto *rightScroll = new QScrollArea(split);
    rightScroll->setObjectName(QStringLiteral("knowledgeRightScroll"));
    rightScroll->setWidgetResizable(true);
    rightScroll->setFrameShape(QFrame::NoFrame);
    rightScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    rightScroll->viewport()->setAutoFillBackground(false);
    auto *right = new QWidget(rightScroll);
    right->setObjectName(QStringLiteral("knowledgeRightContent"));
    rightScroll->setWidget(right);
    auto *rightLay = new QVBoxLayout(right);
    rightLay->setContentsMargins(12, 0, 0, 0);

    m_status = new QLabel(QStringLiteral("选择左侧知识点查看或编辑"), right);
    m_status->setObjectName(QStringLiteral("knowledgeStatus"));
    m_status->setWordWrap(true);
    rightLay->addWidget(m_status);

    auto *form = new QFormLayout();
    m_name = new QLineEdit(right);
    m_name->setObjectName(QStringLiteral("knowledgeName"));
    m_description = new QPlainTextEdit(right);
    m_description->setMaximumHeight(80);
    m_content = new QPlainTextEdit(right);
    m_content->setMaximumHeight(110);
    m_difficulty = new QSpinBox(right);
    m_difficulty->setRange(1, 5);
    m_minutes = new QSpinBox(right);
    m_minutes->setRange(1, 600);
    m_importance = new QSpinBox(right);
    m_importance->setRange(1, 3);
    m_parentCombo = new QComboBox(right);
    m_mergeCombo = new QComboBox(right);
    form->addRow(QStringLiteral("名称"), m_name);
    form->addRow(QStringLiteral("简介/定义"), m_description);
    form->addRow(QStringLiteral("详细内容"), m_content);
    form->addRow(QStringLiteral("难度（1–5）"), m_difficulty);
    form->addRow(QStringLiteral("预计分钟"), m_minutes);
    form->addRow(QStringLiteral("重要性（1–3）"), m_importance);
    form->addRow(QStringLiteral("父节点"), m_parentCombo);
    form->addRow(QStringLiteral("合并到"), m_mergeCombo);
    rightLay->addLayout(form);

    auto *actions = new QHBoxLayout();
    auto *createBtn = new QPushButton(QStringLiteral("新建"), right);
    createBtn->setObjectName(QStringLiteral("primary"));
    auto *saveBtn = new QPushButton(QStringLiteral("保存编辑"), right);
    m_confirmBtn = new QPushButton(QStringLiteral("确认候选"), right);
    m_mergeBtn = new QPushButton(QStringLiteral("合并"), right);
    auto *reparentBtn = new QPushButton(QStringLiteral("移动到父节点"), right);
    m_archiveBtn = new QPushButton(QStringLiteral("归档"), right);
    actions->addWidget(createBtn);
    actions->addWidget(saveBtn);
    actions->addWidget(m_confirmBtn);
    actions->addWidget(m_mergeBtn);
    actions->addWidget(reparentBtn);
    actions->addWidget(m_archiveBtn);
    actions->addStretch(1);
    rightLay->addLayout(actions);

    rightLay->addWidget(new QLabel(QStringLiteral("来源证据（原文片段与定位）"), right));
    m_evidence = new QTextBrowser(right);
    m_evidence->setObjectName(QStringLiteral("knowledgeEvidence"));
    m_evidence->setMinimumHeight(140);
    rightLay->addWidget(m_evidence, 1);
    split->addWidget(rightScroll);
    split->setStretchFactor(0, 2);
    split->setStretchFactor(1, 3);
    lay->addWidget(split, 1);

    m_hint = new QLabel(this);
    m_hint->setObjectName(QStringLiteral("hint"));
    m_hint->setWordWrap(true);
    lay->addWidget(m_hint);
    m_error = new QLabel(this);
    m_error->setObjectName(QStringLiteral("hint"));
    m_error->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::error().name()));
    m_error->setWordWrap(true);
    m_error->hide();
    lay->addWidget(m_error);

    connect(m_subjectCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &KnowledgePage::onSubjectChanged);
    connect(m_tree, &QTreeWidget::itemSelectionChanged,
            this, &KnowledgePage::onSelectionChanged);
    // FIX-05 F-39：搜索防抖。旧实现每敲一个字符就整棵树 clear + 重建 + 重查数据库，
    // 输入「卷积神经网络」等于 6 次全量查询与 6 次重建；现在停顿 180ms 才重算一次，
    // 且复用已加载的节点（applyFilter 不碰数据库）。
    m_filterDebounce = new QTimer(this);
    m_filterDebounce->setSingleShot(true);
    m_filterDebounce->setInterval(180);
    connect(m_filterDebounce, &QTimer::timeout, this, &KnowledgePage::applyFilter);
    connect(m_filter, &QLineEdit::textChanged, this, [this] {
        if (m_filterDebounce)
            m_filterDebounce->start();
    });
    connect(createBtn, &QPushButton::clicked, this, &KnowledgePage::onCreate);
    connect(saveBtn, &QPushButton::clicked, this, &KnowledgePage::onSave);
    connect(m_confirmBtn, &QPushButton::clicked, this, &KnowledgePage::onConfirm);
    connect(m_mergeBtn, &QPushButton::clicked, this, &KnowledgePage::onMerge);
    connect(m_archiveBtn, &QPushButton::clicked, this, &KnowledgePage::onArchive);
    connect(reparentBtn, &QPushButton::clicked, this, &KnowledgePage::onReparent);
    connect(m_upBtn, &QPushButton::clicked, this, &KnowledgePage::onMoveUp);
    connect(m_downBtn, &QPushButton::clicked, this, &KnowledgePage::onMoveDown);

    setActionsEnabled(false);
    refresh();
}

void KnowledgePage::loadSubjects()
{
    if (!m_subjects)
        return;
    const qint64 previous = currentSubjectId();
    QList<domain::Subject> subjects;
    const domain::AppError err = m_subjects->list(&subjects);
    m_subjectCombo->blockSignals(true);
    m_subjectCombo->clear();
    for (const domain::Subject &s : subjects)
        m_subjectCombo->addItem(s.name, s.id);
    const int index = m_subjectCombo->findData(previous);
    m_subjectCombo->setCurrentIndex(index >= 0 ? index : (subjects.isEmpty() ? -1 : 0));
    m_subjectCombo->blockSignals(false);
    if (!err.isOk())
        showError(err.userMessage());
}

qint64 KnowledgePage::currentSubjectId() const
{
    return m_subjectCombo && m_subjectCombo->currentIndex() >= 0
               ? m_subjectCombo->currentData().toLongLong()
               : 0;
}

void KnowledgePage::refresh()
{
    loadSubjects();
    loadTree();
}

void KnowledgePage::focusSubject(qint64 subjectId)
{
    if (subjectId > 0 && m_subjectCombo)
    {
        const int index = m_subjectCombo->findData(subjectId);
        if (index >= 0)
            m_subjectCombo->setCurrentIndex(index);
    }
    refresh();
}

void KnowledgePage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    // E06：本页此前是全部页面中唯一没有 showEvent 的页面（另一个是 DependencyPage）。
    // 用户在「网络采集」页生成候选后切回来，若只凭构造时的一次 refresh()，
    // 看到的是旧快照——表现为「候选更新 30 个，知识体系却为空」。
    // 与其余 11 个页面对齐：每次显示都重新取数，不缓存过期视图。
    refresh();
}

void KnowledgePage::loadTree()
{
    m_tree->clear();
    m_nodes.clear();
    m_loadedNodes.clear();
    m_treeItems.clear();
    clearDetail();
    const qint64 subjectId = currentSubjectId();
    if (!m_knowledge || subjectId <= 0)
    {
        m_hint->setText(QStringLiteral("请先创建学习主题，再整理其知识点。"));
        return;
    }

    QList<domain::KnowledgeNode> nodes;
    const domain::AppError err = m_knowledge->list(subjectId, &nodes);
    if (!err.isOk())
    {
        showError(err.userMessage());
        return;
    }

    QHash<qint64, QTreeWidgetItem *> items;
    for (const domain::KnowledgeNode &node : nodes)
    {
        m_nodes.insert(node.id, node);
        // 先建独立项，再按父子关系挂到树里：直接 new QTreeWidgetItem(m_tree)
        // 会先成为顶层项，addChild 后可能残留重复节点（F-04 顺手修掉）。
        auto *item = new QTreeWidgetItem();
        item->setText(0, node.name);
        item->setText(1, domain::knowledgeReviewStatusLabel(node.reviewStatus));
        item->setData(0, Qt::UserRole, node.id);
        items.insert(node.id, item);
    }
    for (const domain::KnowledgeNode &node : nodes)
    {
        QTreeWidgetItem *item = items.value(node.id);
        QTreeWidgetItem *parentItem = node.parentId > 0 ? items.value(node.parentId) : nullptr;
        if (parentItem && parentItem != item)
            parentItem->addChild(item);
        else
            m_tree->addTopLevelItem(item);
    }
    m_tree->expandAll();

    // FIX-05 F-39：节点与树项缓存下来，后续过滤只重算可见性。
    m_loadedNodes = nodes;
    m_treeItems = items;
    applyFilter();

    m_hint->setText(nodes.isEmpty()
                        ? QStringLiteral("当前主题尚无知识点：可在右侧填写名称后点击「新建」，"
                                         "或从采集流程生成候选后在此确认。")
                        : QStringLiteral("共 %1 个知识点；已确认/已归档/%2").arg(nodes.size())
                              .arg(QStringLiteral("已合并节点不显示在树中")));

    // 新建也能指定父节点（F-30）：无选中时保留全部可选节点。
    populateNodeChoices(0);
}

void KnowledgePage::applyFilter()
{
    const QString filter = m_filter ? m_filter->text().trimmed() : QString();

    if (filter.isEmpty())
    {
        for (auto it = m_treeItems.cbegin(); it != m_treeItems.cend(); ++it)
        {
            if (it.value())
                it.value()->setHidden(false);
        }
        return;
    }

    // FIX-04 F-29：命中的知识点连同**所有祖先**都要可见，
    // 否则命中子节点会被折叠的父链挡住（旧实现只对命中项本身 setHidden）。
    QSet<qint64> visible;
    for (const domain::KnowledgeNode &node : m_loadedNodes)
    {
        if (!node.name.contains(filter))
            continue;
        qint64 cursor = node.id;
        int guard = 0;
        while (cursor > 0 && guard++ < 256)
        {
            if (visible.contains(cursor))
                break;
            visible.insert(cursor);
            const auto it = m_nodes.constFind(cursor);
            if (it == m_nodes.constEnd())
                break;
            cursor = it->parentId;
        }
    }
    for (auto it = m_treeItems.cbegin(); it != m_treeItems.cend(); ++it)
    {
        if (it.value())
            it.value()->setHidden(!visible.contains(it.key()));
    }
    if (!visible.isEmpty())
        m_tree->expandAll(); // 祖先展开，命中项才真的看得见
}

void KnowledgePage::selectNode(qint64 id)
{
    QList<QTreeWidgetItem *> pending;
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i)
        pending.append(m_tree->topLevelItem(i));
    while (!pending.isEmpty())
    {
        QTreeWidgetItem *item = pending.takeFirst();
        if (item->data(0, Qt::UserRole).toLongLong() == id)
        {
            m_tree->setCurrentItem(item);
            return;
        }
        for (int i = 0; i < item->childCount(); ++i)
            pending.append(item->child(i));
    }
}

void KnowledgePage::onSubjectChanged()
{
    loadTree();
}

qint64 KnowledgePage::selectedId(bool *ok) const
{
    if (ok)
        *ok = false;
    QTreeWidgetItem *item = m_tree ? m_tree->currentItem() : nullptr;
    if (!item)
        return 0;
    const qint64 id = item->data(0, Qt::UserRole).toLongLong();
    if (id <= 0 || !m_nodes.contains(id))
        return 0;
    if (ok)
        *ok = true;
    return id;
}

void KnowledgePage::setActionsEnabled(bool enabled)
{
    for (QPushButton *b : {m_confirmBtn, m_mergeBtn, m_archiveBtn, m_upBtn, m_downBtn})
        b->setEnabled(enabled);
}

void KnowledgePage::clearDetail()
{
    m_name->clear();
    m_description->clear();
    m_content->clear();
    m_difficulty->setValue(2);
    m_minutes->setValue(20);
    m_importance->setValue(2);
    m_parentCombo->clear();
    m_mergeCombo->clear();
    m_evidence->clear();
    m_status->setText(QStringLiteral("选择左侧知识点查看或编辑"));
    m_error->hide();
    setActionsEnabled(false);
}

void KnowledgePage::populateNodeChoices(qint64 excludeId)
{
    // FIX-04 F-30：新建时也要能选父节点，所以不再只在「选中某个知识点」时才填充。
    m_parentCombo->blockSignals(true);
    m_parentCombo->clear();
    m_parentCombo->addItem(QStringLiteral("（根节点）"), 0);
    m_mergeCombo->clear();
    for (const domain::KnowledgeNode &other : m_nodes)
    {
        if (other.id == excludeId
            || other.reviewStatus == domain::KnowledgeReviewStatus::Merged
            || other.reviewStatus == domain::KnowledgeReviewStatus::Archived)
        {
            continue;
        }
        m_parentCombo->addItem(other.name, other.id);
        m_mergeCombo->addItem(other.name, other.id);
    }
    m_parentCombo->blockSignals(false);
    m_mergeBtn->setEnabled(excludeId > 0 && m_mergeCombo->count() > 0);
}

void KnowledgePage::showDetail(qint64 id)
{
    if (!m_nodes.contains(id))
        return;
    const domain::KnowledgeNode &node = m_nodes.value(id);
    m_name->setText(node.name);
    m_description->setPlainText(node.description);
    m_content->setPlainText(node.content);
    m_difficulty->setValue(node.difficulty);
    m_minutes->setValue(node.estimatedMinutes);
    m_importance->setValue(node.importance);

    // 第一行：审核状态 + 来源
    QString statusText = QStringLiteral("%1 · %2")
                             .arg(domain::knowledgeReviewStatusLabel(node.reviewStatus),
                                  node.sourceType.isEmpty() ? QStringLiteral("人工")
                                                            : node.sourceType);
    // 第二行：算法置信度 —— 算法输出，如实呈现（人工确认不得改写它）
    QString confidenceText;
    if (!node.algorithm.isEmpty())
    {
        confidenceText = QStringLiteral("算法置信度 %1（%2@%3）")
                             .arg(node.confidence, 0, 'f', 2)
                             .arg(node.algorithm, node.algorithmVersion);
    }
    // 第三行：人工审核痕迹 —— 「人工已确认」与「算法置信度」分行显示，
    // 禁止把人工确认渲染成算法置信度（FIX-06）。
    QString reviewedText;
    if (!node.reviewedAt.isEmpty())
    {
        reviewedText = QStringLiteral("人工已确认（%1）")
                           .arg(node.reviewedBy.isEmpty() ? QStringLiteral("人工")
                                                          : node.reviewedBy);
    }
    QStringList statusLines;
    statusLines << statusText;
    if (!confidenceText.isEmpty())
        statusLines << confidenceText;
    if (!reviewedText.isEmpty())
        statusLines << reviewedText;
    m_status->setText(statusLines.join(QLatin1Char('\n')));
    m_confirmBtn->setEnabled(node.reviewStatus == domain::KnowledgeReviewStatus::Candidate);

    populateNodeChoices(id);    const int parentIndex = m_parentCombo->findData(node.parentId);
    m_parentCombo->setCurrentIndex(parentIndex >= 0 ? parentIndex : 0);
    m_mergeBtn->setEnabled(m_mergeCombo->count() > 0);
    m_archiveBtn->setEnabled(node.reviewStatus != domain::KnowledgeReviewStatus::Archived);
    m_upBtn->setEnabled(true);
    m_downBtn->setEnabled(true);

    QList<domain::KnowledgeEvidence> list;
    const domain::AppError err = m_knowledge->evidence(id, &list);
    if (!err.isOk())
    {
        showError(err.userMessage());
        return;
    }
    QString html;
    for (const domain::KnowledgeEvidence &e : list)
    {
        QString snippet = e.evidenceText;
        if (snippet.size() > 160)
            snippet = snippet.left(160) + QStringLiteral("…");
        html += QStringLiteral("<p><b>%1</b>%2<br>来源：%3%4<br>定位：%5–%6<br>%7</p>")
                    .arg(e.resourceTitle.isEmpty() ? QStringLiteral("（无标题资料）")
                                                   : e.resourceTitle.toHtmlEscaped(),
                         e.segmentHeading.isEmpty()
                             ? QString()
                             : QStringLiteral(" · ") + e.segmentHeading.toHtmlEscaped(),
                         e.resourceUrl.toHtmlEscaped(),
                         e.weight > 0 ? QStringLiteral("（权重 %1）").arg(e.weight, 0, 'f', 2)
                                      : QString(),
                         QString::number(e.evidenceStart), QString::number(e.evidenceEnd),
                         snippet.toHtmlEscaped());
    }
    m_evidence->setHtml(html.isEmpty() ? QStringLiteral("（暂无来源证据）") : html);
}

void KnowledgePage::onSelectionChanged()
{
    bool ok = false;
    const qint64 id = selectedId(&ok);
    if (!ok)
    {
        clearDetail();
        return;
    }
    showDetail(id);
}

void KnowledgePage::showError(const QString &text)
{
    m_error->setText(text);
    m_error->show();
}

void KnowledgePage::onCreate()
{
    const qint64 subjectId = currentSubjectId();
    if (!m_knowledge || subjectId <= 0)
    {
        showError(QStringLiteral("请先创建学习主题"));
        return;
    }
    // FIX-04 F-30：界面上填的难度/预计时长/重要性/父节点全部落库（旧实现被忽略）。
    domain::KnowledgeDraft draft;
    draft.subjectId = subjectId;
    draft.name = m_name->text();
    draft.description = m_description->toPlainText();
    draft.content = m_content->toPlainText();
    draft.difficulty = m_difficulty->value();
    draft.estimatedMinutes = m_minutes->value();
    draft.importance = m_importance->value();
    draft.parentId = m_parentCombo->currentIndex() >= 0
                         ? m_parentCombo->currentData().toLongLong()
                         : 0;

    qint64 id = 0;
    const domain::AppError err = m_knowledge->create(draft, &id);
    if (!err.isOk())
    {
        showError(err.userMessage());
        return;
    }
    m_error->hide();
    // 新建成功后清空表单：否则残留内容会让下一次新建必然撞「名称重复」。
    m_name->clear();
    m_description->clear();
    m_content->clear();
    m_difficulty->setValue(2);
    m_minutes->setValue(20);
    m_importance->setValue(2);
    refresh();
    selectNode(id);
    emit dataChanged();
}

void KnowledgePage::onSave()
{
    bool ok = false;
    const qint64 id = selectedId(&ok);
    if (!ok || !m_knowledge)
        return;
    const domain::AppError err = m_knowledge->edit(
        id, m_name->text(), m_description->toPlainText(), m_content->toPlainText(),
        m_difficulty->value(), m_minutes->value(), m_importance->value());
    if (!err.isOk())
    {
        showError(err.userMessage());
        return;
    }
    m_error->hide();
    refresh();
    selectNode(id);
    emit dataChanged();
}

void KnowledgePage::onConfirm()
{
    bool ok = false;
    const qint64 id = selectedId(&ok);
    if (!ok || !m_knowledge)
        return;
    const domain::AppError err = m_knowledge->confirm(id);
    if (!err.isOk())
    {
        showError(err.userMessage());
        return;
    }
    m_error->hide();
    refresh();
    selectNode(id);
    emit dataChanged();
}

void KnowledgePage::onMerge()
{
    bool ok = false;
    const qint64 source = selectedId(&ok);
    if (!ok || !m_knowledge || m_mergeCombo->currentIndex() < 0)
        return;
    const qint64 target = m_mergeCombo->currentData().toLongLong();
    const domain::AppError err = m_knowledge->merge(source, target);
    if (!err.isOk())
    {
        showError(err.userMessage());
        return;
    }
    m_error->hide();
    refresh();
    selectNode(target);
    emit dataChanged();
}

void KnowledgePage::onArchive()
{
    bool ok = false;
    const qint64 id = selectedId(&ok);
    if (!ok || !m_knowledge)
        return;
    const domain::AppError err = m_knowledge->archive(id);
    if (!err.isOk())
    {
        showError(err.userMessage());
        return;
    }
    m_error->hide();
    refresh();
    emit dataChanged();
}

void KnowledgePage::onReparent()
{
    bool ok = false;
    const qint64 id = selectedId(&ok);
    if (!ok || !m_knowledge || m_parentCombo->currentIndex() < 0)
        return;
    const domain::AppError err = m_knowledge->setParent(id, m_parentCombo->currentData().toLongLong());
    if (!err.isOk())
    {
        showError(err.userMessage());
        return;
    }
    m_error->hide();
    refresh();
    selectNode(id);
    emit dataChanged();
}

void KnowledgePage::onMoveUp()
{
    bool ok = false;
    const qint64 id = selectedId(&ok);
    if (!ok || !m_knowledge)
        return;
    const domain::AppError err = m_knowledge->move(id, true);
    if (!err.isOk())
    {
        showError(err.userMessage());
        return;
    }
    m_error->hide();
    refresh();
    selectNode(id);
    emit dataChanged();
}

void KnowledgePage::onMoveDown()
{
    bool ok = false;
    const qint64 id = selectedId(&ok);
    if (!ok || !m_knowledge)
        return;
    const domain::AppError err = m_knowledge->move(id, false);
    if (!err.isOk())
    {
        showError(err.userMessage());
        return;
    }
    m_error->hide();
    refresh();
    selectNode(id);
    emit dataChanged();
}

} // namespace presentation
} // namespace kf
