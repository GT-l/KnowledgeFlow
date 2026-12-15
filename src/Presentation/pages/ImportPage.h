#pragma once

#include <QStringList>
#include <QWidget>

class QComboBox;
class QLabel;
class QListWidget;
class QPushButton;
class QShowEvent;

namespace kf
{
namespace application
{
class ImportService;
class SubjectService;
}
}

namespace kf
{
namespace presentation
{

/**
 * @brief D02 本地资料导入页（C01–C03 导入能力接入界面）。
 *
 * 口径：
 *  - 入队与执行都走 ImportService，界面不直接解析文件、不直接写库；
 *  - 每个文件的成功/失败都逐条显示：失败必须显示服务层落库的原因，不吞错；
 *  - 重复导入如实标注（仍算完成，但不假装新增了资料）；
 *  - 任务列表来自 ImportService::list（落库状态），重试/取消调用对应服务方法；
 *  - 服务不可用时明说「不可用」，不提供假按钮。
 */
class ImportPage : public QWidget
{
    Q_OBJECT

public:
    explicit ImportPage(application::ImportService *import,
                        application::SubjectService *subjects,
                        QWidget *parent = nullptr);

    /// 把若干本地文件导入当前所选主题（按钮与测试共用同一入口），返回成功数量。
    int importFiles(const QStringList &paths);

    bool retrySelected();
    bool cancelSelected();

    void reloadSubjects();
    void reloadJobs();

protected:
    void showEvent(QShowEvent *event) override;

private:
    void chooseFiles();
    qint64 selectedSubjectId() const;
    qint64 selectedJobId() const;
    void setStatus(const QString &text, bool error);

    application::ImportService *m_import = nullptr;
    application::SubjectService *m_subjects = nullptr;

    QComboBox *m_subjectCombo = nullptr;
    QPushButton *m_chooseButton = nullptr;
    QPushButton *m_refreshButton = nullptr;
    QListWidget *m_jobList = nullptr;
    QPushButton *m_retryButton = nullptr;
    QPushButton *m_cancelButton = nullptr;
    QLabel *m_statusLabel = nullptr;
};

} // namespace presentation
} // namespace kf
