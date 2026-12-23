# v0.1.2 发版说明（首页资料学习主流程修复：资料留存、原文匹配、本地模式、候选确认、预算与增量课程）

发布日期：2026-12-23。本版为首页「从资料到今日学习」主流程的修复批次（基线 `4172c8e` / v0.1.1，提交 `85937a6`）：解决发现阶段耗尽预算、目录自动确认、课程缓存漏项相互影响的问题，覆盖 E11 知识发现与 E12 课程体系/每日计划。版本号从 0.1.1 升为 **0.1.2**（修复类批次，按补丁版本发布）。**无 schema 迁移，沿用 v29**。

## 1. 修复总览

| 严重度 | 基线问题与后果 | v0.1.2 修复及验收依据 |
|---|---|---|
| P0 | `C++` 首页固定网页用例中，初始目录就有 123 项，超过 80 个节点的预算，抓取 0 页；目录仍被自动确认；旧端到端测试直接写入课时并发送信号，绕过了故障 | 发现阶段分配初始词预算，保留根主题查询，解析多来源选择；首页实际点击测试要求读到网页正文和多行代码，再进入今日任务 |
| P0 | 发现结果与原文脱节，目录标题也能进入学习流程 | 保存网页及清洗结果，预览正文和证据，禁止选择空目录；按主题事务确认，非法选择整批回滚；生产课程只取已确认项，排除旧目录占位 |
| P1 | 首页缺少只读本机资料的入口，无法明确控制本次是否请求外部服务 | 增加本地资料导入入口和「仅用本地资料（不联网）」选项，本次发现和课程生成禁用在线增强；本地测试要求检索回调次数为零且能取得正文 |
| P1 | 固定排期与用户预算不符，已有课程直接复用可能漏掉新增内容 | 首页可设 1–30 天、每天 5–480 分钟，恢复任务沿用配置；追加课时并重排，保留原课时 ID、笔记与进度；重复查看计划不新建计划 |

## 2. 升级说明

- 数据库 schema **无迁移**（沿用 v29）；旧库、旧课程（含 v0.1.0 的 16 项章节数据）照常读取。
- 保留原有已确认、已归档和用户编辑的数据；旧占位课时不会被批量重写（可先编辑补充原文，或在新主题导入资料复验）。
- 新增行为：首页支持设置学习周期（1–30 天）与每日时长（5–480 分钟），确认生成时按该预算排期；同主题新增内容确认后追加课时并重排计划，原课时 ID / 笔记 / 学习进度保留。
- 「仅用本地资料（不联网）」：约束本次发现与课程生成流程，不发起在线检索、不调用 LLM 增强；范围包含该主题下此前缓存的网页。
- 无新增第三方依赖。

## 3. 验收证据摘要

- 提交者回归（Linux / Qt 6.8.2 / 离屏）：73/73 CTest 套件通过，3 个真实 AI 用例跳过（无 Key）。
- 本地全量门禁（Windows / Qt 6.9.1 / MSYS2 UCRT64 GCC / Ninja / Release）：`bash scripts/run_tests.sh` → **73/73 套件通过、0 warning**（Total 115.53s；报告 `build-release-e12r/test-results/`；见 §5）。
- 重点用例：`src/tests/test_quick_discovery.cpp`、`test_e12r_b_ui_e2e.cpp`、`test_e12r_b_production_chain.cpp`（网页由固定响应提供，未验证公网可用性）。
- 本地 Windows 便携包：`dist/KnowledgeFlow-0.1.2-Windows-x64.zip`（见 §5），隔离 PATH 启动冒烟通过（打开 `schemaVersion=29`）。
- CI 与 GitHub Release：见 §4。

## 4. CI 与 GitHub Release

- `main` push run `51234952211`（`10c0d1c`）：**success**。
- 首轮 tag push（`v0.1.2` → `10c0d1c`）run `51234974413`：**failure**（未发布）。Windows x64 与 macOS Intel x64 两个车道 success，但 `macos-latest (arm64)` 车道因 GitHub hosted runner 容量问题长时间排队后被取消（`The job was not acquired by Runner of type hosted even after multiple attempts`，0 步执行，属环境容量而非代码/测试失败）；release job 按 FIX-02 门禁（arm64 未验证不得自动发版）跳过创建 Release。无 Release 产生（API 404）。
- 按 workflow 内置人工确认通道，在 tag `v0.1.2` 上以 `workflow_dispatch` 参数 `force_release_without_arm64=true` 重新触发：run `51239130355`（attempt 1）——Windows x64 / macOS Intel x64 / macOS arm64 **三车道全部 success**，release job **success**（run 总结论 success，updated 2026-12-23T03:53:26Z）；本次 arm64 成功完成全量门禁，Release 说明如实标注「本次 arm64 产物已验证」。
- **Release v0.1.2 已发布**（release id `493980882`，`published_at` 2026-12-23T03:53:23Z，draft=false，prerelease=false）：
  - [Release v0.1.2](https://github.com/GT-l/KnowledgeFlow/releases/tag/v0.1.2)
  - `KnowledgeFlow-0.1.2-macOS-arm64.dmg` — 29,679,362 B，SHA-256 `dfecf2597c7898efb2183492213f296ab12aed236aa0286160670c6702a1c758`
  - `KnowledgeFlow-0.1.2-macOS-x64.dmg` — 29,841,109 B，SHA-256 `47970a0845f59bdb0652dbb6dcd512f70f65af07e1d68b7191f73054c014f27f`
  - `KnowledgeFlow-0.1.2-Windows-x64.zip` — 40,871,689 B，SHA-256 `2709a8c895d351285ef2fcba5f2c8eb47bad534e0d9d9f8021a7ccc1f3984ab6`
  - 另有 GitHub 自动生成的 Source code (zip)/(tar.gz)。
- 说明：CI Release 资产由 Qt 6.9.3 / MSVC（Windows）与 macOS runner 产出，并经过 CI 的 0-warning + CTest + 插件校验 + Windows 启动冒烟；本机 `dist/` 的验收包（§5）由本机 Qt 6.9.1 / MSYS2 构建，两者功能一致、大小与哈希不同。

## 5. 本地打包产物（Windows x64 便携包，用于本机验收）

- 文件：`dist/KnowledgeFlow-0.1.2-Windows-x64.zip`
- 大小：36,665,166 字节；SHA-256：`e9e219c81fdd7bb11eca98da51999ecee901546e7fe879044c6151d961c40ad3`
- 内容：46 个文件（87 MB 解压后）—— `KnowledgeFlow.exe`、Qt 6.9.1 运行库（Core / Gui / Network / Sql / Widgets）、`platforms/qwindows.dll`、`sqldrivers/qsqlite.dll`（仅保留 SQLite 驱动，已移除 `qsqlibase` / `qsqlmysql` / `qsqlodbc` / `qsqlpsql`），以及 `styles` / `imageformats` / `tls` / `networkinformation` / `generic` 插件与 MSYS2 UCRT64 运行库闭包（`libstdc++-6.dll` / `libgcc_s_seh-1.dll` / `libwinpthread-1.dll` / ICU / FreeType / HarfBuzz / GLib 等，已由 `ldd` 递归核对无缺失）。zip 完整性（CRC）校验通过。
- 构建环境：MSYS2 UCRT64 Qt 6.9.1 / GCC / Ninja / Release；门禁命令 `QT_DIR=/c/msys64/ucrt64 BUILD_DIR=build-release-e12r bash scripts/run_tests.sh`（中文仓库路径下 moc 需经 `subst K:` 映射为 `K:` 路径执行：`cd /k && QT_DIR=/c/msys64/ucrt64 BUILD_DIR=build-release-e12r bash /k/scripts/run_tests.sh`）→ **73/73 通过、0 warning**。
- 启动冒烟：将 `PATH` 限制为「包目录 + `System32` + `Windows`」、`APPDATA` 指向临时目录后启动 `KnowledgeFlow.exe`，进程保持运行 8 秒（`timeout` 退出码 124）；stderr 日志显示 `KnowledgeFlow starting` 与 `opened ... knowledgeflow.db (schemaVersion=29)`，无 `Could not find the Qt platform plugin` 等错误。
- 使用：解压到可写目录 → 双击 `KnowledgeFlow.exe`；请保留同目录 DLL 与插件子目录，勿单独拷贝 exe。
- 说明：GitHub Release 上由 CI 产出的 `KnowledgeFlow-0.1.2-Windows-x64.zip`（40,871,689 B）使用 Qt 6.9.3 / MSVC 构建，大小与哈希会与本地包不同（见 §4）；两者功能一致。

## 6. 已知限制

- **P1 内容质量**：按词摘录会漏掉同义表达，也可能取到同名异义内容；现有自动测试不能证明教学有效性。
- **P1 存量数据**：保留原有已确认、已归档和用户编辑的数据，旧占位课时不会被批量重写；后续提供带预览、备份和撤销的旧课程修复工具。
- **未实测边界**：公开来源超时与限流、真实 AI 可选增强（本机无 `KF_LLM_API_KEY`）、Windows 与 macOS 的导入和小窗口交互、断网时的本地学习；`passages-v1` 原文匹配最坏每节点扫描主题全部文本，大库应增加索引和耗时基准。
- 其余与 `docs/KNOWN_LIMITATIONS.md` 一致：macOS 包未签名未公证；Windows / macOS 真机 DPI、字体与人工操作体验建议最终人工验收。

## 7. 主要修改文件

- 应用层：`src/Application/DiscoveryPlanService.cpp`、`ContentGenerationService.cpp`、`GenerationOrchestrator.cpp`、`GenerationOrchestratorJob.cpp`、`KnowledgeDiscoveryEngine.cpp`、`KnowledgeService.h/.cpp`
- 领域：`src/Domain/DependencyGraph.h`
- 基础设施：`src/Infrastructure/DependencyGraphBuilder.cpp`、`CurriculumRepository.cpp`、`KnowledgeRepository.cpp`、`HtmlContentParser.cpp`
- 表现层：`src/Presentation/MainWindow.cpp`、`src/Presentation/pages/HomePage.h/.cpp`、`src/Presentation/pages/PlanPage.h/.cpp`
- 测试：`src/tests/test_quick_discovery.cpp`、`test_e12r_b_ui_e2e.cpp`、`test_e12r_b_production_chain.cpp`
- 文档：`docs/SOURCE_LEARNING_REVIEW.md`、`README.md`、`docs/USER_GUIDE.md`、本文件、`PROJECT_PLAN.md`
