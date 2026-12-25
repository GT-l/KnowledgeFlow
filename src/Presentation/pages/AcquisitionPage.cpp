#include "Presentation/pages/AcquisitionPage.h"

#include <QComboBox>
#include <QFrame>
#include <QGroupBox>
#include <QHash>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSize>
#include <QShowEvent>
#include <QSpinBox>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>

#include <memory>
#include <utility>

#include "Application/AcquisitionService.h"
#include "Application/CoverageService.h"
#include "Application/DiscoveryRuntime.h"
#include "Application/KnowledgeCandidateExtractor.h"
#include "Application/KnowledgeDiscoveryEngine.h"
#include "Application/KnowledgeDiscoveryJob.h"
#include "Application/KnowledgeService.h"
#include "Application/SubjectService.h"
#include "Application/TopicUnderstandingService.h"
#include "Domain/AppError.h"
#include "Domain/Knowledge.h"
#include "Domain/KnowledgeCard.h"
#include "Domain/Relation.h"
#include "Domain/Subject.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/DiscoveryRepository.h"
#include "Infrastructure/DomainProfileStore.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/LlmConfigStore.h"
#include "Infrastructure/OpenAiCompatibleEnhancer.h"
#include "Infrastructure/RelationRepository.h"
#include "Infrastructure/SubjectRepository.h"
#include "Presentation/Theme.h"
#include "Presentation/UiKit.h"

namespace kf
{
namespace presentation
{

AcquisitionPage::AcquisitionPage(application::AcquisitionService *acquisition,
                                 application::SubjectService *subjects,
                                 QWidget *parent)
    : AcquisitionPage(acquisition, subjects, nullptr, application::DiscoverySourceCallbacks(),
                      parent)
{
}

AcquisitionPage::AcquisitionPage(application::AcquisitionService *acquisition,
                                 application::SubjectService *subjects,
                                 infra::Database *database,
                                 application::DiscoverySourceCallbacks discoveryCallbacks,
                                 QWidget *parent)
    : QWidget(parent)
    , m_acquisition(acquisition)
    , m_subjects(subjects)
    , m_database(database)
    , m_discoveryCallbacks(std::move(discoveryCallbacks))
{
    setObjectName(QStringLiteral("acquisitionPage"));
    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);
    auto *scroll = new QScrollArea(this);
    scroll->setObjectName(QStringLiteral("acquisitionScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *content = new QWidget(scroll);
    scroll->setWidget(content);
    rootLayout->addWidget(scroll);
    auto *outer = new QVBoxLayout(content);
    outer->setContentsMargins(Theme::pageMargins());
    outer->setSpacing(10);

    auto *title = makeTitle(QStringLiteral("网络采集"), this);
    outer->addWidget(title);

    // UX：把“怎么用”压缩成一句话；长说明折叠，避免一进页面就是一堵字墙。
    auto *hint = new QLabel(
        QStringLiteral("推荐流程：① 输入主题 →「分析主题与关键词」；② 勾选关键词和来源；"
                       "③「开始发现」→ 到「知识体系」确认候选。旧采集工具在页面下方。"),
        this);
    hint->setObjectName(QStringLiteral("acqShortHint"));
    hint->setFont(Theme::fontBody());
    hint->setWordWrap(true);
    outer->addWidget(hint);

    auto *detailsToggle = new QPushButton(QStringLiteral("详细说明 ▾"), this);
    detailsToggle->setObjectName(QStringLiteral("acqDetailsToggle"));
    detailsToggle->setCheckable(true);
    detailsToggle->setCursor(Qt::PointingHandCursor);
    detailsToggle->setMaximumWidth(140);
    auto *details = new QLabel(
        QStringLiteral("旧工具：输入关键词后点「细化关键词」取回候选词，勾选后点「用所选词搜索」；"
                       "或点「展开知识点」按条目结构列出知识点，勾选后点「抓取所选知识点」生成知识点树；"
                       "也可直接搜索、勾选结果抓取，或粘贴 http/https 网址抓取。"
                       "抓取结果复用解析管线清洗正文，候选需到「知识体系」页人工确认；"
                       "只接受 UTF-8 文本页面。搜索/抓取在主线程同步执行，慢网络时界面会等待。"),
        this);
    details->setObjectName(QStringLiteral("acqDetailedHint"));
    details->setFont(Theme::fontSecondary());
    details->setWordWrap(true);
    details->hide();
    connect(detailsToggle, &QPushButton::toggled, this,
            [details, detailsToggle](bool checked) {
                details->setVisible(checked);
                detailsToggle->setText(checked ? QStringLiteral("收起说明 ▴")
                                               : QStringLiteral("详细说明 ▾"));
            });
    outer->addWidget(detailsToggle, 0, Qt::AlignLeft);
    outer->addWidget(details);

    if (!m_acquisition || !m_subjects)
    {
        auto *unavailable = new QLabel(
            QStringLiteral("网络采集服务不可用：读不到本地数据，无法联网获取资料。"), this);
        unavailable->setObjectName(QStringLiteral("acqUnavailable"));
        unavailable->setWordWrap(true);
        setState(unavailable, QStringLiteral("error"));
        outer->addWidget(unavailable);
        outer->addStretch(1);
        return;
    }

    // UX：本页定位为高级工具；首页的一步式发现才是默认路径。
    auto *advancedNotice = new QLabel(
        QStringLiteral("这里是高级工具：可以手动选择来源、调整关键词并观察每一步。"
                       "多数情况下请回到首页输入主题，一键生成知识体系。"), this);
    advancedNotice->setObjectName(QStringLiteral("hint"));
    advancedNotice->setWordWrap(true);
    outer->addWidget(advancedNotice);

    buildDiscoverySection(outer);

    auto *legacyTitle = makeSectionTitle(
        QStringLiteral("手动资料采集（可选：按关键词或网址逐条抓取）"), this);
    outer->addWidget(legacyTitle);

    auto *controls = new QWidget(this);
    // 主题/关键词/条数/搜索/细化/展开 共 6 个控件排一行会横向溢出，
    // 窄窗口下「搜索」按钮被裁掉。改用可换行布局。
    auto *controlLayout = new FlowLayout(controls, 0, 8, 8);

    m_subjectCombo = new QComboBox(controls);
    m_subjectCombo->setObjectName(QStringLiteral("acqSubjectCombo"));
    controlLayout->addWidget(m_subjectCombo);

    m_keywordEdit = new QLineEdit(controls);
    m_keywordEdit->setObjectName(QStringLiteral("acqKeywordEdit"));
    m_keywordEdit->setPlaceholderText(QStringLiteral("输入关键词，例如：互斥锁 / mutex"));
    m_keywordEdit->setClearButtonEnabled(true);
    controlLayout->addWidget(m_keywordEdit, 1);

    m_maxResultsSpin = new QSpinBox(controls);
    m_maxResultsSpin->setObjectName(QStringLiteral("acqMaxResultsSpin"));
    m_maxResultsSpin->setRange(1, 20);
    m_maxResultsSpin->setValue(10);
    m_maxResultsSpin->setPrefix(QStringLiteral("最多 "));
    m_maxResultsSpin->setSuffix(QStringLiteral(" 条"));
    controlLayout->addWidget(m_maxResultsSpin);

    m_searchButton = new QPushButton(QStringLiteral("搜索"), controls);
    m_searchButton->setObjectName(QStringLiteral("acqSearchButton"));
    controlLayout->addWidget(m_searchButton);
    m_suggestButton = new QPushButton(QStringLiteral("细化关键词"), controls);
    m_suggestButton->setObjectName(QStringLiteral("acqSuggestButton"));
    m_suggestButton->setToolTip(QStringLiteral("根据输入词取回更详细的候选关键词，勾选后确认再搜索"));
    controlLayout->addWidget(m_suggestButton);
    m_expandButton = new QPushButton(QStringLiteral("展开知识点"), controls);
    m_expandButton->setObjectName(QStringLiteral("acqExpandButton"));
    m_expandButton->setToolTip(
        QStringLiteral("按维基条目结构（章节大纲 + 相关条目）展开该关键词下的知识点，勾选后抓取生成知识点树"));
    controlLayout->addWidget(m_expandButton);
    outer->addWidget(controls);

    // E08：关键词细化区——候选词可勾选，确认后才用于正式搜索。
    auto *suggestRow = new QWidget(this);
    auto *suggestLayout = new QVBoxLayout(suggestRow);
    suggestLayout->setContentsMargins(0, 0, 0, 0);
    suggestLayout->setSpacing(6);
    auto *suggestHint = new QLabel(
        QStringLiteral("细化关键词（勾选需要的词，点「用所选词搜索」；点击原「搜索」则直接用上方输入的词）："),
        suggestRow);
    suggestHint->setFont(Theme::fontSecondary());
    suggestHint->setWordWrap(true);
    suggestLayout->addWidget(suggestHint);
    m_suggestionList = new QListWidget(suggestRow);
    m_suggestionList->setObjectName(QStringLiteral("acqSuggestionList"));
    m_suggestionList->setSelectionMode(QAbstractItemView::NoSelection);
    styleListView(m_suggestionList);
    m_suggestionList->setMaximumHeight(140);
    suggestLayout->addWidget(m_suggestionList);
    m_useSuggestionsButton = new QPushButton(QStringLiteral("用所选词搜索"), suggestRow);
    m_useSuggestionsButton->setObjectName(QStringLiteral("acqUseSuggestionsButton"));
    suggestLayout->addWidget(m_useSuggestionsButton);
    outer->addWidget(suggestRow);

    // E10：知识点展开区——按维基条目结构列出章节大纲与相关条目，勾选后抓取生成知识点树。
    auto *expandRow = new QWidget(this);
    auto *expandLayout = new QVBoxLayout(expandRow);
    expandLayout->setContentsMargins(0, 0, 0, 0);
    expandLayout->setSpacing(6);
    auto *expandHint = new QLabel(
        QStringLiteral("知识点展开（按维基条目结构列出章节大纲与相关条目；章节默认勾选、相关条目需额外抓取页面；"
                       "勾选后点「抓取所选知识点」生成以该条目为根的知识点树）："),
        expandRow);
    expandHint->setFont(Theme::fontSecondary());
    expandHint->setWordWrap(true);
    expandLayout->addWidget(expandHint);
    m_expansionList = new QListWidget(expandRow);
    m_expansionList->setObjectName(QStringLiteral("acqExpansionList"));
    m_expansionList->setSelectionMode(QAbstractItemView::NoSelection);
    styleListView(m_expansionList);
    m_expansionList->setMaximumHeight(180);
    expandLayout->addWidget(m_expansionList);
    m_collectExpandedButton = new QPushButton(QStringLiteral("抓取所选知识点"), expandRow);
    m_collectExpandedButton->setObjectName(QStringLiteral("acqCollectExpandedButton"));
    expandLayout->addWidget(m_collectExpandedButton);
    outer->addWidget(expandRow);

    auto *urlRow = new QWidget(this);
    auto *urlLayout = new QHBoxLayout(urlRow);
    urlLayout->setContentsMargins(0, 0, 0, 0);
    urlLayout->setSpacing(8);
    m_urlEdit = new QLineEdit(urlRow);
    m_urlEdit->setObjectName(QStringLiteral("acqUrlEdit"));
    m_urlEdit->setPlaceholderText(
        QStringLiteral("或直接粘贴网页地址（http/https），例如：https://example.com/article"));
    m_urlEdit->setClearButtonEnabled(true);
    urlLayout->addWidget(m_urlEdit, 1);
    m_urlButton = new QPushButton(QStringLiteral("抓取该网址"), urlRow);
    m_urlButton->setObjectName(QStringLiteral("acqUrlFetchButton"));
    urlLayout->addWidget(m_urlButton);
    outer->addWidget(urlRow);

    m_resultList = new QListWidget(this);
    m_resultList->setObjectName(QStringLiteral("acqResultList"));
    m_resultList->setSelectionMode(QAbstractItemView::ExtendedSelection);
    styleListView(m_resultList);
    outer->addWidget(m_resultList, 1);

    auto *actions = new QWidget(this);
    auto *actionLayout = new QHBoxLayout(actions);
    actionLayout->setContentsMargins(0, 0, 0, 0);
    actionLayout->setSpacing(8);
    m_selectAllButton = new QPushButton(QStringLiteral("全选"), actions);
    m_selectAllButton->setObjectName(QStringLiteral("acqSelectAllButton"));
    actionLayout->addWidget(m_selectAllButton);
    m_collectButton = new QPushButton(QStringLiteral("抓取并提取候选"), actions);
    m_collectButton->setObjectName(QStringLiteral("acqCollectButton"));
    actionLayout->addWidget(m_collectButton);
    actionLayout->addStretch(1);
    outer->addWidget(actions);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("acqStatus"));
    m_statusLabel->setWordWrap(true);
    m_statusLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    outer->addWidget(m_statusLabel);

    connect(m_subjectCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        clearResults();
        clearSuggestions();
        clearExpansion();
        setStatus(QStringLiteral("已切换学习主题，请重新细化、展开或搜索。"), false);
    });
    connect(m_searchButton, &QPushButton::clicked, this, &AcquisitionPage::onSearchClicked);
    connect(m_keywordEdit, &QLineEdit::returnPressed, this, &AcquisitionPage::onSearchClicked);
    connect(m_suggestButton, &QPushButton::clicked, this, &AcquisitionPage::onSuggestClicked);
    connect(m_useSuggestionsButton, &QPushButton::clicked, this,
            &AcquisitionPage::onUseSuggestionsClicked);
    connect(m_expandButton, &QPushButton::clicked, this, &AcquisitionPage::onExpandClicked);
    connect(m_collectExpandedButton, &QPushButton::clicked, this,
            &AcquisitionPage::onCollectExpandedClicked);
    connect(m_urlButton, &QPushButton::clicked, this, &AcquisitionPage::onUrlClicked);
    connect(m_urlEdit, &QLineEdit::returnPressed, this, &AcquisitionPage::onUrlClicked);
    connect(m_selectAllButton, &QPushButton::clicked, m_resultList, &QListWidget::selectAll);
    connect(m_collectButton, &QPushButton::clicked, this, &AcquisitionPage::onCollectClicked);

    reloadSubjects();
    if (m_subjectCombo && m_subjectCombo->count() > 0 && m_statusLabel
        && m_statusLabel->text().isEmpty())
    {
        setStatus(QStringLiteral("选择学习主题并输入关键词搜索，再勾选要抓取的文章。"), false);
    }
}

void AcquisitionPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    reloadSubjects();
}

void AcquisitionPage::reloadSubjects()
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
        setStatus(QStringLiteral("读取学习主题失败：%1").arg(err.message()), true);
        if (m_searchButton)
            m_searchButton->setEnabled(false);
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

    const bool hasSubject = m_subjectCombo->count() > 0;
    if (m_searchButton)
        m_searchButton->setEnabled(hasSubject);
    if (m_suggestButton)
        m_suggestButton->setEnabled(hasSubject);
    if (m_useSuggestionsButton)
        m_useSuggestionsButton->setEnabled(hasSubject);
    if (m_expandButton)
        m_expandButton->setEnabled(hasSubject);
    if (m_collectExpandedButton)
        m_collectExpandedButton->setEnabled(hasSubject);
    if (m_collectButton)
        m_collectButton->setEnabled(hasSubject);
    if (m_urlButton)
        m_urlButton->setEnabled(hasSubject);
    if (!hasSubject)
        setStatus(QStringLiteral("还没有学习主题：请先在「学习主题」创建主题，再联网采集。"), true);
}

qint64 AcquisitionPage::selectedSubjectId() const
{
    if (!m_subjectCombo || m_subjectCombo->currentIndex() < 0)
        return 0;
    return m_subjectCombo->currentData().toLongLong();
}

void AcquisitionPage::clearResults()
{
    m_results.clear();
    if (m_resultList)
        m_resultList->clear();
}

void AcquisitionPage::clearSuggestions()
{
    m_suggestions.clear();
    if (m_suggestionList)
        m_suggestionList->clear();
}

void AcquisitionPage::clearExpansion()
{
    m_expansion = domain::KnowledgeExpansion();
    if (m_expansionList)
        m_expansionList->clear();
}

void AcquisitionPage::setStatus(const QString &text, bool error)
{
    if (!m_statusLabel)
        return;
    m_statusLabel->setText(text);
    m_statusLabel->setStyleSheet(
        QStringLiteral("color: %1;")
            .arg(error ? Theme::error().name() : Theme::textPrimary().name()));
}

bool AcquisitionPage::suggestKeywords(const QString &keyword, int maxSuggestions)
{
    clearSuggestions();
    if (!m_acquisition)
    {
        setStatus(QStringLiteral("细化关键词失败：网络采集服务不可用。"), true);
        return false;
    }
    const qint64 subjectId = selectedSubjectId();
    if (subjectId <= 0)
    {
        setStatus(QStringLiteral("细化关键词失败：请先选择学习主题。"), true);
        return false;
    }
    if (keyword.trimmed().isEmpty())
    {
        setStatus(QStringLiteral("请先输入简单关键词，例如「互斥锁」，再点「细化关键词」。"), true);
        return false;
    }

    QList<domain::KeywordSuggestion> suggestions;
    const int limit = qBound(1, maxSuggestions, 50);
    const domain::AppError err =
        m_acquisition->suggestKeywords(subjectId, keyword.trimmed(), limit, &suggestions);
    if (!err.isOk())
    {
        QString text = QStringLiteral("细化关键词失败：%1").arg(err.message());
        if (err.code() == domain::ErrorCode::PermissionDenied)
            text += QStringLiteral("（归档主题只读，不能联网采集）");
        if (err.code() == domain::ErrorCode::NetworkError
            || err.code() == domain::ErrorCode::HttpStatusError)
        {
            text += QStringLiteral("\n关键词建议来源暂时不可达：仍可在下方「直接粘贴」网址抓取，"
                                   "或点「搜索」直接用原词尝试。");
        }
        setStatus(text, true);
        return false;
    }

    m_suggestions = suggestions;
    for (int i = 0; i < m_suggestions.size(); ++i)
    {
        const domain::KeywordSuggestion &item = m_suggestions.at(i);
        QString text = item.keyword;
        if (!item.description.isEmpty())
            text += QStringLiteral(" — %1").arg(item.description);
        QListWidgetItem *row = new QListWidgetItem(text, m_suggestionList);
        row->setFlags(row->flags() | Qt::ItemIsUserCheckable);
        row->setCheckState(Qt::Unchecked);
        row->setData(Qt::UserRole, i);
    }
    setStatus(QStringLiteral("已取回 %1 个更详细的关键词。勾选需要的词后点「用所选词搜索」；"
                             "不勾选也可直接点原「搜索」用输入的词。")
                  .arg(m_suggestions.size()),
              false);
    return true;
}

bool AcquisitionPage::searchWithSelectedSuggestions(int maxResults)
{
    if (m_suggestions.isEmpty() || !m_suggestionList)
    {
        setStatus(QStringLiteral("请先点「细化关键词」取得候选词，再勾选后搜索。"), true);
        return false;
    }
    QStringList chosen;
    for (int i = 0; i < m_suggestionList->count(); ++i)
    {
        QListWidgetItem *row = m_suggestionList->item(i);
        if (!row || row->checkState() != Qt::Checked)
            continue;
        const int index = row->data(Qt::UserRole).toInt();
        if (index >= 0 && index < m_suggestions.size())
            chosen.append(m_suggestions.at(index).keyword);
    }
    if (chosen.isEmpty())
    {
        setStatus(QStringLiteral("请至少勾选一个候选关键词，再点「用所选词搜索」。"), true);
        return false;
    }
    const QString combined = chosen.join(QLatin1Char(' '));
    if (m_keywordEdit)
        m_keywordEdit->setText(combined);
    return search(combined, maxResults);
}

bool AcquisitionPage::expandKnowledgePoints(const QString &keyword)
{
    clearExpansion();
    if (!m_acquisition)
    {
        setStatus(QStringLiteral("展开知识点失败：网络采集服务不可用。"), true);
        return false;
    }
    const qint64 subjectId = selectedSubjectId();
    if (subjectId <= 0)
    {
        setStatus(QStringLiteral("展开知识点失败：请先选择学习主题。"), true);
        return false;
    }
    if (keyword.trimmed().isEmpty())
    {
        setStatus(QStringLiteral("请先输入关键词，例如「互斥锁」，再点「展开知识点」。"), true);
        return false;
    }

    domain::KnowledgeExpansion expansion;
    const domain::AppError err =
        m_acquisition->expandKnowledgePoints(subjectId, keyword.trimmed(), &expansion);
    if (!err.isOk())
    {
        QString text = QStringLiteral("展开知识点失败：%1").arg(err.message());
        if (err.code() == domain::ErrorCode::PermissionDenied)
            text += QStringLiteral("（归档主题只读，不能联网采集）");
        if (err.code() == domain::ErrorCode::NetworkError
            || err.code() == domain::ErrorCode::HttpStatusError)
        {
            text += QStringLiteral("\n条目结构来源暂时不可达：仍可在下方「直接粘贴网址」输入任意"
                                   " http/https 页面抓取。");
        }
        setStatus(text, true);
        return false;
    }

    m_expansion = expansion;
    int sectionCount = 0;
    int linkCount = 0;
    for (int i = 0; i < m_expansion.points.size(); ++i)
    {
        const domain::KnowledgePointNode &point = m_expansion.points.at(i);
        QString text;
        if (point.kind == QStringLiteral("section"))
        {
            ++sectionCount;
            const QString indent = QString(qMax(0, point.level - 1) * 2, QLatin1Char(' '));
            text = QStringLiteral("%1章节：%2").arg(indent, point.title);
        }
        else
        {
            ++linkCount;
            text = QStringLiteral("相关条目：%1").arg(point.title);
        }
        QListWidgetItem *row = new QListWidgetItem(text, m_expansionList);
        row->setFlags(row->flags() | Qt::ItemIsUserCheckable);
        row->setCheckState(point.kind == QStringLiteral("section") ? Qt::Checked
                                                                   : Qt::Unchecked);
        row->setData(Qt::UserRole, i);
        if (!point.url.isEmpty())
            row->setToolTip(point.url.toString());
    }
    setStatus(QStringLiteral("已按条目「%1」展开 %2 个候选知识点（章节 %3 个，默认勾选；相关条目 %4 个，"
                             "勾选后额外抓取页面）。勾选后点「抓取所选知识点」生成知识点树。")
                  .arg(m_expansion.entryTitle)
                  .arg(m_expansion.points.size())
                  .arg(sectionCount)
                  .arg(linkCount),
              false);
    return true;
}

bool AcquisitionPage::collectExpandedPoints()
{
    if (!m_acquisition || !m_expansionList)
    {
        setStatus(QStringLiteral("采集失败：网络采集服务不可用。"), true);
        return false;
    }
    const qint64 subjectId = selectedSubjectId();
    if (subjectId <= 0)
    {
        setStatus(QStringLiteral("采集失败：请先选择学习主题。"), true);
        return false;
    }
    if (m_expansion.points.isEmpty())
    {
        setStatus(QStringLiteral("请先点「展开知识点」取得候选知识点清单，再勾选后抓取。"), true);
        return false;
    }

    QStringList selectedTitles;
    for (int i = 0; i < m_expansionList->count(); ++i)
    {
        QListWidgetItem *row = m_expansionList->item(i);
        if (!row || row->checkState() != Qt::Checked)
            continue;
        const int index = row->data(Qt::UserRole).toInt();
        if (index >= 0 && index < m_expansion.points.size())
        {
            const QString &title = m_expansion.points.at(index).title;
            if (!selectedTitles.contains(title))
                selectedTitles.append(title);
        }
    }
    if (selectedTitles.isEmpty())
    {
        setStatus(QStringLiteral("请至少勾选一个知识点（可勾选章节或相关条目），再点「抓取所选知识点」。"),
                  true);
        return false;
    }

    application::AcquisitionService::Result result;
    const domain::AppError err = m_acquisition->collectExpanded(
        subjectId, m_expansion, selectedTitles, domain::CancellationToken(), &result);
    if (!err.isOk())
    {
        QString text = QStringLiteral("采集失败：%1").arg(err.message());
        if (err.code() == domain::ErrorCode::PermissionDenied)
            text += QStringLiteral("（归档主题只读，不能联网采集）");
        setStatus(text, true);
        return false;
    }

    QStringList lines;
    lines << QStringLiteral("知识点树采集：提交 %1 页 → 抓取保存 %2 篇、跳过 %3 篇（已采集过或重复）、失败 %4 篇")
                 .arg(result.selected)
                 .arg(result.saved)
                 .arg(result.skipped)
                 .arg(result.failed);
    lines << QStringLiteral("解析：成功 %1 篇、跳过 %2 篇（重复正文）、失败 %3 篇")
                 .arg(result.parsed)
                 .arg(result.parseSkipped)
                 .arg(result.parseFailed);
    lines << QStringLiteral("候选知识点树（根条目 → 章节 / 相关条目）：新建 %1 个、更新 %2 个、跳过 %3 个")
                 .arg(result.candidatesCreated)
                 .arg(result.candidatesUpdated)
                 .arg(result.candidatesSkipped);
    if (result.candidatesCreated + result.candidatesUpdated > 0)
    {
        lines << QStringLiteral("候选已生成：请到「知识体系」页查看知识点树并人工确认"
                                "（候选不会自动成为正式知识点）。");
    }
    if (!result.errors.isEmpty())
    {
        lines << QStringLiteral("失败/提示（共 %1 条）：").arg(result.errors.size());
        const int shown = qMin(5, result.errors.size());
        for (int i = 0; i < shown; ++i)
            lines << QStringLiteral("  - %1").arg(result.errors.at(i));
        if (result.errors.size() > shown)
            lines << QStringLiteral("  …等共 %1 条").arg(result.errors.size());
    }

    const bool hasFailure =
        result.failed > 0 || result.parseFailed > 0 || result.candidatesFailed > 0;
    setStatus(lines.join(QLatin1Char('\n')), hasFailure);
    if (result.candidatesCreated + result.candidatesUpdated > 0)
        emit candidatesReady(subjectId); // 让知识体系页聚焦到刚采集的主题
    return !hasFailure;
}

bool AcquisitionPage::search(const QString &keyword, int maxResults)
{
    clearResults();
    if (!m_acquisition)
    {
        setStatus(QStringLiteral("搜索失败：网络采集服务不可用。"), true);
        return false;
    }
    const qint64 subjectId = selectedSubjectId();
    if (subjectId <= 0)
    {
        setStatus(QStringLiteral("搜索失败：请先选择学习主题。"), true);
        return false;
    }

    QList<domain::SearchResultItem> results;
    const domain::AppError err = m_acquisition->search(subjectId, keyword, maxResults, &results);
    if (!err.isOk())
    {
        QString text = QStringLiteral("搜索失败：%1").arg(err.message());
        if (err.code() == domain::ErrorCode::PermissionDenied)
        {
            text += QStringLiteral("（归档主题只读，不能联网采集）");
        }
        // E06：搜索来源不可达是环境事实，不假装成功。明确给出可用的兜底路径，
        // 否则用户只看到裸的 "network error 2: Connection closed"，不知道下一步能做什么。
        // 直接 URL 抓取走同一个采集/解析/候选管线，不依赖维基百科搜索 API。
        if (err.code() == domain::ErrorCode::NetworkError
            || err.code() == domain::ErrorCode::HttpStatusError)
        {
            text += QStringLiteral("\n搜索来源暂时不可达：可在下方「直接粘贴网址」输入任意"
                                   " http/https 页面（如 https://www.runoob.com/cplusplus/"
                                   "cpp-tutorial.html）抓取，同样会生成候选知识点。");
        }
        setStatus(text, true);
        return false;
    }

    m_results = results;
    for (int i = 0; i < m_results.size(); ++i)
    {
        const domain::SearchResultItem &item = m_results.at(i);
        QString text = item.title;
        if (!item.sourceName.isEmpty())
            text += QStringLiteral(" — %1").arg(item.sourceName);
        if (!item.snippet.isEmpty())
            text += QStringLiteral("\n%1").arg(item.snippet);
        auto *row = new QListWidgetItem(text, m_resultList);
        row->setData(Qt::UserRole, i);
        row->setToolTip(item.url.toString());
    }
    setStatus(QStringLiteral("搜索到 %1 条结果。在列表中选择要抓取的文章（可点「全选」），"
                             "再点「抓取并提取候选」。")
                  .arg(m_results.size()),
              false);
    return true;
}

bool AcquisitionPage::collectSelected()
{
    if (!m_acquisition || !m_resultList)
    {
        setStatus(QStringLiteral("采集失败：网络采集服务不可用。"), true);
        return false;
    }
    const qint64 subjectId = selectedSubjectId();
    if (subjectId <= 0)
    {
        setStatus(QStringLiteral("采集失败：请先选择学习主题。"), true);
        return false;
    }

    QList<domain::SearchResultItem> selected;
    const QList<QListWidgetItem *> rows = m_resultList->selectedItems();
    for (QListWidgetItem *row : rows)
    {
        const int index = row->data(Qt::UserRole).toInt();
        if (index >= 0 && index < m_results.size())
            selected.append(m_results.at(index));
    }
    if (selected.isEmpty())
    {
        setStatus(QStringLiteral("请先在搜索结果中选中要抓取的文章（可点「全选」），再点「抓取并提取候选」。"),
                  true);
        return false;
    }
    return runCollect(subjectId, selected);
}

bool AcquisitionPage::collectUrl(const QString &urlText)
{
    if (!m_acquisition)
    {
        setStatus(QStringLiteral("采集失败：网络采集服务不可用。"), true);
        return false;
    }
    const qint64 subjectId = selectedSubjectId();
    if (subjectId <= 0)
    {
        setStatus(QStringLiteral("采集失败：请先选择学习主题。"), true);
        return false;
    }
    const QString trimmed = urlText.trimmed();
    const QUrl url(trimmed);
    if (trimmed.isEmpty() || !url.isValid()
        || (url.scheme() != QStringLiteral("http") && url.scheme() != QStringLiteral("https"))
        || url.host().isEmpty())
    {
        setStatus(QStringLiteral("请粘贴以 http:// 或 https:// 开头的有效网页地址。"), true);
        return false;
    }

    domain::SearchResultItem item;
    item.title = url.toString();
    item.url = url;
    item.sourceName = QStringLiteral("网页");
    return runCollect(subjectId, {item});
}

bool AcquisitionPage::runCollect(qint64 subjectId,
                                 const QList<domain::SearchResultItem> &items)
{
    application::AcquisitionService::Result result;
    const domain::AppError err =
        m_acquisition->collectSelected(subjectId, items, domain::CancellationToken(), &result);
    if (!err.isOk())
    {
        QString text = QStringLiteral("采集失败：%1").arg(err.message());
        if (err.code() == domain::ErrorCode::PermissionDenied)
            text += QStringLiteral("（归档主题只读，不能联网采集）");
        setStatus(text, true);
        return false;
    }

    QStringList lines;
    lines << QStringLiteral("采集结果：提交 %1 篇 → 抓取保存 %2 篇、跳过 %3 篇（已采集过或重复）、失败 %4 篇")
                 .arg(result.selected)
                 .arg(result.saved)
                 .arg(result.skipped)
                 .arg(result.failed);
    lines << QStringLiteral("解析：成功 %1 篇、跳过 %2 篇（重复正文）、失败 %3 篇")
                 .arg(result.parsed)
                 .arg(result.parseSkipped)
                 .arg(result.parseFailed);
    lines << QStringLiteral("候选知识点：新建 %1 个、更新 %2 个、跳过 %3 个")
                 .arg(result.candidatesCreated)
                 .arg(result.candidatesUpdated)
                 .arg(result.candidatesSkipped);

    if (result.saved == 0 && result.skipped > 0 && result.failed == 0)
    {
        lines << QStringLiteral("所选文章此前均已采集过，本次未新增资料；候选已按现有资料刷新。");
    }
    if (result.candidatesCreated + result.candidatesUpdated > 0)
    {
        lines << QStringLiteral("候选已生成：请到「知识体系」页查看并人工确认"
                                "（候选不会自动成为正式知识点）。");
    }
    else if (result.parsed > 0 || result.parseSkipped > 0)
    {
        lines << QStringLiteral("本次未产生新的候选知识点：候选提取需要正文中存在足够重复的术语，"
                                "可检查抓取正文或重试。");
    }
    if (!result.errors.isEmpty())
    {
        lines << QStringLiteral("失败/提示（共 %1 条）：").arg(result.errors.size());
        const int shown = qMin(5, result.errors.size());
        for (int i = 0; i < shown; ++i)
            lines << QStringLiteral("  - %1").arg(result.errors.at(i));
        if (result.errors.size() > shown)
            lines << QStringLiteral("  …等共 %1 条").arg(result.errors.size());
    }

    const bool hasFailure =
        result.failed > 0 || result.parseFailed > 0 || result.candidatesFailed > 0;
    setStatus(lines.join(QLatin1Char('\n')), hasFailure);
    if (result.candidatesCreated + result.candidatesUpdated > 0)
        emit candidatesReady(subjectId); // E06：让知识体系页聚焦到刚采集的主题
    return !hasFailure;
}

void AcquisitionPage::onSearchClicked()
{
    search(m_keywordEdit ? m_keywordEdit->text() : QString(),
           m_maxResultsSpin ? m_maxResultsSpin->value() : 10);
}

void AcquisitionPage::onSuggestClicked()
{
    suggestKeywords(m_keywordEdit ? m_keywordEdit->text() : QString(),
                    m_maxResultsSpin ? m_maxResultsSpin->value() : 10);
}

void AcquisitionPage::onUseSuggestionsClicked()
{
    searchWithSelectedSuggestions(m_maxResultsSpin ? m_maxResultsSpin->value() : 10);
}

void AcquisitionPage::onExpandClicked()
{
    expandKnowledgePoints(m_keywordEdit ? m_keywordEdit->text() : QString());
}

void AcquisitionPage::onCollectExpandedClicked()
{
    collectExpandedPoints();
}

void AcquisitionPage::onCollectClicked()
{
    collectSelected();
}

void AcquisitionPage::onUrlClicked()
{
    collectUrl(m_urlEdit ? m_urlEdit->text() : QString());
}

// ============================================================================
// E11-J 知识发现：五区升级（配置 / 关键词计划 / 进度 / 知识树预览 / 覆盖度）
// ============================================================================

namespace
{

QString discoveryStageLabel(const QString &stage)
{
    if (stage == QStringLiteral("understanding"))
        return QStringLiteral("理解主题");
    if (stage == QStringLiteral("searching"))
        return QStringLiteral("搜索来源");
    if (stage == QStringLiteral("fetching"))
        return QStringLiteral("抓取页面");
    if (stage == QStringLiteral("extracting"))
        return QStringLiteral("提取候选");
    if (stage == QStringLiteral("failed"))
        return QStringLiteral("失败");
    if (stage == QStringLiteral("cancelled"))
        return QStringLiteral("已取消");
    if (stage == QStringLiteral("done"))
        return QStringLiteral("完成");
    return stage;
}

} // namespace

void AcquisitionPage::buildDiscoverySection(QVBoxLayout *outer)
{
    m_discSection = new QGroupBox(QStringLiteral("知识发现（主题理解 → 关键词计划 → 后台发现 → 知识树预览）"));
    m_discSection->setObjectName(QStringLiteral("discSection"));
    auto *sectionLayout = new QVBoxLayout(m_discSection);
    sectionLayout->setSpacing(8);

    if (!m_database)
    {
        m_discUnavailable = new QLabel(
            QStringLiteral("知识发现服务不可用：数据库不可用，无法创建任务或预览知识树。"), m_discSection);
        m_discUnavailable->setObjectName(QStringLiteral("discUnavailable"));
        m_discUnavailable->setWordWrap(true);
        setState(m_discUnavailable, QStringLiteral("error"));
        sectionLayout->addWidget(m_discUnavailable);
        outer->addWidget(m_discSection);
        return;
    }

    // UX：把三步流程直接写在发现区顶部，用户不必猜下一步点什么。
    auto *stepsHint = new QLabel(
        QStringLiteral("① 输入主题并「分析主题与关键词」  →  ② 勾选关键词和来源  →  ③「开始发现」并查看知识树/覆盖度"),
        m_discSection);
    stepsHint->setObjectName(QStringLiteral("discStepsHint"));
    stepsHint->setWordWrap(true);
    sectionLayout->addWidget(stepsHint);

    // ---- 1. 主题配置 ----
    // 两行布局：第一行「根主题输入框 + 分析按钮」自适应撑满，第二行预算参数自动换行。
    // 旧版把所有控件塞进同一个 FlowLayout，输入框会被压到只剩几十像素、占位文字被截断。
    auto *configRow = new QWidget(m_discSection);
    auto *configOuter = new QVBoxLayout(configRow);
    configOuter->setContentsMargins(0, 0, 0, 0);
    configOuter->setSpacing(8);
    auto *topicRow = new QWidget(configRow);
    auto *topicLayout = new QHBoxLayout(topicRow);
    topicLayout->setContentsMargins(0, 0, 0, 0);
    topicLayout->setSpacing(8);
    m_discTopicEdit = new QLineEdit(topicRow);
    m_discTopicEdit->setObjectName(QStringLiteral("discTopicEdit"));
    m_discTopicEdit->setPlaceholderText(QStringLiteral("根主题，例如：C++ / 数据结构"));
    m_discTopicEdit->setClearButtonEnabled(true);
    m_discTopicEdit->setMinimumWidth(200);
    topicLayout->addWidget(m_discTopicEdit, 1);
    m_discAnalyzeButton = new QPushButton(QStringLiteral("① 分析主题与关键词"), topicRow);
    m_discAnalyzeButton->setObjectName(QStringLiteral("discAnalyzeButton"));
    // 样式由 Theme.cpp 的统一主按钮 QSS 提供（含圆角/内边距/三态），不再内联覆盖。
    topicLayout->addWidget(m_discAnalyzeButton);
    configOuter->addWidget(topicRow);
    auto *paramRow = new QWidget(configRow);
    auto *configLayout = new FlowLayout(paramRow, 0, 8, 8);
    m_discDepthSpin = new QSpinBox(paramRow);
    m_discDepthSpin->setObjectName(QStringLiteral("discDepthSpin"));
    m_discDepthSpin->setRange(0, 6);
    m_discDepthSpin->setValue(4);
    m_discDepthSpin->setPrefix(QStringLiteral("深度 "));
    configLayout->addWidget(m_discDepthSpin);
    m_discMaxNodesSpin = new QSpinBox(paramRow);
    m_discMaxNodesSpin->setObjectName(QStringLiteral("discMaxNodesSpin"));
    m_discMaxNodesSpin->setRange(1, 500);
    m_discMaxNodesSpin->setValue(40);
    m_discMaxNodesSpin->setPrefix(QStringLiteral("节点 "));
    configLayout->addWidget(m_discMaxNodesSpin);
    m_discMaxPagesSpin = new QSpinBox(paramRow);
    m_discMaxPagesSpin->setObjectName(QStringLiteral("discMaxPagesSpin"));
    m_discMaxPagesSpin->setRange(0, 200);
    m_discMaxPagesSpin->setValue(30);
    m_discMaxPagesSpin->setPrefix(QStringLiteral("页面 "));
    configLayout->addWidget(m_discMaxPagesSpin);
    configOuter->addWidget(paramRow);
    sectionLayout->addWidget(configRow);

    m_discDomainLabel = new QLabel(QStringLiteral("领域识别：尚未分析主题"), m_discSection);
    m_discDomainLabel->setObjectName(QStringLiteral("discDomainLabel"));
    m_discDomainLabel->setWordWrap(true);
    sectionLayout->addWidget(m_discDomainLabel);

    auto *sourceRow = new QWidget(m_discSection);
    // 提示文字放上方、列表占满整行宽度：旧版把提示和列表并排，窄窗口下列表被挤到
    // 只剩一列宽度，来源名称被截成「Stack Excha...」「GitH...」。
    auto *sourceLayout = new QVBoxLayout(sourceRow);
    sourceLayout->setContentsMargins(0, 0, 0, 0);
    sourceLayout->setSpacing(6);
    auto *sourceHint = new QLabel(QStringLiteral("发现来源（勾选参与搜索的来源）："), sourceRow);
    sourceHint->setFont(Theme::fontSecondary());
    sourceLayout->addWidget(sourceHint);
    m_discSourceList = new QListWidget(sourceRow);
    m_discSourceList->setObjectName(QStringLiteral("discSourceList"));
    // UX：每个来源独占一行、整行可点击切换勾选。
    // 旧版横向网格（LeftToRight + 固定 gridSize）在 Qt 列表模式下会把名称裁成
    // 「Stack Excha...」「维基...」，这里改为单列纵向列表，名称完整显示、窄窗口也不挤压。
    m_discSourceList->setFlow(QListView::TopToBottom);
    m_discSourceList->setWrapping(false);
    m_discSourceList->setUniformItemSizes(true);
    m_discSourceList->setMinimumHeight(120);
    m_discSourceList->setMaximumHeight(210);
    m_discSourceList->setAlternatingRowColors(true);
    if (m_acquisition)
    {
        const auto infos = m_acquisition->providerRegistry().infos();
        for (const domain::ProviderInfo &info : infos)
        {
            const auto provider = m_acquisition->providerRegistry().find(info.id);
            const bool supportsKeyword =
                provider && provider->capabilities().keywordSearch;
            auto *item = new QListWidgetItem(info.displayName.isEmpty() ? info.id : info.displayName,
                                             m_discSourceList);
            item->setSizeHint(QSize(0, 32));
            item->setData(Qt::UserRole, info.id);
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
            item->setCheckState(supportsKeyword ? Qt::Checked : Qt::Unchecked);
        }
    }
    if (m_discSourceList->count() == 0)
    {
        auto *item = new QListWidgetItem(QStringLiteral("离线（仅本地/已采集内容）"), m_discSourceList);
        item->setSizeHint(QSize(0, 32));
        item->setData(Qt::UserRole, QStringLiteral("offline"));
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Unchecked);
    }
    sourceLayout->addWidget(m_discSourceList, 1);
    sectionLayout->addWidget(sourceRow);

    auto *controlRow = new QWidget(m_discSection);
    auto *controlLayout = new QHBoxLayout(controlRow);
    controlLayout->setContentsMargins(0, 0, 0, 0);
    controlLayout->setSpacing(8);
    m_discStartButton = new QPushButton(QStringLiteral("③ 开始发现"), controlRow);
    m_discStartButton->setObjectName(QStringLiteral("discStartButton"));
    // 同上：统一走 Theme QSS 主按钮三态，不内联覆盖。
    controlLayout->addWidget(m_discStartButton);
    m_discPauseButton = new QPushButton(QStringLiteral("暂停"), controlRow);
    m_discPauseButton->setObjectName(QStringLiteral("discPauseButton"));
    controlLayout->addWidget(m_discPauseButton);
    m_discResumeButton = new QPushButton(QStringLiteral("继续"), controlRow);
    m_discResumeButton->setObjectName(QStringLiteral("discResumeButton"));
    controlLayout->addWidget(m_discResumeButton);
    m_discCancelButton = new QPushButton(QStringLiteral("取消"), controlRow);
    m_discCancelButton->setObjectName(QStringLiteral("discCancelButton"));
    controlLayout->addWidget(m_discCancelButton);
    controlLayout->addStretch(1);
    sectionLayout->addWidget(controlRow);

    m_discStatusLabel = new QLabel(
        QStringLiteral("输入根主题后先分析关键词，或直接开始发现（任务在后台线程执行，候选不自动确认）。"),
        m_discSection);
    m_discStatusLabel->setObjectName(QStringLiteral("discStatusLabel"));
    m_discStatusLabel->setWordWrap(true);
    m_discStatusLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    sectionLayout->addWidget(m_discStatusLabel);

    // ---- 2. 关键词计划 ----
    auto *keywordGroup = new QGroupBox(QStringLiteral("关键词计划（可勾选、手动增删改；点击条目查看原因与推荐查询）"),
                                       m_discSection);
    keywordGroup->setObjectName(QStringLiteral("discKeywordGroup"));
    auto *keywordLayout = new QVBoxLayout(keywordGroup);
    keywordLayout->setSpacing(6);
    m_discKeywordList = new QListWidget(keywordGroup);
    m_discKeywordList->setObjectName(QStringLiteral("discKeywordList"));
    styleListView(m_discKeywordList);
    m_discKeywordList->setMaximumHeight(160);
    keywordLayout->addWidget(m_discKeywordList);
    auto *keywordEditRow = new QWidget(keywordGroup);
    auto *keywordEditLayout = new QHBoxLayout(keywordEditRow);
    keywordEditLayout->setContentsMargins(0, 0, 0, 0);
    keywordEditLayout->setSpacing(8);
    m_discKeywordEdit = new QLineEdit(keywordEditRow);
    m_discKeywordEdit->setObjectName(QStringLiteral("discKeywordEdit"));
    m_discKeywordEdit->setPlaceholderText(QStringLiteral("手动添加关键词"));
    keywordEditLayout->addWidget(m_discKeywordEdit, 1);
    m_discAddKeywordButton = new QPushButton(QStringLiteral("添加"), keywordEditRow);
    m_discAddKeywordButton->setObjectName(QStringLiteral("discAddKeywordButton"));
    keywordEditLayout->addWidget(m_discAddKeywordButton);
    m_discRemoveKeywordButton = new QPushButton(QStringLiteral("删除选中"), keywordEditRow);
    m_discRemoveKeywordButton->setObjectName(QStringLiteral("discRemoveKeywordButton"));
    keywordEditLayout->addWidget(m_discRemoveKeywordButton);
    keywordLayout->addWidget(keywordEditRow);
    m_discKeywordDetailLabel = new QLabel(QStringLiteral("关键词详情：未选择"), keywordGroup);
    m_discKeywordDetailLabel->setObjectName(QStringLiteral("discKeywordDetailLabel"));
    m_discKeywordDetailLabel->setWordWrap(true);
    keywordLayout->addWidget(m_discKeywordDetailLabel);
    sectionLayout->addWidget(keywordGroup);

    // ---- 3. 采集与发现进度 ----
    auto *progressGroup = new QGroupBox(QStringLiteral("发现进度"), m_discSection);
    progressGroup->setObjectName(QStringLiteral("discProgressGroup"));
    auto *progressLayout = new QVBoxLayout(progressGroup);
    progressLayout->setSpacing(4);
    m_discProgressLabel = new QLabel(QStringLiteral("当前阶段：空闲"), progressGroup);
    m_discProgressLabel->setObjectName(QStringLiteral("discProgressLabel"));
    m_discProgressLabel->setWordWrap(true);
    progressLayout->addWidget(m_discProgressLabel);
    m_discCountersLabel = new QLabel(
        QStringLiteral("层级 - · 已发现 0 · 待扩展 0 · 已完成 0 · 当前节点 - · 新增 0 · 重复 0 · 抓取 0（失败 0）· 查询 0"),
        progressGroup);
    m_discCountersLabel->setObjectName(QStringLiteral("discCountersLabel"));
    m_discCountersLabel->setWordWrap(true);
    progressLayout->addWidget(m_discCountersLabel);
    m_discProgressBar = new QProgressBar(progressGroup);
    m_discProgressBar->setObjectName(QStringLiteral("discProgressBar"));
    m_discProgressBar->setRange(0, 100);
    m_discProgressBar->setValue(0);
    progressLayout->addWidget(m_discProgressBar);
    sectionLayout->addWidget(progressGroup);

    // ---- 4. 知识树预览 ----
    auto *treeGroup = new QGroupBox(QStringLiteral("知识树预览（增量刷新；候选需到「知识体系」页人工确认）"),
                                    m_discSection);
    treeGroup->setObjectName(QStringLiteral("discTreeGroup"));
    auto *treeLayout = new QVBoxLayout(treeGroup);
    treeLayout->setSpacing(6);
    m_discTree = new QTreeWidget(treeGroup);
    m_discTree->setObjectName(QStringLiteral("discTreePreview"));
    m_discTree->setColumnCount(3);
    m_discTree->setHeaderLabels({QStringLiteral("知识点"), QStringLiteral("状态"),
                                 QStringLiteral("父级")});
    m_discTree->setMaximumHeight(220);
    styleTreeView(m_discTree);
    treeLayout->addWidget(m_discTree);
    m_discNodeDetailLabel = new QLabel(QStringLiteral("节点详情：未选择"), treeGroup);
    m_discNodeDetailLabel->setObjectName(QStringLiteral("discNodeDetailLabel"));
    m_discNodeDetailLabel->setWordWrap(true);
    m_discNodeDetailLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    treeLayout->addWidget(m_discNodeDetailLabel);
    auto *interveneRow = new QWidget(treeGroup);
    auto *interveneLayout = new FlowLayout(interveneRow, 0, 6, 6);
    m_discReexpandButton = new QPushButton(QStringLiteral("重新扩展所选"), interveneRow);
    m_discReexpandButton->setObjectName(QStringLiteral("discReexpandButton"));
    interveneLayout->addWidget(m_discReexpandButton);
    m_discMergeCombo = new QComboBox(interveneRow);
    m_discMergeCombo->setObjectName(QStringLiteral("discMergeCombo"));
    interveneLayout->addWidget(m_discMergeCombo);
    m_discMergeButton = new QPushButton(QStringLiteral("合并到"), interveneRow);
    m_discMergeButton->setObjectName(QStringLiteral("discMergeButton"));
    interveneLayout->addWidget(m_discMergeButton);
    m_discParentCombo = new QComboBox(interveneRow);
    m_discParentCombo->setObjectName(QStringLiteral("discParentCombo"));
    interveneLayout->addWidget(m_discParentCombo);
    m_discReparentButton = new QPushButton(QStringLiteral("改层级到"), interveneRow);
    m_discReparentButton->setObjectName(QStringLiteral("discReparentButton"));
    interveneLayout->addWidget(m_discReparentButton);
    treeLayout->addWidget(interveneRow);
    sectionLayout->addWidget(treeGroup);

    // ---- 5. 估计覆盖度 ----
    auto *coverageRow = new QWidget(m_discSection);
    auto *coverageLayout = new QHBoxLayout(coverageRow);
    coverageLayout->setContentsMargins(0, 0, 0, 0);
    coverageLayout->setSpacing(8);
    m_discCoverageButton = new QPushButton(QStringLiteral("估计覆盖度"), coverageRow);
    m_discCoverageButton->setObjectName(QStringLiteral("discCoverageButton"));
    coverageLayout->addWidget(m_discCoverageButton);
    m_discCoverageLabel = new QLabel(QStringLiteral("估计覆盖度：尚未评估"), coverageRow);
    m_discCoverageLabel->setObjectName(QStringLiteral("discCoverageLabel"));
    m_discCoverageLabel->setWordWrap(true);
    coverageLayout->addWidget(m_discCoverageLabel, 1);
    sectionLayout->addWidget(coverageRow);

    outer->addWidget(m_discSection);

    connect(m_discAnalyzeButton, &QPushButton::clicked, this,
            &AcquisitionPage::onDiscoveryAnalyzeClicked);
    connect(m_discStartButton, &QPushButton::clicked, this,
            &AcquisitionPage::onDiscoveryStartClicked);
    connect(m_discPauseButton, &QPushButton::clicked, this,
            [this]() { pauseDiscovery(); });
    connect(m_discResumeButton, &QPushButton::clicked, this,
            [this]() { resumeDiscovery(); });
    connect(m_discCancelButton, &QPushButton::clicked, this,
            [this]() { cancelDiscovery(); });
    connect(m_discAddKeywordButton, &QPushButton::clicked, this, [this]() {
        addDiscoveryKeyword(m_discKeywordEdit->text());
        m_discKeywordEdit->clear();
    });
    connect(m_discKeywordEdit, &QLineEdit::returnPressed, this, [this]() {
        addDiscoveryKeyword(m_discKeywordEdit->text());
        m_discKeywordEdit->clear();
    });
    connect(m_discRemoveKeywordButton, &QPushButton::clicked, this, [this]() {
        const int row = m_discKeywordList->currentRow();
        if (row >= 0)
            removeDiscoveryKeyword(row);
    });
    connect(m_discKeywordList, &QListWidget::currentRowChanged, this,
            [this](int) { showDiscoveryKeywordDetail(); });
    connect(m_discKeywordList, &QListWidget::itemChanged, this, [this](QListWidgetItem *item) {
        if (item && item == m_discKeywordList->currentItem())
            showDiscoveryKeywordDetail();
    });
    connect(m_discTree, &QTreeWidget::itemSelectionChanged, this,
            &AcquisitionPage::onDiscoveryTreeSelectionChanged);
    connect(m_discReexpandButton, &QPushButton::clicked, this,
            [this]() { reexpandSelectedDiscoveryNode(); });
    connect(m_discMergeButton, &QPushButton::clicked, this, [this]() {
        mergeSelectedDiscoveryNodeInto(m_discMergeCombo->currentData().toLongLong());
    });
    connect(m_discReparentButton, &QPushButton::clicked, this, [this]() {
        reparentSelectedDiscoveryNode(m_discParentCombo->currentData().toLongLong());
    });
    connect(m_discCoverageButton, &QPushButton::clicked, this,
            [this]() { assessDiscoveryCoverage(); });
    updateDiscoveryButtons();
}

bool AcquisitionPage::analyzeDiscoveryTopic(const QString &topic)
{
    if (!m_database || !m_discKeywordList)
    {
        setDiscoveryStatus(QStringLiteral("分析主题失败：知识发现服务不可用。"), true);
        return false;
    }
    const QString trimmed = topic.trimmed();
    if (trimmed.isEmpty())
    {
        setDiscoveryStatus(QStringLiteral("请先输入根主题，例如「C++」。"), true);
        return false;
    }
    infra::DomainProfileStore store;
    std::shared_ptr<domain::ISemanticEnhancer> enhancer = infra::LlmConfigStore::makeEnhancer();
    const bool llmActive = enhancer && enhancer->available();
    application::TopicUnderstandingService service(store, llmActive ? enhancer.get() : nullptr);
    domain::TopicUnderstandingRequest request;
    request.topic = trimmed;
    request.language = QStringLiteral("zh");
    request.llmEnhanced = llmActive;
    domain::TopicUnderstandingResult result;
    const domain::AppError err = service.analyze(request, &result);
    if (!err.isOk())
    {
        setDiscoveryStatus(QStringLiteral("分析主题失败：%1").arg(err.message()), true);
        return false;
    }

    QString domainText = result.profile.primaryDomain;
    if (!result.profile.direction.isEmpty())
        domainText += QStringLiteral(" / ") + result.profile.direction;
    if (!result.profile.specificField.isEmpty())
        domainText += QStringLiteral(" / ") + result.profile.specificField;
    if (domainText.isEmpty())
        domainText = QStringLiteral("通用");
    m_discDomainLabel->setText(
        QStringLiteral("领域识别：%1（%2，置信度 %3）")
            .arg(domainText,
                 llmActive ? QStringLiteral("规则/领域包 + AI 关键词丰富")
                           : QStringLiteral("规则/领域包"))
            .arg(result.profile.confidence, 0, 'f', 2));

    m_discKeywordList->blockSignals(true);
    m_discKeywordList->clear();
    for (const domain::ExpandedKeyword &kw : result.keywords)
    {
        if (kw.keyword.trimmed().isEmpty())
            continue;
        auto *item = new QListWidgetItem(kw.keyword, m_discKeywordList);
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable | Qt::ItemIsEditable
                       | Qt::ItemIsSelectable);
        item->setCheckState(kw.priority >= 0.5 ? Qt::Checked : Qt::Unchecked);
        item->setData(Qt::UserRole, kw.dimension);
        item->setData(Qt::UserRole + 1, kw.recommendedQuery.isEmpty() ? kw.keyword
                                                                      : kw.recommendedQuery);
        item->setData(Qt::UserRole + 2, kw.reason);
        item->setData(Qt::UserRole + 3, kw.knowledgeType);
        item->setToolTip(QStringLiteral("维度：%1\n原因：%2\n推荐查询：%3")
                             .arg(kw.dimension, kw.reason, kw.recommendedQuery));
    }
    m_discKeywordList->blockSignals(false);
    if (m_discKeywordList->count() > 0)
        m_discKeywordList->setCurrentRow(0);
    showDiscoveryKeywordDetail();
    setDiscoveryStatus(QStringLiteral("已分析主题「%1」：生成 %2 个关键词候选%3（勾选后开始发现）。")
                           .arg(trimmed)
                           .arg(m_discKeywordList->count())
                           .arg(llmActive ? QStringLiteral("，已用 AI 丰富关键词") : QString()),
                       false);
    return true;
}

int AcquisitionPage::discoveryKeywordCount() const
{
    return m_discKeywordList ? m_discKeywordList->count() : 0;
}

QString AcquisitionPage::discoveryKeywordText(int index) const
{
    if (!m_discKeywordList || index < 0 || index >= m_discKeywordList->count())
        return QString();
    return m_discKeywordList->item(index)->text();
}

bool AcquisitionPage::addDiscoveryKeyword(const QString &keyword, const QString &reason,
                                         const QString &query)
{
    if (!m_discKeywordList)
        return false;
    const QString trimmed = keyword.trimmed();
    if (trimmed.isEmpty())
    {
        setDiscoveryStatus(QStringLiteral("关键词不能为空。"), true);
        return false;
    }
    for (int i = 0; i < m_discKeywordList->count(); ++i)
    {
        if (m_discKeywordList->item(i)->text().trimmed().compare(trimmed, Qt::CaseInsensitive) == 0)
        {
            m_discKeywordList->setCurrentRow(i);
            return false; // 去重：不重复添加
        }
    }
    m_discKeywordList->blockSignals(true);
    auto *item = new QListWidgetItem(trimmed, m_discKeywordList);
    item->setFlags(item->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsEditable
                   | Qt::ItemIsSelectable);
    item->setCheckState(Qt::Checked);
    item->setData(Qt::UserRole, QStringLiteral("user"));
    item->setData(Qt::UserRole + 1, query.isEmpty() ? trimmed : query);
    item->setData(Qt::UserRole + 2, reason.isEmpty() ? QStringLiteral("用户手动添加") : reason);
    item->setData(Qt::UserRole + 3, QStringLiteral("用户自定义"));
    item->setToolTip(QStringLiteral("原因：%1\n推荐查询：%2").arg(item->data(Qt::UserRole + 2).toString(),
                                                           item->data(Qt::UserRole + 1).toString()));
    m_discKeywordList->blockSignals(false);
    m_discKeywordList->setCurrentRow(m_discKeywordList->count() - 1);
    showDiscoveryKeywordDetail();
    return true;
}

bool AcquisitionPage::removeDiscoveryKeyword(int index)
{
    if (!m_discKeywordList || index < 0 || index >= m_discKeywordList->count())
        return false;
    delete m_discKeywordList->takeItem(index);
    showDiscoveryKeywordDetail();
    return true;
}

bool AcquisitionPage::editDiscoveryKeyword(int index, const QString &newKeyword)
{
    if (!m_discKeywordList || index < 0 || index >= m_discKeywordList->count())
        return false;
    const QString trimmed = newKeyword.trimmed();
    if (trimmed.isEmpty())
        return false;
    m_discKeywordList->item(index)->setText(trimmed);
    showDiscoveryKeywordDetail();
    return true;
}

bool AcquisitionPage::setDiscoveryKeywordChecked(int index, bool checked)
{
    if (!m_discKeywordList || index < 0 || index >= m_discKeywordList->count())
        return false;
    m_discKeywordList->item(index)->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
    return true;
}

QString AcquisitionPage::discoveryDomainText() const
{
    return m_discDomainLabel ? m_discDomainLabel->text() : QString();
}

void AcquisitionPage::showDiscoveryKeywordDetail()
{
    if (!m_discKeywordDetailLabel || !m_discKeywordList)
        return;
    QListWidgetItem *item = m_discKeywordList->currentItem();
    if (!item)
    {
        m_discKeywordDetailLabel->setText(QStringLiteral("关键词详情：未选择"));
        return;
    }
    m_discKeywordDetailLabel->setText(
        QStringLiteral("关键词详情：%1 ｜ 维度：%2 ｜ 类型：%3 ｜ 原因：%4 ｜ 推荐查询：%5")
            .arg(item->text(), item->data(Qt::UserRole).toString(),
                 item->data(Qt::UserRole + 3).toString(),
                 item->data(Qt::UserRole + 2).toString(),
                 item->data(Qt::UserRole + 1).toString()));
}

void AcquisitionPage::onDiscoveryAnalyzeClicked()
{
    analyzeDiscoveryTopic(m_discTopicEdit ? m_discTopicEdit->text() : QString());
}

bool AcquisitionPage::startDiscovery(const QString &topic)
{
    if (!m_database || !m_discTopicEdit)
    {
        setDiscoveryStatus(QStringLiteral("启动发现失败：知识发现服务不可用。"), true);
        return false;
    }
    if (discoveryRunning())
    {
        setDiscoveryStatus(QStringLiteral("已有发现任务在运行，请等待完成或取消。"), true);
        return false;
    }
    const QString rootTopic = topic.trimmed();
    if (rootTopic.isEmpty())
    {
        setDiscoveryStatus(QStringLiteral("启动发现失败：请先输入根主题。"), true);
        return false;
    }
    qint64 subjectId = selectedSubjectId();
    if (subjectId <= 0)
    {
        // UX：用户只想“输入主题→拿到知识”，不该被“先去创建主题”卡住。
        // 没有可选主题时，用根主题自动建一个普通学习主题并选中；失败照实报错。
        if (!m_subjects)
        {
            setDiscoveryStatus(QStringLiteral("启动发现失败：主题服务不可用，无法自动创建主题。"), true);
            return false;
        }
        qint64 newId = 0;
        const domain::AppError createErr = m_subjects->create(
            rootTopic, rootTopic, QStringLiteral("由知识发现自动创建"), &newId);
        if (!createErr.isOk() || newId <= 0)
        {
            setDiscoveryStatus(QStringLiteral("启动发现失败：自动创建主题失败：%1")
                                   .arg(createErr.isOk() ? QStringLiteral("未获得主题 id")
                                                         : createErr.userMessage()),
                               true);
            return false;
        }
        reloadSubjects();
        if (m_subjectCombo)
        {
            const int idx = m_subjectCombo->findData(newId);
            if (idx >= 0)
                m_subjectCombo->setCurrentIndex(idx);
        }
        subjectId = newId;
        setDiscoveryStatus(QStringLiteral("已为「%1」自动创建学习主题，正在开始发现。").arg(rootTopic));
    }
    infra::SubjectRepository subjects(*m_database);
    domain::Subject subject;
    const domain::AppError subjErr = subjects.findById(subjectId, &subject);
    if (!subjErr.isOk())
    {
        setDiscoveryStatus(QStringLiteral("启动发现失败：%1").arg(subjErr.message()), true);
        return false;
    }
    if (subject.status != domain::SubjectStatus::Active)
    {
        setDiscoveryStatus(QStringLiteral("启动发现失败：归档/暂停主题只读，不能创建发现任务。"), true);
        return false;
    }

    QStringList selectedProviders;
    if (m_discSourceList)
    {
        for (int i = 0; i < m_discSourceList->count(); ++i)
        {
            QListWidgetItem *item = m_discSourceList->item(i);
            if (item->checkState() == Qt::Checked)
                selectedProviders.append(item->data(Qt::UserRole).toString());
        }
    }
    std::shared_ptr<domain::ISemanticEnhancer> enhancer = infra::LlmConfigStore::makeEnhancer();
    const bool llmActive = enhancer && enhancer->available();
    // 重新生成前清掉旧版发现留下的空壳候选（无正文/占位简介），避免旧碎片继续混在树里。
    {
        infra::KnowledgeRepository knowledgeRepo(*m_database);
        int removed = 0;
        (void)knowledgeRepo.removeEmptyDiscoveryNodes(subjectId, &removed);
    }
    QJsonObject config;
    config.insert(QStringLiteral("language"), QStringLiteral("zh"));
    config.insert(QStringLiteral("useLlmEnhancement"), llmActive);
    config.insert(QStringLiteral("maxDepth"), m_discDepthSpin ? m_discDepthSpin->value() : 2);
    config.insert(QStringLiteral("maxNodes"), m_discMaxNodesSpin ? m_discMaxNodesSpin->value() : 40);
    config.insert(QStringLiteral("maxPages"), m_discMaxPagesSpin ? m_discMaxPagesSpin->value() : 30);
    config.insert(QStringLiteral("maxTotalQueries"),
                  qMax(1, m_discMaxNodesSpin ? m_discMaxNodesSpin->value() * 2 : 80));
    config.insert(QStringLiteral("maxQueriesPerNode"), 4);
    config.insert(QStringLiteral("maxResultsPerQuery"), 5);
    config.insert(QStringLiteral("staleRoundsToStop"), 3);
    config.insert(QStringLiteral("providers"), QJsonArray::fromStringList(selectedProviders));

    infra::DiscoveryRepository repo(*m_database);
    domain::DiscoveryTaskRecord task;
    task.subjectId = subjectId;
    task.rootTopic = rootTopic;
    task.language = QStringLiteral("zh");
    task.configJson = QString::fromUtf8(QJsonDocument(config).toJson(QJsonDocument::Compact));
    qint64 taskId = 0;
    const domain::AppError taskErr = repo.createTask(task, &taskId);
    if (!taskErr.isOk())
    {
        setDiscoveryStatus(QStringLiteral("创建发现任务失败：%1").arg(taskErr.message()), true);
        return false;
    }

    // 根节点 + 用户勾选的关键词计划节点（depth=1，挂在根下）；引擎只扩展 pending 节点。
    domain::DiscoveryNodeRecord root;
    root.taskId = taskId;
    root.subjectId = subjectId;
    root.keyword = rootTopic;
    root.normalizedKeyword = application::KnowledgeCandidateExtractor::normalizeKeyword(rootTopic);
    root.depth = 0;
    root.priority = 1.0;
    root.status = domain::DiscoveryNodeStatus::Pending;
    root.sourceOrigin = QStringLiteral("root");
    root.reason = QStringLiteral("根主题");
    qint64 rootId = 0;
    bool inserted = false;
    const domain::AppError rootErr = repo.addNode(root, &rootId, &inserted);
    if (!rootErr.isOk())
    {
        repo.deleteTask(taskId);
        setDiscoveryStatus(QStringLiteral("创建根节点失败：%1").arg(rootErr.message()), true);
        return false;
    }
    if (m_discKeywordList)
    {
        for (int i = 0; i < m_discKeywordList->count(); ++i)
        {
            QListWidgetItem *item = m_discKeywordList->item(i);
            if (item->checkState() != Qt::Checked)
                continue;
            const QString keyword = item->text().trimmed();
            const QString normalized =
                application::KnowledgeCandidateExtractor::normalizeKeyword(keyword);
            if (normalized.isEmpty()
                || normalized
                       == application::KnowledgeCandidateExtractor::normalizeKeyword(rootTopic))
                continue;
            domain::DiscoveryNodeRecord node;
            node.taskId = taskId;
            node.subjectId = subjectId;
            node.parentNodeId = rootId;
            node.keyword = keyword;
            node.normalizedKeyword = normalized;
            node.depth = 1;
            node.priority = 0.7;
            node.status = domain::DiscoveryNodeStatus::Pending;
            node.sourceOrigin = QStringLiteral("user_plan");
            node.reason = item->data(Qt::UserRole + 2).toString();
            qint64 nodeId = 0;
            bool nodeInserted = false;
            repo.addNode(node, &nodeId, &nodeInserted); // 重复关键词幂等忽略
        }
    }

    m_currentTaskId = taskId;
    m_currentSubjectId = subjectId;
    m_lastTreeNodes = -1;
    m_lastTreeDiscovered = -1;

    if (m_discoveryJob)
        m_discoveryJob->deleteLater();
    application::DiscoverySourceCallbacks callbacks = m_discoveryCallbacks;
    if (!callbacks.search && !callbacks.fetch && m_acquisition)
        callbacks = application::makeDiscoverySourceCallbacks(m_acquisition->providerRegistry());
    if (llmActive)
        callbacks.enhancer = enhancer;
    m_discoveryJob = new application::KnowledgeDiscoveryJob(*m_database, callbacks, this);
    connect(m_discoveryJob, &application::KnowledgeDiscoveryJob::progress, this,
            &AcquisitionPage::onDiscoveryProgress);
    connect(m_discoveryJob, &application::KnowledgeDiscoveryJob::paused, this, [this]() {
        setDiscoveryStatus(QStringLiteral("发现任务已暂停（当前安全点生效后不再发起新查询/抓取）。"),
                           false);
        updateDiscoveryButtons();
    });
    connect(m_discoveryJob, &application::KnowledgeDiscoveryJob::resumed, this, [this]() {
        setDiscoveryStatus(QStringLiteral("发现任务已继续。"), false);
        updateDiscoveryButtons();
    });
    connect(m_discoveryJob, &application::KnowledgeDiscoveryJob::finished, this,
            &AcquisitionPage::onDiscoveryFinished);

    m_discProgressBar->setValue(0);
    m_discProgressLabel->setText(QStringLiteral("当前阶段：准备中"));
    setDiscoveryStatus(QStringLiteral("已创建发现任务 #%1（主题：%2），后台执行中…")
                           .arg(taskId)
                           .arg(rootTopic),
                       false);
    m_discoveryJob->start(taskId);
    updateDiscoveryButtons();
    return true;
}

void AcquisitionPage::pauseDiscovery()
{
    if (m_discoveryJob && m_discoveryJob->isRunning())
    {
        m_discoveryJob->pause();
        setDiscoveryStatus(QStringLiteral("已请求暂停：安全点生效后不再发起新查询/抓取。"), false);
    }
    updateDiscoveryButtons();
}

void AcquisitionPage::resumeDiscovery()
{
    if (m_discoveryJob && m_discoveryJob->isRunning() && m_discoveryJob->isPaused())
    {
        m_discoveryJob->resume();
        setDiscoveryStatus(QStringLiteral("已继续发现任务。"), false);
    }
    updateDiscoveryButtons();
}

void AcquisitionPage::cancelDiscovery()
{
    if (m_discoveryJob && m_discoveryJob->isRunning())
    {
        m_discoveryJob->cancel();
        setDiscoveryStatus(QStringLiteral("已请求取消：已采集结果与待扩展节点保留，可续跑。"), false);
    }
    updateDiscoveryButtons();
}

bool AcquisitionPage::discoveryRunning() const
{
    return m_discoveryJob && m_discoveryJob->isRunning();
}

bool AcquisitionPage::discoveryPaused() const
{
    return m_discoveryJob && m_discoveryJob->isPaused();
}

QString AcquisitionPage::discoveryStatusText() const
{
    return m_discStatusLabel ? m_discStatusLabel->text() : QString();
}

void AcquisitionPage::setDiscoveryStatus(const QString &text, bool error)
{
    if (!m_discStatusLabel)
        return;
    m_discStatusLabel->setText(text);
    m_discStatusLabel->setStyleSheet(
        QStringLiteral("color: %1;")
            .arg(error ? Theme::error().name() : Theme::textPrimary().name()));
}

void AcquisitionPage::updateDiscoveryButtons()
{
    const bool running = discoveryRunning();
    if (m_discStartButton)
        m_discStartButton->setEnabled(!running);
    if (m_discPauseButton)
        m_discPauseButton->setEnabled(running && !discoveryPaused());
    if (m_discResumeButton)
        m_discResumeButton->setEnabled(running && discoveryPaused());
    if (m_discCancelButton)
        m_discCancelButton->setEnabled(running);
}

void AcquisitionPage::onDiscoveryProgress(qint64 taskId, const QString &stage,
                                          const QString &currentKeyword, int depth,
                                          int nodesTotal, int nodesExpanded, int nodesPending,
                                          int nodesDiscovered, int nodesDuplicate,
                                          int pagesFetched, int pagesFailed, int queriesExecuted)
{
    Q_UNUSED(taskId);
    if (m_discProgressLabel)
    {
        m_discProgressLabel->setText(
            QStringLiteral("当前阶段：%1 ｜ 当前关键词：%2（层级 %3）")
                .arg(discoveryStageLabel(stage), currentKeyword.isEmpty() ? QStringLiteral("-")
                                                                         : currentKeyword)
                .arg(depth));
    }
    if (m_discCountersLabel)
    {
        m_discCountersLabel->setText(
            QStringLiteral("层级 %1 · 已发现 %2 · 待扩展 %3 · 已完成 %4 · 当前节点 %5 · 新增 %6 · 重复 %7 · 抓取 %8（失败 %9）· 查询 %10")
                .arg(depth)
                .arg(nodesTotal)
                .arg(nodesPending)
                .arg(nodesExpanded)
                .arg(currentKeyword.isEmpty() ? QStringLiteral("-") : currentKeyword)
                .arg(nodesDiscovered)
                .arg(nodesDuplicate)
                .arg(pagesFetched)
                .arg(pagesFailed)
                .arg(queriesExecuted));
    }
    if (m_discProgressBar)
    {
        const int pct = nodesTotal > 0 ? qBound(0, nodesExpanded * 100 / nodesTotal, 100) : 0;
        m_discProgressBar->setValue(pct);
    }
    if (nodesTotal != m_lastTreeNodes || nodesDiscovered != m_lastTreeDiscovered)
    {
        m_lastTreeNodes = nodesTotal;
        m_lastTreeDiscovered = nodesDiscovered;
        refreshDiscoveryTree();
    }
    updateDiscoveryButtons();
}

void AcquisitionPage::onDiscoveryFinished(int errorCode, const QString &errorMessage,
                                          const QString &stopReason, int nodesAdded,
                                          int nodesDuplicate, int pagesFetched, int pagesFailed,
                                          int queriesExecuted, int candidatesCreated)
{
    QString text = QStringLiteral("发现任务结束：停止原因 %1；新增节点 %2、重复 %3、抓取 %4（失败 %5）、查询 %6、生成候选 %7。")
                       .arg(stopReason.isEmpty() ? QStringLiteral("-") : stopReason)
                       .arg(nodesAdded)
                       .arg(nodesDuplicate)
                       .arg(pagesFetched)
                       .arg(pagesFailed)
                       .arg(queriesExecuted)
                       .arg(candidatesCreated);
    if (errorCode != 0)
        text = QStringLiteral("发现任务失败（错误码 %1）：%2\n%3").arg(errorCode).arg(errorMessage, text);
    else if (stopReason == QStringLiteral("cancelled"))
        text += QStringLiteral("\n任务已取消：已落库结果与 pending 节点保留，可再次开始发现续跑。");
    else
        text += QStringLiteral("\n候选知识点已就绪：请到「知识体系」页人工确认（不会自动确认）。");
    setDiscoveryStatus(text, errorCode != 0);
    if (m_discProgressLabel)
    {
        m_discProgressLabel->setText(
            QStringLiteral("当前阶段：%1 ｜ 停止原因：%2")
                .arg(errorCode != 0 ? QStringLiteral("失败")
                                    : discoveryStageLabel(QStringLiteral("done")),
                     stopReason.isEmpty() ? QStringLiteral("-") : stopReason));
    }
    m_lastTreeNodes = -1;
    m_lastTreeDiscovered = -1;
    refreshDiscoveryTree();
    updateDiscoveryButtons();
    if (errorCode == 0 && m_currentSubjectId > 0)
        emit candidatesReady(m_currentSubjectId);
}

void AcquisitionPage::refreshDiscoveryTree()
{
    if (!m_database || !m_discTree)
        return;
    const qint64 subjectId = m_currentSubjectId > 0 ? m_currentSubjectId : selectedSubjectId();
    if (subjectId <= 0)
        return;
    infra::KnowledgeRepository repo(*m_database);
    QList<domain::KnowledgeNode> nodes;
    if (!repo.listNodes(subjectId, &nodes).isOk())
        return;
    QHash<qint64, domain::KnowledgeNode> byId;
    for (const domain::KnowledgeNode &node : nodes)
        byId.insert(node.id, node);
    QHash<qint64, QList<qint64>> children;
    QStringList rootIds;
    for (const domain::KnowledgeNode &node : nodes)
    {
        if (node.parentId > 0 && byId.contains(node.parentId))
            children[node.parentId].append(node.id);
        else
            rootIds.append(QString::number(node.id));
    }
    const qint64 selectedId = m_discTree->currentItem()
                                  ? m_discTree->currentItem()->data(0, Qt::UserRole).toLongLong()
                                  : 0;

    struct Builder
    {
        const QHash<qint64, domain::KnowledgeNode> &byId;
        const QHash<qint64, QList<qint64>> &children;
        QTreeWidget *tree;

        QTreeWidgetItem *build(qint64 id)
        {
            const domain::KnowledgeNode &node = byId[id];
            auto *item = new QTreeWidgetItem(tree);
            item->setText(0, node.name);
            item->setText(1, domain::knowledgeReviewStatusLabel(node.reviewStatus));
            const qint64 parentId = node.parentId;
            item->setText(2, parentId > 0 && byId.contains(parentId) ? byId.value(parentId).name
                                                                     : QStringLiteral("-"));
            item->setData(0, Qt::UserRole, node.id);
            for (qint64 childId : children.value(id))
            {
                if (!byId.contains(childId))
                    continue;
                QTreeWidgetItem *child = build(childId);
                item->addChild(child);
            }
            return item;
        }
    };

    m_discTree->blockSignals(true);
    m_discTree->clear();
    Builder builder{byId, children, m_discTree};
    for (const QString &rootIdText : rootIds)
    {
        const qint64 rootId = rootIdText.toLongLong();
        if (byId.contains(rootId))
            builder.build(rootId);
    }
    m_discTree->expandAll();
    if (selectedId > 0)
    {
        QTreeWidgetItemIterator it(m_discTree);
        while (*it)
        {
            if ((*it)->data(0, Qt::UserRole).toLongLong() == selectedId)
            {
                m_discTree->setCurrentItem(*it);
                break;
            }
            ++it;
        }
    }
    m_discTree->blockSignals(false);
    populateDiscoveryInterventionCombos();
    onDiscoveryTreeSelectionChanged();
}

int AcquisitionPage::discoveryTreeItemCount() const
{
    if (!m_discTree)
        return 0;
    int count = 0;
    QTreeWidgetItemIterator it(m_discTree);
    while (*it)
    {
        ++count;
        ++it;
    }
    return count;
}

void AcquisitionPage::populateDiscoveryInterventionCombos()
{
    if (!m_database || !m_discMergeCombo || !m_discParentCombo)
        return;
    const qint64 subjectId = m_currentSubjectId > 0 ? m_currentSubjectId : selectedSubjectId();
    if (subjectId <= 0)
        return;
    infra::KnowledgeRepository repo(*m_database);
    QList<domain::KnowledgeNode> nodes;
    if (!repo.listNodes(subjectId, &nodes).isOk())
        return;
    const qint64 mergeBefore = m_discMergeCombo->currentData().toLongLong();
    const qint64 parentBefore = m_discParentCombo->currentData().toLongLong();
    m_discMergeCombo->clear();
    m_discParentCombo->clear();
    for (const domain::KnowledgeNode &node : nodes)
    {
        if (node.reviewStatus == domain::KnowledgeReviewStatus::Merged
            || node.reviewStatus == domain::KnowledgeReviewStatus::Archived)
            continue;
        m_discMergeCombo->addItem(node.name, node.id);
        m_discParentCombo->addItem(node.name, node.id);
    }
    m_discParentCombo->insertItem(0, QStringLiteral("（根节点）"), 0);
    if (mergeBefore > 0)
    {
        const int idx = m_discMergeCombo->findData(mergeBefore);
        if (idx >= 0)
            m_discMergeCombo->setCurrentIndex(idx);
    }
    if (parentBefore >= 0)
    {
        const int idx = m_discParentCombo->findData(parentBefore);
        if (idx >= 0)
            m_discParentCombo->setCurrentIndex(idx);
    }
}

bool AcquisitionPage::selectDiscoveryTreeNode(const QString &name)
{
    if (!m_discTree)
        return false;
    QTreeWidgetItemIterator it(m_discTree);
    while (*it)
    {
        if ((*it)->text(0) == name)
        {
            m_discTree->setCurrentItem(*it);
            onDiscoveryTreeSelectionChanged();
            return true;
        }
        ++it;
    }
    return false;
}

void AcquisitionPage::onDiscoveryTreeSelectionChanged()
{
    if (!m_discNodeDetailLabel)
        return;
    QTreeWidgetItem *item = m_discTree ? m_discTree->currentItem() : nullptr;
    if (!item)
    {
        m_discNodeDetailLabel->setText(QStringLiteral("节点详情：未选择"));
        return;
    }
    const qint64 nodeId = item->data(0, Qt::UserRole).toLongLong();
    if (!m_database || nodeId <= 0)
        return;
    const qint64 subjectId = m_currentSubjectId > 0 ? m_currentSubjectId : selectedSubjectId();
    infra::KnowledgeRepository repo(*m_database);
    domain::KnowledgeNode node;
    if (!repo.findNode(nodeId, &node).isOk())
    {
        m_discNodeDetailLabel->setText(QStringLiteral("节点详情：读取失败"));
        return;
    }
    QString parentName = QStringLiteral("-");
    if (node.parentId > 0)
    {
        domain::KnowledgeNode parent;
        if (repo.findNode(node.parentId, &parent).isOk())
            parentName = parent.name;
    }
    QList<domain::KnowledgeEvidence> evidence;
    repo.listEvidence(nodeId, &evidence);
    QStringList evidenceLines;
    for (const domain::KnowledgeEvidence &ev : evidence)
    {
        const QString source = ev.resourceTitle.isEmpty() ? ev.resourceUrl : ev.resourceTitle;
        evidenceLines << QStringLiteral("%1（%2）：%3")
                             .arg(source.isEmpty() ? QStringLiteral("来源") : source,
                                  ev.resourceUrl.isEmpty() ? QStringLiteral("无URL") : ev.resourceUrl,
                                  ev.evidenceText.left(120));
    }
    QStringList relationLines;
    infra::RelationRepository relations(*m_database);
    QList<domain::KnowledgeRelation> list;
    if (relations.list(subjectId, -1, &list).isOk())
    {
        for (const domain::KnowledgeRelation &rel : list)
        {
            if (rel.sourceId != nodeId && rel.targetId != nodeId)
                continue;
            relationLines << QStringLiteral("%1（%2%3）")
                                 .arg(domain::relationTypeLabel(rel.type),
                                      rel.sourceId == nodeId ? QStringLiteral("→ ")
                                                             : QStringLiteral("← "),
                                      rel.sourceId == nodeId ? rel.targetName : rel.sourceName);
        }
    }
    const domain::KnowledgeCard nodeCard =
        domain::KnowledgeCard::fromContent(node.content, node.name);
    const QString nodeReadable = nodeCard.isValid() ? nodeCard.toReadableText() : node.content.trimmed();
    const QString contentText = !nodeReadable.isEmpty()
                                    ? nodeReadable.left(160)
                                    : (node.description.trimmed().isEmpty()
                                           ? QStringLiteral("（暂无内容）")
                                           : node.description.left(160));
    m_discNodeDetailLabel->setText(
        QStringLiteral("节点详情：%1 ｜ 状态：%2 ｜ 父级：%3 ｜ 内容：%4\n来源与证据（%5）：%6\n前置/关系（%7）：%8")
            .arg(node.name, domain::knowledgeReviewStatusLabel(node.reviewStatus), parentName,
                 contentText)
            .arg(evidenceLines.size())
            .arg(evidenceLines.isEmpty() ? QStringLiteral("无") : evidenceLines.join(QStringLiteral("；")))
            .arg(relationLines.size())
            .arg(relationLines.isEmpty() ? QStringLiteral("无") : relationLines.join(QStringLiteral("；"))));
}

QString AcquisitionPage::discoveryNodeDetailText() const
{
    return m_discNodeDetailLabel ? m_discNodeDetailLabel->text() : QString();
}

bool AcquisitionPage::reexpandSelectedDiscoveryNode()
{
    if (!m_database || !m_discTree)
        return false;
    QTreeWidgetItem *item = m_discTree->currentItem();
    if (!item || m_currentTaskId <= 0)
    {
        setDiscoveryStatus(QStringLiteral("重新扩展失败：请先选择发现任务生成的知识点节点。"), true);
        return false;
    }
    const qint64 knowledgeId = item->data(0, Qt::UserRole).toLongLong();
    const QString nodeName = item->text(0);
    infra::DiscoveryRepository repo(*m_database);
    QList<domain::DiscoveryNodeRecord> nodes;
    if (!repo.listNodes(m_currentTaskId, -1, 1000, &nodes).isOk())
        return false;
    qint64 discoveryNodeId = 0;
    for (const domain::DiscoveryNodeRecord &node : nodes)
    {
        if (node.knowledgeId == knowledgeId)
        {
            discoveryNodeId = node.id;
            break;
        }
    }
    if (discoveryNodeId <= 0)
    {
        setDiscoveryStatus(QStringLiteral("重新扩展失败：该知识点没有对应的发现节点。"), true);
        return false;
    }
    application::DiscoverySourceCallbacks callbacks = m_discoveryCallbacks;
    if (!callbacks.search && !callbacks.fetch && m_acquisition)
        callbacks = application::makeDiscoverySourceCallbacks(m_acquisition->providerRegistry());
    if (!callbacks.enhancer)
        callbacks.enhancer = infra::LlmConfigStore::makeEnhancer();
    application::KnowledgeDiscoveryEngine engine(*m_database, callbacks);
    domain::DiscoveryRunSummary summary;
    const domain::AppError err = engine.expandSingleNode(
        m_currentTaskId, discoveryNodeId, std::make_shared<DiscoveryControl>(), nullptr,
        &summary);
    if (!err.isOk())
    {
        setDiscoveryStatus(QStringLiteral("重新扩展失败：%1").arg(err.message()), true);
        return false;
    }
    refreshDiscoveryTree();
    setDiscoveryStatus(QStringLiteral("已重新扩展「%1」：新增 %2、抓取 %3、查询 %4。")
                           .arg(nodeName)
                           .arg(summary.nodesAdded)
                           .arg(summary.pagesFetched)
                           .arg(summary.queriesExecuted),
                       false);
    return true;
}

bool AcquisitionPage::mergeSelectedDiscoveryNodeInto(qint64 targetKnowledgeId)
{
    if (!m_database || !m_discTree)
        return false;
    QTreeWidgetItem *item = m_discTree->currentItem();
    if (!item)
    {
        setDiscoveryStatus(QStringLiteral("合并失败：请先选择要合并的知识点。"), true);
        return false;
    }
    const qint64 sourceId = item->data(0, Qt::UserRole).toLongLong();
    if (sourceId <= 0 || targetKnowledgeId <= 0 || sourceId == targetKnowledgeId)
    {
        setDiscoveryStatus(QStringLiteral("合并失败：请选择不同的目标知识点。"), true);
        return false;
    }
    application::KnowledgeService service(*m_database);
    const domain::AppError err = service.merge(sourceId, targetKnowledgeId);
    if (!err.isOk())
    {
        setDiscoveryStatus(QStringLiteral("合并失败：%1").arg(err.message()), true);
        return false;
    }
    refreshDiscoveryTree();
    setDiscoveryStatus(QStringLiteral("已合并知识点 #%1 → #%2（来源证据保留）。").arg(sourceId).arg(targetKnowledgeId),
                       false);
    return true;
}

bool AcquisitionPage::reparentSelectedDiscoveryNode(qint64 parentKnowledgeId)
{
    if (!m_database || !m_discTree)
        return false;
    QTreeWidgetItem *item = m_discTree->currentItem();
    if (!item)
    {
        setDiscoveryStatus(QStringLiteral("改层级失败：请先选择知识点。"), true);
        return false;
    }
    const qint64 nodeId = item->data(0, Qt::UserRole).toLongLong();
    const QString nodeName = item->text(0);
    if (nodeId <= 0)
        return false;
    application::KnowledgeService service(*m_database);
    const domain::AppError err = service.setParent(nodeId, parentKnowledgeId);
    if (!err.isOk())
    {
        setDiscoveryStatus(QStringLiteral("改层级失败：%1").arg(err.message()), true);
        return false;
    }
    refreshDiscoveryTree();
    setDiscoveryStatus(QStringLiteral("已将知识点「%1」改挂到新父级。").arg(nodeName), false);
    return true;
}

bool AcquisitionPage::assessDiscoveryCoverage()
{
    if (!m_database || !m_discCoverageLabel)
        return false;
    const qint64 subjectId = m_currentSubjectId > 0 ? m_currentSubjectId : selectedSubjectId();
    if (subjectId <= 0)
    {
        setDiscoveryStatus(QStringLiteral("估计覆盖度失败：请先选择学习主题。"), true);
        return false;
    }
    domain::CoverageRequest request;
    request.subjectId = subjectId;
    request.topic = m_discTopicEdit ? m_discTopicEdit->text().trimmed() : QString();
    if (request.topic.isEmpty())
        request.topic = QStringLiteral("当前主题");
    application::CoverageService service(*m_database);
    domain::CoverageAssessment assessment;
    const domain::AppError err = service.assess(request, &assessment);
    if (!err.isOk())
    {
        setDiscoveryStatus(QStringLiteral("估计覆盖度失败：%1").arg(err.message()), true);
        return false;
    }
    m_discCoverageLabel->setText(
        QStringLiteral("估计覆盖度：%1 / 100 ｜ 缺口 %2 项 ｜ %3")
            .arg(assessment.overallScore, 0, 'f', 2)
            .arg(assessment.gaps.size())
            .arg(application::CoverageService::disclaimer()));
    setDiscoveryStatus(QStringLiteral("已完成估计覆盖度评估（基于当前已采集内容与规则估算）。"), false);
    return true;
}

QString AcquisitionPage::discoveryCoverageText() const
{
    return m_discCoverageLabel ? m_discCoverageLabel->text() : QString();
}

void AcquisitionPage::onDiscoveryStartClicked()
{
    QString topic = m_discTopicEdit ? m_discTopicEdit->text().trimmed() : QString();
    if (topic.isEmpty() && m_keywordEdit)
        topic = m_keywordEdit->text().trimmed();
    if (topic.isEmpty())
        topic = m_discTopicEdit ? m_discTopicEdit->text().trimmed() : QString();
    startDiscovery(topic);
}

} // namespace presentation
} // namespace kf
