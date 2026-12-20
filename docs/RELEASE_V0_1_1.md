# v0.1.1 发版说明（E12-R 学习体验落地修复：生产链路、动态教学策略、学习界面与掌握度闭环）

发布日期：2026-12-20。本版为 E12-R A–G 批次汇总：在 v0.1.0 课程体系基础上，把「主题发现 → 课程组织 → 内容生成 → 质量验证 → 每日计划 → 独立学习 → 练习自测 → 掌握度 / 复习 / 每日总结」接通为唯一生产链路，并把固定 16 项章节升级为按六类教学策略动态组织的教学模块。默认不依赖 LLM（规则 + 真实资料）；LLM 仅作可选增强，API Key 仅从本机环境变量读取。版本号从 0.1.0 升为 **0.1.1**（E12-R 为修复类批次，按补丁版本发布）。

## 1. E12-R 各批交付总览

| 批次 | 交付 |
|---|---|
| E12-R-A | 全量源码审计（`docs/E12_R_A_AUDIT.md`）：定位生产链路断裂——`ContentGenerationJob` / 编排未接入、普通用户只产出知识点与日任务、`StudySessionPage` 不可达；列出问题清单与六项待确认决策 |
| E12-R-B | 唯一生产编排层 `GenerationOrchestrator` + 后台 `GenerationOrchestratorJob`（进度 / 五态状态 / 失败重试 / 重启恢复）；首页发现完成自动触发生成，完成后可进入学习页；旧 `LessonGenerationJob` 降级为旧主题补微课；**schema v28**：新增 `content_generation_tasks` 表 + 2 索引（纳入备份，核心表 30 → 31）；LLM Key 改为仅从环境变量 `KF_LLM_API_KEY` 读取，不再写入 `llm.json`；新增 Mock LLM 协议测试（调用、来源标记、失败回落） |
| E12-R-C | 教学内容引擎：`Domain/TeachingStrategy` 六类可扩展教学策略注册机制（编程与软件工程 / 数学与计算 / 自然科学 / 理论与人文知识 / 工程技术 / 实践技能）；动态教学模块（12 / 12 / 12 / 12 / 13 / 10 项，取消固定 16 项）；`ISemanticEnhancer::generateStructuredLesson` 结构化 Schema 与策略化 Prompt；`TeachingQualityValidator`（必备模块、最小字数、编程示例代码、自测参考答案、反占位、反重复、领域要求）；未通过验证保持 draft 并给出原因 |
| E12-R-D | 课程组织与每日计划：课程模块按知识树层级聚类，写入真实模块名 / 说明 / 学习目标（不再用「课程体系 / 第N阶段」占位）；先修关系写入 `prerequisite_lesson_ids_json` 并由 `CurriculumValidator::checkDependencyOrder` 校验（环 / 错序如实报告）；今日 / 计划任务显示具体课时标题；内容生成后按章节体量推导课时估时 |
| E12-R-E | 独立学习界面：**schema v29**（`lesson_progress` 新增 `completed_sections_json`，默认 `'[]'`，失败回滚验证）；学习页顶部显示真实模块名与预计剩余时间，底部新增「完成本节」「标记本节重点」（持久化，重启恢复 ✓ / ★ 标记）；动态模块导航与断点续学；兼容旧 16 项课程数据 |
| E12-R-F | 掌握度与复习闭环：知识级掌握度合并 `exercise_attempts` 真实作答流水；学习统计薄弱知识点显示掌握等级与判定依据；`ReviewService::dueQueue` 到期 / 逾期复习排入每日计划复习预算（同知识点不重复排）；计划页显示计划调整记录与原因 |
| E12-R-G | 最终验收：域外主题明确标注「专业覆盖不足」（通用策略 + 真实资料基础组织，不冒充完整专业课程）；薄资料课时保持 draft 并写明未通过质量验证原因；新增全链路服务级端到端验收；真实 AI 集成测试在无 Key 时明确 `QSKIP` 标记未实测 |

## 2. 升级说明

- 数据库 schema 自动迁移 **v27 → v28 → v29**：
  - v28 仅新增 `content_generation_tasks` 表与 2 个索引（`idx_gentasks_subject` / `idx_gentasks_status`），不修改任何已有表结构；
  - v29 仅对 `lesson_progress` 执行 `ALTER TABLE ... ADD COLUMN completed_sections_json TEXT NOT NULL DEFAULT '[]'`，不增表、不改既有列；
  - 旧库（v1 / v4 / v19 等）升级与迁移失败回滚均有测试覆盖，不破坏既有数据。
- 旧课程兼容：v0.1.0 已生成的 16 项 `lesson_sections` 照常读取和展示；旧 `LessonGenerationJob` 仅保留旧主题补微课职责，不参与新课程内容生成。
- 备份核心表清单 30 → **31** 张（新增 `content_generation_tasks`）。
- LLM Key：不再读写 `llm.json` 中的 `apiKey`；启用 AI 增强请设置环境变量 `KF_LLM_API_KEY` 后重启应用。「设置 → AI 增强」只保存 Base URL / 模型等非敏感配置，页面只显示是否检测到环境变量。

## 3. 验收证据摘要

- 本地全量门禁（Release）：`bash scripts/run_tests.sh` → **73/73 套件通过、0 warning**（含新增 E12-R 七个测试目标）。
- clean 重建：`cmake --build build-release-e12r --clean-first` → **0 error / 0 warning**（Qt 6.9.1 / mingw64-ucrt64 / Ninja）。
- 新增测试目标：
  - `kf_e12rb_production_chain`：迁移建表与数据保留、编排层生成 / 幂等、状态机与重试、恢复扫描、无 LLM 降级、后台 Job、Mock LLM 协议（成功与失败回落）；
  - `kf_e12rb_ui_e2e`：真实 UI 信号触发生产链 → 点击「开始今天的学习」→ 进入 `StudySessionPage` 并读到真实章节；
  - `kf_e12rc_teaching_engine`：六策略与可扩展注册、动态结构、质量验证拒假、结构化 Mock LLM、占位内容落 draft、C++ / Python / 机器学习三主题内容质量；
  - `kf_e12rd_curriculum_plan`：模块命名、先修落库与校验、估时推导、课时标题显示；
  - `kf_e12re_study_ui`：v29 列与默认值、模块名 / 剩余时间展示、完成本节与重点标记持久化、v29 失败回滚；
  - `kf_e12rf_mastery_review`：练习流水进入掌握度、薄弱点依据、SM-2 到期排课、计划调整记录展示；
  - `kf_e12rg_final_acceptance`：域外主题覆盖不足标记、薄资料不伪造、全链路端到端、真实 AI 无 Key 跳过。
- 本地 Windows 便携包：`dist/KnowledgeFlow-0.1.1-Windows-x64.zip`（见 §5）；隔离 `PATH` 启动 8 秒保持运行，日志确认打开数据库 `schemaVersion=29`，无 Qt 平台插件错误。
- CI 与 GitHub Release：见 §4（发版后回填）。

## 4. CI 与 GitHub Release

- 首轮 `main` push（commit `354118c`，run `50609328305`）：Windows x64 车道 success；macOS Intel x64 在 `Full regression gate` 失败，arm64 随之阻断、release skipped。根因：新测试 `src/tests/test_e12r_g_final_acceptance.cpp` 使用 `QSKIP("...")`（变参宏省略变参），Apple clang 报 `-Wvariadic-macro-arguments-omitted`，触发 0-warning 门禁；不是业务断言失败。
- 修复 commit `fd92b75`（`QTest::qSkip(...) + return`，与既有 `TestAnalysis` 写法一致，语义不变）；`main` push run `50611202131`：Windows x64 / macOS Intel x64 / macOS arm64 **三车道全部 success**（release skipped）。
- tag `v0.1.1` → `fd92b75`；tag run `50612506976`：三个构建车道 + release job 全部 success（run 总结论 success，attempt 1）。
- **Release v0.1.1** 已发布（`published_at` 2026-12-20T10:32:16Z，draft=false）：
  - [Release v0.1.1](https://github.com/GT-l/KnowledgeFlow/releases/tag/v0.1.1)
  - `KnowledgeFlow-0.1.1-macOS-arm64.dmg` — 29,667,439 B，SHA-256 `3bb5bc85c088585e3466482f9d7192452cf7839c34a3283a2fa1ef6819532f13`
  - `KnowledgeFlow-0.1.1-macOS-x64.dmg` — 29,816,089 B，SHA-256 `ab24e5a2cef72674292515fe3e84e4a9e7fa191721c1764eb74dd056763d9609`
  - `KnowledgeFlow-0.1.1-Windows-x64.zip` — 40,855,302 B，SHA-256 `1ddd19e69f43212482f9de9e62db65e0adeb6fbe00a35cabe3c5d021be4b8b02`
  - 另有 GitHub 自动生成的 Source code (zip)/(tar.gz)。
- 说明：CI Release 资产由 Qt 6.9.3 / MSVC（Windows）与 macOS runner 产出，并经过 CI 的 0-warning + CTest + 插件校验 + Windows 启动冒烟；本机 `dist/` 的验收包（§5）由本机 Qt 6.9.1 / MSYS2 构建，两者功能一致、哈希不同。

## 5. 本地打包产物（Windows x64 便携包，用于本机验收）

- 文件：`dist/KnowledgeFlow-0.1.1-Windows-x64.zip`
- 大小：36,643,457 字节；SHA-256：`52f657df9a75b34b5163dbc7b317a7c0ca342ccdf45005ec187e84bc5aa12ebc`
- 内容：46 个文件（87 MB 解压后）—— `KnowledgeFlow.exe`、Qt 6.9.1 运行库（Core / Gui / Network / Sql / Widgets）、`platforms/qwindows.dll`、`sqldrivers/qsqlite.dll`（仅保留 SQLite 驱动）、`styles` / `imageformats` / `tls` / `networkinformation` 插件，以及 MSYS2 UCRT64 运行库闭包（`libstdc++-6.dll` / `libgcc_s_seh-1.dll` / `libwinpthread-1.dll` / ICU / FreeType / HarfBuzz / GLib 等，均已由 `ldd` 递归核对无缺失）。
- 构建环境：MSYS2 UCRT64 Qt 6.9.1 / GCC / Ninja / Release；构建脚本即 `QT_DIR=/c/msys64/ucrt64 BUILD_DIR=build-release-e12r bash scripts/run_tests.sh`（73/73 通过、0 warning）。
- 启动冒烟：将 `PATH` 限制为「包目录 + `System32` + `Windows`」、`APPDATA` 指向临时目录后启动 `KnowledgeFlow.exe`，进程保持运行 8 秒（`timeout` 退出码 124）；stderr 日志显示 `KnowledgeFlow starting`、`opened .../knowledgeflow.db (schemaVersion=29)`，无 `Could not find the Qt platform plugin` 等错误。
- 使用：解压到可写目录 → 双击 `KnowledgeFlow.exe`；请保留同目录 DLL 与插件子目录，勿单独拷贝 exe。
- 说明：GitHub Release 上由 CI 产出的 `KnowledgeFlow-0.1.1-Windows-x64.zip` 使用 Qt 6.9.3 / MSVC 构建，大小与哈希会与本地包不同（见 §4）；两者功能一致。

## 6. 已知限制（与 `docs/KNOWN_LIMITATIONS.md` §6 一致）

- 真实大模型教学效果**未实测**（本机无 `KF_LLM_API_KEY`，真实 AI 集成测试明确 `QSKIP`）；LLM 协议仅由 Mock 增强器 / `FakeLlmServer` 与无 Key 降级路径验证。
- C++ / Python / 机器学习三主题内容质量为自动结构 / 实质校验，非专家或真实学习者人工评审。
- 简答与编程题为规则近似判分，不编译、不运行代码。
- 掌握度、6 级状态、SM-2 复习、逾期衰减、计划重排均为可解释规则，未做真实学习者效度评估；自适应重排需用户确认后应用，不静默改写既有计划。
- 域外主题仅保证通用教学策略 + 真实资料基础组织，并明确标注「专业覆盖不足」；资料不足的课时保持 draft，不伪造 ready 内容。
- Windows 便携包已做本地启动冒烟；Windows / macOS 真机 DPI、字体与人工操作体验仍建议最终人工验收；macOS 包未签名未公证。

## 7. 主要新增 / 修改文件（E12-R 汇总）

- 新增 Domain：`TeachingStrategy.h/.cpp`、`GenerationTask.h`
- 新增 Application：`GenerationOrchestrator.h/.cpp`、`GenerationOrchestratorJob.h/.cpp`、`TeachingQualityValidator.h/.cpp`
- 新增 Infrastructure：`GenerationTaskRepository.h/.cpp`
- 修改核心：`ContentGenerationService`、`CurriculumService`、`CurriculumValidator`、`CurriculumRepository`、`StudyPlanService`、`LessonProgressService`、`LessonProgressRepository`、`MasteryRepository`、`OpenAiCompatibleEnhancer`、`LlmConfigStore`、`Database`（v28 / v29）、`BackupService`、`HomePage`、`MainWindow`、`PlanPage`、`TodayPage`、`StatsPage`、`StudySessionPage`、`SettingsPage`、`main.cpp`
- 新增测试：`test_e12r_b_production_chain.cpp`、`test_e12r_b_ui_e2e.cpp`、`test_e12r_c_teaching_engine.cpp`、`test_e12r_d_curriculum_plan.cpp`、`test_e12r_e_study_ui.cpp`、`test_e12r_f_mastery_review.cpp`、`test_e12r_g_final_acceptance.cpp`
- 文档：`docs/E12_R_A_AUDIT.md`、`docs/E12_R_B_DB_V28.md`、`docs/E12_R_B_COMPLETION.md`、`docs/E12_R_C_REPORT.md`、`docs/E12_R_D_REPORT.md`、`docs/E12_R_E_REPORT.md`、`docs/E12_R_F_REPORT.md`、`docs/E12_R_G_FINAL_ACCEPTANCE.md`、本文件、`README.md`、`docs/USER_GUIDE.md`、`docs/KNOWN_LIMITATIONS.md`、`PROJECT_PLAN.md`
