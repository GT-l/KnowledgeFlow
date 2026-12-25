#include "KnowledgePage.h"

#include "../Theme.h"
#include "../../Application/KnowledgeService.h"
#include "../../Application/SubjectService.h"
#include "../../Domain/KnowledgeCard.h"
#include "../../Domain/Subject.h"

#include <QComboBox>
#include <QEvent>
#include <QFormLayout>
#include <QFrame>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSet>
#include <QShowEvent>
#include <QSpinBox>
#include <QTabWidget>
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

namespace
{

QString htmlList(const QStringList &items)
{
    if (items.isEmpty())
        return QString();
    QString out = QStringLiteral("<ol>");
    for (const QString &item : items)
        out += QStringLiteral("<li>%1</li>").arg(item.toHtmlEscaped());
    out += QStringLiteral("</ol>");
    return out;
}

QString cardReaderHtml(const domain::KnowledgeNode &node, const domain::KnowledgeCard &card,
                       bool isCard)
{
    const QString bg = Theme::card().name();
    const QString fg = Theme::textPrimary().name();
    const QString sub = Theme::textSecondary().name();
    const QString accent = Theme::accent().name();
    const QString soft = Theme::accentSoft().name();
    const QString border = Theme::border().name();
    const QString warnBg = Theme::isDark() ? QStringLiteral("#2B2314") : QStringLiteral("#FFF8E8");

    const auto h2 = [&](const QString &text) {
        return QStringLiteral("<h3 style=\"color:%1;margin:16px 0 6px 0;\">%2</h3>")
            .arg(accent, text.toHtmlEscaped());
    };
    const auto callout = [&](const QString &text) {
        return QStringLiteral("<div style=\"background:%1;border-left:4px solid %2;padding:10px 12px;margin:6px 0;\">%3</div>")
            .arg(soft, accent, text.toHtmlEscaped());
    };

    QString body;
    if (!isCard)
    {
        const QString raw = node.content.trimmed();
        body += h2(QStringLiteral("知识点正文"));
        const QStringList paras = (raw.isEmpty() ? node.description : raw).split(
            QStringLiteral("\n\n"), Qt::SkipEmptyParts);
        for (const QString &p : paras)
            body += QStringLiteral("<p>%1</p>").arg(p.trimmed().toHtmlEscaped().replace(
                QStringLiteral("\n"), QStringLiteral("<br>")));
        if (paras.isEmpty())
            body += QStringLiteral("<p style=\"color:%1\">暂无正文，可在「编辑与结构」页补充。</p>").arg(sub);
        return QStringLiteral("<html><body style=\"background:%1;color:%2;font-size:14px;\">%3</body></html>")
            .arg(bg, fg, body);
    }

    body += callout(card.definition.isEmpty()
                        ? QStringLiteral("资料中尚未给出明确概念定义。")
                        : card.definition);
    if (!card.keyPropositions.isEmpty())
        body += h2(QStringLiteral("关键命题与属性")) + htmlList(card.keyPropositions);
    if (!card.why.isEmpty())
        body += h2(QStringLiteral("为什么重要")) + QStringLiteral("<p>%1</p>").arg(card.why.toHtmlEscaped());
    if (!card.mechanism.isEmpty())
        body += h2(QStringLiteral("核心机制与步骤")) + htmlList(card.mechanism);
    if (!card.examples.isEmpty())
        body += h2(QStringLiteral("正例与应用")) + htmlList(card.examples);
    if (!card.counterExamples.isEmpty())
        body += h2(QStringLiteral("反例与边界条件")) + htmlList(card.counterExamples);
    if (!card.misconceptions.isEmpty())
        body += h2(QStringLiteral("常见误区与辨析")) + htmlList(card.misconceptions);
    if (!card.prerequisites.isEmpty() || !card.successors.isEmpty() || !card.related.isEmpty())
    {
        QStringList rel;
        if (!card.prerequisites.isEmpty())
            rel << QStringLiteral("先修：%1").arg(card.prerequisites.join(QStringLiteral("、")));
        if (!card.successors.isEmpty())
            rel << QStringLiteral("后续：%1").arg(card.successors.join(QStringLiteral("、")));
        if (!card.related.isEmpty())
            rel << QStringLiteral("相关：%1").arg(card.related.join(QStringLiteral("、")));
        body += h2(QStringLiteral("知识关系与先修")) + QStringLiteral("<p>%1</p>").arg(rel.join(QStringLiteral("<br>")));
    }
    if (!card.practice.isEmpty())
        body += h2(QStringLiteral("分层练习")) + htmlList(card.practice);
    if (!card.selfCheck.isEmpty())
        body += h2(QStringLiteral("自测与参考答案"))
                + QStringLiteral("<div style=\"background:%1;border:1px solid %2;padding:10px 12px;\">%3</div>")
                      .arg(warnBg, border,
                           card.selfCheck.toHtmlEscaped().replace(QStringLiteral("\n"), QStringLiteral("<br>")));
    if (!card.sourceLines.isEmpty())
        body += h2(QStringLiteral("资料来源与溯源")) + htmlList(card.sourceLines.mid(0, 6));
    return QStringLiteral("<html><body style=\"background:%1;color:%2;font-size:14px;\">%3</body></html>")
        .arg(bg, fg, body);
}

} // namespace

KnowledgePage::KnowledgePage(application::SubjectService *subjects,
                             application::KnowledgeService *knowledge, QWidget *parent)
    : QWidget(parent), m_subjects(subjects), m_knowledge(knowledge)
{
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(24, 20, 24, 20);
    lay->setSpacing(10);

    auto *headerRow = new QHBoxLayout();
    headerRow->setSpacing(16);
    auto *titleCol = new QVBoxLayout();
    auto *eyebrow = new QLabel(QStringLiteral("KNOWLEDGE ATLAS · 知识图谱本体"), this);
    eyebrow->setObjectName(QStringLiteral("eyebrow"));
    titleCol->addWidget(eyebrow);
    auto *title = new QLabel(QStringLiteral("知识体系"), this);
    title->setObjectName(QStringLiteral("pageTitle"));
    title->setFont(Theme::fontTitle());
    titleCol->addWidget(title);
    auto *subtitle = new QLabel(
        QStringLiteral("按「定义 → 命题 → 机制 → 正反例 → 误区 → 练习与自测」审阅每个知识点；只有目录或一句话的条目不会被当成已掌握。"),
        this);
    subtitle->setObjectName(QStringLiteral("pageSubtitle"));
    subtitle->setWordWrap(true);
    titleCol->addWidget(subtitle);
    headerRow->addLayout(titleCol, 1);
    auto *top = new QHBoxLayout();
    top->addWidget(new QLabel(QStringLiteral("学习主题"), this));
    m_subjectCombo = new QComboBox(this);
    m_subjectCombo->setObjectName(QStringLiteral("knowledgeSubjectCombo"));
    m_subjectCombo->setMinimumWidth(200);
    top->addWidget(m_subjectCombo);
    headerRow->addLayout(top);
    lay->addLayout(headerRow);

    auto *split = new QSplitter(Qt::Horizontal, this);
    split->setObjectName(QStringLiteral("knowledgeMainSplitter"));
    split->setChildrenCollapsible(false);

    // ---- 左：知识树导航 ----
    auto *left = new QFrame(split);
    left->setObjectName(QStringLiteral("card"));
    auto *leftLay = new QVBoxLayout(left);
    leftLay->setContentsMargins(14, 12, 14, 12);
    auto *treeHead = new QHBoxLayout();
    auto *treeTitle = new QLabel(QStringLiteral("知识目录"), left);
    treeTitle->setObjectName(QStringLiteral("sectionTitle"));
    m_treeCount = new QLabel(left);
    m_treeCount->setObjectName(QStringLiteral("hint"));
    treeHead->addWidget(treeTitle);
    treeHead->addStretch(1);
    treeHead->addWidget(m_treeCount);
    leftLay->addLayout(treeHead);
    m_filter = new QLineEdit(left);
    m_filter->setObjectName(QStringLiteral("knowledgeFilter"));
    m_filter->setPlaceholderText(QStringLiteral("搜索知识点 / 概念…"));
    leftLay->addWidget(m_filter);

    m_tree = new QTreeWidget(left);
    m_tree->setObjectName(QStringLiteral("knowledgeTree"));
    m_tree->setColumnCount(2);
    m_tree->setHeaderLabels({QStringLiteral("知识点"), QStringLiteral("状态")});
    m_tree->setRootIsDecorated(true);
    m_tree->setMinimumWidth(280);
    m_tree->header()->setStretchLastSection(false);
    m_tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    leftLay->addWidget(m_tree, 1);

    auto *treeBtns = new QHBoxLayout();
    m_upBtn = new QPushButton(QStringLiteral("上移"), left);
    m_downBtn = new QPushButton(QStringLiteral("下移"), left);
    treeBtns->addWidget(m_upBtn);
    treeBtns->addWidget(m_downBtn);
    treeBtns->addStretch(1);
    leftLay->addLayout(treeBtns);
    split->addWidget(left);

    // ---- 右：阅读 / 编辑 / 证据 三视图工作台 ----
    auto *rightPanel = new QWidget(split);
    rightPanel->setObjectName(QStringLiteral("knowledgeRightPanel"));
    auto *rightCol = new QVBoxLayout(rightPanel);
    rightCol->setContentsMargins(12, 0, 0, 0);
    rightCol->setSpacing(8);

    m_status = new QLabel(QStringLiteral("选择左侧知识点查看或编辑"), rightPanel);
    m_status->setObjectName(QStringLiteral("knowledgeStatus"));
    m_status->setWordWrap(true);
    rightCol->addWidget(m_status);

    // 所有操作按钮常驻可见：切到阅读/编辑/证据任一标签都能直接确认或保存。
    auto *actions = new QHBoxLayout();
    actions->setSpacing(6);
    auto *createBtn = new QPushButton(QStringLiteral("新建"), rightPanel);
    createBtn->setObjectName(QStringLiteral("secondaryButton"));
    auto *saveBtn = new QPushButton(QStringLiteral("保存编辑"), rightPanel);
    m_confirmBtn = new QPushButton(QStringLiteral("确认候选"), rightPanel);
    m_confirmBtn->setObjectName(QStringLiteral("knowledgeConfirmButton"));
    m_mergeBtn = new QPushButton(QStringLiteral("合并"), rightPanel);
    auto *reparentBtn = new QPushButton(QStringLiteral("移动到父节点"), rightPanel);
    m_archiveBtn = new QPushButton(QStringLiteral("归档"), rightPanel);
    for (QPushButton *b : {createBtn, saveBtn, m_confirmBtn, m_mergeBtn, reparentBtn, m_archiveBtn})
        actions->addWidget(b);
    actions->addStretch(1);
    rightCol->addLayout(actions);

    m_tabs = new QTabWidget(rightPanel);
    m_tabs->setObjectName(QStringLiteral("knowledgeDetailTabs"));

    // Tab 1：结构化知识卡阅读器
    auto *readerPage = new QWidget(m_tabs);
    auto *readerLay = new QVBoxLayout(readerPage);
    readerLay->setContentsMargins(10, 10, 10, 10);
    readerLay->setSpacing(6);
    auto *metaRow = new QHBoxLayout();
    m_readerMeta = new QLabel(QStringLiteral("选择左侧知识点查看知识卡"), readerPage);
    m_readerMeta->setObjectName(QStringLiteral("knowledgeCardMeta"));
    m_readerMeta->setWordWrap(true);
    metaRow->addWidget(m_readerMeta, 1);
    m_completenessBar = new QProgressBar(readerPage);
    m_completenessBar->setObjectName(QStringLiteral("knowledgeCompletenessBar"));
    m_completenessBar->setRange(0, 10);
    m_completenessBar->setTextVisible(false);
    m_completenessBar->setFixedWidth(110);
    m_completenessBar->setToolTip(QStringLiteral("维度完整度（0–10）"));
    m_completenessBar->setValue(0);
    metaRow->addWidget(m_completenessBar);
    readerLay->addLayout(metaRow);

    m_reader = new QTextBrowser(readerPage);
    m_reader->setObjectName(QStringLiteral("knowledgeCardReader"));
    m_reader->setOpenExternalLinks(true);
    m_reader->setMinimumHeight(220);
    readerLay->addWidget(m_reader, 1);
    m_missingLabel = new QLabel(readerPage);
    m_missingLabel->setObjectName(QStringLiteral("knowledgeMissingAspects"));
    m_missingLabel->setWordWrap(true);
    readerLay->addWidget(m_missingLabel);
    m_tabs->addTab(readerPage, QStringLiteral("知识卡阅读"));

    // Tab 2：编辑与结构（保留 knowledgeRightScroll 与全部原字段对象名）
    auto *rightScroll = new QScrollArea(m_tabs);
    rightScroll->setObjectName(QStringLiteral("knowledgeRightScroll"));
    rightScroll->setWidgetResizable(true);
    rightScroll->setFrameShape(QFrame::NoFrame);
    rightScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    rightScroll->viewport()->setAutoFillBackground(false);
    auto *right = new QWidget(rightScroll);
    right->setObjectName(QStringLiteral("knowledgeRightContent"));
    rightScroll->setWidget(right);
    auto *editLay = new QVBoxLayout(right);
    editLay->setContentsMargins(10, 12, 10, 12);
    auto *form = new QFormLayout();
    m_name = new QLineEdit(right);
    m_name->setObjectName(QStringLiteral("knowledgeName"));
    m_description = new QPlainTextEdit(right);
    m_description->setMaximumHeight(90);
    m_content = new QPlainTextEdit(right);
    m_content->setObjectName(QStringLiteral("knowledgeContentEdit"));
    m_content->setMaximumHeight(220);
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
    editLay->addLayout(form);
    auto *editHint = new QLabel(
        QStringLiteral("提示：结构化知识卡未修改正文时直接保存会保留完整卡片结构；手动改写正文后按纯文本保存。"), right);
    editHint->setObjectName(QStringLiteral("hint"));
    editHint->setWordWrap(true);
    editLay->addWidget(editHint);
    editLay->addStretch(1);
    m_tabs->addTab(rightScroll, QStringLiteral("编辑与结构"));

    // Tab 3：来源证据
    m_evidence = new QTextBrowser(m_tabs);
    m_evidence->setObjectName(QStringLiteral("knowledgeEvidence"));
    m_evidence->setOpenExternalLinks(true);
    m_evidence->setMinimumHeight(200);
    m_tabs->addTab(m_evidence, QStringLiteral("来源证据"));

    rightCol->addWidget(m_tabs, 1);
    split->addWidget(rightPanel);
    split->setStretchFactor(0, 2);
    split->setStretchFactor(1, 4);
    split->setSizes({360, 760});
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
    if (m_treeCount)
        m_treeCount->setText(err.isOk() ? QStringLiteral("%1 个节点").arg(nodes.size())
                                        : QString());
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
    if (m_reader)
        m_reader->clear();
    if (m_readerMeta)
        m_readerMeta->setText(QStringLiteral("选择左侧知识点查看知识卡"));
    if (m_missingLabel)
        m_missingLabel->clear();
    if (m_completenessBar)
        m_completenessBar->setValue(0);
    m_loadedRawContent.clear();
    m_loadedReadableContent.clear();
    m_loadedIsCard = false;
    m_status->setText(QStringLiteral("选择左侧知识点查看或编辑"));
    m_error->hide();
    setActionsEnabled(false);
}

void KnowledgePage::renderReader(qint64 id)
{
    if (!m_reader || !m_nodes.contains(id))
        return;
    if (m_rendering)
        return;
    m_rendering = true;
    const domain::KnowledgeNode &node = m_nodes.value(id);
    const domain::KnowledgeCard card = domain::KnowledgeCard::fromContent(node.content, node.name);
    const bool isCard = card.isValid();
    m_reader->setHtml(cardReaderHtml(node, card, isCard));
    if (isCard)
    {
        m_readerMeta->setText(
            QStringLiteral("%1 · 认知层级：%2 · 完整度 %3/10 · 预计 %4 分钟")
                .arg(card.knowledgeType, card.cognitiveLevel).arg(card.completeness())
                .arg(node.estimatedMinutes));
        m_completenessBar->setValue(card.completeness());
        m_missingLabel->setText(card.missingAspects.isEmpty()
            ? QStringLiteral("✓ 已具备定义、命题、机制、示例、边界、练习与来源等核心维度（详见各小节）。")
            : QStringLiteral("资料诚实缺口（未编造）：%1 —— 可导入更完整的资料后重新整理。")
                  .arg(card.missingAspects.join(QStringLiteral("、"))));
    }
    else
    {
        m_readerMeta->setText(QStringLiteral("%1 · 纯文本正文（未结构化）").arg(node.name));
        m_completenessBar->setValue(node.content.trimmed().isEmpty() ? 0 : 4);
        m_missingLabel->setText(QStringLiteral("该条目尚未生成结构化知识卡；确认后将按现有正文生成课程。"));
    }
    m_rendering = false;
}

void KnowledgePage::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if ((event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange
         || event->type() == QEvent::ApplicationPaletteChange)
        && !m_rendering && m_reader)
    {
        bool ok = false;
        const qint64 id = selectedId(&ok);
        if (ok)
            renderReader(id);
    }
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
    const domain::KnowledgeCard card = domain::KnowledgeCard::fromContent(node.content, node.name);
    m_loadedIsCard = card.isValid();
    m_loadedRawContent = node.content;
    m_content->setPlainText(card.isValid() ? card.toReadableText() : node.content);
    m_loadedReadableContent = m_content->toPlainText();
    renderReader(id);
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
    const QString editedContent = m_content->toPlainText();
    const QString contentToSave =
        (m_loadedIsCard && editedContent == m_loadedReadableContent)
            ? m_loadedRawContent
            : editedContent;
    const domain::AppError err = m_knowledge->edit(
        id, m_name->text(), m_description->toPlainText(), contentToSave,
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
