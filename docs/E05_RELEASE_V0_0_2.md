# E05 发布 v0.0.2（含「网络采集」页）

> 批次：E05（阶段五「体验收口」· 发版）。
> 触发：用户 2026-12-15「怎么没发版发包，不发包我怎么验证」——E04 联网获取知识链路只进了 `main` 源码、版本仍为 0.0.1，已发布安装包不含「网络采集」页。
> 版本：**0.0.1 → 0.0.2**（`CMakeLists.txt` / `README.md` / `docs/USER_GUIDE.md` / tag `v0.0.2` 一致）。

## 1. 本版变更（v0.0.1 → v0.0.2）

只有 E04 一项功能交付，**无 schema 变更**（仍 v19，可直接沿用旧数据目录）：

- 新增「网络采集」页（导航 15 → **16** 项，位于「资料导入」之后）：选择学习主题 → 中文维基百科公开 API 关键词搜索（只预览不落库）→ 全选或勾选结果 →「抓取并提取候选」→ 抓取落库 → 清洗解析 → 生成候选知识点（`candidate` / `auto`，到「知识体系」页人工确认）。也可在「直接粘贴网页地址」输入单个 `http://` / `https://` 网页地址后点「抓取该网址」单页抓取。
- 服务层新增 `Application/AcquisitionService.{h,cpp}`（复用 A05 `CollectResourcesUseCase::collectItems`、A06 `ParseResourcesUseCase::parseOne`、A07 `BuildKnowledgeCandidatesUseCase::build`）；`CollectResourcesUseCase` 增 `collectItems`，`WikipediaSearchProvider` 构造增可选 `wikiBaseUrl`。
- 失败如实显示：逐项列出采集/解析/候选的新建、更新、跳过、失败计数与前 5 条原因；归档主题只读被拒；服务缺失显示「不可用」且不建按钮。
- 无服务端、无 Apple 开发者账号（未签名/未公证）、不接 LLM；抓取/解析/候选在主线程同步执行（无进度条/取消按钮）。
- 新增测试套件 `kf_acquisition_service`（9 项）与 `kf_acquisition_ui`（9 项）；本地全量门禁 **43/43 套件、0 warning、598 项用例**。

## 2. 本地发版构建

- 命令：`bash scripts/package_mac.sh`（Release 构建 → CTest 门禁 → macdeployqt → DMG）
- 结果：Release ctest **43/43 通过**、0 warning；bundle 版本 `0.0.2`
- 产物：`dist/KnowledgeFlow-0.0.2-macOS-arm64.dmg`（29 MB，30,120,322 B；SHA-256 `149cf3432565c386818019d88be5c75589a8e2f562920716bd7c76026f0c8113`）；CI 另在 tag 上产出三平台安装包（见 §3）

## 3. CI 与 GitHub Release

- commit `5468437` + tag `v0.0.2` → tag run `49527984899`（2026-12-15T11:19:23Z 创建，11:28:46Z 完成）：
  - `windows-latest (x64)`、`macos-latest (arm64)`、`macos-15-intel (x64)` 三车道 Build + CTest + 打包全 **success**；`release` job **success**；
  - `main` 分支 run `49527969832` 同步 **success**（release skipped）。
- [Release v0.0.2](https://github.com/GT-l/KnowledgeFlow/releases/tag/v0.0.2)（2026-12-15T11:19:09Z 创建）：资产仅 3 个安装包（约 28–40 MB），无日志/报告：
  - `KnowledgeFlow-0.0.2-macOS-arm64.dmg` — 28,471,910 B
  - `KnowledgeFlow-0.0.2-macOS-x64.dmg` — 28,676,036 B
  - `KnowledgeFlow-0.0.2-Windows-x64.zip` — 39,987,517 B（含 `platforms/qwindows.dll` / `sqldrivers/qsqlite.dll` 插件校验 + zip 校验 + 启动冒烟）

## 4. 下载与验证

- macOS：打开 `KnowledgeFlow-0.0.2-macOS-{arm64,x64}.dmg` → 拖入「应用程序」→ 从启动台运行（不要从 DMG 直接运行）。未签名/未公证，首次打开请**右键 → 打开**。
- Windows x64：解压 `KnowledgeFlow-0.0.2-Windows-x64.zip` 到可写目录 → 运行 `KnowledgeFlow.exe`（便携版；保留同目录 `platforms/`、`sqldrivers/` 等插件目录）。
- 验证「网络采集」页：左侧「网络采集」→ 选主题 → 输入关键词（如「互斥锁」）→「搜索」→ 全选 →「抓取并提取候选」→ 查看状态区计数 → 到「知识体系」页确认为止候选。若当前网络访问不了中文维基百科，在「直接粘贴网页地址」里粘贴可访问的 http/https 网页地址后点「抓取该网址」。

## 5. 已知限制

见 `docs/KNOWN_LIMITATIONS.md` §4（联网采集）与 §5（平台与发行）；完整说明见 `docs/E04_ONLINE_ACQUISITION.md`。发版后仍开放：同步服务端待单独决策；导入/采集/备份主线程执行；学习路径无手工调序；Windows 真机 UI 待人工验收；macOS 未签名未公证。
