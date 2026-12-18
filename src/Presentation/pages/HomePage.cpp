#include "HomePage.h"

#include "../../Application/AcquisitionService.h"
#include "../../Application/DiscoveryRuntime.h"
#include "../../Application/KnowledgeDiscoveryJob.h"
#include "../../Application/KnowledgeService.h"
#include "../../Application/KnowledgeTreeBuilder.h"
#include "../../Application/SubjectService.h"
#include "../../Application/TopicUnderstandingService.h"
#include "../../Domain/Discovery.h"
#include "../../Domain/Knowledge.h"
#include "../../Infrastructure/Database.h"
#include "../../Infrastructure/DiscoveryRepository.h"
#include "../../Infrastructure/DomainProfileStore.h"
#include "../../Infrastructure/KnowledgeRepository.h"
#include "../../Infrastructure/LlmConfigStore.h"
#include "../../Infrastructure/OpenAiCompatibleEnhancer.h"
#include "../Theme.h"
#include "../UiKit.h"

#include <QCoreApplication>
#include <QFrame>

#include <algorithm>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSet>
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

/// 关键词计划：按优先级排序、去重、限量，避免用户做任何勾选。
QList<domain::ExpandedKeyword> planKeywords(const domain::TopicUnderstandingResult &result,
                                             const QString &rootTopic, int limit)
{
    QList<domain::ExpandedKeyword> out;
    QSet<QString> seen;
    const QString rootNorm =
        application::KnowledgeCandidateExtractor::normalizeKeyword(rootTopic);
    seen.insert(rootNorm);
    QList<domain::ExpandedKeyword> sorted = result.keywords;
    std::sort(sorted.begin(), sorted.end(),
              [](const domain::ExpandedKeyword &a, const domain::ExpandedKeyword &b) {
                  return a.priority > b.priority;
              });
    // AI 关键词丰富优先级被封顶（低于领域包词），如果只按 priority 截断，LLM 词永远进不了
    // 首页的一步式计划；这里为 LLM 建议词预留最多 8 个名额，确保丰富结果真正被使用。
    QList<domain::ExpandedKeyword> nonLlm;
    QList<domain::ExpandedKeyword> llm;
    for (const domain::ExpandedKeyword &kw : sorted)
    {
        if (kw.source == domain::KeywordSource::Llm)
            llm.append(kw);
        else
            nonLlm.append(kw);
    }
    const int llmQuota = qMin(8, qMax(2, limit / 3));
    QList<domain::ExpandedKeyword> selected;
    for (const domain::ExpandedKeyword &kw : nonLlm)
    {
        if (selected.size() >= limit - qMin(llmQuota, llm.size()))
            break;
        selected.append(kw);
    }
    int llmTaken = 0;
    for (const domain::ExpandedKeyword &kw : llm)
    {
        if (selected.size() >= limit || llmTaken >= llmQuota)
            break;
        selected.append(kw);
        ++llmTaken;
    }
    std::sort(selected.begin(), selected.end(),
              [](const domain::ExpandedKeyword &a, const domain::ExpandedKeyword &b) {
                  return a.priority > b.priority;
              });
    for (const domain::ExpandedKeyword &kw : selected)
    {
        if (out.size() >= limit)
            break;
        if (kw.keyword.trimmed().isEmpty())
            continue;
        const QString norm = application::KnowledgeCandidateExtractor::normalizeKeyword(kw.keyword);
        if (norm.isEmpty() || seen.contains(norm))
            continue;
        seen.insert(norm);
        out.append(kw);
    }
    return out;
}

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
    root->setContentsMargins(Theme::pageMargins());
    root->setSpacing(14);

    // ---- Hero：单一目标、单一主操作 ----
    auto *hero = new QFrame(this);
    hero->setObjectName(QStringLiteral("heroCard"));
    auto *heroLay = new QVBoxLayout(hero);
    heroLay->setContentsMargins(26, 22, 26, 22);
    heroLay->setSpacing(12);

    auto *eyebrow = new QLabel(QStringLiteral("知识发现 · 一步完成"), hero);
    eyebrow->setObjectName(QStringLiteral("eyebrow"));
    heroLay->addWidget(eyebrow);

    auto *title = new QLabel(QStringLiteral("你想搞懂什么？"), hero);
    title->setObjectName(QStringLiteral("pageTitle"));
    heroLay->addWidget(title);

    auto *subtitle = new QLabel(
        QStringLiteral("输入一个主题，自动生成知识体系。来源、关键词和整理步骤都由软件完成。"), hero);
    subtitle->setObjectName(QStringLiteral("pageSubtitle"));
    subtitle->setWordWrap(true);
    heroLay->addWidget(subtitle);

    auto *inputRow = new QHBoxLayout();
    inputRow->setSpacing(10);
    m_topicInput = new QLineEdit(hero);
    m_topicInput->setObjectName(QStringLiteral("topicInput"));
    m_topicInput->setPlaceholderText(QStringLiteral("例如：C++、数据结构、机器学习"));
    m_topicInput->setClearButtonEnabled(true);
    inputRow->addWidget(m_topicInput, 1);
    m_generateButton = new QPushButton(QStringLiteral("生成知识体系"), hero);
    m_generateButton->setObjectName(QStringLiteral("homeGenerateButton"));
    m_generateButton->setCursor(Qt::PointingHandCursor);
    inputRow->addWidget(m_generateButton);
    heroLay->addLayout(inputRow);

    auto *chipRow = new QHBoxLayout();
    chipRow->setSpacing(8);
    chipRow->addWidget(new QLabel(QStringLiteral("试试："), hero));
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

    m_domainLabel = new QLabel(
        QStringLiteral("自动完成：识别领域 → 扩展关键词 → 检索公开资料 → 抽取知识点 → 建立体系。"),
        hero);
    m_domainLabel->setObjectName(QStringLiteral("domainLabel"));
    m_domainLabel->setWordWrap(true);
    heroLay->addWidget(m_domainLabel);

    auto *advancedRow = new QHBoxLayout();
    advancedRow->setSpacing(8);
    auto *advancedHint = new QLabel(QStringLiteral("要自己选来源和关键词？"), hero);
    advancedHint->setObjectName(QStringLiteral("hint"));
    auto *advancedButton = new QPushButton(QStringLiteral("打开高级采集工具"), hero);
    advancedButton->setObjectName(QStringLiteral("ghost"));
    advancedButton->setCursor(Qt::PointingHandCursor);
    m_advancedButton = advancedButton;
    advancedRow->addWidget(advancedHint);
    advancedRow->addWidget(advancedButton);
    advancedRow->addStretch(1);
    heroLay->addLayout(advancedRow);

    root->addWidget(hero);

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

    // ---- 结果卡：明确回答「结果是什么 / 下一步做什么」 ----
    m_resultCard = new QFrame(this);
    m_resultCard->setObjectName(QStringLiteral("card"));
    auto *resultLay = new QVBoxLayout(m_resultCard);
    resultLay->setContentsMargins(20, 18, 20, 18);
    resultLay->setSpacing(10);
    m_resultTitle = new QLabel(QStringLiteral("知识体系已生成"), m_resultCard);
    m_resultTitle->setObjectName(QStringLiteral("sectionTitle"));
    m_resultSummary = new QLabel(QStringLiteral(""), m_resultCard);
    m_resultSummary->setObjectName(QStringLiteral("pageSubtitle"));
    m_resultSummary->setWordWrap(true);
    m_resultTree = new QTreeWidget(m_resultCard);
    m_resultTree->setObjectName(QStringLiteral("quickResultTree"));
    m_resultTree->setColumnCount(2);
    m_resultTree->setHeaderLabels({QStringLiteral("知识点"), QStringLiteral("状态")});
    m_resultTree->setMaximumHeight(210);
    // 首列自适应 + 末列拉伸：否则长知识点名被截断、右侧留一大片空白。
    styleTreeView(m_resultTree);
    resultLay->addWidget(m_resultTitle);
    resultLay->addWidget(m_resultSummary);
    resultLay->addWidget(m_resultTree);
    auto *resultBtnRow = new QHBoxLayout();
    // 下一步主入口：直接把刚生成的知识体系排成学习计划，避免用户自己翻页找按钮。
    m_goPlanButton = new QPushButton(QStringLiteral("生成学习计划 →"), m_resultCard);
    m_goPlanButton->setObjectName(QStringLiteral("homeGoPlanButton"));
    m_goPlanButton->setCursor(Qt::PointingHandCursor);
    resultBtnRow->addWidget(m_goPlanButton);
    m_openKnowledgeButton = new QPushButton(QStringLiteral("查看/编辑知识点"), m_resultCard);
    m_openKnowledgeButton->setObjectName(QStringLiteral("quickOpenKnowledgeButton"));
    m_openKnowledgeButton->setCursor(Qt::PointingHandCursor);
    resultBtnRow->addWidget(m_openKnowledgeButton);
    auto *resultHint = new QLabel(
        QStringLiteral("知识点已自动收录；可继续编辑，或直接排成每天的学习计划。"), m_resultCard);
    resultHint->setObjectName(QStringLiteral("hint"));
    resultBtnRow->addWidget(resultHint, 1);
    resultLay->addLayout(resultBtnRow);
    m_resultCard->hide();
    root->addWidget(m_resultCard);

    // ---- 真实主题列表（保持首页可核对数据，不做虚假统计） ----
    auto *subjectsHeader = new QHBoxLayout();
    subjectsHeader->setSpacing(10);
    auto *subjectsTitle = new QLabel(QStringLiteral("我的学习主题"), this);
    subjectsTitle->setObjectName(QStringLiteral("sectionTitle"));
    subjectsHeader->addWidget(subjectsTitle);
    subjectsHeader->addStretch(1);
    // 直接进入今天的学习：今日任务页会自动选中今天的第一个任务并展示「标题 / 内容 / 示例」。
    m_startTodayButton = new QPushButton(QStringLiteral("开始今天的学习 →"), this);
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
    connect(m_goPlanButton, &QPushButton::clicked, this, [this]() {
        if (m_subjectId > 0)
            emit requestGeneratePlan(m_subjectId);
    });
    connect(advancedButton, &QPushButton::clicked, this, &HomePage::requestOpenDiscovery);

    rebuildSubjects();
}

void HomePage::refresh()
{
    rebuildSubjects();
}

void HomePage::rebuildSubjects()
{
    while (QLayoutItem *item = m_contentLay->takeAt(0))
    {
        if (QWidget *w = item->widget())
            w->deleteLater();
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
        m_emptyLabel->setText(QStringLiteral("还没有学习主题。输入上面的主题并生成，即可自动创建。"));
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
                QStringLiteral("%1（%2）").arg(s.name, domain::subjectStatusToString(s.status)),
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
        if (m_domainLabel)
            m_domainLabel->setText(QStringLiteral("请先输入一个主题，例如 C++。"));
        return false;
    }
    if (m_busy || (m_job && m_job->isRunning()))
        return false;
    if (!m_services.database || !m_services.subjects)
    {
        if (m_domainLabel)
            m_domainLabel->setText(QStringLiteral("知识发现不可用：本地数据库未打开，无法生成知识体系。"));
        return false;
    }

    setBusy(true);
    m_resultCard->hide();
    m_taskId = 0;
    m_subjectId = 0;
    setStage(QStringLiteral("理解主题"), QStringLiteral("正在识别「%1」的领域与知识点结构…").arg(topic), 8);

    // 1. 主题理解 + 关键词计划（规则/领域包 + 可选 AI 关键词丰富；无用户操作）
    std::shared_ptr<domain::ISemanticEnhancer> enhancer = m_services.enhancer;
    if (!enhancer)
        enhancer = infra::LlmConfigStore::makeEnhancer();
    const bool llmActive = enhancer && enhancer->available();
    if (llmActive)
        setStage(QStringLiteral("理解主题"), QStringLiteral("正在用 AI 丰富「%1」的关键词…").arg(topic), 8);
    infra::DomainProfileStore store;
    application::TopicUnderstandingService understanding(store, llmActive ? enhancer.get() : nullptr);
    domain::TopicUnderstandingRequest request;
    request.topic = topic;
    request.language = QStringLiteral("zh");
    request.llmEnhanced = llmActive;
    domain::TopicUnderstandingResult understood;
    const domain::AppError analyzeErr = understanding.analyze(request, &understood);
    if (!analyzeErr.isOk())
    {
        setStage(QStringLiteral("失败"), analyzeErr.userMessage(), 0);
        setBusy(false);
        return false;
    }
    const QList<domain::ExpandedKeyword> keywords =
        planKeywords(understood, topic, llmActive ? 12 : 24);
    const QString domainText = understood.profile.primaryDomain.isEmpty()
                                   ? QStringLiteral("通用")
                                   : understood.profile.primaryDomain;
    if (m_domainLabel)
        m_domainLabel->setText(
            QStringLiteral("已识别领域：%1 ｜ 自动生成 %2 个关键词%3，无需手动勾选。")
                .arg(domainText)
                .arg(keywords.size())
                .arg(llmActive ? QStringLiteral("（含 AI 关键词丰富）") : QString()));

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
        (void)knowledgeRepo.removeEmptyDiscoveryNodes(m_subjectId, &removed);
    }
    QJsonObject config;
    config.insert(QStringLiteral("language"), QStringLiteral("zh"));
    config.insert(QStringLiteral("useLlmEnhancement"), llmActive);
    // LLM 校对模式下每页都要串行调用大模型（免费模型单次约 10-30 秒），
    // 因此使用更小的发现预算并限制总时长，保证几分钟内产出可读知识体系。
    config.insert(QStringLiteral("maxDepth"), llmActive ? 2 : 3);
    config.insert(QStringLiteral("maxNodes"), llmActive ? 26 : 80);
    config.insert(QStringLiteral("maxPages"), llmActive ? 6 : 50);
    config.insert(QStringLiteral("maxTotalQueries"), llmActive ? 12 : 160);
    config.insert(QStringLiteral("maxQueriesPerNode"), llmActive ? 2 : 5);
    config.insert(QStringLiteral("maxResultsPerQuery"), llmActive ? 4 : 6);
    config.insert(QStringLiteral("maxRuntimeSeconds"), llmActive ? 150 : 300);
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

    // 4. 根节点 + 自动关键词计划节点
    domain::DiscoveryNodeRecord root;
    root.taskId = m_taskId;
    root.subjectId = m_subjectId;
    root.keyword = topic;
    root.normalizedKeyword = application::KnowledgeCandidateExtractor::normalizeKeyword(topic);
    root.depth = 0;
    root.priority = 1.0;
    root.status = domain::DiscoveryNodeStatus::Pending;
    root.sourceOrigin = QStringLiteral("root");
    root.reason = QStringLiteral("用户输入的主题");
    qint64 rootId = 0;
    bool inserted = false;
    const domain::AppError rootErr = repo.addNode(root, &rootId, &inserted);
    if (!rootErr.isOk() || rootId <= 0)
    {
        repo.deleteTask(m_taskId);
        setStage(QStringLiteral("失败"), rootErr.userMessage(), 0);
        setBusy(false);
        return false;
    }
    for (const domain::ExpandedKeyword &kw : keywords)
    {
        domain::DiscoveryNodeRecord node;
        node.taskId = m_taskId;
        node.subjectId = m_subjectId;
        node.parentNodeId = rootId;
        node.keyword = kw.keyword;
        node.normalizedKeyword = application::KnowledgeCandidateExtractor::normalizeKeyword(kw.keyword);
        node.depth = 1;
        node.priority = kw.priority;
        node.status = domain::DiscoveryNodeStatus::Pending;
        node.sourceOrigin = QStringLiteral("domain-pack");
        node.reason = kw.reason;
        qint64 nodeId = 0;
        bool nodeInserted = false;
        repo.addNode(node, &nodeId, &nodeInserted);
    }

    // 5. 后台执行（回调来自真实来源装配或测试注入）
    application::DiscoverySourceCallbacks callbacks = m_services.discoveryCallbacks;
    if (!callbacks.search && !callbacks.fetch && m_services.acquisition)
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
             llmActive ? QStringLiteral("正在检索公开资料并用 AI 校对知识点…")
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

    // 构建树并自动采纳候选：用户无需逐条确认。
    application::KnowledgeTreeBuilder builder(*m_services.database);
    application::TreeBuildStats stats;
    const domain::AppError buildErr = builder.build(m_subjectId, m_taskId,
                                                    application::TreeBuildOptions(), &stats);
    if (!buildErr.isOk())
        setStage(QStringLiteral("整理提示"), buildErr.userMessage(), 96);
    int confirmed = 0;
    if (m_services.knowledge)
    {
        QList<domain::KnowledgeNode> nodes;
        if (m_services.knowledge->list(m_subjectId, &nodes).isOk())
        {
            for (const domain::KnowledgeNode &node : nodes)
            {
                if (node.reviewStatus == domain::KnowledgeReviewStatus::Candidate)
                {
                    if (m_services.knowledge->confirm(node.id).isOk())
                        ++confirmed;
                }
            }
        }
    }

    infra::DiscoveryRepository repo(*m_services.database);
    QList<domain::DiscoveryResultRecord> results;
    repo.listResults(m_taskId, &results);
    QSet<QString> providers;
    for (const domain::DiscoveryResultRecord &r : results)
        if (!r.provider.isEmpty())
            providers.insert(r.provider);

    QList<domain::KnowledgeNode> nodes;
    if (m_services.knowledge)
        m_services.knowledge->list(m_subjectId, &nodes);
    showResult(m_topicInput ? m_topicInput->text().trimmed() : QStringLiteral("该主题"),
               nodes.size(), providers.size(), confirmed, stopReason);
    refreshResultTree();

    setStage(QStringLiteral("完成"), QStringLiteral("知识体系已生成，结果见下方卡片。"), 100);
    if (m_progressCard)
        m_progressCard->hide();
}

void HomePage::showResult(const QString &topic, int nodeCount, int uniqueSources, int confirmed,
                          const QString &stopReason)
{
    if (m_resultTitle)
        m_resultTitle->setText(QStringLiteral("已生成「%1」知识体系").arg(topic));
    if (m_resultSummary)
    {
        m_resultSummary->setText(
            QStringLiteral("共 %1 个知识点 · 来自 %2 类公开来源 · 自动收录 %3 条 · %4。可直接学习或继续调整。")
                .arg(nodeCount)
                .arg(qMax(uniqueSources, 0))
                .arg(qMax(confirmed, 0))
                .arg(stopReason.isEmpty() ? QStringLiteral("已完成")
                                          : domain::discoveryStopReasonLabel(
                                                domain::discoveryStopReasonFromString(stopReason))));
    }
    if (m_resultCard)
        m_resultCard->show();
    // 结果卡的两个按钮在还没有主题 id 时点了不会有任何反应：直接置灰。
    if (m_openKnowledgeButton)
        m_openKnowledgeButton->setEnabled(m_subjectId > 0);
    if (m_goPlanButton)
        m_goPlanButton->setEnabled(m_subjectId > 0);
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
    QList<domain::KnowledgeNode> nodes;
    if (!m_services.knowledge->list(m_subjectId, &nodes).isOk())
        return;
    QSet<qint64> added;
    std::sort(nodes.begin(), nodes.end(), [](const domain::KnowledgeNode &a,
                                             const domain::KnowledgeNode &b) {
        return a.sortOrder < b.sortOrder;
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
            item->setText(0, n.name);
            item->setText(1, n.reviewStatus == domain::KnowledgeReviewStatus::Confirmed
                                 ? QStringLiteral("已收录")
                                 : QStringLiteral("候选"));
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
        item->setText(0, n.name);
        item->setText(1, n.reviewStatus == domain::KnowledgeReviewStatus::Confirmed
                             ? QStringLiteral("已收录")
                             : QStringLiteral("候选"));
    }
    m_resultTree->expandToDepth(1);
}

} // namespace presentation
} // namespace kf
