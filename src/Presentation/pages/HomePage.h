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

private:
    void rebuild();

    application::SubjectService *m_service = nullptr;
    QLabel *m_greeting = nullptr;
    QVBoxLayout *m_contentLay = nullptr;
    QLabel *m_emptyLabel = nullptr;
    QPushButton *m_createButton = nullptr;
    QListWidget *m_subjectList = nullptr;
};

} // namespace presentation
} // namespace kf
