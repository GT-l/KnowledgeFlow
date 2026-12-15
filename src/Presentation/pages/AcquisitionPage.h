#pragma once

#include <QList>
#include <QWidget>

#include "Domain/Acquisition.h"

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QShowEvent;
class QSpinBox;

namespace kf
{
namespace application
{
class AcquisitionService;
class SubjectService;
}
}

namespace kf
{
namespace presentation
{

/**
 * @brief E04 网络采集页：搜索 → 勾选结果 → 抓取并提取候选知识点。
 *
 * 口径：
 *  - 搜索与抓取/解析/候选全部走 AcquisitionService，界面不直接联网、不解析、
 *    不写库；
 *  - 先展示搜索结果并让用户选择，再抓取所选；抓取后如实显示保存/跳过/失败、
 *    解析成功/失败、候选新建/更新/跳过数量与逐条失败原因；
 *  - 候选只是算法建议，页面明确提示到「知识体系」页人工确认；
 *  - 抓取/解析在界面线程同步执行（v1 限制，网络慢时界面会等待）；
 *  - 服务不可用时明说「不可用」，不创建任何操作按钮。
 */
class AcquisitionPage : public QWidget
{
    Q_OBJECT

public:
    explicit AcquisitionPage(application::AcquisitionService *acquisition,
                             application::SubjectService *subjects,
                             QWidget *parent = nullptr);

    /// 搜索关键词并填充结果列表（按钮与测试共用同一入口）。
    bool search(const QString &keyword, int maxResults);

    /// 抓取列表中当前选中的搜索结果并跑完解析/候选链路（按钮与测试共用同一入口）。
    bool collectSelected();

    /// 直接抓取一个 http/https 网页 URL 并跑完解析/候选链路（不依赖搜索来源）。
    bool collectUrl(const QString &urlText);

    void reloadSubjects();
    qint64 selectedSubjectId() const;
    int resultCount() const { return m_results.size(); }

signals:
    /// E06：本次采集产生了候选；MainWindow 据此把知识体系页聚焦到该主题。
    void candidatesReady(qint64 subjectId);

protected:
    void showEvent(QShowEvent *event) override;

private:
    void onSearchClicked();
    void onCollectClicked();
    void onUrlClicked();
    bool runCollect(qint64 subjectId, const QList<domain::SearchResultItem> &items);
    void clearResults();
    void setStatus(const QString &text, bool error);

    application::AcquisitionService *m_acquisition = nullptr;
    application::SubjectService *m_subjects = nullptr;

    QComboBox *m_subjectCombo = nullptr;
    QLineEdit *m_keywordEdit = nullptr;
    QSpinBox *m_maxResultsSpin = nullptr;
    QPushButton *m_searchButton = nullptr;
    QLineEdit *m_urlEdit = nullptr;
    QPushButton *m_urlButton = nullptr;
    QListWidget *m_resultList = nullptr;
    QPushButton *m_selectAllButton = nullptr;
    QPushButton *m_collectButton = nullptr;
    QLabel *m_statusLabel = nullptr;
    QList<domain::SearchResultItem> m_results;
};

} // namespace presentation
} // namespace kf
