# E03 发布 v0.0.1（修复 Windows 包 Qt 插件 + Release 只保留安装包 + 版本重置）

> 批次：E03（阶段五 · 发版批次）。
> 触发：① 用户反馈 Windows 包启动即报 `qt.qpa.plugin: Could not find the Qt platform plugin "windows" in ""`，且 Release 附带了测试日志等非安装包文件；② 用户要求删除现有安装包，**版本号重新从 `0.0.1` 开始**。
> 版本：`0.0.1`（`CMakeLists.txt` / `README.md` / `docs/USER_GUIDE.md` / tag `v0.0.1` 一致）。
> 结论：**已发布** —— [Release v0.0.1](https://github.com/GT-l/KnowledgeFlow/releases/tag/v0.0.1)（2026-12-15 09:18:02 UTC）已创建；**Release 资产只有 3 个安装包**：`KnowledgeFlow-0.0.1-macOS-arm64.dmg`（28,359,665 B）、`KnowledgeFlow-0.0.1-macOS-x64.dmg`（28,428,743 B）、`KnowledgeFlow-0.0.1-Windows-x64.zip`（39,865,676 B，已含 Qt 插件，体积由旧包约 19 MB 增至约 40 MB）。CI tag run [`49504427798`](https://github.com/GT-l/KnowledgeFlow/actions/runs/49504427798) 三车道 + `release` job 全 success；Windows 打包步骤的插件硬校验/zip 校验/启动冒烟全部通过。本地门禁 41/41 套件、0 warning、580 项用例；本地 Release 构建 + ctest 41/41 通过，产出 `dist/KnowledgeFlow-0.0.1-macOS-arm64.dmg`（30,062,755 B，bundle 0.0.1）。

## 1. 版本重置与旧包清理

- 删除 GitHub 上既有全部 Release（`v1.1.0` / `v1.0.0` / `v0.2.0`，含其全部资产）与全部旧 tag（`v1.1.0` / `v1.0.0` / `v0.3.0` / `v0.2.0`）；
- 清空本地 `dist/` 内旧 DMG（0.1.0 / 1.0.0 / 1.1.0）；
- 版本号重新从 **0.0.1** 开始（`CMakeLists.txt`、README、用户指南、tag 一致）；既有代码、schema（v19）与测试基线不变。
- 历史批次文档中提到的旧版本号/旧 Release 链接仅作历史记录，不再有效；当前发布入口为 `v0.0.1`。

## 2. 根因（此前 Windows 包）

`.github/workflows/ci.yml` 旧逻辑：

1. 对 `build/knowledgeflow.exe` 运行 `windeployqt`——Qt 运行时 DLL 与插件被部署到 **`build/platforms/`、`build/sqldrivers/` 等子目录**；
2. 打包时却只 `cp build/knowledgeflow.exe` 与 `cp build/*.dll`（仅根目录 DLL）到 `dist/KnowledgeFlow-*-Windows-x64/`，**没有拷贝任何插件子目录**；
3. zip 内因此缺少 `platforms/qwindows.dll`（也缺数据库驱动 `sqldrivers/qsqlite.dll`），Qt 启动时找不到 `windows` 平台插件，报错退出。

> 测试在 CI 上能过是因为测试直接使用安装的 Qt（插件在 Qt 安装目录），并没有验证打出来的 zip 能运行——这是门禁的盲区。

## 3. 修复内容（`ci.yml`）

### 3.1 Windows 打包步骤（`Package Windows (portable zip)`）

- 在 `build/package-win/KnowledgeFlow-<版本>-Windows-x64/` 建暂存目录，复制 exe 并命名为 `KnowledgeFlow.exe`；
- 直接对**暂存目录内的 exe** 运行 `windeployqt --release --no-translations --no-system-d3d-compiler --no-opengl-sw`，让 Qt DLL 与 `platforms/`、`sqldrivers/` 等插件直接部署到 exe 同级；
- 硬校验（失败即阻断，不发坏包）：
  - 暂存目录必须存在 `platforms/qwindows.dll` 与 `sqldrivers/qsqlite.dll`；
  - 打出的 zip 列表必须能查到 `qwindows.dll` 与 `qsqlite.dll`；
- 冒烟：用 PowerShell 在打包目录真实启动 `KnowledgeFlow.exe` 6 秒，若提前退出或 stderr/stdout 出现 `Could not find the Qt platform plugin` / `no Qt platform plugin` 则失败（确认 Qt 平台插件可加载）；
- 暂存目录放在 `build/` 而非 `dist/`，上传 artifact 的 `dist/` 只包含安装包 zip。

### 3.2 Release 清理步骤（`Clean non-release files from dist`）

- 删除 `dist` 下所有目录（`test-results-*` 等），文件只保留 `*.dmg` / `*.zip` / `*.exe`；
- 强制复核：`dist` 内文件数必须等于安装包文件数、至少 2 个（macOS + Windows）、且同时存在 `.dmg` 与 `.zip`/`.exe`；否则 release job 失败；
- 因此 **Release 资产只包含 macOS DMG 与 Windows 便携 zip**，不再附带 `build.log` / `ctest.log` / `ctest.xml` / `summary.md` 等日志。

## 4. 发布检查清单

| 项 | 状态 | 证据 |
|---|---|---|
| 旧 Release / tag / 本地旧包清理 | ✅ | Releases 列表已清空、远端无旧 tag、`dist/` 已清空 |
| 版本号一致（0.0.1） | ✅ | CMake `VERSION 0.0.1`、README / USER_GUIDE v0.0.1、tag `v0.0.1` → commit `7ffbc4a` |
| CI YAML 语法 | ✅ | `ruby -ryaml` 解析通过 |
| 本地门禁（无代码 / 测试变更） | ✅ | 沿用 E01 基线 41/41 套件、0 warning、580 项用例 |
| 本地 Release DMG | ✅ | `bash scripts/package_mac.sh` → Release ctest **41/41 通过**，`dist/KnowledgeFlow-0.0.1-macOS-arm64.dmg`（30,062,755 B；`CFBundleShortVersionString`/`CFBundleVersion` = 0.0.1；SHA-256 前缀 `438b6dfa3905e592`） |
| Windows 打包校验（插件硬校验 + zip 校验 + 启动冒烟） | ✅ | tag run `49504427798` 的 `windows-latest (x64)` job：`Package Windows (portable zip)` success（`platforms/qwindows.dll`、`sqldrivers/qsqlite.dll` 暂存目录与 zip 校验通过；打包目录 `KnowledgeFlow.exe` 启动并保持运行 6 秒） |
| CI 三车道 + release | ✅ | tag run [`49504427798`](https://github.com/GT-l/KnowledgeFlow/actions/runs/49504427798)：`macos-latest (arm64)`、`macos-15-intel (x64)`、`windows-latest (x64)`、`release` 全部 completed/success（`Clean non-release files from dist` 与 `Create GitHub Release` success） |
| Release 资产仅安装包（DMG + zip） | ✅ | GitHub Releases 仅 1 个（v0.0.1）；资产 = `KnowledgeFlow-0.0.1-macOS-arm64.dmg`、`KnowledgeFlow-0.0.1-macOS-x64.dmg`、`KnowledgeFlow-0.0.1-Windows-x64.zip` 共 3 个，无日志/报告/空文件；远端 tag 仅 `v0.0.1` |

## 5. 已知限制

延续 `docs/KNOWN_LIMITATIONS.md`；Windows 包仍为便携 zip（非安装器，需保留目录内 `platforms/`、`sqldrivers/` 等文件，不能只拷 exe），未做真机 UI 验收（文件对话框 / DPI / 退出清理仍需人工），macOS 包未签名未公证。
