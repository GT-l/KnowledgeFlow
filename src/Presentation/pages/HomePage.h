#pragma once

#include <QWidget>

class QLabel;
class QListWidget;
class QPushButton;
class QVBoxLayout;

namespace kf
{
namespace application
{
class SubjectService;
}
}

namespace kf
{
namespace presentation
{

/**
 * @brief 首页（UI_UX_SPEC §4.1）。
 *
 * A03/A04 状态：无主题 → 空状态 + "创建学习主题"入口；有主题 → 真实主题概览。
 * UX 修订：顶部常驻「3 步开始」卡片，直接告诉用户下一步点哪里（用户反馈找不到重点和用法）。
 * 规范红线：不显示任何虚假统计（今日任务数、连续天数、掌握率等均无真实数据来源，
 * 对应批次完成后才出现）。
 */
class HomePage : public QWidget
{
    Q_OBJECT

public:
    explicit HomePage(application::SubjectService *subjectService, QWidget *parent = nullptr);

    /// 从 SubjectService 重新加载主题列表（数据变化时由 MainWindow 调用）。
    void refresh();

signals:
    void requestCreateSubject();
    /// UX：快速上手的第 2 步按钮，由 MainWindow 接回「网络采集」页。
    void requestOpenDiscovery();
    /// FIX-04 F-27：读取失败时的「重试」入口（由 MainWindow 接回 refresh）。
    void requestRetry();

private:
    void rebuild();
    /// 渲染「读不到数据」状态：原因可见 + 重试按钮，绝不降级成空状态。
    void renderDataError(const QString &reason);

    application::SubjectService *m_service = nullptr;
    QLabel *m_greeting = nullptr;
    QVBoxLayout *m_contentLay = nullptr;
    QLabel *m_emptyLabel = nullptr;
    QLabel *m_errorState = nullptr;
    QPushButton *m_retryButton = nullptr;
    QPushButton *m_createButton = nullptr;
    QListWidget *m_subjectList = nullptr;
};

} // namespace presentation
} // namespace kf
