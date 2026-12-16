#include "Presentation/pages/AcquisitionPage.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QShowEvent>
#include <QSpinBox>
#include <QVBoxLayout>

#include "Application/AcquisitionService.h"
#include "Application/SubjectService.h"
#include "Domain/AppError.h"
#include "Domain/Subject.h"
#include "Presentation/Theme.h"

namespace kf
{
namespace presentation
{

AcquisitionPage::AcquisitionPage(application::AcquisitionService *acquisition,
                                 application::SubjectService *subjects,
                                 QWidget *parent)
    : QWidget(parent)
    , m_acquisition(acquisition)
    , m_subjects(subjects)
{
    setObjectName(QStringLiteral("acquisitionPage"));
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(24, 20, 24, 20);
    outer->setSpacing(10);

    auto *title = new QLabel(QStringLiteral("网络采集"), this);
    title->setFont(Theme::fontTitle());
    outer->addWidget(title);

    auto *hint = new QLabel(
        QStringLiteral("输入简单关键词后：①「细化关键词」取回更详细的候选词，勾选后点「用所选词搜索」；"
                       "②「展开知识点」按维基条目结构（章节大纲 + 相关条目）列出该关键词下的知识点，"
                       "勾选后点「抓取所选知识点」生成以该条目为根的知识点树；"
                       "③ 也可点「搜索」直接用原词搜索。勾选搜索结果后抓取。"
                       "还可以直接粘贴一个 http/https 网页地址抓取（不依赖维基百科是否可访问）。"
                       "抓取的页面会复用现有解析管线清洗正文；普通抓取提取术语候选，"
                       "展开抓取按条目结构生成父子候选知识点。"
                       "候选只是算法建议，需到「知识体系」页人工确认后才成为正式知识点；"
                       "只接受 UTF-8 文本页面（非 UTF-8 / 非文本直接失败并给出原因）。"
                       "细化、展开、搜索与抓取都在主线程同步执行，网络较慢时界面会等待。"),
        this);
    hint->setFont(Theme::fontSecondary());
    hint->setWordWrap(true);
    outer->addWidget(hint);

    if (!m_acquisition || !m_subjects)
    {
        auto *unavailable = new QLabel(
            QStringLiteral("网络采集服务不可用：读不到本地数据，无法联网获取资料。"), this);
        unavailable->setObjectName(QStringLiteral("acqUnavailable"));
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
    m_suggestionList->setWordWrap(true);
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
    m_expansionList->setWordWrap(true);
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
    m_resultList->setWordWrap(true);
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

} // namespace presentation
} // namespace kf
