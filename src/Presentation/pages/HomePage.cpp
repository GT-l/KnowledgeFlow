#include "HomePage.h"
#include "Application/StarterCourse.h"
#include <QHeaderView>
#include <QSplitter>
#include <QScrollBar>

#include "../../Application/AcquisitionService.h"
#include "../../Application/DiscoveryPlanService.h"
#include "../../Application/DiscoveryRuntime.h"
#include "../../Application/KnowledgeDiscoveryEngine.h"
#include "../../Application/KnowledgeDiscoveryJob.h"
#include "../../Application/KnowledgeService.h"
#include "../../Application/KnowledgeTreeBuilder.h"
#include "../../Application/LessonProgressService.h"
#include "../../Application/SubjectService.h"
#include "../../Application/TopicUnderstandingService.h"
#include "../../Domain/Curriculum.h"
#include "../../Domain/Discovery.h"
#include "../../Domain/Knowledge.h"
#include "../../Domain/KnowledgeCard.h"
#include "../../Domain/LessonProgress.h"
#include "../../Infrastructure/CurriculumRepository.h"
#include "../../Infrastructure/Database.h"
#include "../../Infrastructure/DiscoveryRepository.h"
#include "../../Infrastructure/DomainProfileStore.h"
#include "../../Infrastructure/KnowledgeRepository.h"
#include "../../Infrastructure/LlmConfigStore.h"
#include "../../Infrastructure/OpenAiCompatibleEnhancer.h"
#include "../Theme.h"
#include "../UiKit.h"

#include <QCheckBox>
#include <QCoreApplication>
#include "Infrastructure/NullSemanticEnhancer.h"
#include <QFrame>

#include <algorithm>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QHash>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSet>
#include <QShowEvent>
#include <QStyle>
#include <QSpinBox>
#include <QTreeWidgetItemIterator>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace kf
{
namespace presentation
{
namespace
{

QString friendlyStage(const QString &stage)
{
    if (stage == QStringLiteral("understanding"))
        return QStringLiteral("理解主题");
    if (stage == QStringLiteral("searching"))
        return QStringLiteral("检索公开资料");
    if (stage == QStringLiteral("fetching"))
        return QStringLiteral("阅读资料");
    if (stage == QStringLiteral("extracting"))
        return QStringLiteral("整理知识点");
    if (stage == QStringLiteral("done"))
        return QStringLiteral("完成");
    if (stage == QStringLiteral("failed"))
        return QStringLiteral("失败");
    if (stage == QStringLiteral("cancelled"))
        return QStringLiteral("已停止");
    return QStringLiteral("准备中");
}

// E12-B：首页不再私有规划关键词；统一由 DiscoveryPlanService 消费 QueryPlanner 的 PlannedQuery。

} // namespace

HomePage::HomePage(const QuickDiscoveryServices &services, QWidget *parent)
    : QWidget(parent), m_services(services)
{
    buildUi();
}

HomePage::HomePage(application::SubjectService *subjectService, QWidget *parent)
    : HomePage([subjectService]() {
          QuickDiscoveryServices services;
          services.subjects = subjectService;
          return services;
      }(), parent)
{
}

bool HomePage::usingLocalSourcesOnly() const
{
    return m_localRun || (!m_localOnly->isHidden() && m_localOnly->isChecked());
}

void HomePage::buildUi()
{
    // 首页内容放进滚动区：960×600 最小窗口下若直接塞进 QVBoxLayout，
    // 布局会把 hero 压到小于 sizeHint，输入框、示例 chip 与说明文字互相重叠（组件堆叠）。
    auto *pageOuter = new QVBoxLayout(this);
    pageOuter->setContentsMargins(0, 0, 0, 0);
    pageOuter->setSpacing(0);
    auto *scroll = new QScrollArea(this);
    m_scroll = scroll;
    scroll->setObjectName(QStringLiteral("homeScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->viewport()->setAutoFillBackground(false);
    pageOuter->addWidget(scroll);

    auto *content = new QWidget(scroll);
    content->setObjectName(QStringLiteral("homeContent"));
    scroll->setWidget(content);

    auto *root = new QVBoxLayout(content);
    root->setSizeConstraint(QLayout::SetMinimumSize);
    root->setContentsMargins(28, 22, 28, 24);
    root->setSpacing(14);

    // ---- 学习闭环流程条：让用户一眼看懂「建模 → 审阅 → 计划与学习」 ----
    auto *flowStrip = new QFrame(this);
    flowStrip->setObjectName(QStringLiteral("flowStrip"));
    auto *flowLay = new QHBoxLayout(flowStrip);
    flowLay->setContentsMargins(18, 12, 18, 12);
    flowLay->setSpacing(20);
    struct StepInfo { const char *no; const char *title; const char *desc; };
    const StepInfo steps[] = {
        { "01", "主题建模与检索", "按定义、结构、原理、流程、应用与误区维度拆解并抓取原文" },
        { "02", "审阅知识体系", "在层级目录中核对每个知识点的定义、机制、示例与来源" },
        { "03", "确认计划与学习", "勾选可学知识卡，按每日时间预算生成课程与今日任务" }
    };
    for (int i = 0; i < 3; ++i)
    {
        auto *col = new QVBoxLayout();
        col->setSpacing(2);
        auto *badgeRow = new QHBoxLayout();
        auto *noLabel = new QLabel(QString::fromLatin1(steps[i].no), flowStrip);
        noLabel->setObjectName(QStringLiteral("stepBadge"));
        auto *stTitle = new QLabel(QString::fromUtf8(steps[i].title), flowStrip);
        stTitle->setObjectName(QStringLiteral("flowStepTitle"));
        badgeRow->addWidget(noLabel);
        badgeRow->addWidget(stTitle);
        badgeRow->addStretch(1);
        col->addLayout(badgeRow);
        auto *stDesc = new QLabel(QString::fromUtf8(steps[i].desc), flowStrip);
        stDesc->setObjectName(QStringLiteral("flowStepDesc"));
        stDesc->setWordWrap(true);
        col->addWidget(stDesc);
        flowLay->addLayout(col, 1);
        if (i < 2)
        {
            auto *arrow = new QLabel(QStringLiteral("→"), flowStrip);
            arrow->setObjectName(QStringLiteral("flowArrow"));
            flowLay->addWidget(arrow, 0, Qt::AlignVCenter);
        }
    }
    root->addWidget(flowStrip);

    // ---- Hero：单一目标、单一主操作 ----
    auto *hero = new QFrame(this);
    hero->setObjectName(QStringLiteral("heroCard"));
    auto *heroLay = new QVBoxLayout(hero);
    heroLay->setContentsMargins(22, 20, 22, 20);
    heroLay->setSpacing(12);

    auto *eyebrow = new QLabel(QStringLiteral("KNOWLEDGE WORKBENCH · 本地可溯源知识体系"), hero);
    eyebrow->setObjectName(QStringLiteral("eyebrow"));
    heroLay->addWidget(eyebrow);
    auto *title = new QLabel(QStringLiteral("今天想学什么？"), hero);
    title->setObjectName(QStringLiteral("pageTitle"));
    heroLay->addWidget(title);
    auto *heroSub = new QLabel(
        QStringLiteral("不是罗列一句半句的名词解释：软件从公开资料与本地文件中抽取完整知识卡，组织成层级化、可核对的课程体系。"), hero);
    heroSub->setObjectName(QStringLiteral("pageSubtitle"));
    heroSub->setWordWrap(true);
    heroLay->addWidget(heroSub);

    auto *inputRow = new QHBoxLayout();
    inputRow->setSpacing(10);
    m_topicInput = new QLineEdit(hero);
    m_topicInput->setObjectName(QStringLiteral("topicInput"));
    m_topicInput->setPlaceholderText(QStringLiteral("输入想掌握的主题，例如：C++、数据结构、操作系统…"));
    m_topicInput->setClearButtonEnabled(true);
    m_topicInput->setAccessibleName(QStringLiteral("学习主题"));
    m_topicInput->setFocus(Qt::OtherFocusReason);
    inputRow->addWidget(m_topicInput, 1);
    m_generateButton = new QPushButton(QStringLiteral("生成知识体系"), hero);
    m_generateButton->setObjectName(QStringLiteral("homeGenerateButton"));
    m_generateButton->setDefault(true);
    m_generateButton->setCursor(Qt::PointingHandCursor);
    inputRow->addWidget(m_generateButton);
    heroLay->addLayout(inputRow);

    auto *chipRow = new QHBoxLayout();
    chipRow->setSpacing(8);
    chipRow->addWidget(new QLabel(QStringLiteral("推荐"), hero));
    const QStringList examples{QStringLiteral("C++"), QStringLiteral("数据结构"),
                               QStringLiteral("Python"), QStringLiteral("机器学习"),
                               QStringLiteral("Qt")};
    for (const QString &text : examples)
    {
        auto *chip = new QPushButton(text, hero);
        chip->setObjectName(QStringLiteral("chip"));
        chip->setCursor(Qt::PointingHandCursor);
        chip->setProperty("topic", text);
        // 之前示例 chip 从未 connect：用户点「试试：C++」毫无反应。
        connect(chip, &QPushButton::clicked, this, &HomePage::onChipClicked);
        m_chips.append(chip);
        chipRow->addWidget(chip);
    }
    chipRow->addStretch(1);
    heroLay->addLayout(chipRow);

    m_domainLabel = new QLabel(hero);
    m_domainLabel->setObjectName(QStringLiteral("domainLabel"));
    m_domainLabel->setWordWrap(true);
    m_domainLabel->hide();
    heroLay->addWidget(m_domainLabel);

    auto *advancedRow = new QHBoxLayout();
    advancedRow->setSpacing(10);
    auto *advancedButton = new QPushButton(QStringLiteral("更多来源"), hero);
    advancedButton->setObjectName(QStringLiteral("ghost"));
    advancedButton->setCursor(Qt::PointingHandCursor);
    m_advancedButton = advancedButton;
    m_localOnly = new QCheckBox(QStringLiteral("仅用本地资料"), hero);
    m_localOnly->setObjectName(QStringLiteral("homeLocalOnly"));
    m_localOnly->setToolTip(QStringLiteral("先将文件导入同名主题，再从该主题已解析的资料中提取原文。本次禁用 AI。"));
    advancedRow->addWidget(m_localOnly);
    m_supplement = new QCheckBox(QStringLiteral("同时检索网络资料"), hero);
    m_supplement->setObjectName(QStringLiteral("homeWebSearch"));
    m_supplement->hide();
    advancedRow->addWidget(m_supplement);
    connect(m_supplement, &QCheckBox::toggled, this, [this](bool enabled) {
        if (enabled) m_localOnly->setChecked(false);
    });
    connect(m_localOnly, &QCheckBox::toggled, this, [this](bool enabled) {
        if (enabled) m_supplement->setChecked(false);
    });
    connect(m_topicInput, &QLineEdit::textChanged, this, [this](const QString &text) {
        const bool builtin = application::StarterCourse::supports(text);
        m_supplement->setVisible(builtin);
        if (!builtin) m_supplement->setChecked(false);
        m_localOnly->setText(builtin ? QStringLiteral("补充导入资料") : QStringLiteral("仅用本地资料"));
        m_domainLabel->hide();
        if (!m_busy) m_resultCard->hide();
    });
    advancedRow->addStretch();
    auto *importButton = new QPushButton(QStringLiteral("导入资料"), hero);
    connect(importButton, &QPushButton::clicked, this, &HomePage::requestImport);
    advancedRow->addWidget(importButton);
    advancedRow->addWidget(advancedButton);
    heroLay->addLayout(advancedRow);

    root->addWidget(hero);

    // ---- E12-I：继续学习工作区（打开首页第一眼：接着上次学 / 开始第一节课） ----
    m_continueCard = new QFrame(this);
    m_continueCard->setObjectName(QStringLiteral("homeContinueCard"));
    auto *continueLay = new QVBoxLayout(m_continueCard);
    continueLay->setContentsMargins(20, 16, 20, 16);
    continueLay->setSpacing(8);
    auto *continueHeader = new QHBoxLayout();
    continueHeader->setSpacing(10);
    auto *continueTag = new QLabel(QStringLiteral("继续学习"), m_continueCard);
    continueTag->setObjectName(QStringLiteral("sectionTitle"));
    continueHeader->addWidget(continueTag);
    continueHeader->addStretch(1);
    m_continueSummary = new QLabel(QString(), m_continueCard);
    m_continueSummary->setObjectName(QStringLiteral("continueSummary"));
    continueHeader->addWidget(m_continueSummary);
    continueLay->addLayout(continueHeader);

    m_continueTitle = new QLabel(QStringLiteral("正在读取学习进度…"), m_continueCard);
    m_continueTitle->setObjectName(QStringLiteral("continueLessonTitle"));
    m_continueTitle->setWordWrap(true);
    continueLay->addWidget(m_continueTitle);

    m_continueMeta = new QLabel(QString(), m_continueCard);
    m_continueMeta->setObjectName(QStringLiteral("continueLessonMeta"));
    m_continueMeta->setWordWrap(true);
    continueLay->addWidget(m_continueMeta);

    auto *continueActions = new QHBoxLayout();
    continueActions->setSpacing(8);
    m_continueButton = new QPushButton(QStringLiteral("继续学习"), m_continueCard);
    m_continueButton->setObjectName(QStringLiteral("homeContinueButton"));
    m_continueButton->setCursor(Qt::PointingHandCursor);
    continueActions->addWidget(m_continueButton);
    continueActions->addStretch(1);
    continueLay->addLayout(continueActions);

    m_continueList = new QListWidget(m_continueCard);
    m_continueList->setObjectName(QStringLiteral("homeContinueList"));
    styleListView(m_continueList);
    m_continueList->setMaximumHeight(Theme::listHeight(3));
    m_continueList->hide();
    connect(m_continueList, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        if (!item)
            return;
        const qint64 lessonId = item->data(Qt::UserRole).toLongLong();
        if (lessonId > 0)
            emit requestContinueLesson(lessonId);
    });
    continueLay->addWidget(m_continueList);

    connect(m_continueButton, &QPushButton::clicked, this, &HomePage::onContinueClicked);

    // ---- 进度卡：只告诉用户当前在做什么 ----
    m_progressCard = new QFrame(this);
    m_progressCard->setObjectName(QStringLiteral("card"));
    auto *progressLay = new QVBoxLayout(m_progressCard);
    progressLay->setContentsMargins(20, 16, 20, 16);
    progressLay->setSpacing(8);
    m_stageLabel = new QLabel(QStringLiteral("准备中"), m_progressCard);
    m_stageLabel->setObjectName(QStringLiteral("sectionTitle"));
    m_detailLabel = new QLabel(QStringLiteral(""), m_progressCard);
    m_detailLabel->setObjectName(QStringLiteral("pageSubtitle"));
    m_detailLabel->setWordWrap(true);
    m_progressBar = new QProgressBar(m_progressCard);
    m_progressBar->setObjectName(QStringLiteral("quickProgressBar"));
    m_progressBar->setRange(0, 100);
    progressLay->addWidget(m_stageLabel);
    progressLay->addWidget(m_detailLabel);
    progressLay->addWidget(m_progressBar);
    m_cancelButton = new QPushButton(QStringLiteral("停止生成"), m_progressCard);
    m_cancelButton->setObjectName(QStringLiteral("quickCancelButton"));
    m_cancelButton->setMaximumWidth(140);
    progressLay->addWidget(m_cancelButton, 0, Qt::AlignLeft);
    m_progressCard->hide();
    root->addWidget(m_progressCard);

    // ---- 结果卡：知识审阅工作台（左目录树 + 右完整知识卡预览 + 底部计划预算） ----
    m_resultCard = new QFrame(this);
    m_resultCard->setObjectName(QStringLiteral("homeReader"));
    auto *resultLay = new QVBoxLayout(m_resultCard);
    resultLay->setContentsMargins(20, 16, 20, 18);
    resultLay->setSpacing(10);
    auto *resultHeadRow = new QHBoxLayout();
    m_resultTitle = new QLabel(QStringLiteral("知识体系已生成"), m_resultCard);
    m_resultTitle->setObjectName(QStringLiteral("sectionTitle"));
    resultHeadRow->addWidget(m_resultTitle);
    resultHeadRow->addStretch(1);
    m_selectAll = new QPushButton(QStringLiteral("全选可学内容"), m_resultCard);
    m_selectAll->setObjectName(QStringLiteral("homeSelectReadable"));
    connect(m_selectAll, &QPushButton::clicked, this, [this]() {
        bool check = false;
        for (QTreeWidgetItemIterator it(m_resultTree); *it; ++it)
            if (!(*it)->isHidden() && (*it)->data(0, Qt::CheckStateRole).isValid() && (*it)->checkState(0) != Qt::Checked)
                check = true;
        for (QTreeWidgetItemIterator it(m_resultTree); *it; ++it)
            if (!(*it)->isHidden() && (*it)->data(0, Qt::CheckStateRole).isValid())
                (*it)->setCheckState(0, check ? Qt::Checked : Qt::Unchecked);
        m_selectAll->setText(check ? QStringLiteral("取消全选") : QStringLiteral("全选可学内容"));
    });
    resultHeadRow->addWidget(m_selectAll);
    resultLay->addLayout(resultHeadRow);

    m_resultSummary = new QLabel(QStringLiteral(""), m_resultCard);
    m_resultSummary->setObjectName(QStringLiteral("pageSubtitle"));
    m_resultSummary->setWordWrap(true);
    resultLay->addWidget(m_resultSummary);
    m_structureStats = new QLabel(QString(), m_resultCard);
    m_structureStats->setObjectName(QStringLiteral("homeStructureStats"));
    m_structureStats->setWordWrap(true);
    resultLay->addWidget(m_structureStats);

    auto *treeSearchRow = new QHBoxLayout();
    auto *treeFilter = new QLineEdit(m_resultCard);
    treeFilter->setObjectName(QStringLiteral("homeTreeFilter"));
    treeFilter->setPlaceholderText(QStringLiteral("筛选目录中的知识点…"));
    treeFilter->setClearButtonEnabled(true);
    treeSearchRow->addWidget(treeFilter, 1);
    auto *expandAllBtn = new QPushButton(QStringLiteral("展开全部"), m_resultCard);
    expandAllBtn->setObjectName(QStringLiteral("ghost"));
    connect(expandAllBtn, &QPushButton::clicked, this, [this] { m_resultTree->expandAll(); });
    treeSearchRow->addWidget(expandAllBtn);
    resultLay->addLayout(treeSearchRow);

    m_resultTree = new QTreeWidget(m_resultCard);
    m_resultTree->setObjectName(QStringLiteral("quickResultTree"));
    m_resultTree->setColumnCount(2);
    m_resultTree->setIndentation(14);
    m_resultTree->setHeaderLabels({QStringLiteral("知识点 / 模块"), QStringLiteral("状态")});
    m_resultTree->setMinimumWidth(230);
    styleTreeView(m_resultTree);
    m_resultTree->header()->setStretchLastSection(false);
    m_resultTree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_resultTree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    connect(treeFilter, &QLineEdit::textChanged, this, [this](const QString &q) {
        const QString needle = q.trimmed();
        auto applyNode = [&](auto &&self, QTreeWidgetItem *item) -> bool {
            const bool selfHit = needle.isEmpty()
                || item->text(0).contains(needle, Qt::CaseInsensitive)
                || item->data(0, Qt::UserRole + 1).toString().contains(needle, Qt::CaseInsensitive);
            bool childHit = false;
            for (int i = 0; i < item->childCount(); ++i)
                if (self(self, item->child(i)))
                    childHit = true;
            const bool visible = selfHit || childHit;
            item->setHidden(!visible);
            if (!needle.isEmpty() && childHit)
                item->setExpanded(true);
            return visible;
        };
        for (int i = 0; i < m_resultTree->topLevelItemCount(); ++i)
            applyNode(applyNode, m_resultTree->topLevelItem(i));
    });

    auto *reading = new QSplitter(Qt::Horizontal, m_resultCard);
    reading->setObjectName(QStringLiteral("homeWorkbenchSplitter"));
    reading->setChildrenCollapsible(false);
    reading->setMinimumHeight(320);
    reading->setMaximumHeight(520);
    reading->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    auto *treePane = new QFrame(reading);
    treePane->setObjectName(QStringLiteral("homeTreePane"));
    auto *treePaneLay = new QVBoxLayout(treePane);
    treePaneLay->setContentsMargins(0, 0, 0, 0);
    treePaneLay->addWidget(m_resultTree, 1);
    reading->addWidget(treePane);

    auto *previewShell = new QFrame(reading);
    previewShell->setObjectName(QStringLiteral("homePreviewShell"));
    auto *previewShellLay = new QVBoxLayout(previewShell);
    previewShellLay->setContentsMargins(14, 12, 14, 12);
    previewShellLay->setSpacing(6);
    auto *previewHead = new QHBoxLayout();
    m_previewTitle = new QLabel(QStringLiteral("知识卡预览"), previewShell);
    m_previewTitle->setObjectName(QStringLiteral("homePreviewTitle"));
    previewHead->addWidget(m_previewTitle, 1);
    m_previewMeta = new QLabel(QString(), previewShell);
    m_previewMeta->setObjectName(QStringLiteral("homePreviewMeta"));
    previewHead->addWidget(m_previewMeta);
    previewShellLay->addLayout(previewHead);

    auto *reader = new QScrollArea(previewShell);
    reader->setObjectName(QStringLiteral("homePreviewScroll"));
    reader->setWidgetResizable(true);
    reader->setFrameShape(QFrame::NoFrame);
    reader->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    reader->setMinimumWidth(260);
    previewShellLay->addWidget(reader, 1);
    reading->addWidget(previewShell);
    reading->setStretchFactor(0, 2);
    reading->setStretchFactor(1, 3);
    reading->setSizes({340, 560});
    resultLay->addWidget(reading);

    m_preview = new QLabel(previewShell);
    m_preview->setObjectName(QStringLiteral("homeEvidencePreview"));
    m_preview->setTextFormat(Qt::PlainText);
    m_preview->setWordWrap(true);
    m_preview->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    m_preview->setAccessibleName(QStringLiteral("课文与来源"));
    m_preview->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    m_preview->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
    reader->setWidget(m_preview);
    connect(m_resultTree, &QTreeWidget::currentItemChanged, this, [this, reader](QTreeWidgetItem *item) {
        if (!item || !m_services.knowledge)
        {
            m_preview->clear();
            if (m_previewMeta)
                m_previewMeta->clear();
            return;
        }
        if (m_previewTitle)
            m_previewTitle->setText(item->text(0));
        const int comp = item->data(0, Qt::UserRole + 3).toInt();
        if (m_previewMeta)
            m_previewMeta->setText(comp >= 0
                ? QStringLiteral("知识卡维度完整度 %1/10").arg(comp)
                : QStringLiteral("纯文本资料"));
        QString text = item->data(0, Qt::UserRole + 1).toString();
        QList<domain::KnowledgeEvidence> sources;
        const auto err = m_services.knowledge->evidence(item->data(0, Qt::UserRole).toLongLong(), &sources);
        if (!err.isOk())
            text += QStringLiteral("\n读取依据失败：") + err.userMessage();
        for (const auto &source : sources)
        {
            if (source.resourceUrl.startsWith(QStringLiteral("qrc:/courses/")))
                text += QStringLiteral("\n\n来源：") + source.resourceTitle;
            else if (source.resourceId > 0)
                text += QStringLiteral("\n%1 · 段落 #%2  %3")
                            .arg(source.resourceTitle).arg(source.segmentId).arg(source.resourceUrl);
        }
        text.replace(QStringLiteral("```cpp\n"), QStringLiteral("示例程序\n"));
        text.replace(QStringLiteral("\n```\n"), QStringLiteral("\n"));
        m_preview->setText(text);
        reader->verticalScrollBar()->setValue(0);
    });
    auto *budget = new QHBoxLayout();
    m_days = new QSpinBox(m_resultCard);
    m_days->setObjectName(QStringLiteral("homeStudyDays"));
    m_days->setRange(1, 30);
    m_days->setValue(30);
    m_days->setSuffix(QStringLiteral(" 天"));
    m_minutes = new QSpinBox(m_resultCard);
    m_minutes->setObjectName(QStringLiteral("homeDailyMinutes"));
    m_minutes->setRange(5, 480);
    m_minutes->setValue(45);
    m_minutes->setSuffix(QStringLiteral(" 分钟"));
    budget->addWidget(new QLabel(QStringLiteral("学习周期"), m_resultCard));
    budget->addWidget(m_days);
    budget->addWidget(new QLabel(QStringLiteral("每天"), m_resultCard));
    budget->addWidget(m_minutes);
    budget->addStretch();
    resultLay->addLayout(budget);
    auto *resultBtnRow = new QHBoxLayout();
    // 下一步主入口：直接把刚生成的知识体系排成学习计划，避免用户自己翻页找按钮。
    m_goPlanButton = new QPushButton(QStringLiteral("生成学习计划"), m_resultCard);
    m_goPlanButton->setObjectName(QStringLiteral("homeGoPlanButton"));
    m_goPlanButton->setCursor(Qt::PointingHandCursor);
    m_studySelected = new QPushButton(QStringLiteral("学习本课"), m_resultCard);
    m_studySelected->setObjectName(QStringLiteral("homeStudySelected"));
    m_studySelected->hide();
    connect(m_studySelected, &QPushButton::clicked, this, [this] {
        const auto *item = m_resultTree->currentItem();
        if (!item || !m_services.database || !m_courseReady) return;
        const auto nodeId = item->data(0, Qt::UserRole).toLongLong();
        infra::CurriculumRepository repo(*m_services.database);
        qint64 lessonId = 0;
        const auto err = repo.readyLessonForKnowledge(m_subjectId, nodeId, &lessonId);
        if (err.isOk())
            emit requestContinueLesson(lessonId);
        else
            m_resultSummary->setText(err.userMessage());
    });
    connect(m_resultTree, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *item) {
        m_studySelected->setEnabled(item && item->data(0, Qt::UserRole + 2).toBool());
    });
    resultBtnRow->addWidget(m_studySelected);
    resultBtnRow->addWidget(m_goPlanButton);
    m_openKnowledgeButton = new QPushButton(QStringLiteral("编辑知识点"), m_resultCard);
    m_openKnowledgeButton->setObjectName(QStringLiteral("quickOpenKnowledgeButton"));
    m_openKnowledgeButton->setCursor(Qt::PointingHandCursor);
    resultBtnRow->addWidget(m_openKnowledgeButton);
    resultBtnRow->addStretch();
    resultLay->addLayout(resultBtnRow);
    m_resultCard->setMinimumHeight(520);
    m_resultCard->hide();
    root->addWidget(m_resultCard);
    root->addWidget(m_continueCard);

    // ---- 真实主题列表（保持首页可核对数据，不做虚假统计） ----
    auto *subjectsHeader = new QHBoxLayout();
    subjectsHeader->setSpacing(10);
    auto *subjectsTitle = new QLabel(QStringLiteral("我的学习主题"), this);
    subjectsTitle->setObjectName(QStringLiteral("sectionTitle"));
    subjectsHeader->addWidget(subjectsTitle);
    subjectsHeader->addStretch(1);
    // 直接进入今天的学习：今日任务页会自动选中今天的第一个任务并展示「标题 / 内容 / 示例」。
    m_startTodayButton = new QPushButton(QStringLiteral("今日任务"), this);
    m_startTodayButton->setObjectName(QStringLiteral("homeStartTodayButton"));
    m_startTodayButton->setCursor(Qt::PointingHandCursor);
    connect(m_startTodayButton, &QPushButton::clicked, this, &HomePage::requestStartToday);
    subjectsHeader->addWidget(m_startTodayButton);
    root->addLayout(subjectsHeader);

    m_contentLay = new QVBoxLayout();
    m_contentLay->setSpacing(Theme::spacingUnit());
    root->addLayout(m_contentLay);
    root->addStretch(1);

    connect(m_generateButton, &QPushButton::clicked, this, &HomePage::onGenerateClicked);
    connect(m_topicInput, &QLineEdit::returnPressed, this, &HomePage::onGenerateClicked);
    connect(m_cancelButton, &QPushButton::clicked, this, [this]() {
        if (m_job)
            m_job->cancel();
    });
    connect(m_openKnowledgeButton, &QPushButton::clicked, this, [this]() {
        if (m_subjectId > 0)
            emit requestOpenKnowledge(m_subjectId);
    });
    connect(m_goPlanButton, &QPushButton::clicked, this, &HomePage::confirmAndGenerate);
    connect(advancedButton, &QPushButton::clicked, this, &HomePage::requestOpenDiscovery);

    rebuildSubjects();
    rebuildContinueCard();
}

void HomePage::refresh()
{
    rebuildSubjects();
    rebuildContinueCard();
}

void HomePage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (!m_busy && !m_resultCard->isHidden())
        refreshResultTree();
    // 从学习会话返回首页时刷新「继续学习」：不刷新会停留上次的课时。
    refresh();
}

void HomePage::onContinueClicked()
{
    if (m_continueLessonId > 0)
        emit requestContinueLesson(m_continueLessonId);
}

void HomePage::rebuildSubjects()
{
    while (QLayoutItem *item = m_contentLay->takeAt(0))
    {
        if (QWidget *w = item->widget())
        {
            w->hide();
            w->deleteLater();
        }
        delete item;
    }
    m_emptyLabel = nullptr;
    m_errorState = nullptr;
    m_retryButton = nullptr;
    m_createButton = nullptr;
    m_subjectList = nullptr;

    if (!m_services.subjects)
    {
        renderDataError(QStringLiteral("本地数据库未打开"));
        return;
    }
    QList<domain::Subject> subjects;
    int subjectCount = 0;
    const domain::AppError err = m_services.subjects->list(&subjectCount, &subjects);
    if (!err.isOk())
    {
        renderDataError(err.userMessage());
        return;
    }

    if (subjectCount == 0)
    {
        m_emptyLabel = new QLabel(this);
        m_emptyLabel->setObjectName(QStringLiteral("pageSubtitle"));
        m_emptyLabel->setWordWrap(true);
        m_emptyLabel->setText(QStringLiteral("还没有学习主题。试试 C++ 入门，离线学习 12 课，编写成绩统计程序。"));
        m_emptyLabel->setProperty("state", QStringLiteral("empty"));
        m_contentLay->addWidget(m_emptyLabel);
    }
    else
    {
        m_subjectList = new QListWidget(this);
        styleListView(m_subjectList);
        for (const domain::Subject &s : subjects)
        {
            auto *item = new QListWidgetItem(
                s.name,
                m_subjectList);
            // 存 id：首页主题列表此前是纯展示，点任何一条都没有反应。
            item->setData(Qt::UserRole, s.id);
        }
        // 按实际条数给高度：只有 1 个主题时不再留一大块空白，多于 4 条时滚动。
        m_subjectList->setMaximumHeight(qMin(subjects.size(), 4) * 30 + 14);
        connect(m_subjectList, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
            if (!item)
                return;
            const qint64 subjectId = item->data(Qt::UserRole).toLongLong();
            if (subjectId > 0)
                emit requestOpenKnowledge(subjectId);
        });
        m_contentLay->addWidget(m_subjectList);
    }

    m_createButton = new QPushButton(QStringLiteral("创建学习主题"), this);
    // 视觉上降级为次要操作，避免与主操作「生成知识体系」争夺注意力。
    // 用统一的 secondaryButton 样式（圆角/内边距/三态由 Theme QSS 提供），
    // 不再内联覆盖全局样式——旧版内联只写背景/颜色，在 Windows 上丢圆角与交互反馈。
    m_createButton->setObjectName(QStringLiteral("secondaryButton"));
    m_createButton->setCursor(Qt::PointingHandCursor);
    m_createButton->setMaximumWidth(180);
    connect(m_createButton, &QPushButton::clicked, this, &HomePage::requestCreateSubject);
    m_contentLay->addWidget(m_createButton, 0, Qt::AlignLeft);
}

void HomePage::rebuildContinueCard()
{
    if (!m_continueCard || !m_continueTitle || !m_continueMeta || !m_continueButton
        || !m_continueList || !m_continueSummary)
        return;

    m_continueLessonId = 0;
    m_continueCard->show();
    m_continueSummary->clear();
    m_continueList->clear();
    m_continueList->hide();
    m_continueButton->hide();
    m_continueCard->setProperty("state", QStringLiteral("normal"));

    auto showNotice = [this](const QString &title, const QString &detail, const QString &state) {
        m_continueCard->setVisible(state != QStringLiteral("empty"));
        m_continueTitle->setText(title);
        m_continueMeta->setText(detail);
        m_continueCard->setProperty("state", state);
        m_continueCard->style()->unpolish(m_continueCard);
        m_continueCard->style()->polish(m_continueCard);
    };

    if (!m_services.lessonProgress || !m_services.database || !m_services.subjects)
    {
        showNotice(QStringLiteral("暂未接入学习进度服务"),
                   QStringLiteral("本地数据库或课时进度服务不可用，无法读取未完成课时；"
                                  "可以继续输入主题生成知识体系。"),
                   QStringLiteral("unavailable"));
        return;
    }

    QList<domain::Subject> subjects;
    int subjectCount = 0;
    const domain::AppError subjectErr = m_services.subjects->list(&subjectCount, &subjects);
    if (!subjectErr.isOk())
    {
        showNotice(QStringLiteral("读取学习进度失败：%1").arg(subjectErr.userMessage()),
                   QStringLiteral("数据来自本地数据库，读取失败时不会显示假的进度。"),
                   QStringLiteral("error"));
        return;
    }

    struct ContinueEntry
    {
        qint64 lessonId = 0;
        qint64 subjectId = 0;
        QString title;
        QString subjectName;
        int estimatedMinutes = 15;
        domain::LessonProgressStatus status = domain::LessonProgressStatus::Unvisited;
        double masteryScore = 0.0;
        int accumulatedSeconds = 0;
        int lastPosition = 0;
        QString startedAt;
    };

    infra::CurriculumRepository curriculum(*m_services.database);
    QList<ContinueEntry> entries;
    QString firstReadError;
    for (const domain::Subject &subject : subjects)
    {
        QList<domain::LessonProgressRecord> records;
        const domain::AppError recErr =
            m_services.lessonProgress->listBySubject(subject.id, &records);
        if (!recErr.isOk())
        {
            if (firstReadError.isEmpty())
                firstReadError = recErr.userMessage();
            continue;
        }
        QHash<qint64, domain::LessonProgressRecord> byLesson;
        for (const domain::LessonProgressRecord &record : records)
            byLesson.insert(record.lessonId, record);

        QList<infra::CurriculumRepository::LessonRow> lessons;
        const domain::AppError lessonErr = curriculum.listLessons(subject.id, &lessons);
        if (!lessonErr.isOk())
        {
            if (firstReadError.isEmpty())
                firstReadError = lessonErr.userMessage();
            continue;
        }
        for (const infra::CurriculumRepository::LessonRow &lesson : lessons)
        {
            ContinueEntry entry;
            entry.lessonId = lesson.id;
            entry.subjectId = subject.id;
            entry.title = lesson.title.isEmpty()
                              ? QStringLiteral("课时 #%1").arg(lesson.id)
                              : lesson.title;
            entry.subjectName = subject.name;
            entry.estimatedMinutes = lesson.estimatedMinutes > 0 ? lesson.estimatedMinutes : 15;
            const auto it = byLesson.constFind(lesson.id);
            if (it != byLesson.constEnd())
            {
                entry.status = it->status;
                entry.masteryScore = it->masteryScore;
                entry.accumulatedSeconds = it->accumulatedSeconds;
                entry.lastPosition = it->lastPosition;
                entry.startedAt = it->startedAt;
            }
            entries.append(entry);
        }
    }

    if (entries.isEmpty())
    {
        if (!firstReadError.isEmpty())
        {
            showNotice(QStringLiteral("读取学习进度失败：%1").arg(firstReadError),
                       QStringLiteral("数据来自本地数据库，读取失败时不会显示假的进度。"),
                       QStringLiteral("error"));
            return;
        }
        showNotice(QStringLiteral("还没有可继续的课时"),
                   QStringLiteral("输入上方主题并生成知识体系，再到「今日任务」开始第一节课；"
                                  "学过的课时会出现在这里。"),
                   QStringLiteral("empty"));
        return;
    }

    int mastered = 0;
    int verified = 0;
    int learning = 0;
    int needsReview = 0;
    for (const ContinueEntry &entry : entries)
    {
        switch (entry.status)
        {
        case domain::LessonProgressStatus::Mastered:    ++mastered; break;
        case domain::LessonProgressStatus::Verified:    ++verified; break;
        case domain::LessonProgressStatus::Learning:    ++learning; break;
        case domain::LessonProgressStatus::NeedsReview: ++needsReview; break;
        default: break;
        }
    }
    m_continueSummary->setText(
        QStringLiteral("共 %1 课时 · 已掌握 %2 · 已学完 %3 · 学习中 %4 · 需复习 %5")
            .arg(entries.size())
            .arg(mastered)
            .arg(mastered + verified)
            .arg(learning)
            .arg(needsReview));

    // 优先级：学习中（最近开始）→ 需复习（分数最低）→ 未开始（顺序第一节）→
    // 已学完未验证（顺序第一节）→ 已验证/已掌握视作已完成巩固。
    auto rankOf = [](domain::LessonProgressStatus status) {
        switch (status)
        {
        case domain::LessonProgressStatus::Learning:    return 0;
        case domain::LessonProgressStatus::NeedsReview: return 1;
        case domain::LessonProgressStatus::Unvisited:   return 2;
        case domain::LessonProgressStatus::Completed:   return 3;
        case domain::LessonProgressStatus::Verified:    return 4;
        case domain::LessonProgressStatus::Mastered:    return 5;
        }
        return 6;
    };

    int best = -1;
    int bestRank = 99;
    for (int i = 0; i < entries.size(); ++i)
    {
        const ContinueEntry &entry = entries.at(i);
        const int rank = rankOf(entry.status);
        if (rank > 3)
            continue;
        bool better = false;
        if (rank < bestRank)
        {
            better = true;
        }
        else if (rank == bestRank && best >= 0)
        {
            const ContinueEntry &current = entries.at(best);
            if (rank == 0)
                better = entry.startedAt > current.startedAt;
            else if (rank == 1)
                better = entry.masteryScore < current.masteryScore;
        }
        if (better)
        {
            best = i;
            bestRank = rank;
        }
    }

    if (best < 0)
    {
        showNotice(QStringLiteral("所有课时都已通过验证"),
                   QStringLiteral("共 %1 课时，全部已验证或已掌握。"
                                  "到「练习与复习」做自测巩固，或输入新主题开始下一门。")
                       .arg(entries.size()),
                   QStringLiteral("done"));
        return;
    }

    const ContinueEntry &primary = entries.at(best);
    m_continueLessonId = primary.lessonId;
    m_continueTitle->setText(primary.title);

    QString detail = primary.subjectName;
    switch (primary.status)
    {
    case domain::LessonProgressStatus::Learning:
        detail += QStringLiteral(" · 学习中");
        if (primary.accumulatedSeconds > 0)
            detail += QStringLiteral(" · 已累计 %1 分钟")
                          .arg(qMax(1, primary.accumulatedSeconds / 60));
        if (primary.lastPosition > 0)
            detail += QStringLiteral(" · 上次停在第 %1 节").arg(primary.lastPosition + 1);
        m_continueButton->setText(QStringLiteral("继续学习"));
        break;
    case domain::LessonProgressStatus::NeedsReview:
        detail += QStringLiteral(" · 需要复习巩固");
        if (primary.masteryScore > 0.0)
            detail += QStringLiteral(" · 掌握度 %1")
                          .arg(static_cast<int>(qRound(primary.masteryScore)));
        m_continueButton->setText(QStringLiteral("继续学习"));
        break;
    case domain::LessonProgressStatus::Completed:
        detail += QStringLiteral(" · 已学完，尚未通过自测验证");
        if (primary.masteryScore > 0.0)
            detail += QStringLiteral(" · 掌握度 %1")
                          .arg(static_cast<int>(qRound(primary.masteryScore)));
        m_continueButton->setText(QStringLiteral("继续学习"));
        break;
    case domain::LessonProgressStatus::Unvisited:
    default:
        detail += QStringLiteral(" · 未开始 · 预计 %1 分钟").arg(primary.estimatedMinutes);
        m_continueButton->setText(QStringLiteral("开始学习 →"));
        break;
    }
    m_continueMeta->setText(detail);
    m_continueButton->show();

    // 接下来最多 3 条（不含主推课时）；点击任一条直接打开该课时。
    auto statusLabel = [](domain::LessonProgressStatus status) {
        switch (status)
        {
        case domain::LessonProgressStatus::Learning:    return QStringLiteral("学习中");
        case domain::LessonProgressStatus::Completed:   return QStringLiteral("已学完，待验证");
        case domain::LessonProgressStatus::Verified:    return QStringLiteral("已验证");
        case domain::LessonProgressStatus::Mastered:    return QStringLiteral("已掌握");
        case domain::LessonProgressStatus::NeedsReview: return QStringLiteral("需复习");
        case domain::LessonProgressStatus::Unvisited:   return QStringLiteral("未开始");
        }
        return QStringLiteral("未开始");
    };
    int listed = 0;
    for (int i = 0; i < entries.size() && listed < 3; ++i)
    {
        if (i == best)
            continue;
        const ContinueEntry &entry = entries.at(i);
        auto *item = new QListWidgetItem(
            QStringLiteral("%1 · %2 · %3").arg(entry.subjectName, entry.title,
                                               statusLabel(entry.status)),
            m_continueList);
        item->setData(Qt::UserRole, entry.lessonId);
        ++listed;
    }
    if (listed > 0)
        m_continueList->show();
}

void HomePage::renderDataError(const QString &reason)
{
    m_errorState = new QLabel(this);
    m_errorState->setObjectName(QStringLiteral("dataErrorState"));
    m_errorState->setWordWrap(true);
    m_errorState->setText(QStringLiteral("读取学习主题失败：%1").arg(reason));
    setState(m_errorState, QStringLiteral("error"));
    m_contentLay->addWidget(m_errorState);

    m_retryButton = new QPushButton(QStringLiteral("重试"), this);
    m_retryButton->setObjectName(QStringLiteral("retryButton"));
    m_retryButton->setCursor(Qt::PointingHandCursor);
    connect(m_retryButton, &QPushButton::clicked, this, &HomePage::requestRetry);
    m_contentLay->addWidget(m_retryButton, 0, Qt::AlignLeft);
}

void HomePage::onGenerateClicked()
{
    generateKnowledgeSystem(m_topicInput ? m_topicInput->text() : QString());
}

void HomePage::onChipClicked()
{
    auto *chip = qobject_cast<QPushButton *>(sender());
    if (!chip)
        return;
    const QString topic = chip->property("topic").toString();
    if (m_topicInput)
        m_topicInput->setText(topic);
    generateKnowledgeSystem(topic);
}

void HomePage::setBusy(bool busy)
{
    m_busy = busy;
    m_localOnly->setEnabled(!busy);
    m_supplement->setEnabled(!busy);
    m_selectAll->setEnabled(!busy);
    if (m_generateButton)
        m_generateButton->setEnabled(!busy && m_services.database && m_services.subjects);
    if (m_topicInput)
        m_topicInput->setEnabled(!busy);
    if (m_cancelButton)
        m_cancelButton->setVisible(busy);
    // 示例 chip 与「高级采集工具」必须一起禁用：
    // 否则生成过程中点 chip 会再次触发生成（旧实现里 onChipClicked 根本没接线，
    // 修好接线后这条就变成了真实的后门）。
    for (QPushButton *chip : m_chips)
        chip->setEnabled(!busy);
    if (m_advancedButton)
        m_advancedButton->setEnabled(!busy);
}

void HomePage::showGenerationProgress(int percent, const QString &stage)
{
    setStage(QStringLiteral("生成课程"),
             stage.isEmpty() ? QStringLiteral("正在组织课程并生成教学内容…") : stage,
             qBound(0, percent, 100));
}

void HomePage::finishGeneration(bool ok, const QString &message)
{
    setStage(ok ? QStringLiteral("课程就绪") : QStringLiteral("生成失败"),
             message.isEmpty()
                 ? (ok ? QStringLiteral("课程内容已生成，可进入学习。")
                       : QStringLiteral("课程内容生成失败，请查看原因或重试。"))
                 : message,
             ok ? 100 : 0);
    setBusy(false);
    m_courseReady = ok;
    m_studySelected->setVisible(ok);
    m_resultTree->setEnabled(true);
    if (!m_resultCard->isHidden())
        refreshResultTree();
    m_days->setEnabled(!ok);
    m_minutes->setEnabled(!ok);
    m_goPlanButton->setEnabled(true);
    m_goPlanButton->setText(ok ? QStringLiteral("查看学习计划 →") : QStringLiteral("重试生成课程"));
    m_resultSummary->setText(message);
    m_progressCard->setVisible(!ok);
    refresh();
}

void HomePage::setStage(const QString &stage, const QString &detail, int percent)
{
    if (m_progressCard)
        m_progressCard->show();
    if (m_stageLabel)
        m_stageLabel->setText(stage);
    if (m_detailLabel)
        m_detailLabel->setText(detail);
    if (m_progressBar)
        m_progressBar->setValue(qBound(0, percent, 100));
    // 旧实现在这里调用 QCoreApplication::processEvents()：会在生成中途投递用户事件，
    // 而此时后台任务还没启动，「再次生成」的守卫拦不住第二次触发。
    // 发现引擎本身已通过定时器在主线程发 progress，不需要手工泵事件。
}

bool HomePage::generateKnowledgeSystem(const QString &topicText)
{
    const QString topic = topicText.trimmed();
    if (topic.isEmpty())
    {
        m_domainLabel->show();
        m_domainLabel->setText(QStringLiteral("请先输入一个主题，例如 C++。"));
        return false;
    }
    if (m_busy || (m_job && m_job->isRunning()))
        return false;
    if (!m_services.database || !m_services.subjects)
    {
        m_domainLabel->show();
        m_domainLabel->setText(QStringLiteral("知识发现不可用：本地数据库未打开，无法生成知识体系。"));
        return false;
    }

    setBusy(true);
    m_resultCard->hide();
    m_courseReady = false;
    m_studySelected->hide();
    m_topicInput->setText(topic);
    const bool starter = application::StarterCourse::supports(topic);
    m_localRun = starter ? !m_supplement->isChecked() : m_localOnly->isChecked();
    m_goPlanButton->setText(QStringLiteral("生成学习计划"));
    m_days->setEnabled(true);
    m_minutes->setEnabled(true);
    m_taskId = 0;
    m_subjectId = 0;
    setStage(QStringLiteral("理解主题"), QStringLiteral("正在识别「%1」的领域与知识点结构…").arg(topic), 8);

    // 2. 主题：同名复用，否则自动创建
    QList<domain::Subject> subjects;
    int count = 0;
    const domain::AppError listErr = m_services.subjects->list(&count, &subjects);
    if (!listErr.isOk())
    {
        setStage(QStringLiteral("失败"), listErr.userMessage(), 0);
        setBusy(false);
        return false;
    }
    for (const domain::Subject &s : subjects)
    {
        if (s.name.trimmed() == topic)
        {
            m_subjectId = s.id;
            break;
        }
    }
    if (m_subjectId <= 0)
    {
        const domain::AppError createErr = m_services.subjects->create(
            topic, topic, QStringLiteral("由一步式知识发现自动创建"), &m_subjectId);
        if (!createErr.isOk() || m_subjectId <= 0)
        {
            setStage(QStringLiteral("失败"),
                     createErr.isOk() ? QStringLiteral("创建主题失败：未获得主题 id")
                                      : createErr.userMessage(), 0);
            setBusy(false);
            return false;
        }
        rebuildSubjects();
    }

    if (starter && m_localRun && !m_localOnly->isChecked())
    {
        const auto err = application::StarterCourse::prepare(*m_services.database, m_subjectId);
        setBusy(false);
        if (!err.isOk())
        {
            setStage(QStringLiteral("讲义加载失败"), err.userMessage(), 0);
            return false;
        }
        m_progressCard->hide();
        refreshResultTree();
        showResult(topic, 0, QString());
        return true;
    }

    // 1. 主题理解 + QueryPlanner 查询计划（规则/领域包 + 可选 AI 丰富；无用户操作）
    std::shared_ptr<domain::ISemanticEnhancer> enhancer = m_services.enhancer;
    if (m_localRun)
        enhancer = std::make_shared<infra::NullSemanticEnhancer>();
    else if (!enhancer)
        enhancer = infra::LlmConfigStore::makeEnhancer();
    const bool llmActive = enhancer && enhancer->available();
    if (llmActive)
        setStage(QStringLiteral("理解主题"), QStringLiteral("正在用 AI 规划「%1」的课程体系…").arg(topic), 8);

    domain::DiscoveryConfig planConfig;
    planConfig.language = QStringLiteral("zh");
    planConfig.useLlmEnhancement = llmActive;
    planConfig.maxQueriesPerNode = llmActive ? 2 : 5;
    application::DiscoveryPlanService planService(*m_services.database,
                                                  m_services.acquisition
                                                      ? &m_services.acquisition->providerRegistry()
                                                      : nullptr);
    planService.setEnhancer(enhancer);
    domain::TopicUnderstandingResult understood;
    QList<domain::PlannedQuery> plannedQueries;
    const domain::AppError analyzeErr =
        planService.plan(topic, QStringLiteral("zh"), planConfig, &understood, &plannedQueries);
    if (!analyzeErr.isOk())
    {
        setStage(QStringLiteral("失败"), analyzeErr.userMessage(), 0);
        setBusy(false);
        return false;
    }

    // 3. 任务配置：默认全部支持关键词搜索的来源，合理预算
    QStringList providers;
    if (m_services.acquisition)
    {
        for (const domain::ProviderInfo &info : m_services.acquisition->providerRegistry().infos())
        {
            const auto provider = m_services.acquisition->providerRegistry().find(info.id);
            if (provider && provider->capabilities().keywordSearch)
                providers.append(info.id);
        }
    }
    // 重新生成前清掉旧版发现留下的空壳候选（无正文/占位简介），避免旧碎片继续混在树里。
    {
        infra::KnowledgeRepository knowledgeRepo(*m_services.database);
        int removed = 0;
        const auto cleanup = knowledgeRepo.removeEmptyDiscoveryNodes(m_subjectId, &removed);
        if (!cleanup.isOk())
        {
            setStage(QStringLiteral("清理失败"), cleanup.userMessage(), 0);
            setBusy(false);
            return false;
        }
    }
    QJsonObject config;
    config.insert(QStringLiteral("language"), QStringLiteral("zh"));
    config.insert(QStringLiteral("useLlmEnhancement"), llmActive);
    // LLM 校对模式下每页都要串行调用大模型（免费模型单次约 10-30 秒），
    // 因此使用更小的发现预算并限制总时长，保证几分钟内产出可读知识体系。
    config.insert(QStringLiteral("maxDepth"), llmActive ? 2 : 3);
    config.insert(QStringLiteral("maxNodes"), llmActive ? 26 : 80);
    config.insert(QStringLiteral("maxPages"), llmActive ? 4 : 50);
    config.insert(QStringLiteral("maxTotalQueries"), llmActive ? 8 : 160);
    config.insert(QStringLiteral("maxQueriesPerNode"), llmActive ? 2 : 5);
    config.insert(QStringLiteral("maxResultsPerQuery"), llmActive ? 4 : 6);
    config.insert(QStringLiteral("maxRuntimeSeconds"), llmActive ? 120 : 300);
    config.insert(QStringLiteral("staleRoundsToStop"), 3);
    config.insert(QStringLiteral("providers"), QJsonArray::fromStringList(providers));

    infra::DiscoveryRepository repo(*m_services.database);
    domain::DiscoveryTaskRecord task;
    task.subjectId = m_subjectId;
    task.rootTopic = topic;
    task.language = QStringLiteral("zh");
    task.configJson = QString::fromUtf8(QJsonDocument(config).toJson(QJsonDocument::Compact));
    const domain::AppError taskErr = repo.createTask(task, &m_taskId);
    if (!taskErr.isOk() || m_taskId <= 0)
    {
        setStage(QStringLiteral("失败"), taskErr.userMessage(), 0);
        setBusy(false);
        return false;
    }

    // 4. 由 DiscoveryPlanService 落库 PlannedQuery 与 depth=1 节点（QueryPlanner 唯一入口）
    qint64 rootId = 0;
    int legacyFallback = 0;
    const domain::AppError planErr = planService.persist(m_taskId, m_subjectId, understood,
                                                          plannedQueries, &rootId,
                                                          &legacyFallback);
    if (!planErr.isOk() || rootId <= 0)
    {
        repo.deleteTask(m_taskId);
        setStage(QStringLiteral("失败"), planErr.isOk() ? QStringLiteral("计划落库失败")
                                                        : planErr.userMessage(), 0);
        setBusy(false);
        return false;
    }

    // 5. 后台执行（回调来自真实来源装配或测试注入）
    application::DiscoverySourceCallbacks callbacks = m_services.discoveryCallbacks;
    if (m_localRun)
        callbacks = application::DiscoverySourceCallbacks();
    else if (!callbacks.search && !callbacks.fetch && m_services.acquisition)
        callbacks = application::makeDiscoverySourceCallbacks(m_services.acquisition->providerRegistry());
    if (llmActive)
        callbacks.enhancer = enhancer;
    if (m_job)
        m_job->deleteLater();
    m_job = new application::KnowledgeDiscoveryJob(*m_services.database, callbacks, this);
    connect(m_job, &application::KnowledgeDiscoveryJob::progress, this,
            [this](qint64, const QString &stage, const QString &keyword, int, int, int, int,
                   int discovered, int, int pagesFetched, int, int) {
                const int percent = qBound(5, 10 + discovered * 3 + pagesFetched * 2, 95);
                setStage(friendlyStage(stage),
                         keyword.isEmpty() ? QStringLiteral("正在整理知识点…")
                                           : QStringLiteral("正在处理：%1").arg(keyword),
                         percent);
            });
    connect(m_job, &application::KnowledgeDiscoveryJob::finished, this,
            &HomePage::onDiscoveryFinished);
    setStage(QStringLiteral("检索资料"),
             m_localRun ? QStringLiteral("正在整理同一主题下已解析的本地资料…")
             : llmActive ? QStringLiteral("正在检索公开资料并用 AI 校对知识点…")
                       : QStringLiteral("正在检索并阅读公开资料…"),
             20);
    m_job->start(m_taskId);
    return true;
}

void HomePage::onDiscoveryFinished(int errorCode, const QString &errorMessage,
                                   const QString &stopReason, int, int, int, int, int, int)
{
    setBusy(false);
    // 页面可能已被重建（重试路径），此时数据库指针可能已经失效：先判空再解引用。
    if (!m_services.database)
    {
        setStage(QStringLiteral("生成失败"), QStringLiteral("本地数据库未打开，无法整理知识体系。"), 0);
        return;
    }
    if (errorCode != 0)
    {
        setStage(QStringLiteral("生成失败"), errorMessage.isEmpty() ? QStringLiteral("未知错误")
                                                                    : errorMessage, 0);
        return;
    }
    if (stopReason == QStringLiteral("cancelled"))
    {
        setStage(QStringLiteral("已停止"), QStringLiteral("已经生成的知识点会保留，可再次生成继续扩展。"), 100);
        return;
    }

    setStage(QStringLiteral("整理知识点"), QStringLiteral("正在把发现结果整理成知识体系…"), 96);

    application::KnowledgeTreeBuilder builder(*m_services.database);
    application::TreeBuildStats stats;
    auto err = builder.build(m_subjectId, m_taskId, application::TreeBuildOptions(), &stats);
    if (!err.isOk() || !m_services.knowledge)
    {
        setStage(QStringLiteral("整理失败"), err.isOk() ? QStringLiteral("知识服务不可用") : err.userMessage(), 0);
        return;
    }
    // 树构建可能补建占位候选：用本次检索的真实证据再兜底一次正文，避免只剩标题。
    (void)application::KnowledgeDiscoveryEngine::fillMissingCandidateBodies(
        *m_services.database, m_subjectId, m_taskId);
    infra::DiscoveryRepository repo(*m_services.database);
    QList<domain::DiscoveryResultRecord> results;
    err = repo.listResults(m_taskId, &results);
    if (!err.isOk())
    {
        setStage(QStringLiteral("来源读取失败"), err.userMessage(), 0);
        return;
    }
    QSet<QString> providers;
    for (const auto &r : results)
        if (r.resourceId > 0 && !r.provider.isEmpty())
            providers.insert(r.provider);

    if (application::StarterCourse::supports(m_topicInput->text()))
    {
        err = application::StarterCourse::prepare(*m_services.database, m_subjectId);
        if (!err.isOk())
        {
            setStage(QStringLiteral("讲义加载失败"), err.userMessage(), 0);
            return;
        }
    }
    m_progressCard->hide();
    refreshResultTree();
    if (m_resultTree->topLevelItemCount() == 0)
        return;
    showResult(m_topicInput->text().trimmed(), providers.size(), stopReason);
}

int HomePage::studyDays() const { return m_days->value(); }
int HomePage::dailyMinutes() const { return m_minutes->value(); }

void HomePage::confirmAndGenerate()
{
    if (m_busy || !m_services.knowledge || m_subjectId <= 0)
        return;
    if (m_courseReady)
    {
        emit requestGeneratePlan(m_subjectId);
        return;
    }
    QList<qint64> selected;
    bool confirmed = false;
    for (QTreeWidgetItemIterator it(m_resultTree); *it; ++it)
    {
        if ((*it)->data(0, Qt::UserRole + 2).toBool())
            confirmed = true;
        else if ((*it)->checkState(0) == Qt::Checked)
            selected.append((*it)->data(0, Qt::UserRole).toLongLong());
    }
    if (selected.isEmpty() && !confirmed)
    {
        m_resultSummary->setText(QStringLiteral("请勾选有正文的候选。若只有目录，请先导入资料或编辑知识点补充正文。"));
        return;
    }
    const auto err = m_services.knowledge->confirmSelection(m_subjectId, selected);
    if (!err.isOk())
    {
        m_resultSummary->setText(err.userMessage());
        return;
    }
    refreshResultTree();
    setBusy(true);
    m_cancelButton->hide();
    m_resultTree->setEnabled(false);
    m_days->setEnabled(false);
    m_minutes->setEnabled(false);
    m_goPlanButton->setEnabled(false);
    setStage(QStringLiteral("生成课程"), QStringLiteral("正在整理已确认的知识点…"), 5);
    emit courseGenerationReady(m_subjectId);
}

void HomePage::showResult(const QString &topic, int uniqueSources, const QString &stopReason)
{
    m_resultTitle->setText(QStringLiteral("%1  ·  %2 项可学").arg(topic).arg(m_readableCount));
    Q_UNUSED(stopReason);
    if (m_readableCount == 0)
        m_resultSummary->setText(QStringLiteral("没有找到正文。请导入同主题的资料，或从更多来源添加网页。"));
    else if (application::StarterCourse::supports(topic))
        m_resultSummary->setText(QStringLiteral("C++17 入门 · 选择左侧课时预览讲义，勾选后生成计划。"));
    else
        m_resultSummary->setText(m_localRun ? QStringLiteral("本地资料 · 勾选要学习的内容。")
            : QStringLiteral("公开来源 %1 类 · 阅读原文后勾选要学习的内容。").arg(uniqueSources));
    if (m_resultCard)
        m_resultCard->show();
    // 结果卡的两个按钮在还没有主题 id 时点了不会有任何反应：直接置灰。
    if (m_openKnowledgeButton)
        m_openKnowledgeButton->setEnabled(m_subjectId > 0);
    if (m_goPlanButton)
        m_goPlanButton->setEnabled(m_subjectId > 0 && m_readableCount > 0);
    // 首页内容在滚动区里：生成完成后自动滚到结果卡，确保下一步按钮在视口内可点
    // （小窗口/大字体下结果卡可能落在折叠线以下，用户会以为「没有入口」）。
    if (m_scroll && m_resultCard)
    {
        // 先立即滚动一次（先激活布局，让刚显示的结果卡拿到真实几何），
        // 再在事件循环下一拍补一次：仅靠 singleShot 时，测试/快速点击可能在
        // 定时器触发前就点「生成学习计划」，按钮仍在视口外导致点击未命中
        // （macOS x64 车道 v0.0.11/v0.0.12 两次复现）。
        if (m_scroll->widget() && m_scroll->widget()->layout())
            m_scroll->widget()->layout()->activate();
        m_scroll->ensureWidgetVisible(m_resultCard, 0, 12);
        QTimer::singleShot(0, this, [this]() {
            if (m_scroll && m_resultCard)
                m_scroll->ensureWidgetVisible(m_resultCard, 0, 12);
        });
    }
}

void HomePage::refreshResultTree()
{
    if (!m_resultTree || !m_services.knowledge)
        return;
    m_resultTree->clear();
    m_readableCount = 0;
    m_selectAll->setText(QStringLiteral("全选可学内容"));
    m_selectAll->setVisible(!m_courseReady);
    QList<domain::KnowledgeNode> nodes;
    const auto err = m_services.knowledge->list(m_subjectId, &nodes);
    if (!err.isOk())
    {
        setStage(QStringLiteral("读取失败"), err.userMessage(), 0);
        return;
    }
    nodes.removeIf([](const auto &n) { return n.reviewStatus == domain::KnowledgeReviewStatus::Archived; });
    const auto hasBody = [](const auto &n) {
        return !n.content.trimmed().isEmpty()
            || (!n.description.trimmed().isEmpty()
                && !n.description.startsWith(QStringLiteral("知识发现候选"))
                && !n.description.startsWith(QStringLiteral("来自知识发现任务")));
    };
    // 旧版仅有关键词的自动候选仍可在知识体系编辑，避免它们淹没新讲义。
    if (application::StarterCourse::supports(m_topicInput->text()) && m_localRun)
        nodes.removeIf([&](const auto &n) {
            return n.reviewStatus == domain::KnowledgeReviewStatus::Candidate
                && (n.algorithm.startsWith(QStringLiteral("e11-")) || n.algorithm.startsWith(QStringLiteral("e10-")))
                && !hasBody(n);
        });
    if (nodes.isEmpty())
    {
        setStage(QStringLiteral("未找到可用资料"), QStringLiteral("请换一个关键词或导入本地资料。"), 0);
        return;
    }
    QTreeWidgetItem *firstReadable = nullptr;
    int structuredCards = 0;
    int completenessSum = 0;
    int withExamples = 0;
    auto populate = [&](QTreeWidgetItem *item, const domain::KnowledgeNode &n) {
        const bool confirmed = n.reviewStatus == domain::KnowledgeReviewStatus::Confirmed;
        const bool readable = hasBody(n);
        if (readable) ++m_readableCount;
        item->setData(0, Qt::UserRole, n.id);
        const domain::KnowledgeCard card = domain::KnowledgeCard::fromContent(n.content, n.name);
        if (card.isValid())
        {
            ++structuredCards;
            completenessSum += card.completeness();
            if (!card.examples.isEmpty())
                ++withExamples;
        }
        item->setData(0, Qt::UserRole + 3, card.isValid() ? card.completeness() : -1);
        const QString body = card.isValid() ? card.toReadableText() : n.content.trimmed();
        item->setData(0, Qt::UserRole + 1, readable
            ? (body.isEmpty() ? n.description : body)
            : QStringLiteral("只有目录，暂缺可核对的正文。"));
        item->setData(0, Qt::UserRole + 2, confirmed && readable);
        item->setText(0, n.name);
        item->setText(1, !readable ? QStringLiteral("缺正文")
                         : confirmed ? QStringLiteral("已确认") : QStringLiteral("待确认"));
        if (!confirmed && readable && !m_courseReady)
            item->setCheckState(0, Qt::Unchecked);
        if (readable && (!m_courseReady || confirmed) && !firstReadable)
            firstReadable = item;
    };
    QSet<qint64> added;
    std::sort(nodes.begin(), nodes.end(), [](const domain::KnowledgeNode &a,
                                             const domain::KnowledgeNode &b) {
        return a.sortOrder == b.sortOrder ? a.id < b.id : a.sortOrder < b.sortOrder;
    });
    auto appendChildren = [&](auto &&self, qint64 parentId, QTreeWidgetItem *parentItem,
                              int depth) -> void {
        if (depth > 4)
            return;
        for (const domain::KnowledgeNode &n : nodes)
        {
            if (n.parentId != parentId || added.contains(n.id))
                continue;
            added.insert(n.id);
            auto *item = new QTreeWidgetItem(parentItem ? parentItem : m_resultTree->invisibleRootItem());
            populate(item, n);
            self(self, n.id, item, depth + 1);
        }
    };
    appendChildren(appendChildren, 0, nullptr, 0);
    // 父节点缺失/环形数据不得导致知识点消失：作为根节点补齐。
    for (const domain::KnowledgeNode &n : nodes)
    {
        if (added.contains(n.id))
            continue;
        auto *item = new QTreeWidgetItem(m_resultTree);
        populate(item, n);
    }
    m_resultTree->expandToDepth(1);
    m_resultTree->setCurrentItem(firstReadable ? firstReadable : m_resultTree->topLevelItem(0));
    if (firstReadable)
        m_resultTree->scrollToItem(firstReadable);
    if (m_structureStats)
    {
        const int avg = structuredCards > 0 ? qRound(static_cast<double>(completenessSum) / structuredCards) : 0;
        m_structureStats->setText(
            QStringLiteral("体系概览：%1 个一级模块 · %2 个知识条目 · %3 张结构化知识卡 · 平均维度完整度 %4/10 · 含正例/示例 %5 个")
                .arg(m_resultTree->topLevelItemCount()).arg(nodes.size())
                .arg(structuredCards).arg(avg).arg(withExamples));
    }
    m_selectAll->setEnabled(m_readableCount > 0);
    if (!firstReadable)
        m_preview->setText(QStringLiteral("本次只有目录，没有足够的正文。请导入本地资料或编辑知识点，再生成课程。"));
}

} // namespace presentation
} // namespace kf
