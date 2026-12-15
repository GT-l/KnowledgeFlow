# 发布 v0.0.3（E06 补丁版）

> 批次：E06 修复的补丁发版（阶段五「体验收口」）。
> 触发：用户 2026-12-15 选择「发补丁版 v0.0.3」——E06 已修复「采集后知识体系空白」与「搜索不可达提示」并通过本地 + CI 双验收，但 v0.0.2 安装包不含该修复。
> 版本：**0.0.2 → 0.0.3**（`CMakeLists.txt` / `README.md` / `docs/USER_GUIDE.md` / tag `v0.0.3` 一致）。

## 1. 本版变更（v0.0.2 → v0.0.3）

**只含 E06 一项修复，不新增功能、无 schema 变更**（仍 v19，可直接沿用旧数据目录）：

- **修复「采集后知识体系空白」**：`KnowledgePage` / `DependencyPage` 补 `showEvent`，切页时重新取数；`AcquisitionPage` 产出候选发 `candidatesReady(subjectId)`，MainWindow 连接后调 `KnowledgePage::focusSubject()` 定位到刚采集主题——多主题下采集 A、知识页停在 B 的错位消除。
- **搜索不可达兜底提示**：`zh.wikipedia.org` / `en.wikipedia.org` 在当前网络 TLS 握手失败属环境事实（非代码缺陷），搜索/HTTP 失败文案追加「直接粘贴 http/https 网址」引导，复用同一采集 / 解析 / 候选管线，不伪造结果。
- **回归测试**：`kf_acquisition_ui` 9 → 13，新增 4 项端到端功能流程用例；经变异测试验证（临时禁用修复后 3 项失败、恢复后 13 项全过）。本地门禁 **43/43 套件、0 warning、602 项用例**。
- 详细诊断、用例与实测见 `docs/E06_FUNCTION_FLOW_TEST_CASES.md`。

## 2. 本地门禁与打包

- 本地门禁：`QT_DIR=/c/msys64/ucrt64 BUILD_DIR=build-v003 bash scripts/run_tests.sh` → **43/43 套件通过、0 warning**（`warnings.txt` 0 字节，2026-12-15）。
- 本地 DMG：**未在本机产出**——当前开发机为 Windows / MinGW 环境，缺少 macOS 专有的 `hdiutil` / `macdeployqt`，`scripts/package_mac.sh` 无法在此运行。按诚实口径不虚报本地产物；安装包以 §4 的 CI 三车道产物为准（CI 在 macOS / Windows runner 上正式打包并校验）。
- bundle 版本：`CMakeLists.txt` 已设为 `0.0.3`，CI 打包脚本读取该值命名产物（`KnowledgeFlow-0.0.3-*`）。

## 3. 升级说明与数据兼容

- 数据库 schema 仍为 v19，旧版数据目录可直接沿用，无需迁移。
- 已确认的候选仍为候选、不会自动成为正式知识点；本修复只让「已生成的候选」在切页时可见并定位到采集主题。
- 若关键词搜索仍因网络不可达失败，请改用页面下方「直接粘贴网页地址」抓取任意可访问的 http/https 页面。

## 4. CI 与 GitHub Release

- commit `2bf0d86` + tag `v0.0.3` → [tag run `49561418969`](https://github.com/GT-l/KnowledgeFlow/actions/runs/49561418969)（2026-12-15T14:19:42Z 创建，14:29:06Z 完成）：
  - `macos-latest (arm64)`、`macos-15-intel (x64)`、`windows-latest (x64)` 三车道 Build + CTest + 打包全 **success**；`release` job **success**；
  - `main` 分支 run `49561394800` 同步 **success**（release skipped）。
- [Release v0.0.3](https://github.com/GT-l/KnowledgeFlow/releases/tag/v0.0.3)（2026-12-15T14:19:18Z 创建）：资产仅 3 个安装包，无日志/报告：
  - `KnowledgeFlow-0.0.3-macOS-arm64.dmg` — 28,473,050 B
  - `KnowledgeFlow-0.0.3-macOS-x64.dmg` — 28,676,948 B
  - `KnowledgeFlow-0.0.3-Windows-x64.zip` — 39,987,820 B（含 `platforms/qwindows.dll` / `sqldrivers/qsqlite.dll` 插件校验 + zip 校验 + 启动冒烟）

## 5. 下载与验证

- macOS：打开 `KnowledgeFlow-0.0.3-macOS-{arm64,x64}.dmg` → 拖入「应用程序」→ 从启动台运行（不要从 DMG 直接运行）。未签名 / 未公证，首次打开请**右键 → 打开**。
- Windows x64：解压 `KnowledgeFlow-0.0.3-Windows-x64.zip` 到可写目录 → 运行 `KnowledgeFlow.exe`（便携版；保留同目录 `platforms/`、`sqldrivers/` 等插件目录）。
- 验证 E06 修复：左侧「网络采集」→ 选主题 → 粘贴可访问的 http/https 页面 →「抓取该网址」→ 状态区显示候选生成 → **不手动刷新**直接切到「知识体系」页，应定位到该主题并显示「候选」节点。

## 6. 已知限制

见 `docs/KNOWN_LIMITATIONS.md` §4（联网采集）与 §5（平台与发行）、`docs/E06_FUNCTION_FLOW_TEST_CASES.md` §4。发版后仍开放：同步服务端待单独决策；导入 / 采集 / 备份主线程执行；学习路径无手工调序；Windows 真机 UI 待人工验收；macOS 未签名未公证。
