#pragma once

#include <QHash>
#include <QString>

namespace kf
{
namespace domain
{

/**
 * @brief C07 备份与恢复领域类型。
 *
 * 备份是数据库文件的**一致性快照**（SQLite VACUUM INTO），不是「文件存在就算成功」：
 * 每次备份后必须跑完整性校验（PRAGMA integrity_check + 核心表行数 + SHA-256），
 * 校验通过才算有效备份。恢复也必须真实打开恢复库核对数据一致。
 */

enum class BackupKind
{
    Manual = 0,
    Auto
};

inline QString backupKindToString(BackupKind kind)
{
    return kind == BackupKind::Auto ? QStringLiteral("auto") : QStringLiteral("manual");
}

enum class BackupStatus
{
    Valid = 0,
    Corrupt,     ///< 完整性校验失败（损坏/截断/校验和不符）
    Missing      ///< 文件不存在
};

inline QString backupStatusToString(BackupStatus status)
{
    switch (status)
    {
    case BackupStatus::Valid:   return QStringLiteral("valid");
    case BackupStatus::Corrupt: return QStringLiteral("corrupt");
    case BackupStatus::Missing: return QStringLiteral("missing");
    }
    return QStringLiteral("missing");
}

/// 备份的输出（成功即已校验通过）。
struct BackupResult
{
    QString filePath;        ///< 备份数据库文件
    QString metaPath;        ///< 元数据 sidecar（.kfbak.json）
    qint64 bytes = 0;
    QString sha256;
    BackupKind kind = BackupKind::Manual;
    QString createdAt;
    QHash<QString, int> tableRows; ///< 核心表 → 行数（校验基准）
    QString summary;
};

/// 备份元数据（落 sidecar，可复查）。
struct BackupMeta
{
    QString filePath;
    QString databasePath;
    qint64 bytes = 0;
    QString sha256;
    BackupKind kind = BackupKind::Manual;
    QString createdAt;
    QHash<QString, int> tableRows;
    int schemaVersion = 0;
};

/**
 * @brief 自动备份调度（E01）：配置 + 上次运行状态，持久化在 user_settings 的 backup.auto.* 键。
 *
 * 口径：
 *  - 只在应用运行期间由定时检查触发（关闭应用不会触发）；
 *  - 间隔取整小时，范围 1–168；「上次尝试」无论成功失败都会更新（失败按间隔退避，不刷屏重试）；
 *  - lastError 只在最近一次失败时非空，成功后清空。
 */
struct BackupSchedule
{
    bool enabled = false;
    QString dirPath;
    int intervalHours = 24;
    QString lastSuccessAt;   ///< 上次成功的自动备份时间（UTC ISO，毫秒）
    QString lastAttemptAt;   ///< 上次尝试时间（UTC ISO，毫秒；成功或失败）
    QString lastError;       ///< 上次失败原因（成功后清空）
};

/// 恢复预览（只读检查，不改任何数据）。
struct RestorePreview
{
    QString backupPath;
    QString targetPath;
    BackupStatus status = BackupStatus::Missing;
    QString sha256;
    QString createdAt;
    int schemaVersion = 0;
    QHash<QString, int> tableRows;
    QString summary;
    bool canRestore() const { return status == BackupStatus::Valid; }
};

/// 恢复结果（真实恢复到目标路径并打开验证后才有成功）。
struct RestoreResult
{
    QString targetPath;
    BackupStatus status = BackupStatus::Missing;
    QHash<QString, int> verifiedRows; ///< 恢复后实际读到的行数
    bool dataMatches = false;         ///< 与备份元数据逐表一致
    QString summary;
};

} // namespace domain
} // namespace kf
