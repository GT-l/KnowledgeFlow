#pragma once

#include <QList>
#include <QWidget>

#include "Domain/LearningPath.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QShowEvent;

namespace kf
{
namespace application
{
class KnowledgeService;
class LearningPathService;
class SubjectService;
}
}

namespace kf
{
namespace presentation
{

/**
 * @brief D03 个性化学习路径页（C04 学习路径接入界面）。
 *
 * 口径：
 *  - 预览只算不落库；「应用并保存」才落一条路径快照；撤销只标状态、不删历史；
 *  - 目标只能从本主题「已确认」知识点中勾选（候选/已合并不进路径，与 B04/C04 同口径）；
 *  - 补齐前置、跳过已掌握、环阻断、缺失目标与截断全部如实展示，摘要与说明来自服务层；
 *  - 「已保存路径」展示的是生成时快照，查看快照不改当前预览；
 *  - 归档主题可预览（只读）但保存/撤销由服务层拒绝，界面如实显示原因；
 *  - 服务不可用时明说「不可用」，不提供假按钮。
 */
class LearningPathPage : public QWidget
{
    Q_OBJECT

public:
    LearningPathPage(application::LearningPathService *paths,
                     application::SubjectService *subjects,
                     application::KnowledgeService *knowledge,
                     QWidget *parent = nullptr);

    void reloadSubjects();
    void reloadTargets();
    void reloadPaths();

    /// 当前勾选的目标知识点 id。
    QList<qint64> checkedTargetIds() const;
    /// 预览所选目标（只算不落库）。
    bool previewSelected();
    /// 应用并保存为一条路径快照，返回新路径 id（失败返回 0）。
    qint64 applySelected();
    /// 撤销「已保存路径」中所选的路径（软删除）。
    bool revokeSelected();
    /// 把所选已保存路径的快照步骤显示到步骤列表。
    bool loadSelectedPath();

protected:
    void showEvent(QShowEvent *event) override;

private:
    void onSubjectChanged();
    void clearPreview();
    void showSteps(const QList<domain::PathStep> &steps);
    void setStatus(const QString &text, bool error);
    qint64 selectedSubjectId() const;
    qint64 selectedSavedPathId() const;
    domain::PathOptions currentOptions() const;

    application::LearningPathService *m_paths = nullptr;
    application::SubjectService *m_subjects = nullptr;
    application::KnowledgeService *m_knowledge = nullptr;

    QComboBox *m_subjectCombo = nullptr;
    QCheckBox *m_prereqCheck = nullptr;
    QLineEdit *m_nameEdit = nullptr;
    QPushButton *m_refreshButton = nullptr;
    QListWidget *m_targetList = nullptr;
    QPushButton *m_previewButton = nullptr;
    QPushButton *m_applyButton = nullptr;
    QLabel *m_summaryLabel = nullptr;
    QListWidget *m_stepList = nullptr;
    QLabel *m_notesLabel = nullptr;
    QListWidget *m_savedList = nullptr;
    QPushButton *m_loadButton = nullptr;
    QPushButton *m_revokeButton = nullptr;
    QLabel *m_statusLabel = nullptr;
};

} // namespace presentation
} // namespace kf
