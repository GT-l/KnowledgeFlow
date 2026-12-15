# D01 设置页与备份恢复界面 · 交付说明

> 批次：D01（阶段四「界面整合」第一批）。依赖 C07（备份/恢复服务）、C09（性能/体验）。
> 后续更新：**E01** 已在本页新增「自动备份（应用运行时）」区（启用 / 间隔 1–168 小时 / 保存 / 状态 / 60 秒定时检查），见 `docs/E01_AUTO_BACKUP_SCHEDULE.md`；下文第 8 条与缺口第 2 条为 D01 当时口径。
> 门禁：本地 **37/37 套件、0 warning、540 项用例**（530 → 540，新增 `kf_settings` 10 项）；CI run `49462674202` 三车道全 success；无 schema 变更。

## 1. 交付内容

| 层 | 文件 | 说明 |
|---|---|---|
| Presentation | `pages/SettingsPage.{h,cpp}` | 设置页：外观说明 + 数据目录 + 备份/校验/恢复预览/恢复到新文件 |
| Presentation | `MainWindow.{h,cpp}` | `AppServices` 增加 `backup` / `databasePath`；`PageSettings` 换为真实 `SettingsPage` |
| Presentation | `main.cpp` | 创建 `BackupService` 并注入 |
| 清理 | 删除 `pages/PlaceholderPage.{h,cpp}` | 导航中最后一个占位页清零 |
| 测试 | `src/tests/test_settings.cpp` | `kf_settings` 10 项（含 init/cleanupTestCase） |

**无 schema 变更**：设置页只调用既有 C07 `BackupService`，不新增表/列，不自己复制数据库文件。

## 2. 页面行为口径

1. **外观**：如实说明当前是固定浅色主题（DesignToken 唯一来源），主题切换/提醒/来源偏好不在本版本范围内——**不提供无实际作用的开关**。
2. **数据目录**：显示真实数据库路径（由 `main.cpp` 注入 `db.connection().databaseName()`，数据库未打开时回落到默认路径）。
3. **备份**：默认目录 `<数据库目录>/backups`，可修改/选择目录；「立即备份」调用 `BackupService::backup(dir, Manual)`，成功后显示完整结果：摘要（已校验通过）、备份文件、sidecar 路径、SHA-256。空目录明确失败提示，不静默。
4. **校验**：选择 `.db` 备份文件调用 `BackupService::verify`，区分三态——有效（创建时间/schema 版本/核心表数/字节数）、损坏或校验和不符、文件不存在。
5. **恢复预览**：选择备份文件调用 `BackupService::previewRestore`（只读，不写任何文件），显示可恢复/不可恢复；只有预览通过后才启用「恢复到新文件…」。
6. **恢复到新文件**：调用 `BackupService::restore(backup, target)`，只写到用户选择的新文件；**不覆盖当前打开的数据库**；目标已存在时被服务层拒绝（AlreadyExists）并如实提示；成功后明确告诉用户：退出应用后用恢复文件替换数据库（同名 `-wal`/`-shm` 一并删除）再启动。
7. **服务不可用**：数据库未打开（`BackupService` 注入为 `nullptr`）时显示「备份与恢复服务不可用」，不创建任何可点击的备份/恢复按钮，不伪装成功。
8. 页面明确声明限制：备份为整库快照、明文不加密、sidecar 必须配套保存（自动备份定时触发已在 E01 接入，本页原「只做手动备份」的声明已替换为自动备份区与限制说明）。

## 3. 测试（`kf_settings`）

| 用例 | 断言 |
|---|---|
| `settingsPageIsWiredAndNotPlaceholder` | 真实 `SettingsPage`、无占位文案、显示数据库路径、声明明文不加密 |
| `settingsWithoutServiceStatesUnavailable` | 服务缺失时诚实提示「不可用」且无备份按钮 |
| `backupNowCreatesVerifiedSnapshot` | 点击「立即备份」→ 生成 `.db` + `.kfbak.json`，结果含「备份完成并校验通过」/路径/SHA-256 |
| `backupRejectsEmptyDirectory` | 空目录可视失败，不静默 |
| `verifyBackupReportsValidCorruptAndMissing` | 有效 → 通过；篡改一字节 → 损坏；不存在 → 不存在 |
| `previewRestoreIsReadOnly` | 预览成功、按钮从禁用变可用、目录无新增文件 |
| `restoreToNewFileSucceedsAndExplainsSwap` | 恢复到新文件成功、提示「退出应用后」替换、恢复库真实可打开且主题数据在 |
| `restoreRefusesExistingTarget` | 目标已存在 → 失败且原文件内容未被改动 |

（加 `initTestCase` / `cleanupTestCase` 共 10 项 QTest 输出。）

## 4. 已知缺口与取舍

1. 本批只接入**设置（备份/恢复）**：导入、学习路径、限时考试、报告导出等界面仍在后续 UI 批次，按批推进，不在 D01 范围。
2. ~~「自动备份」的定时触发仍未实现（C07 的 `BackupKind::Auto` 只是标记）~~ → **E01 已接入**：设置页可启用自动备份（间隔 1–168 小时），应用运行期间每 60 秒检查到期；关闭应用不触发、主线程同步执行、无轮换/加密等限制见 `docs/E01_AUTO_BACKUP_SCHEDULE.md` §6。
3. 恢复不会在线替换当前数据库（避免破坏打开中的连接与 WAL）；采用「恢复到新文件 + 用户退出后手动替换」的安全流程，页面已写明步骤。
4. 备份轮换/清理策略、备份加密仍不在范围内（见 `C07_BACKUP_RESTORE.md` §5）。
5. 页面未使用后台线程，大库备份（VACUUM INTO）期间界面会阻塞；当前本地库规模可接受，若后续库变大再移入工作线程。
