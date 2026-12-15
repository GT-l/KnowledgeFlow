#include "Presentation/pages/SettingsPage.h"

#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include "Application/BackupService.h"
#include "Domain/Backup.h"
#include "Presentation/Theme.h"

namespace kf
{
namespace presentation
{

namespace
{

QLabel *makeSectionTitle(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setFont(Theme::fontBody());
    return label;
}

QLabel *makeNote(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setFont(Theme::fontSecondary());
    label->setWordWrap(true);
    label->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::textSecondary().name()));
    return label;
}

QLabel *makeResultLabel(const QString &objectName, QWidget *parent)
{
    auto *label = new QLabel(parent);
    label->setObjectName(objectName);
    label->setWordWrap(true);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return label;
}

void setLabelError(QLabel *label, bool error)
{
    if (!label)
        return;
    label->setStyleSheet(
        QStringLiteral("color: %1;").arg(error ? Theme::error().name() : Theme::textPrimary().name()));
}

} // namespace

SettingsPage::SettingsPage(application::BackupService *backup, const QString &databasePath,
                           QWidget *parent)
    : QWidget(parent)
    , m_service(backup)
    , m_databasePath(databasePath)
{
    setObjectName(QStringLiteral("settingsPage"));
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(24, 20, 24, 20);
    outer->setSpacing(12);

    auto *title = new QLabel(QStringLiteral("设置"), this);
    title->setFont(Theme::fontTitle());
    outer->addWidget(title);

    // ---- 外观（如实说明当前能力，不放无实际作用的开关） ----
    outer->addWidget(makeSectionTitle(QStringLiteral("外观"), this));
    auto *appearance = makeNote(
        QStringLiteral("当前为固定浅色主题（颜色/字号/间距统一来自 DesignToken）；"
                       "主题切换、提醒与来源偏好不在本版本范围内，本页不提供无实际作用的开关。"),
        this);
    appearance->setObjectName(QStringLiteral("settingsAppearanceNote"));
    outer->addWidget(appearance);

    // ---- 数据目录 ----
    outer->addWidget(makeSectionTitle(QStringLiteral("数据与备份"), this));
    auto *pathLabel = makeNote(
        QStringLiteral("数据库：%1")
            .arg(m_databasePath.isEmpty() ? QStringLiteral("（未知，数据库未打开）") : m_databasePath),
        this);
    pathLabel->setObjectName(QStringLiteral("settingsDatabasePath"));
    outer->addWidget(pathLabel);

    if (!m_service)
    {
        auto *unavailable = new QLabel(
            QStringLiteral("备份与恢复服务不可用：本地数据库未打开，无法备份或恢复。"), this);
        unavailable->setObjectName(QStringLiteral("settingsUnavailable"));
        unavailable->setProperty("state", QStringLiteral("error"));
        unavailable->setWordWrap(true);
        unavailable->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::error().name()));
        outer->addWidget(unavailable);
        outer->addStretch(1);
        return;
    }

    // ---- 备份 ----
    auto *backupRow = new QWidget(this);
    auto *backupLayout = new QHBoxLayout(backupRow);
    backupLayout->setContentsMargins(0, 0, 0, 0);
    backupLayout->setSpacing(8);

    auto *dirCaption = new QLabel(QStringLiteral("备份目录"), backupRow);
    backupLayout->addWidget(dirCaption);

    m_backupDirEdit = new QLineEdit(backupRow);
    m_backupDirEdit->setObjectName(QStringLiteral("settingsBackupDirEdit"));
    const QFileInfo dbInfo(m_databasePath);
    const QString defaultDir = dbInfo.absoluteDir().filePath(QStringLiteral("backups"));
    m_backupDirEdit->setText(defaultDir);
    backupLayout->addWidget(m_backupDirEdit, 1);

    m_backupDirButton = new QPushButton(QStringLiteral("选择目录…"), backupRow);
    m_backupDirButton->setObjectName(QStringLiteral("settingsBackupDirButton"));
    backupLayout->addWidget(m_backupDirButton);

    m_backupButton = new QPushButton(QStringLiteral("立即备份"), backupRow);
    m_backupButton->setObjectName(QStringLiteral("settingsBackupButton"));
    backupLayout->addWidget(m_backupButton);
    outer->addWidget(backupRow);

    m_backupResult = makeResultLabel(QStringLiteral("settingsBackupResult"), this);
    outer->addWidget(m_backupResult);

    auto *verifyRow = new QWidget(this);
    auto *verifyLayout = new QHBoxLayout(verifyRow);
    verifyLayout->setContentsMargins(0, 0, 0, 0);
    verifyLayout->setSpacing(8);
    m_verifyButton = new QPushButton(QStringLiteral("校验备份…"), verifyRow);
    m_verifyButton->setObjectName(QStringLiteral("settingsVerifyButton"));
    verifyLayout->addWidget(m_verifyButton);
    verifyLayout->addStretch(1);
    outer->addWidget(verifyRow);

    m_verifyResult = makeResultLabel(QStringLiteral("settingsVerifyResult"), this);
    outer->addWidget(m_verifyResult);

    outer->addWidget(makeNote(
        QStringLiteral("备份是整库快照（SQLite VACUUM INTO），明文不加密；"
                       "备份文件与同名 .kfbak.json 元数据必须配套保存，单独复制 .db 会被判为损坏。"
                       "自动备份的定时触发不在本版本范围内，本页只做手动备份。"),
        this));

    // ---- 恢复 ----
    outer->addWidget(makeSectionTitle(QStringLiteral("恢复"), this));

    auto *restoreRow = new QWidget(this);
    auto *restoreLayout = new QHBoxLayout(restoreRow);
    restoreLayout->setContentsMargins(0, 0, 0, 0);
    restoreLayout->setSpacing(8);

    m_restoreChooseButton = new QPushButton(QStringLiteral("选择备份并预览…"), restoreRow);
    m_restoreChooseButton->setObjectName(QStringLiteral("settingsRestoreChooseButton"));
    restoreLayout->addWidget(m_restoreChooseButton);

    m_restoreButton = new QPushButton(QStringLiteral("恢复到新文件…"), restoreRow);
    m_restoreButton->setObjectName(QStringLiteral("settingsRestoreButton"));
    m_restoreButton->setEnabled(false);
    restoreLayout->addWidget(m_restoreButton);
    restoreLayout->addStretch(1);
    outer->addWidget(restoreRow);

    m_restorePreview = makeResultLabel(QStringLiteral("settingsRestorePreview"), this);
    outer->addWidget(m_restorePreview);

    m_restoreResult = makeResultLabel(QStringLiteral("settingsRestoreResult"), this);
    outer->addWidget(m_restoreResult);

    outer->addWidget(makeNote(
        QStringLiteral("恢复只写入你选择的新文件，不会覆盖当前打开的数据库。"
                       "要启用恢复出的数据：退出应用后，用它替换上面的数据库文件"
                       "（同名 -wal / -shm 文件一并删除）再重新启动。"),
        this));

    outer->addStretch(1);

    connect(m_backupDirButton, &QPushButton::clicked, this, &SettingsPage::chooseBackupDirectory);
    connect(m_backupButton, &QPushButton::clicked, this, [this] { runBackup(m_backupDirEdit->text()); });
    connect(m_verifyButton, &QPushButton::clicked, this, &SettingsPage::chooseBackupToVerify);
    connect(m_restoreChooseButton, &QPushButton::clicked, this, &SettingsPage::chooseBackupToRestore);
    connect(m_restoreButton, &QPushButton::clicked, this, &SettingsPage::chooseRestoreTarget);
}

void SettingsPage::chooseBackupDirectory()
{
    const QString dir = QFileDialog::getExistingDirectory(this, QStringLiteral("选择备份目录"),
                                                          m_backupDirEdit->text());
    if (!dir.isEmpty())
        m_backupDirEdit->setText(dir);
}

void SettingsPage::chooseBackupToVerify()
{
    const QString file = QFileDialog::getOpenFileName(
        this, QStringLiteral("选择要校验的备份"),
        m_backupDirEdit->text(),
        QStringLiteral("备份数据库 (*.db);;所有文件 (*)"));
    if (!file.isEmpty())
        verifyBackupFile(file);
}

void SettingsPage::chooseBackupToRestore()
{
    const QString file = QFileDialog::getOpenFileName(
        this, QStringLiteral("选择要恢复的备份"),
        m_backupDirEdit->text(),
        QStringLiteral("备份数据库 (*.db);;所有文件 (*)"));
    if (!file.isEmpty())
        previewRestoreFile(file);
}

void SettingsPage::chooseRestoreTarget()
{
    if (m_selectedBackupPath.isEmpty())
        return;
    const QString stamp = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const QString suggested =
        QFileInfo(m_selectedBackupPath).absoluteDir().filePath(
            QStringLiteral("knowledgeflow-restored-%1.db").arg(stamp));
    const QString target = QFileDialog::getSaveFileName(
        this, QStringLiteral("恢复到一个新文件（不会覆盖当前数据库）"), suggested,
        QStringLiteral("数据库文件 (*.db)"));
    if (!target.isEmpty())
        restoreBackupFile(m_selectedBackupPath, target);
}

bool SettingsPage::runBackup(const QString &dirPath)
{
    if (!m_service || !m_backupResult)
        return false;

    const QString dir = dirPath.trimmed();
    if (dir.isEmpty())
    {
        m_backupResult->setText(QStringLiteral("备份失败：请先填写或选择备份目录。"));
        setLabelError(m_backupResult, true);
        return false;
    }

    domain::BackupResult result;
    const domain::AppError err =
        m_service->backup(dir, domain::BackupKind::Manual, &result);
    if (!err.isOk())
    {
        m_backupResult->setText(QStringLiteral("备份失败：%1").arg(err.message()));
        setLabelError(m_backupResult, true);
        return false;
    }

    m_backupResult->setText(
        QStringLiteral("%1\n备份文件：%2\n元数据：%3\nSHA-256：%4")
            .arg(result.summary, result.filePath, result.metaPath, result.sha256));
    setLabelError(m_backupResult, false);
    return true;
}

bool SettingsPage::verifyBackupFile(const QString &filePath)
{
    if (!m_service || !m_verifyResult)
        return false;

    domain::BackupMeta meta;
    domain::BackupStatus status = domain::BackupStatus::Missing;
    const domain::AppError err = m_service->verify(filePath, &meta, &status);
    if (err.isOk() && status == domain::BackupStatus::Valid)
    {
        m_verifyResult->setText(
            QStringLiteral("校验通过：备份有效（创建于 %1，schema v%2，%3 张核心表，%4 字节）。")
                .arg(meta.createdAt)
                .arg(meta.schemaVersion)
                .arg(meta.tableRows.size())
                .arg(meta.bytes));
        setLabelError(m_verifyResult, false);
        return true;
    }

    if (status == domain::BackupStatus::Missing)
    {
        m_verifyResult->setText(
            QStringLiteral("校验失败：备份文件不存在（%1）。").arg(filePath));
    }
    else
    {
        m_verifyResult->setText(
            QStringLiteral("校验失败：备份已损坏或元数据不匹配 —— %1").arg(err.message()));
    }
    setLabelError(m_verifyResult, true);
    return false;
}

bool SettingsPage::previewRestoreFile(const QString &filePath)
{
    if (!m_service || !m_restorePreview)
        return false;

    const QString target =
        QFileInfo(filePath).absoluteDir().filePath(QStringLiteral("knowledgeflow-restored.db"));
    domain::RestorePreview preview;
    const domain::AppError err = m_service->previewRestore(filePath, target, &preview);

    m_selectedBackupPath = filePath;
    if (m_restoreButton)
        m_restoreButton->setEnabled(true);

    if (err.isOk() && preview.canRestore())
    {
        m_restorePreview->setText(
            QStringLiteral("恢复预览：备份有效，可恢复（创建于 %1，schema v%2，%3 张核心表）。"
                           "预览不会修改任何文件；点击「恢复到新文件…」选择保存位置。")
                .arg(preview.createdAt)
                .arg(preview.schemaVersion)
                .arg(preview.tableRows.size()));
        setLabelError(m_restorePreview, false);
        return true;
    }

    m_restorePreview->setText(
        QStringLiteral("恢复预览：不可恢复 —— %1").arg(preview.summary));
    setLabelError(m_restorePreview, true);
    return false;
}

bool SettingsPage::restoreBackupFile(const QString &filePath, const QString &targetPath)
{
    if (!m_service || !m_restoreResult)
        return false;

    if (filePath.isEmpty() || targetPath.trimmed().isEmpty())
    {
        m_restoreResult->setText(QStringLiteral("恢复失败：请先选择备份文件与恢复目标位置。"));
        setLabelError(m_restoreResult, true);
        return false;
    }

    domain::RestoreResult result;
    const domain::AppError err = m_service->restore(filePath, targetPath, &result);
    if (!err.isOk())
    {
        m_restoreResult->setText(
            QStringLiteral("恢复失败：%1（目标文件不会被覆盖，也不会留下半成品）")
                .arg(err.message()));
        setLabelError(m_restoreResult, true);
        return false;
    }

    m_restoreResult->setText(
        QStringLiteral("恢复成功：%1（%2 张表）。当前打开的数据库未被修改——请退出应用后，"
                       "用该文件替换数据库，再重新启动。")
            .arg(result.targetPath)
            .arg(result.verifiedRows.size()));
    setLabelError(m_restoreResult, false);
    return true;
}

} // namespace presentation
} // namespace kf
