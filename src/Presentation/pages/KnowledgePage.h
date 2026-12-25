#pragma once

#include <QHash>
#include <QWidget>

#include "Domain/Knowledge.h"

class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QTabWidget;
class QShowEvent;
class QSpinBox;
class QTimer;
class QTextBrowser;
class QTreeWidget;
class QTreeWidgetItem;

namespace kf
{
namespace application
{
class SubjectService;
class KnowledgeService;
} // namespace application

namespace presentation
{

/**
 * @brief 知识体系页（A08）：左侧知识树 + 右侧详情/来源证据。
 *
 * 候选确认、编辑、合并、归档、父子分类、同级排序和来源查看均为真实数据操作，
 * 全部经 Application::KnowledgeService，不直接访问数据库。
 */
class KnowledgePage : public QWidget
{
    Q_OBJECT

public:
    explicit KnowledgePage(application::SubjectService *subjects,
                           application::KnowledgeService *knowledge,
                           QWidget *parent = nullptr);

    void refresh();

    /// E06：让知识体系页聚焦到指定主题并立即刷新（采集完成后由 MainWindow 调用）。
    /// 传 0 表示只刷新、不改变当前选中主题。
    void focusSubject(qint64 subjectId);

signals:
    void dataChanged();

private slots:
    void onSubjectChanged();
    void onSelectionChanged();
    void onCreate();
    void onConfirm();
    void onSave();
    void onMerge();
    void onArchive();
    void onReparent();
    void onMoveUp();
    void onMoveDown();

private:
    void loadSubjects();
    void loadTree();

protected:
    void showEvent(QShowEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void renderReader(qint64 id);
    /// FIX-05 F-39：只用已加载节点重算可见性（不查库、不重建树）。
    void applyFilter();
    qint64 currentSubjectId() const;
    void selectNode(qint64 id);
    qint64 selectedId(bool *ok) const;
    void showDetail(qint64 id);
    void clearDetail();
    /// FIX-04 F-30：父节点/合并目标下拉的可选集合（新建时也能选父节点）。
    void populateNodeChoices(qint64 excludeId);
    void showError(const QString &text);
    void setActionsEnabled(bool enabled);

    application::SubjectService *m_subjects = nullptr;
    application::KnowledgeService *m_knowledge = nullptr;
    QComboBox *m_subjectCombo = nullptr;
    QTreeWidget *m_tree = nullptr;
    QLineEdit *m_filter = nullptr;
    QLineEdit *m_name = nullptr;
    QPlainTextEdit *m_description = nullptr;
    QPlainTextEdit *m_content = nullptr;
    QSpinBox *m_difficulty = nullptr;
    QSpinBox *m_minutes = nullptr;
    QSpinBox *m_importance = nullptr;
    QComboBox *m_parentCombo = nullptr;
    QComboBox *m_mergeCombo = nullptr;
    QTextBrowser *m_evidence = nullptr;
    QLabel *m_status = nullptr;
    QLabel *m_hint = nullptr;
    QLabel *m_error = nullptr;
    QPushButton *m_confirmBtn = nullptr;
    QPushButton *m_mergeBtn = nullptr;
    QPushButton *m_archiveBtn = nullptr;
    QPushButton *m_upBtn = nullptr;
    QPushButton *m_downBtn = nullptr;
    QHash<qint64, domain::KnowledgeNode> m_nodes;
    /// FIX-05 F-39：搜索输入防抖 + 已加载节点缓存。
    QTimer *m_filterDebounce = nullptr;
    QList<domain::KnowledgeNode> m_loadedNodes;
    QHash<qint64, QTreeWidgetItem *> m_treeItems;
    QTabWidget *m_tabs = nullptr;
    QTextBrowser *m_reader = nullptr;
    QLabel *m_readerMeta = nullptr;
    QLabel *m_missingLabel = nullptr;
    QLabel *m_treeCount = nullptr;
    QProgressBar *m_completenessBar = nullptr;
    QString m_loadedRawContent;
    QString m_loadedReadableContent;
    bool m_loadedIsCard = false;
    bool m_rendering = false;
};

} // namespace presentation
} // namespace kf
