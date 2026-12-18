#pragma once

#include <QWidget>

#include "Domain/AppError.h"
#include "Domain/Backup.h"

class QCheckBox;
class QDateTime;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTimer;

namespace kf
{
namespace application
{
class BackupService;
}
}

namespace kf
{
namespace presentation
{

/**
 * @brief D01 设置页：外观说明 + 数据目录 + 手动备份 / 校验 / 恢复预览 / 恢复到新文件。
 *
 * 口径（沿用 C07）：
 *  - 所有备份动作都走 BackupService，界面不自己复制数据库文件；
 *  - 备份成功必须显示「已校验通过」的完整结果（文件 + sidecar + 行数 + SHA-256），
 *    不允许只弹一个「成功」；
 *  - 恢复只写到**新文件**，不覆盖当前打开的数据库；页面明确提示需退出应用后替换；
 *  - 外观/提醒/来源偏好尚未实现，本页只如实说明，不放假开关（README §5）。
 *  - 数据库不可用（backup 服务为 nullptr）时明说「备份与恢复服务不可用」，不伪装可用。
 *
 * E01：自动备份调度（应用运行期间由 QTimer 定时检查到期，调用 BackupService 的
 * loadSchedule/saveSchedule/isDue/runScheduledBackup；到期判定与状态回写都在服务层，
 * 页面只展示与转发）。关闭应用期间不会触发，页面如实写明。
 */
class SettingsPage : public QWidget
{
    Q_OBJECT

public:
    explicit SettingsPage(application::BackupService *backup,
                          const QString &databasePath,
                          QWidget *parent = nullptr);

    /// 立刻备份到指定目录（按钮与测试共用同一入口）。
    bool runBackup(const QString &dirPath);

    /// 校验一个备份文件（按钮与测试共用同一入口）。
    bool verifyBackupFile(const QString &filePath);

    /// 只读预览恢复，不改任何文件（按钮与测试共用同一入口）。
    bool previewRestoreFile(const QString &filePath);

    /// 恢复到一个新文件（目标已存在则拒绝，不覆盖）。
    bool restoreBackupFile(const QString &filePath, const QString &targetPath);

    /// E01：保存自动备份设置（读取界面上的启用/间隔/备份目录，校验在服务层）。
    bool saveAutoBackupSettings();

    /// E01：到期则执行一次自动备份（定时器与测试共用入口）；返回是否真正执行了备份。
    bool runAutoBackupIfDue(const QDateTime &nowUtc);

    /// 保存 AI 增强配置（本机 llm.json）；启用时顺带测试连接。返回是否保存成功。
    bool saveLlmSettings();

    QString selectedBackupPath() const { return m_selectedBackupPath; }

private:
    void chooseBackupDirectory();
    void chooseBackupToVerify();
    void chooseBackupToRestore();
    void chooseRestoreTarget();
    void refreshAutoBackupUi();
    void applyAutoBackupResult(const domain::AppError &err,
                               const domain::BackupResult &result);

    application::BackupService *m_service = nullptr;
    QString m_databasePath;
    QString m_selectedBackupPath;

    QLineEdit *m_backupDirEdit = nullptr;
    QPushButton *m_backupDirButton = nullptr;
    QPushButton *m_backupButton = nullptr;
    QLabel *m_backupResult = nullptr;

    QCheckBox *m_autoCheck = nullptr;
    QSpinBox *m_autoIntervalSpin = nullptr;
    QPushButton *m_autoSaveButton = nullptr;
    QLabel *m_autoStatus = nullptr;
    QTimer *m_autoTimer = nullptr;

    QPushButton *m_verifyButton = nullptr;
    QLabel *m_verifyResult = nullptr;

    QCheckBox *m_llmEnabledCheck = nullptr;
    QLineEdit *m_llmBaseUrlEdit = nullptr;
    QLineEdit *m_llmModelEdit = nullptr;
    QLineEdit *m_llmFallbackEdit = nullptr;
    QLineEdit *m_llmKeyEdit = nullptr;
    QPushButton *m_llmSaveButton = nullptr;
    QLabel *m_llmStatus = nullptr;

    QPushButton *m_restoreChooseButton = nullptr;
    QPushButton *m_restoreButton = nullptr;
    QLabel *m_restorePreview = nullptr;
    QLabel *m_restoreResult = nullptr;
};

} // namespace presentation
} // namespace kf
