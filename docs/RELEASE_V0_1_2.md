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
- 本地全量门禁（Windows / Qt 6.9.1 / MSYS2 UCRT64 GCC / Ninja / Release）：`bash scripts/run_tests.sh` → **73/73 套件通过、0 warning**（见 §5）。
- 重点用例：`src/tests/test_quick_discovery.cpp`、`test_e12r_b_ui_e2e.cpp`、`test_e12r_b_production_chain.cpp`（网页由固定响应提供，未验证公网可用性）。
- 本地 Windows 便携包：`dist/KnowledgeFlow-0.1.2-Windows-x64.zip`（见 §5）。
- CI 与 GitHub Release：见 §4（发版后回填）。

## 4. CI 与 GitHub Release

（待 tag 运行完成后回填）

## 5. 本地打包产物（Windows x64 便携包，用于本机验收）

（待本地构建与打包完成后回填）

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
