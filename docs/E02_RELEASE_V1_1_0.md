# E02 发布 v1.1.0（阶段五 · 发版批次）

> 批次：E02（发布 v1.1.0，把 v1.0.0 之后阶段四界面整合 D01–D05 与阶段五 E01 自动备份正式发版）。
> 版本：`1.0.0 → 1.1.0`（`CMakeLists.txt`、`README.md`、tag `v1.1.0` 三处一致）。
> 结论：**已发布** —— [GitHub Release v1.1.0](https://github.com/GT-l/KnowledgeFlow/releases/tag/v1.1.0)（2026-12-15 08:52:05 UTC）已创建，三平台资产齐全；CI tag run `49499852142` 三车道 + release job 全 success。本地门禁 41/41 套件、0 warning、580 项用例；本地 Release 构建 + ctest 41/41 通过并产出 `dist/KnowledgeFlow-1.1.0-macOS-arm64.dmg`（28 MB，bundle 版本 1.1.0）。

## 1. v1.1.0 相对 v1.0.0 的变更

| 批次 | 内容 |
|---|---|
| D01 | 「设置」页接入 C07：数据库路径、手动备份、校验、恢复预览、恢复到新文件；删除最后一个占位页 `PlaceholderPage` |
| D02 | 「资料导入」页接入 C01–C03：多文件导入 TXT/MD/HTML/PDF/DOCX/EPUB、任务失败原因、重试 / 取消 |
| D03 | 「学习路径」页接入 C04：目标勾选（仅已确认）、预览不落库、应用保存快照、查看快照、撤销保留历史；归档只读 |
| D04 | 「限时考试」页接入 C05（开考 / 逐题作答不泄露对错 / 交卷 / 超时自动交卷 / 成绩与难度知识点分桶 / 历史恢复 / 趋势）；「学习报告」页接入 C06（日 / 周 / 月固定窗口预览、样本不足、先预览再导出 CSV / PDF）；`ExamService` 增补只读 `find` / `paper`；导航 13 → 15 项 |
| D05 | 阶段四验收收尾：覆盖矩阵、导航 15 项与无占位审计、诚实性核对、文档一致性回填 |
| E01 | 自动备份定时触发：`BackupService` 增 `loadSchedule` / `saveSchedule` / `isDue` / `runScheduledBackup`（`user_settings` 的 `backup.auto.*`）；设置页增启用 / 间隔 1–168 小时 / 保存 / 状态 + 60 秒 `QTimer`；失败如实记录并按间隔退避 |

- 全部 15 个导航页（学习主题 · 资料导入 · 我的学习 · 知识体系 · 知识依赖图 · 学习路径 · 学习计划 · 今日任务 · 组卷测试 · 限时考试 · 错题本 · 学习统计 · 学习报告 · 设置，含底部设置）均为真实页面。
- schema 仍为 **v19**，无数据库迁移变更；升级时沿用既有迁移机制。
- 本地门禁：**41/41 套件、0 warning、580 项用例**；新增代码 `-Wshadow` 探测无告警（E01 后基线）。

## 2. 发布检查清单

| 项 | 状态 | 证据 |
|---|---|---|
| 版本号一致（CMake / README / tag） | ✅ | `CMakeLists.txt` `VERSION 1.1.0`，README 顶部 v1.1.0，tag `v1.1.0` → commit `20a1900` |
| 本地全量门禁 | ✅ | `build-e01`：41/41 套件、0 warning、580 项用例（E01 后实测；本批无代码变更） |
| 本地 Release 构建 + 门禁 + DMG | ✅ | `bash scripts/package_mac.sh` → Release ctest **41/41 通过**，`dist/KnowledgeFlow-1.1.0-macOS-arm64.dmg`（28 MB；`Info.plist` CFBundleShortVersionString = 1.1.0；SHA-256 前缀 `55d5c4e347160caa`） |
| CI 三车道（Windows x64 / macOS Intel x64 / macOS arm64） | ✅ | tag run [`49499852142`](https://github.com/GT-l/KnowledgeFlow/actions/runs/49499852142)：`macos-15-intel (x64)`、`macos-latest (arm64)`、`windows-latest (x64)` 均 completed/success |
| GitHub Release 自动创建与三平台资产 | ✅ | [v1.1.0 Release](https://github.com/GT-l/KnowledgeFlow/releases/tag/v1.1.0)（`release` job success）；资产：macOS arm64 DMG 28,359,649 B / macOS x64 DMG 28,428,746 B / Windows x64 zip 18,962,615 B + build.log / ctest.log / ctest.xml / summary.md |
| 用户文档 | ✅ | `docs/USER_GUIDE.md`（v1.1.0）+ `README.md` |
| 已知限制如实登记 | ✅ | `docs/KNOWN_LIMITATIONS.md` + 本文 §4 |

## 3. 发布产物（已实际发布）

- `KnowledgeFlow-1.1.0-macOS-arm64.dmg`（28,359,649 B，SHA-256 前缀 `2a394496be22322e`）
- `KnowledgeFlow-1.1.0-macOS-x64.dmg`（28,428,746 B，SHA-256 前缀 `3e806cede5d1c173`）
- `KnowledgeFlow-1.1.0-Windows-x64.zip`（18,962,615 B，SHA-256 前缀 `0da15c484dbbe990`）
- CI 测试报告（`build.log` / `ctest.log` / `ctest.xml` / `summary.md`，随 Release 附上；各车道 `test-results-*` 不作为资产）

## 4. 已知限制（v1.1.0 仍开放，非阻塞）

完整清单见 `docs/KNOWN_LIMITATIONS.md`，摘要：

1. 自动备份仅在应用运行期间每 60 秒检查触发（不是系统级定时任务），关闭应用不到期；重新打开后按「上次尝试 + 间隔」判断，可能立即补一次；失败按间隔退避。
2. 备份与导入在主线程同步执行，大库 / 大文件期间界面短暂无响应；无备份轮换 / 清理 / 加密。
3. 学习路径不支持手工调序 / 增删步骤（`PathDiff` 未接 UI）。
4. 报告 PDF 仍在主线程渲染；报告周期为固定窗口 1 / 7 / 30 天（非自然日历）。
5. 同步（C08）仅有协议设计与离线队列纯计算，无服务端、不跨设备同步；是否实现服务端需单独决策。
6. 导入格式覆盖用最小构造样例验证，未做真实文档集评估；不支持 GBK 等非 UTF-8 文本与扫描件 OCR；表格结构不保留。
7. 阶段二算法输出一律为候选 / 建议，未做金标准评估，不报准确率。
8. macOS 包未签名 / 未公证（首次打开需右键 → 打开）；Windows 包为便携 zip，真机 UI 验收仍需人工。

## 5. 发版执行记录

- 本地：`BUILD_DIR=build-e01 bash scripts/run_tests.sh` → 41/41、0 warning、580 项用例（E01 后基线，本批无代码变更）。
- 本地打包：`bash scripts/package_mac.sh` → `EXIT=0`，Release 构建 + ctest **41/41 通过**，`dist/KnowledgeFlow-1.1.0-macOS-arm64.dmg`（28 MB，2026-12-15 16:40 本地时间），bundle 版本 `1.1.0`。
- 版本提交 / tag：`20a1900`（`release(E02): v1.1.0（版本号 1.1.0 + 发布说明 + 本地 DMG 构建与 Release 门禁通过）`）；tag `v1.1.0` 指向同一 commit 并已推送。
- CI run / Release：tag run [`49499852142`](https://github.com/GT-l/KnowledgeFlow/actions/runs/49499852142) completed / **success**（三车道 + release 全 success）；[Release v1.1.0](https://github.com/GT-l/KnowledgeFlow/releases/tag/v1.1.0) 于 2026-12-15 08:52:05 UTC 创建，非 draft / 非 prerelease，三平台安装包与测试报告资产均已上传（无 0 字节资产失败）。
