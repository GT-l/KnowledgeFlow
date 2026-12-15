#pragma once

#include <QWidget>

#include "Domain/DependencyGraph.h"

class QComboBox;
class QLabel;
class QShowEvent;
class QListWidget;
class QPushButton;
class QScrollArea;

namespace kf
{
namespace application
{
class DependencyService;
class SubjectService;
}
}

namespace kf
{
namespace presentation
{

class DependencyGraphView;

/**
 * @brief B04 知识依赖图页：分层 DAG + 学习顺序 + 冲突解释 + 修复入口。
 *
 * 诚实性约束：
 *  - 画不出依赖时说明「为什么画不出」（待确认 N 条 / 没有任何关系），不留白屏；
 *  - 环、多前置、孤立节点、被忽略的关系类型全部写进说明区，不做静默裁剪；
 *  - 修复只能由用户点按钮触发（排除建议关系），不做自动删关系。
 */
class DependencyPage : public QWidget
{
    Q_OBJECT

public:
    DependencyPage(application::SubjectService *subjectService,
                   application::DependencyService *dependencyService,
                   QWidget *parent = nullptr);

    /// 重新加载主题列表并重建依赖图。
    void refresh();
    /// 数据层恢复可用时由 MainWindow 调用。
    void setDependencyService(application::DependencyService *service);

    /// 供 UI 测试断言（无 GUI 交互路径也能验证渲染结果）。
    QString summaryText() const;
    QString conflictText() const;
    qint64 selectedSubjectId() const;

protected:
    void showEvent(QShowEvent *event) override;

private slots:
    void onSubjectChanged();
    void onRebuildClicked();
    void onExcludeClicked();

private:
    void reloadSubjects();
    void rebuild();
    void renderEmpty(const QString &reason);
    void renderError(const QString &reason);

    application::SubjectService *m_subjectService = nullptr;
    application::DependencyService *m_dependencyService = nullptr;

    QComboBox *m_subjectCombo = nullptr;
    QPushButton *m_rebuildButton = nullptr;
    QLabel *m_summary = nullptr;
    QScrollArea *m_canvasArea = nullptr;
    DependencyGraphView *m_view = nullptr;
    QListWidget *m_orderList = nullptr;
    QLabel *m_conflict = nullptr;
    QPushButton *m_excludeButton = nullptr;
    QLabel *m_notes = nullptr;

    domain::DependencyGraph m_graph;
    QString m_statusNote; ///< 最近一次修复动作的回执（显示在摘要里，不做隐式状态）
};

} // namespace presentation
} // namespace kf
