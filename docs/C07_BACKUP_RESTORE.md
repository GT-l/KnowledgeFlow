# C07 备份与恢复 · 交付说明

> 后续更新：**D01** 已把备份/校验/恢复预览/恢复到新文件接入「设置」页（`docs/D01_SETTINGS_BACKUP_UI.md`）；**E01** 已把自动备份定时触发接入「设置」页（`docs/E01_AUTO_BACKUP_SCHEDULE.md`），`BackupService` 增 `loadSchedule` / `saveSchedule` / `isDue` / `runScheduledBackup`（配置存 `user_settings` 的 `backup.auto.*`）。本文件保留 C07 服务层口径。

> 批次：C07（阶段三第八批）。依赖 C00（主题隔离/数据完整性）。
> 门禁：本地 **34/34 套件、0 warning、513 项用例**（502 → 513，新增 `kf_backup` 11 项）；无 schema 变更。

## 1. 交付内容

| 层 | 文件 | 说明 |
|---|---|---|
| Domain | `Backup.h` | `BackupKind`/`BackupStatus`/`BackupResult`/`BackupMeta`/`RestorePreview`/`RestoreResult` |
| Application | `BackupService.{h,cpp}` | 备份（VACUUM INTO）/ 校验 / 恢复预览 / 真实恢复 + 回滚 |
| 测试 | `src/tests/test_backup.cpp` | `kf_backup` 11 项 |

**无 schema 变更**：备份是数据库文件的外部快照，元数据存 sidecar JSON（`<backup>.db.kfbak.json`）。

## 2. 核心口径

1. **不以文件存在为成功依据**：备份 = SQLite `VACUUM INTO` 一致性快照 → `PRAGMA integrity_check` → 14 张核心表逐表核行数 → SHA-256（分块计算）→ 写 sidecar，全部通过才报 Valid；校验失败立即删除残缺备份。
2. **校验可复查**：`verify()` 重算 SHA-256 与字节数与 sidecar 比对，再独立打开备份库跑 integrity_check + 逐表行数核对；篡改任一字节都会被检出并标 Corrupt。
3. **恢复预览只读**：`previewRestore()` 只做校验并返回能否恢复，**不落任何文件、不改任何数据**；校验失败如实返回「不可恢复」。
4. **真实恢复演练**：`restore()` 先预览，校验通过才 `QFile::copy` 到临时文件 → **真实打开恢复库**跑 integrity_check + 逐表行数核对 → 原子 rename 落位；任何失败删除临时文件回滚，**绝不覆盖已存在的目标**（AlreadyExists）。
5. **自动/手动标记**：`BackupKind` 落到 sidecar，可区分来源。

## 3. 核心表清单（校验基准）

subjects / resources / resource_segments / knowledge_points / knowledge_sources / study_plans / daily_tasks / questions / question_records / study_records / review_records / import_jobs / learning_paths / exams。

## 4. 测试（`kf_backup` 11 项）

备份经完整校验（非仅文件存在）、手动/自动标记落库、篡改字节被检出、缺 sidecar 被检出、预览只读且诚实、真实恢复演练（打开恢复库核对主题名与行数）、拒绝覆盖已存在目标、篡改备份恢复被拒且回滚不留半成品、空库也可备份（真实文件非空洞）。

## 5. 已知缺口与取舍

1. **备份是整库快照，不是单主题**：恢复会覆盖目标库的全部数据（因此拒绝覆盖已存在目标）。按主题备份/合并留后续批次。
2. **自动备份定时触发已由 E01 接入**：应用运行期间设置页每 60 秒检查一次到期并调用 `BackupService::runScheduledBackup`（内部 `backup(dir, Auto)`）；关闭应用期间不会触发（不是系统级定时器）；`BackupKind::Auto` 仍只是标记。
3. **sidecar 与备份文件配套**：单独复制 `.db` 而不带 `.kfbak.json` 会导致 verify 报 Corrupt（缺元数据）——这是刻意的安全设计。
4. **无备份加密**：备份文件是明文 SQLite，含用户全部本地数据，用户需自行保管备份目录。
5. **无备份轮换/清理策略**：每批备份生成独立文件，不自动删除旧备份；磁盘管理留 C10 文档说明。
