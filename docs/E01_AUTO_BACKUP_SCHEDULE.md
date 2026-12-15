# E01 自动备份定时触发（阶段五 · 体验收口）

> 批次：E01（阶段五第一项；相关改动随后已随 **v0.0.1** 发布，版本重置见 `docs/E03_RELEASE_V0_0_1.md`；v1.1.0 已撤回）。
> 结论：**验收通过（本地 41/41 套件、0 warning、580 项用例；CI run `49485121151` 三车道全 success）**；无 schema 变更（仍为 v19，复用 `user_settings` 表）。
> 来源：D05 验收遗留清单第 1 条 ——「自动备份仍是手动触发 + `BackupKind::Auto` 标记，无定时调度」。

## 1. 交付内容

| 层 | 文件 | 变更 |
|---|---|---|
| Domain | `src/Domain/Backup.h` | 新增 `BackupSchedule`（启用 / 目录 / 间隔 1–168 小时 / 上次成功 / 上次尝试 / 上次失败原因） |
| Application | `src/Application/BackupService.{h,cpp}` | 新增 `loadSchedule` / `saveSchedule` / `isDue` / `runScheduledBackup`；`backup()` 同毫秒重名时追加序号（避免 `VACUUM INTO` 撞已存在目标） |
| Presentation | `src/Presentation/pages/SettingsPage.{h,cpp}` | 设置页新增「自动备份（应用运行时）」区：启用勾选、间隔（1–168 小时）、保存设置、状态展示；`QTimer` 每 60 秒检查到期并调用服务层；打开页面恢复已保存设置 |
| Tests | `src/tests/test_settings.cpp` | `kf_settings` 10 → 14 项（新增 4 项） |
| Docs | 本文件 + `KNOWN_LIMITATIONS.md` / `USER_GUIDE.md` / `TEST_AUTOMATION.md` / `FINAL_ACCEPTANCE_TEST_PLAN.md` / `PROJECT_PLAN.md` / `C07_BACKUP_RESTORE.md` / `D01_SETTINGS_BACKUP_UI.md` | 限制与口径回填 |

## 2. 服务层口径（定时判定与状态回写都在 `BackupService`）

持久化键（`user_settings`，均为 `backup.auto.*`）：

| 键 | 含义 |
|---|---|
| `backup.auto.enabled` | `"1"` / `"0"` |
| `backup.auto.dir` | 备份目录（空串表示未设置） |
| `backup.auto.interval_hours` | 间隔整小时 1–168（默认 24；读取时越界/非数字回落默认） |
| `backup.auto.last_success_at` | 上次**成功**的自动备份时间（UTC ISO 毫秒） |
| `backup.auto.last_attempt_at` | 上次**尝试**时间（成功或失败都更新，UTC ISO 毫秒） |
| `backup.auto.last_error` | 上次失败原因（成功后清空） |

1. `loadSchedule(&out)`：未设置过的键回落默认（关闭、24 小时），脏间隔回落默认；只有 SQL 失败才返回错误。
2. `saveSchedule(schedule)`：校验 **间隔 1–168 小时** 与 **启用时目录不能为空**（否则 `InvalidArgument` 并说明原因）；单事务只写启用 / 目录 / 间隔三个键，**不动上次运行状态**；非法保存不留半套设置。
3. `isDue(schedule, nowUtc)`：纯判定 —— 未启用或目录为空 = 否；从未尝试 = 是；否则「`now - lastAttemptAt >= intervalHours`」；失败同样按间隔退避（不每分钟重试刷屏）；脏时间戳按到期处理，不因坏数据永久停摆。
4. `runScheduledBackup(nowUtc, &ran, &result)`：到期才执行 `backup(dir, BackupKind::Auto, ...)`。
   - 成功：写 `last_attempt_at` / `last_success_at` = `nowUtc`，清空 `last_error`；
   - 失败：写 `last_attempt_at` = `nowUtc`、`last_error` = 原因，**保留 `last_success_at` 不伪装成功**，并原样返回备份错误；
   - 未启用 / 未到期：`ran = false` 且不触碰任何文件或状态。
5. `backup()` 文件名冲突：同一毫秒已有同名文件时追加 `-1`、`-2`…，避免自动与手动撞车导致 `VACUUM INTO` 失败（首版即唯一名，行为不变）。

## 3. 界面口径（`SettingsPage`）

- 控件 objectName：`settingsAutoBackupCheck`（启用勾选）、`settingsAutoIntervalSpin`（1–168，默认 24，后缀「 小时」）、`settingsAutoSaveButton`（保存自动备份设置）、`settingsAutoStatus`（状态与上次运行结果）。
- 备份目录复用上方「备份目录」输入框（`settingsBackupDirEdit`，与手动备份、选择目录一致）。
- `QTimer` 每 **60 秒** 调一次 `runAutoBackupIfDue(QDateTime::currentDateTimeUtc())`；到期判定在服务层，页面不自己算时间。
- 构造时 `refreshAutoBackupUi()`：从服务层读取并恢复勾选 / 间隔 / 目录，状态文案如实显示「未启用」或「已启用 + 上次成功 / 上次尝试 / 上次失败原因（UTC 原样标注）」。
- 保存：失败显示服务层原文（如「启用自动备份需要先填写或选择备份目录。」）；成功显示「已保存：自动备份已启用（每 N 小时，目录：…；仅在应用运行期间生效）。」或「已保存：自动备份未启用（手动备份不受影响）。」。
- 自动备份成功：`settingsAutoStatus` 显示「自动备份完成：摘要 + 备份文件 + SHA-256 + 调度状态」，并同步写入 `settingsBackupResult`（含元数据路径）；失败显示「自动备份失败：原因 + 调度状态」（红色），同时写 `settingsBackupResult`。
- 备份服务为 `nullptr`（数据库未打开）时：在创建自动备份区之前就已返回，**不创建任何自动备份控件**，仍只显示「备份与恢复服务不可用」。
- 公开入口（按钮与测试共用）：`saveAutoBackupSettings()`、`runAutoBackupIfDue(nowUtc)`（返回是否真正执行了备份）。

## 4. 测试（`kf_settings`，10 → 14 项）

新增 4 项（另含既有 8 项 + init/cleanupTestCase = 14）：

1. `autoBackupSettingsPersistAndValidate`：默认关闭 / 24 小时；启用缺目录与间隔 0 / 169 被拒且不留半套设置；界面保存 48 小时 + 目录后服务层读回一致；`isDue` 纯判定边界（从未尝试 / 2 小时 / 47h59m / 正好 48 小时 / 未启用）。
2. `autoBackupDisabledNeverRuns`：未启用时 `runAutoBackupIfDue` 返回 false、不创建目录、状态保持「未启用」。
3. `autoBackupRunsWhenDueAndNotBefore`：打开页面恢复已保存勾选 / 间隔 / 目录；到期执行产出真实备份并校验有效、sidecar `kind == auto`；状态含「自动备份完成」与上次成功时间；1 小时后未到期不再备份，正好 2 小时再备份一次。
4. `autoBackupFailureIsRecordedAndBackedOff`：用普通文件挡住目录父路径制造真实文件系统失败 → 已尝试、状态含「自动备份失败」、`lastError` 落库、`lastAttemptAt` 更新、`lastSuccessAt` 仍为空；半小时后未到期不重试；修好目录 1 小时后重试成功并清空 `lastError`。

`settingsWithoutServiceStatesUnavailable` 增补两条断言：服务不可用时 `settingsAutoBackupCheck` / `settingsAutoSaveButton` 不存在。

## 5. 门禁

- 本地：`BUILD_DIR=build-e01 bash scripts/run_tests.sh` → **41/41 套件、0 warning、580 项用例**（576 → 580，`kf_settings` 10 → 14）。
- `-Wshadow` 探测：`ninja -C build-shadow kf_settings_tests` 无告警。
- 无 schema 变更（仍为 v19）。
- CI：run `49485121151`（2026-12-15）`macos-15-intel (x64)`、`macos-latest (arm64)`、`windows-latest (x64)` 三车道全 success；`release` 非 tag 跳过。

## 6. 已知缺口

1. **只在应用运行期间触发**：关闭应用期间不会自动备份；重新打开后按「上次尝试 + 间隔」判断，可能立即补一次。不是系统级定时任务/守护进程。
2. 自动备份与手动备份一样在**界面主线程同步执行**（`VACUUM INTO` + 校验），大库期间界面会短暂无响应。
3. 没有备份轮换/清理策略（旧备份需用户自行管理），没有加密。
4. 没有独立的「立即执行自动备份」按钮：手动触发仍走「立即备份」（`BackupKind::Manual`）。
5. 间隔为整小时（1–168），不支持按分钟或固定时刻（如每天 02:00）。
6. `last_error` 只保留最近一次失败原因；时间按 UTC 原样显示，未转本地时区。
