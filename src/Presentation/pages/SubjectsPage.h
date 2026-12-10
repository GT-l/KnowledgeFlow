#pragma once

#include <QWidget>
#include "Domain/Subject.h"

class QListWidget;
class QPushButton;
class QLabel;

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

class SubjectDialog;

/**
 * @brief 学习主题管理页（A04）：列表、新建、编辑、暂停/归档/恢复、删除。
 */
class SubjectsPage : public QWidget
{
    Q_OBJECT

public:
    explicit SubjectsPage(application::SubjectService *service, QWidget *parent = nullptr);

    void refresh();
    /// 供首页空状态入口直接打开新建对话框。
    void openCreateDialog();

signals:
    void dataChanged();
    void requestCollect(qint64 subjectId, const QString &subjectName,
                        const QString &keyword); ///< A05：从主题页发起资料采集

private slots:
    void onCreateClicked();
    void onCollectClicked();
    void onEditClicked();
    void onPauseResumeClicked();
    void onArchiveClicked();
    void onDeleteClicked();

private:
    qint64 selectedSubjectId(bool *ok) const;
    void showError(const QString &text);

    application::SubjectService *m_service = nullptr;
    QListWidget *m_list = nullptr;
    QPushButton *m_createBtn = nullptr;
    QPushButton *m_collectBtn = nullptr;
    QPushButton *m_editBtn = nullptr;
    QPushButton *m_pauseResumeBtn = nullptr;
    QPushButton *m_archiveBtn = nullptr;
    QPushButton *m_deleteBtn = nullptr;
    QLabel *m_errorLabel = nullptr;
};

} // namespace presentation
} // namespace kf
