#pragma once

#include <QStringList>

#include "Domain/AppError.h"
#include "Domain/Backup.h"
#include "Infrastructure/Database.h"

class QDateTime;

namespace kf
{
namespace application
{

/**
 * @brief C07 备份与恢复编排。
 *
 * 硬口径：不以「文件存在」作为备份成功依据。
 *  - 备份：SQLite VACUUM INTO 一致性快照 → integrity_check → 核心表行数 →
 *    SHA-256 → 写 sidecar，全部通过才报 Valid；
 *  - 校验：重新算哈希 + 打开备份库跑 integrity_check + 逐表核行数；
 *  - 恢复预览：只读校验，不改任何数据；
 *  - 恢复：先预览，校验通过才复制（临时文件 + 原子 rename），
 *    再打开恢复库核对行数，失败删除临时文件回滚（不覆盖原目标）。
 */
class BackupService
{
public:
    explicit BackupService(infra::Database &db);

    /// 备份到目录（文件名带时间戳）。成功后返回已校验的 BackupResult。
    domain::AppError backup(const QString &dirPath, domain::BackupKind kind,
                            domain::BackupResult *out);

    /// 校验一个备份（存在性 + SHA-256 + integrity_check + 行数）。
    domain::AppError verify(const QString &backupPath, domain::BackupMeta *out,
                            domain::BackupStatus *status);

    domain::AppError previewRestore(const QString &backupPath, const QString &targetPath,
                                    domain::RestorePreview *out);

    /// 真实恢复到 targetPath（默认不存在或已关闭的库）；失败回滚不覆盖。
    domain::AppError restore(const QString &backupPath, const QString &targetPath,
                             domain::RestoreResult *out);

    /// 核心表清单（校验基准，公开以便测试/文档对齐）。
    static QStringList coreTables();

    // ---- E01 自动备份调度 ----

    /// 读取自动备份配置（未设置过的键回落默认值：关闭、24 小时；脏间隔回落默认）。
    domain::AppError loadSchedule(domain::BackupSchedule *out) const;

    /// 保存自动备份配置（只写启用/目录/间隔三个键，不动上次运行状态）。
    /// 校验：间隔 1–168 小时；启用时备份目录不能为空。
    domain::AppError saveSchedule(const domain::BackupSchedule &schedule);

    /// 纯判定：是否到下一次自动备份时间（未启用或目录为空 = 否；从未尝试 = 是；
    /// 否则按「上次尝试 + 间隔」判断；失败同样按间隔退避；脏时间戳按到期处理）。
    bool isDue(const domain::BackupSchedule &schedule, const QDateTime &nowUtc) const;

    /// 到期则执行一次自动备份（BackupKind::Auto）并回写上次尝试/成功/失败状态。
    /// ran 报告是否真正执行（未启用或未到期为 false）。失败如实返回错误。
    domain::AppError runScheduledBackup(const QDateTime &nowUtc, bool *ran,
                                        domain::BackupResult *out);

private:
    domain::AppError writeSidecar(const domain::BackupMeta &meta, const QString &metaPath);
    domain::AppError readSidecar(const QString &backupPath, domain::BackupMeta *out);

    infra::Database &m_db;
};

} // namespace application
} // namespace kf
