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
        QStringLiteral("输入关键词搜索维基百科公开 API（无需登录、无服务端），勾选需要的条目后抓取；"
                       "也可以直接粘贴一个 http/https 网页地址抓取（不依赖维基百科是否可访问）。"
                       "抓取的页面会复用现有解析管线清洗正文并提取候选知识点。"
                       "候选只是算法建议，需到「知识体系」页人工确认后才成为正式知识点；"
                       "只接受 UTF-8 文本页面（非 UTF-8 / 非文本直接失败并给出原因）。"
                       "抓取与解析在主线程同步执行，网络较慢时界面会等待。"),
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
    outer->addWidget(controls);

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
        setStatus(QStringLiteral("已切换学习主题，请重新搜索。"), false);
    });
    connect(m_searchButton, &QPushButton::clicked, this, &AcquisitionPage::onSearchClicked);
    connect(m_keywordEdit, &QLineEdit::returnPressed, this, &AcquisitionPage::onSearchClicked);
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

void AcquisitionPage::setStatus(const QString &text, bool error)
{
    if (!m_statusLabel)
        return;
    m_statusLabel->setText(text);
    m_statusLabel->setStyleSheet(
        QStringLiteral("color: %1;")
            .arg(error ? Theme::error().name() : Theme::textPrimary().name()));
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
