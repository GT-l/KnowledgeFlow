#pragma once

#include <QStringList>

#include "Domain/AppError.h"
#include "Domain/Backup.h"
#include "Infrastructure/Database.h"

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

private:
    domain::AppError writeSidecar(const domain::BackupMeta &meta, const QString &metaPath);
    domain::AppError readSidecar(const QString &backupPath, domain::BackupMeta *out);

    infra::Database &m_db;
};

} // namespace application
} // namespace kf
