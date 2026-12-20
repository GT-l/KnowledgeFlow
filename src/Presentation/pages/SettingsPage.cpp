#include "Presentation/pages/SettingsPage.h"

#include <QCheckBox>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include "Application/BackupService.h"
#include "Infrastructure/LlmConfigStore.h"
#include "Infrastructure/OpenAiCompatibleEnhancer.h"
#include "Domain/Backup.h"
#include "Presentation/Theme.h"
#include "Presentation/UiKit.h"

namespace kf
{
namespace presentation
{

namespace
{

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

/// E01：自动备份状态的人类可读描述（UTC 时间原样标注，不做时区猜测）。
QString describeSchedule(const domain::BackupSchedule &schedule)
{
    if (!schedule.enabled)
        return QStringLiteral("自动备份未启用（手动备份不受影响）。");

    QStringList lines;
    lines << QStringLiteral("自动备份已启用：每 %1 小时检查一次，仅在应用运行期间生效；备份目录：%2")
                 .arg(schedule.intervalHours)
                 .arg(schedule.dirPath);
    lines << (schedule.lastSuccessAt.isEmpty()
                  ? QStringLiteral("上次成功：尚无")
                  : QStringLiteral("上次成功：%1（UTC）").arg(schedule.lastSuccessAt));
    if (!schedule.lastAttemptAt.isEmpty())
        lines << QStringLiteral("上次尝试：%1（UTC）").arg(schedule.lastAttemptAt);
    if (!schedule.lastError.isEmpty())
        lines << QStringLiteral("上次失败原因：%1").arg(schedule.lastError);
    return lines.join(QLatin1Char('\n'));
}

} // namespace

SettingsPage::SettingsPage(application::BackupService *backup, const QString &databasePath,
                           QWidget *parent)
    : QWidget(parent)
    , m_service(backup)
    , m_databasePath(databasePath)
{
    setObjectName(QStringLiteral("settingsPage"));
    auto *pageOuter = new QVBoxLayout(this);
    pageOuter->setContentsMargins(0, 0, 0, 0);
    pageOuter->setSpacing(0);
    auto *scroll = new QScrollArea(this);
    scroll->setObjectName(QStringLiteral("settingsScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->viewport()->setAutoFillBackground(false);
    auto *content = new QWidget(scroll);
    content->setObjectName(QStringLiteral("settingsContent"));
    scroll->setWidget(content);
    pageOuter->addWidget(scroll);
    auto *outer = new QVBoxLayout(content);
    outer->setContentsMargins(24, 20, 24, 20);
    outer->setSpacing(12);

    auto *title = new QLabel(QStringLiteral("设置"), content);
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

    // ---- AI 增强（免费大模型 API：智谱 GLM，OpenAI 兼容端点） ----
    outer->addWidget(makeSectionTitle(QStringLiteral("AI 增强（免费大模型 API）"), content));
    outer->addWidget(makeNote(
        QStringLiteral("启用后：① 分析主题时用大模型丰富搜索关键词；② 抓取到的网页资料先由大模型"
                       "校对整理成「标题 / 简介 / 正文 / 示例 / 原文依据」的知识点，再写入知识体系；"
                       "③ 未启用或调用失败时自动回落规则算法。免费方案：智谱开放平台 "
                       "open.bigmodel.cn 注册后创建 API Key，默认模型 glm-4-flash-250414（免费）。"
                       "API Key 仅保存在本机数据目录的 llm.json，不写入日志、数据库或安装包。"),
        content));

    auto *llmCheckRow = new QWidget(content);
    auto *llmCheckLayout = new FlowLayout(llmCheckRow, 0, 10, 8);
    m_llmEnabledCheck = new QCheckBox(QStringLiteral("启用 AI 增强（关键词丰富 + 资料校对）"),
                                      llmCheckRow);
    m_llmEnabledCheck->setObjectName(QStringLiteral("settingsLlmEnabledCheck"));
    llmCheckLayout->addWidget(m_llmEnabledCheck);
    outer->addWidget(llmCheckRow);

    auto *llmEndpointRow = new QWidget(content);
    auto *llmEndpointLayout = new FlowLayout(llmEndpointRow, 0, 8, 8);
    m_llmBaseUrlEdit = new QLineEdit(llmEndpointRow);
    m_llmBaseUrlEdit->setObjectName(QStringLiteral("settingsLlmBaseUrlEdit"));
    m_llmBaseUrlEdit->setPlaceholderText(QStringLiteral("Base URL（OpenAI 兼容，如 https://open.bigmodel.cn/api/paas/v4）"));
    m_llmBaseUrlEdit->setMinimumWidth(280);
    llmEndpointLayout->addWidget(m_llmBaseUrlEdit);
    m_llmModelEdit = new QLineEdit(llmEndpointRow);
    m_llmModelEdit->setObjectName(QStringLiteral("settingsLlmModelEdit"));
    m_llmModelEdit->setPlaceholderText(QStringLiteral("主模型，如 glm-4-flash-250414"));
    m_llmModelEdit->setMinimumWidth(180);
    llmEndpointLayout->addWidget(m_llmModelEdit);
    m_llmFallbackEdit = new QLineEdit(llmEndpointRow);
    m_llmFallbackEdit->setObjectName(QStringLiteral("settingsLlmFallbackEdit"));
    m_llmFallbackEdit->setPlaceholderText(QStringLiteral("备用模型（可空）"));
    m_llmFallbackEdit->setMinimumWidth(160);
    llmEndpointLayout->addWidget(m_llmFallbackEdit);
    outer->addWidget(llmEndpointRow);

    auto *llmKeyRow = new QWidget(content);
    auto *llmKeyLayout = new FlowLayout(llmKeyRow, 0, 8, 8);
    m_llmKeyEdit = new QLineEdit(llmKeyRow);
    m_llmKeyEdit->setObjectName(QStringLiteral("settingsLlmKeyEdit"));
    m_llmKeyEdit->setReadOnly(true);
    m_llmKeyEdit->setPlaceholderText(QStringLiteral(
        "API Key 仅来自环境变量 KF_LLM_API_KEY（不会写入配置文件，重启应用后生效）"));
    m_llmKeyEdit->setMinimumWidth(320);
    llmKeyLayout->addWidget(m_llmKeyEdit);
    m_llmSaveButton = new QPushButton(QStringLiteral("保存并测试连接"), llmKeyRow);
    m_llmSaveButton->setObjectName(QStringLiteral("settingsLlmSaveButton"));
    llmKeyLayout->addWidget(m_llmSaveButton);
    outer->addWidget(llmKeyRow);

    m_llmStatus = makeResultLabel(QStringLiteral("settingsLlmStatus"), content);
    outer->addWidget(m_llmStatus);

    {
        const infra::LlmSettings saved = infra::LlmConfigStore::load();
        m_llmEnabledCheck->setChecked(saved.config.enabled);
        m_llmBaseUrlEdit->setText(saved.config.baseUrl);
        m_llmModelEdit->setText(saved.config.model);
        m_llmFallbackEdit->setText(saved.config.fallbackModel);
        const bool hasEnvKey = infra::LlmConfigStore::hasEnvironmentApiKey();
        m_llmKeyEdit->setText(hasEnvKey ? QStringLiteral("已检测到环境变量 KF_LLM_API_KEY（值不显示）")
                                        : QStringLiteral("未检测到环境变量 KF_LLM_API_KEY"));
        if (saved.config.enabled && hasEnvKey)
            m_llmStatus->setText(QStringLiteral("AI 增强已启用（主模型：%1，备用：%2）。")
                                     .arg(saved.config.model, saved.config.fallbackModel));
        else if (saved.config.enabled && !hasEnvKey)
            m_llmStatus->setText(QStringLiteral(
                "AI 增强配置不完整：已启用但未设置环境变量 KF_LLM_API_KEY，当前使用规则算法。"));
        else
            m_llmStatus->setText(QStringLiteral("AI 增强未启用：当前使用规则算法，不发起任何大模型请求。"));
    }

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
                       "备份文件与同名 .kfbak.json 元数据必须配套保存，单独复制 .db 会被判为损坏。"),
        this));

    // ---- E01 自动备份（应用运行期间定时触发） ----
    outer->addWidget(makeSectionTitle(QStringLiteral("自动备份（应用运行时）"), this));

    auto *autoRow = new QWidget(this);
    auto *autoLayout = new QHBoxLayout(autoRow);
    autoLayout->setContentsMargins(0, 0, 0, 0);
    autoLayout->setSpacing(8);

    m_autoCheck = new QCheckBox(QStringLiteral("启用自动备份"), autoRow);
    m_autoCheck->setObjectName(QStringLiteral("settingsAutoBackupCheck"));
    autoLayout->addWidget(m_autoCheck);

    auto *intervalCaption = new QLabel(QStringLiteral("间隔"), autoRow);
    autoLayout->addWidget(intervalCaption);

    m_autoIntervalSpin = new QSpinBox(autoRow);
    m_autoIntervalSpin->setObjectName(QStringLiteral("settingsAutoIntervalSpin"));
    m_autoIntervalSpin->setRange(1, 168);
    m_autoIntervalSpin->setValue(24);
    m_autoIntervalSpin->setSuffix(QStringLiteral(" 小时"));
    autoLayout->addWidget(m_autoIntervalSpin);

    m_autoSaveButton = new QPushButton(QStringLiteral("保存自动备份设置"), autoRow);
    m_autoSaveButton->setObjectName(QStringLiteral("settingsAutoSaveButton"));
    autoLayout->addWidget(m_autoSaveButton);
    autoLayout->addStretch(1);
    outer->addWidget(autoRow);

    m_autoStatus = makeResultLabel(QStringLiteral("settingsAutoStatus"), this);
    outer->addWidget(m_autoStatus);

    outer->addWidget(makeNote(
        QStringLiteral("自动备份只在应用运行期间由定时检查触发：关闭应用期间不会到期，重新打开后"
                       "按\"上次尝试 + 间隔\"判断。备份目录使用上方「备份目录」；失败会如实记录原因，"
                       "并在下一个间隔后再试（不会连续刷屏重试）。"),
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
    connect(m_autoSaveButton, &QPushButton::clicked, this, [this] { saveAutoBackupSettings(); });
    connect(m_llmSaveButton, &QPushButton::clicked, this, [this] { saveLlmSettings(); });

    refreshAutoBackupUi();

    // E01：每 60 秒检查一次是否到期；到期判定与状态回写都在 BackupService 里。
    m_autoTimer = new QTimer(this);
    m_autoTimer->setInterval(60 * 1000);
    connect(m_autoTimer, &QTimer::timeout, this,
            [this] { runAutoBackupIfDue(QDateTime::currentDateTimeUtc()); });
    m_autoTimer->start();
}

bool SettingsPage::saveLlmSettings()
{
    if (!m_llmEnabledCheck || !m_llmBaseUrlEdit || !m_llmModelEdit || !m_llmKeyEdit || !m_llmStatus)
        return false;
    infra::LlmSettings settings = infra::LlmConfigStore::load();
    settings.config.enabled = m_llmEnabledCheck->isChecked();
    settings.config.baseUrl = m_llmBaseUrlEdit->text().trimmed();
    settings.config.model = m_llmModelEdit->text().trimmed();
    settings.config.fallbackModel = m_llmFallbackEdit ? m_llmFallbackEdit->text().trimmed()
                                                       : QString();
    // 安全约束：API Key 不从界面读取、不写入配置文件，仅来自环境变量 KF_LLM_API_KEY。
    // load() 已把环境变量 Key 填入 settings.apiKey（仅内存运行时值）。

    const QUrl url(settings.config.baseUrl);
    if (settings.config.baseUrl.isEmpty() || !url.isValid()
        || (url.scheme() != QStringLiteral("http") && url.scheme() != QStringLiteral("https"))
        || url.host().isEmpty())
    {
        m_llmStatus->setText(QStringLiteral("保存失败：Base URL 需为有效的 http/https 地址。"));
        setLabelError(m_llmStatus, true);
        return false;
    }
    if (settings.config.model.isEmpty())
    {
        m_llmStatus->setText(QStringLiteral("保存失败：请填写主模型名称（如 glm-4-flash-250414）。"));
        setLabelError(m_llmStatus, true);
        return false;
    }
    if (settings.config.enabled && !infra::LlmConfigStore::hasEnvironmentApiKey())
    {
        m_llmStatus->setText(QStringLiteral(
            "保存失败：启用 AI 增强前请先在本机设置环境变量 KF_LLM_API_KEY（密钥不会写入配置文件）。"));
        setLabelError(m_llmStatus, true);
        return false;
    }

    QString saveError;
    if (!infra::LlmConfigStore::save(settings, &saveError))
    {
        m_llmStatus->setText(QStringLiteral("保存失败：%1").arg(saveError));
        setLabelError(m_llmStatus, true);
        return false;
    }
    const bool hasEnvKey = infra::LlmConfigStore::hasEnvironmentApiKey();
    m_llmKeyEdit->setText(hasEnvKey ? QStringLiteral("已检测到环境变量 KF_LLM_API_KEY（值不显示）")
                                    : QStringLiteral("未检测到环境变量 KF_LLM_API_KEY"));

    if (!settings.config.enabled)
    {
        m_llmStatus->setText(QStringLiteral("已保存：AI 增强未启用，继续使用规则算法。"));
        setLabelError(m_llmStatus, false);
        return true;
    }

    m_llmStatus->setText(QStringLiteral("已保存，正在测试连接…"));
    setLabelError(m_llmStatus, false);
    auto enhancer = infra::LlmConfigStore::makeEnhancer();
    if (!enhancer || !enhancer->available())
    {
        m_llmStatus->setText(QStringLiteral("已保存，但配置不完整，AI 增强暂不可用。"));
        setLabelError(m_llmStatus, true);
        return true;
    }
    QString message;
    const domain::AppError pingErr = enhancer->ping(&message);
    if (pingErr.isOk())
    {
        m_llmStatus->setText(QStringLiteral("已保存；%1。AI 增强已生效。").arg(message));
        setLabelError(m_llmStatus, false);
    }
    else
    {
        m_llmStatus->setText(
            QStringLiteral("已保存，但连接测试失败：%1（调用时会自动回落规则算法）。")
                .arg(pingErr.message()));
        setLabelError(m_llmStatus, true);
    }
    return true;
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

void SettingsPage::refreshAutoBackupUi()
{
    if (!m_service || !m_autoStatus || !m_autoCheck || !m_autoIntervalSpin)
        return;

    domain::BackupSchedule schedule;
    const domain::AppError err = m_service->loadSchedule(&schedule);
    if (!err.isOk())
    {
        m_autoStatus->setText(QStringLiteral("读取自动备份设置失败：%1").arg(err.message()));
        setLabelError(m_autoStatus, true);
        return;
    }

    m_autoCheck->setChecked(schedule.enabled);
    m_autoIntervalSpin->setValue(schedule.intervalHours);
    if (!schedule.dirPath.isEmpty() && m_backupDirEdit)
        m_backupDirEdit->setText(schedule.dirPath);
    m_autoStatus->setText(describeSchedule(schedule));
    setLabelError(m_autoStatus, false);
}

bool SettingsPage::saveAutoBackupSettings()
{
    if (!m_service || !m_autoStatus || !m_autoCheck || !m_autoIntervalSpin)
        return false;

    domain::BackupSchedule schedule;
    const domain::AppError loaded = m_service->loadSchedule(&schedule);
    if (!loaded.isOk())
    {
        m_autoStatus->setText(QStringLiteral("保存自动备份设置失败：%1").arg(loaded.message()));
        setLabelError(m_autoStatus, true);
        return false;
    }

    schedule.enabled = m_autoCheck->isChecked();
    schedule.intervalHours = m_autoIntervalSpin->value();
    schedule.dirPath = m_backupDirEdit ? m_backupDirEdit->text().trimmed() : QString();
    const domain::AppError saved = m_service->saveSchedule(schedule);
    if (!saved.isOk())
    {
        m_autoStatus->setText(QStringLiteral("保存自动备份设置失败：%1").arg(saved.message()));
        setLabelError(m_autoStatus, true);
        return false;
    }

    m_autoStatus->setText(
        schedule.enabled
            ? QStringLiteral("已保存：自动备份已启用（每 %1 小时，目录：%2；仅在应用运行期间生效）。")
                  .arg(schedule.intervalHours)
                  .arg(schedule.dirPath)
            : QStringLiteral("已保存：自动备份未启用（手动备份不受影响）。"));
    setLabelError(m_autoStatus, false);
    return true;
}

bool SettingsPage::runAutoBackupIfDue(const QDateTime &nowUtc)
{
    if (!m_service || !m_autoStatus)
        return false;

    bool ran = false;
    domain::BackupResult result;
    const domain::AppError err = m_service->runScheduledBackup(nowUtc, &ran, &result);
    if (!ran)
    {
        if (!err.isOk())
        {
            m_autoStatus->setText(QStringLiteral("自动备份检查失败：%1").arg(err.message()));
            setLabelError(m_autoStatus, true);
        }
        return false;
    }

    applyAutoBackupResult(err, result);
    return true;
}

void SettingsPage::applyAutoBackupResult(const domain::AppError &err,
                                         const domain::BackupResult &result)
{
    if (!m_service || !m_autoStatus)
        return;

    domain::BackupSchedule schedule;
    m_service->loadSchedule(&schedule);
    if (!err.isOk())
    {
        m_autoStatus->setText(QStringLiteral("自动备份失败：%1\n%2")
                                  .arg(err.message(), describeSchedule(schedule)));
        setLabelError(m_autoStatus, true);
        if (m_backupResult)
        {
            m_backupResult->setText(QStringLiteral("自动备份失败：%1").arg(err.message()));
            setLabelError(m_backupResult, true);
        }
        return;
    }

    m_autoStatus->setText(QStringLiteral("自动备份完成：%1\n备份文件：%2\nSHA-256：%3\n%4")
                              .arg(result.summary, result.filePath, result.sha256,
                                   describeSchedule(schedule)));
    setLabelError(m_autoStatus, false);
    if (m_backupResult)
    {
        m_backupResult->setText(QStringLiteral("%1\n备份文件：%2\n元数据：%3\nSHA-256：%4")
                                    .arg(result.summary, result.filePath, result.metaPath,
                                         result.sha256));
        setLabelError(m_backupResult, false);
    }
}

} // namespace presentation
} // namespace kf
