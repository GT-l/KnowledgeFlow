#pragma once

#include <QWidget>

class QLabel;
class QLineEdit;
class QPushButton;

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

    QString selectedBackupPath() const { return m_selectedBackupPath; }

private:
    void chooseBackupDirectory();
    void chooseBackupToVerify();
    void chooseBackupToRestore();
    void chooseRestoreTarget();

    application::BackupService *m_service = nullptr;
    QString m_databasePath;
    QString m_selectedBackupPath;

    QLineEdit *m_backupDirEdit = nullptr;
    QPushButton *m_backupDirButton = nullptr;
    QPushButton *m_backupButton = nullptr;
    QLabel *m_backupResult = nullptr;

    QPushButton *m_verifyButton = nullptr;
    QLabel *m_verifyResult = nullptr;

    QPushButton *m_restoreChooseButton = nullptr;
    QPushButton *m_restoreButton = nullptr;
    QLabel *m_restorePreview = nullptr;
    QLabel *m_restoreResult = nullptr;
};

} // namespace presentation
} // namespace kf
