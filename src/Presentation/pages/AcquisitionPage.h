#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QWidget>

#include "Application/KnowledgeDiscoveryEngine.h"
#include "Domain/Acquisition.h"

class QComboBox;
class QGroupBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QProgressBar;
class QPushButton;
class QScrollArea;
class QShowEvent;
class QSpinBox;
class QTreeWidget;
class QTreeWidgetItem;
class QVBoxLayout;

namespace kf
{
namespace application
{
class AcquisitionService;
class KnowledgeDiscoveryJob;
class SubjectService;
}
namespace infra
{
class Database;
}
}

namespace kf
{
namespace presentation
{

/**
 * @brief E04 网络采集页 + E11-J 知识发现五区升级。
 *
 * 原有 E04/E08/E10 控件与 objectName 全部保留（旧测试继续通过），页面内容放入 QScrollArea，
 * 下方追加「知识发现」区（配置 / 关键词计划 / 采集与发现进度 / 知识树预览 / 覆盖度）：
 *  - 主题配置：根主题、领域识别显示、深度/规模预算、来源勾选、启动/暂停/继续/取消；
 *  - 关键词计划：分类展示、可勾选、手动增删改、查看原因与推荐查询；
 *  - 进度：当前阶段/关键词/层级/已发现/待扩展/已完成/新增/重复/抓取/失败/查询；
 *  - 知识树预览：增量刷新、展开折叠、节点内容/来源/证据/父子/前置、改层级/合并/重新扩展；
 *  - 最终候选仍只是「候选」，需到「知识体系」页人工确认；发现结束发出 candidatesReady。
 *
 * 口径：界面不直接联网/解析/写库；发现任务在 KnowledgeDiscoveryJob 后台线程执行，
 * 信号经主线程轮询到达；未注入数据库/回调时明确显示不可用，不伪装成功。
 */
class AcquisitionPage : public QWidget
{
    Q_OBJECT

public:
    explicit AcquisitionPage(application::AcquisitionService *acquisition,
                             application::SubjectService *subjects,
                             QWidget *parent = nullptr);

    /// E11-J：带数据库与发现网络回调（离线测试注入 fixture；真实运行由 main 装配）。
    AcquisitionPage(application::AcquisitionService *acquisition,
                    application::SubjectService *subjects,
                    infra::Database *database,
                    application::DiscoverySourceCallbacks discoveryCallbacks = {},
                    QWidget *parent = nullptr);

    /// 搜索关键词并填充结果列表（按钮与测试共用同一入口）。
    bool search(const QString &keyword, int maxResults);

    /// E08：按输入词生成更详细的关键词候选并填充候选列表（按钮与测试共用入口）。
    bool suggestKeywords(const QString &keyword, int maxSuggestions);

    /// E08：把候选列表中勾选的词拼成关键词，回填输入框并正式搜索（按钮与测试共用入口）。
    bool searchWithSelectedSuggestions(int maxResults);

    /// 候选关键词条数（测试用）。
    int suggestionCount() const { return m_suggestions.size(); }

    /// E10：按输入词展开条目的知识点清单（章节大纲 + 相关条目）并填充展开列表。
    bool expandKnowledgePoints(const QString &keyword);

    /// E10：按展开列表中勾选的知识点抓取并生成知识点树候选（按钮与测试共用入口）。
    bool collectExpandedPoints();

    /// 展开列表知识点条数（测试用）。
    int expansionPointCount() const { return m_expansion.points.size(); }

    /// 抓取列表中当前选中的搜索结果并跑完解析/候选链路（按钮与测试共用同一入口）。
    bool collectSelected();

    /// 直接抓取一个 http/https 网页 URL 并跑完解析/候选链路（不依赖搜索来源）。
    bool collectUrl(const QString &urlText);

    void reloadSubjects();
    qint64 selectedSubjectId() const;
    int resultCount() const { return m_results.size(); }

    // ---- E11-J 知识发现 ----
    bool analyzeDiscoveryTopic(const QString &topic);
    int discoveryKeywordCount() const;
    QString discoveryKeywordText(int index) const;
    bool addDiscoveryKeyword(const QString &keyword, const QString &reason = QString(),
                             const QString &query = QString());
    bool removeDiscoveryKeyword(int index);
    bool editDiscoveryKeyword(int index, const QString &newKeyword);
    bool setDiscoveryKeywordChecked(int index, bool checked);
    QString discoveryDomainText() const;
    bool startDiscovery(const QString &topic);
    void pauseDiscovery();
    void resumeDiscovery();
    void cancelDiscovery();
    bool discoveryRunning() const;
    bool discoveryPaused() const;
    qint64 currentDiscoveryTaskId() const { return m_currentTaskId; }
    QString discoveryStatusText() const;
    int discoveryTreeItemCount() const;
    QString discoveryNodeDetailText() const;
    bool selectDiscoveryTreeNode(const QString &name);
    bool reexpandSelectedDiscoveryNode();
    bool mergeSelectedDiscoveryNodeInto(qint64 targetKnowledgeId);
    bool reparentSelectedDiscoveryNode(qint64 parentKnowledgeId);
    bool assessDiscoveryCoverage();
    QString discoveryCoverageText() const;

signals:
    /// E06：本次采集产生了候选；MainWindow 据此把知识体系页聚焦到该主题。
    void candidatesReady(qint64 subjectId);

protected:
    void showEvent(QShowEvent *event) override;

private:
    void buildDiscoverySection(QVBoxLayout *outer);
    void onSearchClicked();
    void onSuggestClicked();
    void onUseSuggestionsClicked();
    void onExpandClicked();
    void onCollectExpandedClicked();
    void onCollectClicked();
    void onUrlClicked();
    void onDiscoveryAnalyzeClicked();
    void onDiscoveryStartClicked();
    void onDiscoveryProgress(qint64 taskId, const QString &stage, const QString &currentKeyword,
                             int depth, int nodesTotal, int nodesExpanded, int nodesPending,
                             int nodesDiscovered, int nodesDuplicate, int pagesFetched,
                             int pagesFailed, int queriesExecuted);
    void onDiscoveryFinished(int errorCode, const QString &errorMessage,
                             const QString &stopReason, int nodesAdded, int nodesDuplicate,
                             int pagesFetched, int pagesFailed, int queriesExecuted,
                             int candidatesCreated);
    void onDiscoveryTreeSelectionChanged();
    void refreshDiscoveryTree();
    void populateDiscoveryInterventionCombos();
    void showDiscoveryKeywordDetail();
    void updateDiscoveryButtons();
    void setDiscoveryStatus(const QString &text, bool error = false);
    bool runCollect(qint64 subjectId, const QList<domain::SearchResultItem> &items);
    void clearResults();
    void clearSuggestions();
    void clearExpansion();
    void setStatus(const QString &text, bool error);

    application::AcquisitionService *m_acquisition = nullptr;
    application::SubjectService *m_subjects = nullptr;
    infra::Database *m_database = nullptr;
    application::DiscoverySourceCallbacks m_discoveryCallbacks;

    QComboBox *m_subjectCombo = nullptr;
    QLineEdit *m_keywordEdit = nullptr;
    QSpinBox *m_maxResultsSpin = nullptr;
    QPushButton *m_searchButton = nullptr;
    QPushButton *m_suggestButton = nullptr;              // E08 细化关键词
    QListWidget *m_suggestionList = nullptr;             // E08 候选关键词（可勾选）
    QPushButton *m_useSuggestionsButton = nullptr;       // E08 用所选词搜索
    QPushButton *m_expandButton = nullptr;               // E10 展开知识点
    QListWidget *m_expansionList = nullptr;              // E10 展开的知识点（可勾选）
    QPushButton *m_collectExpandedButton = nullptr;      // E10 抓取所选知识点
    QLineEdit *m_urlEdit = nullptr;
    QPushButton *m_urlButton = nullptr;
    QListWidget *m_resultList = nullptr;
    QPushButton *m_selectAllButton = nullptr;
    QPushButton *m_collectButton = nullptr;
    QLabel *m_statusLabel = nullptr;
    QList<domain::SearchResultItem> m_results;
    QList<domain::KeywordSuggestion> m_suggestions;
    domain::KnowledgeExpansion m_expansion;

    // E11-J 知识发现控件
    QGroupBox *m_discSection = nullptr;
    QLabel *m_discUnavailable = nullptr;
    QLineEdit *m_discTopicEdit = nullptr;
    QPushButton *m_discAnalyzeButton = nullptr;
    QLabel *m_discDomainLabel = nullptr;
    QSpinBox *m_discDepthSpin = nullptr;
    QSpinBox *m_discMaxNodesSpin = nullptr;
    QSpinBox *m_discMaxPagesSpin = nullptr;
    QListWidget *m_discSourceList = nullptr;
    QPushButton *m_discStartButton = nullptr;
    QPushButton *m_discPauseButton = nullptr;
    QPushButton *m_discResumeButton = nullptr;
    QPushButton *m_discCancelButton = nullptr;
    QLabel *m_discStatusLabel = nullptr;
    QListWidget *m_discKeywordList = nullptr;
    QLineEdit *m_discKeywordEdit = nullptr;
    QPushButton *m_discAddKeywordButton = nullptr;
    QPushButton *m_discRemoveKeywordButton = nullptr;
    QLabel *m_discKeywordDetailLabel = nullptr;
    QLabel *m_discProgressLabel = nullptr;
    QLabel *m_discCountersLabel = nullptr;
    QProgressBar *m_discProgressBar = nullptr;
    QTreeWidget *m_discTree = nullptr;
    QLabel *m_discNodeDetailLabel = nullptr;
    QPushButton *m_discReexpandButton = nullptr;
    QComboBox *m_discMergeCombo = nullptr;
    QPushButton *m_discMergeButton = nullptr;
    QComboBox *m_discParentCombo = nullptr;
    QPushButton *m_discReparentButton = nullptr;
    QPushButton *m_discCoverageButton = nullptr;
    QLabel *m_discCoverageLabel = nullptr;
    application::KnowledgeDiscoveryJob *m_discoveryJob = nullptr;
    qint64 m_currentTaskId = 0;
    qint64 m_currentSubjectId = 0;
    int m_lastTreeNodes = -1;
    int m_lastTreeDiscovered = -1;
};

} // namespace presentation
} // namespace kf
