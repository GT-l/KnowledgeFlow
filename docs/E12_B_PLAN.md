# E12-B：专业知识体系发现与质量验证升级 · 实施计划（待确认）

> 日期：2026-12-19
> 基线：`fa6fcb1`（已打 `e12-a-done`），版本 0.0.13，schema v22
> 状态：**仅计划，未写业务代码**。用户确认本计划后才进入实施。
> 上游：`docs/E12_A_AUDIT_PLAN.md`（已确认）；本计划中的数字、门槛、文件清单以真实源码接口为准。

---

## 0. 决策落地对照表

| 用户决策 / 追加要求 | 在本批的落地方式 | 验证方式 |
|---|---|---|
| LLM 默认关闭；配置 Key 后分阶段调用 | 沿用 `KF_LLM_ENABLED` 默认关闭；新增大纲/细化/扩展/审查四阶段端口，全部在工作线程执行 | `KF_LLM_ENABLED=0` 全链路走降级且不报错；分阶段调用顺序有测试 |
| 降级模式过"最低可学性门槛"（目标+原理+示例+自测） | `LearnabilityGate`：四段必需 + 最小长度 + 编程类示例代码；不通过 → `curriculum_lessons.status='draft'`，Repository 层过滤，禁止进入 `daily_tasks` | 单元测试覆盖 4 种不合格样本；排课查询断言只返回 `ready` |
| 分阶段调用设 token 预算与重试 | 每主题 90k token 总预算，分阶段上限；每阶段最多 3 次尝试（2 次重试），主模型→fallback；超限即停并标记 `budget_exhausted` | 预算耗尽测试；重试次数断言；不产生无标记内容 |
| 所有生成内容落 `content_origin` | 枚举：`source_quote` / `system_summary` / `pack_seed` / `model_generated` / `hybrid` / `user_edited`；新行禁止空值（旧行保留 `''`） | 迁移测试 + 生成后逐表扫描断言 |
| pack 仅框架种子，非最终裁决 | pack 提供维度框架与 seed keywords；LLM/证据可覆盖、Validator 可删改；有"种子可被覆盖"专项测试 | 域外主题验收 + 种子覆盖测试 |
| pack 扩充清单单独列 | 见 `docs/E12_B_PACK_EXPANSION.md`（6 个新增，域外验收主题刻意不加入） | 清单评审 |
| 旧数据按钮升级、可预览、失败可回退 | v23 迁移事务化；E12-B 提供 `previewMigration()` 与备份回滚 API/测试；按钮 UI 在 E12-C/I 接入 | v22→v23 迁移 + 回滚测试 |
| 每批内部 tag | 本批门禁通过后打 `e12-b-done` | `git tag -l 'e12-*'` |
| 场景 A/B/C 具体数字 + 计算方法，基准树先行，评分脚本入库 | 先写 4 棵基准树（含 1 个域外主题），再写 `scripts/eval_curriculum.py`；阈值见 §4 | 评分脚本自测 + 验收报告实测数字 |
| DAG 唯一顺序来源（E12-E 承诺） | 本批冻结契约：v23 的 `lesson_knowledge_mapping` 保留依赖边；E12-E 必须删除 `ORDER BY importance/score` 排课 | E12-E 增加 `test_e12e_dag_order.cpp` |
| E12-H 自动化闭环集成测试 | 本批冻结测试用例：答题序列→掌握度→复习入队→计划调整 | E12-H 交付 `test_e12h_closed_loop.cpp` |
| E12-F/I 接真实服务、禁静态 mock | 本批冻结验收口径：UI 用真实流水线产出的数据，不用手写假数据 | E12-F/I 验收清单 |

---

## 1. 三个澄清点的明确答复

### 1.1 新增表与分阶段 LLM 是否拖慢首页/课程页？——不会，但必须靠以下硬约束保证

| 约束 | 具体口径 |
|---|---|
| 生成全部后台化 | 新增 `CurriculumGenerationJob`（`QtConcurrent::run`，与现有 `KnowledgeDiscoveryJob` 同模型），LLM/网络/生成期 DB 写入**零调用发生在 UI 线程**；进度通过 queued signal 回传 |
| 首屏只读、且只读必要表 | 首页只查 `daily_tasks` + `curriculum_lessons.status/title/minutes` + `lesson_progress` 汇总；**不 join** `lesson_sections` / `lesson_exercises` / `lesson_notes`。课程页同理 |
| 索引先行 | v23 建索引：`idx_clessons_subject_order(subject_id, module_id, order_index)`、`idx_clessons_status(subject_id,status)`、`idx_sections_lesson(lesson_id,order_index)`、`idx_tasks_subject_date(subject_id,task_date)`、`idx_jobs_subject_status(subject_id,status)` |
| 性能预算（本地基准机，150 主题 / 5 万课时夹具） | 首页冷启动 ≤ **200 ms p95**、热更新 ≤ **80 ms**；课程页首屏 ≤ **250 ms p95**；两页 SQL 次数 ≤ **3**；生成期 UI 线程单次阻塞 ≤ **16 ms** |
| 可测 | 新增 `test_e12b_perf`：记录 Repository SQL 次数与耗时；CI 断言 SQL 次数/线程约束，时间数值写入验收报告（CI 机器差异不作为硬失败） |
| 生成优先级 | 缓存命中直接读，不重复请求；按"近 7 天课程→后续课程"顺序生成；预算/资料不足的课时保持 `draft`，不进入排课 |

**结论**：本批不新增任何 UI 线程上的 LLM 调用；新增表只在后台生成与 Repository 查询中出现，首页首屏 SQL 次数不增加（仍是 3 条以内）。

### 1.2 QueryPlanner：二选一 → **明确选择"改用 PlannedQuery"，不删除**

理由：`QueryPlanner::plan()` 已实现维度×意图×语言×来源的确定性规划、去重、按来源能力过滤与 `maxQueriesPerNode` 预算，正是多轮发现所需；删除等于重写。死代码的根因是无人接线，不是设计错误。

接线方案（本批完成，不留悬案）：

1. 新增 `Application/DiscoveryPlanService`：`TopicUnderstandingService::analyze` → 从 `ProviderRegistry::infos()/capabilities()` 构造 `QueryProviderTarget`（不硬编码来源）→ `QueryPlanner::plan` → 产出 `QList<PlannedQuery>` + 发现节点种子。
2. `Domain/Discovery.h` 的 `DiscoveryQueryRecord` 追加 `planned` 标记；`discovery_queries` 增列 `normalized_query / plan_reason / source_type / is_planned`，用于断点恢复时原样重放计划。**实施修正**：SQLite 无法 ALTER 原 CHECK 约束，因此不新增 `Planned` 状态值，改用 `is_planned=1 + status='pending'` 标识计划查询；旧数据语义完全不变，避免重建表破坏外键。
3. `HomePage` 删除私有 `planKeywords()`，改为调用 `DiscoveryPlanService`；`AcquisitionPage` 共用同一服务，消除重复规划逻辑。
4. `KnowledgeDiscoveryEngine` 每个节点消费该节点的 `PlannedQuery`（`queryText/language/dimension/intent/providerId`），`discovery_queries` 记录字段来自计划而非手填；`maxQueriesPerNode` 生效，`maxTotalQueries` 仍为总闸。
5. 兼容边界：仅"旧任务断点续跑且无计划快照"允许 `node.keyword` 回退，且必须写 `intent='legacy_fallback'` 并计数；**新任务回退数必须为 0**，作为验收硬指标。
6. 测试：`test_e12b_query_planner.cpp` 断言计划确定性、过滤/去重、节点查询与计划逐字段一致、Production 路径零回退。

### 1.3 DAG 是排课唯一顺序来源 → 写入跨批次契约

- 本批：`lesson_knowledge_mapping` 保存知识点↔课时主归属，`knowledge_relations` 的依赖边是课程依赖 DAG 的唯一输入；pack 顺序与 `importance/score` **不得**写入任何排序字段。
- E12-C：`CurriculumService` 从 DAG 推导 `curriculum_modules.order_index` / `curriculum_lessons.order_index`，并做环检测与缺失前置检测。
- E12-E：`StudyPlanService` 只允许按 DAG 拓扑序排课；**废弃** `PlanRepository::listConfirmedKnowledge` 的 `ORDER BY k.importance DESC, k.score DESC, k.sort_order ASC` 作为排课顺序来源。`importance/score` 降级为"生成优先级与估时权重"，不得影响课程先后。
- 同层确定性 tie-break 用 `(module.order_index, lesson.order_index)`（由 DAG 派生），不再用 importance/score。
- E12-E 必须交付 `test_e12e_dag_order.cpp`：构造"低 importance 但为前置"的节点，断言它排在高 importance 的后继之前。

---

## 2. E12-B 范围与边界

**本批做**：基准树与评分器；QueryPlanner 接线；分阶段 LLM 规划器；pack 框架种子化；分层递归发现与质量审查；最低可学性门槛；v23 迁移（5 表 + 字段 + 索引）；后台 Job 与性能预算；本批测试与验收报告。

**本批不做**（后续批次）：完整教学内容写作与分领域模板（D）；以课时为单位重排课与四类任务（E）；StudySessionPage（F）；练习判分（G）；掌握度/复习/自适应接线（H）；导航精简（I）；发版（J）。

---

## 3. 详细设计

### 3.1 基准树先行（实施第 1 步，先于任何代码）

| 文件 | 规模 | 覆盖 |
|---|---|---|
| `resources/eval/baseline_cpp.json` | 96 节点 / 12 类 | 基础语法、面向对象、内存管理、指针引用、RAII、智能指针、模板、STL、现代 C++、并发、编译链接、工程实践 |
| `resources/eval/baseline_python.json` | 72 节点 / 10 类 | 语法、数据类型、函数、OOP、模块包、异常、迭代生成器、装饰器、并发异步、标准库/虚拟环境/工程实践 |
| `resources/eval/baseline_ml.json` | 78 节点 / 10 类 | 数学、统计、监督、无监督、特征工程、训练、评估、经典算法、深度学习、优化与实践项目 |
| `resources/eval/baseline_signal_processing.json` | 54 节点 / 7 类 | **域外验收主题**：信号与系统、傅里叶、采样、滤波、变换、数字实现、应用；不在任何 pack 内 |

每节点字段：`id, name, aliases[], category, parent_id, level, is_core, evidence_hint`。基准树完成后**先提交用户确认**，确认版冻结后才用于评分（避免"改基准迁就结果"）。

评分器 `scripts/eval_curriculum.py`（Python 3 标准库，无第三方依赖）：输入基准树 + 系统导出的 `resources/eval/actual_*.json`，输出 JSON + Markdown 到 `docs/E12_B_EVAL_REPORT.md`；含 `--self-test`（已知样例验证公式正确性）。系统导出由本批新增的 `CurriculumPlanner::exportForEvaluation()` 生成，字段来自真实数据库，不手写。

### 3.2 分阶段 LLM 规划（A–F，带预算与重试）

| 阶段 | 端口（新增到 `Domain/Llm.h` / `ISemanticEnhancer`） | 输出 | token 上限 |
|---|---|---|---|
| A 大纲 | `planCurriculumOutline(topic, understanding, seeds)` | 一级模块 + 每模块 3–6 课 + 学习目标 | 6,000 |
| B 一级细化 | `refineModule(outlineModule, evidence)` | 课时细化、前置关系建议 | 3,000 × ≤12 |
| C 二级扩展 | `expandSubtopics(lessonDraft, evidence)` | 知识单元与发散点 | 2,000 × ≤12 |
| D 证据校对 | 复用 `proofreadResource()` | 带原文依据的知识点 | 现有上限 |
| E 完整性审查 | `validateCurriculum(tree, baselineHints)` | 缺口清单 + 质量分 | 4,000 |
| F 补缺 | `planCurriculumOutline` 的 gap-fill 模式 | 仅补 E 指出的缺口 | 3,000 × ≤2 |

- 每主题总预算 **90,000 tokens**（`KF_LLM_SUBJECT_TOKEN_BUDGET` 可覆盖），阶段上限之和 ≤ 76k，留重试余量。
- 每次尝试 `max_tokens` 显式传参（现有 `chatJson(... maxTokens)` 已支持），响应超限按阶段截断重试；重试 ≤2 次，退避 500/1500 ms，沿用主模型→fallback 链。
- 输出必须过 schema 校验：只允许引用输入中的 evidence id/URL；关系类型合法；未知字段丢弃。
- 任一阶段失败：不中断整条流水线，记录到 `curriculum_generation_jobs`，该主题标记 `degraded`，由规则+资料路径继续；未过门槛的课时保持 `draft`。
- 所有新增行写 `content_origin`；模型输出统一 `model_generated`，混合整理 `hybrid`，pack 框架 `pack_seed`。

### 3.3 pack 框架种子化（清单见独立文档）

- `DomainProfileStore` 匹配算法不改；`CurriculumPlanner` 读取 `profiles()/genericDimensions()` 作为 **seed**，不把 pack 维度直接当最终树。
- 规则：pack 中每个维度必须经 A/B/C 阶段或证据校验才进入课程；Validator 可标记"seed 冗余/缺失"并触发 F 补缺。
- 本批新增 6 个 pack：`computer-networks`、`compilers`、`software-engineering`、`statistics`、`linear-algebra`、`computer-graphics`。**信号处理刻意不加入**，作为域外验收主题。
- 专项测试：给 cpp pack 人为删除"STL" seed，断言流水线能从证据/LLM 补回；给 pack 注入错误父级，断言 Validator 拒绝——证明 pack 非最终裁决。

### 3.4 分层递归发现与质量审查

- 保留 `KnowledgeDiscoveryEngine` 的五轮停止/断点机制，但每轮的种子来自 `PlannedQuery`，并把当前 `learnedDigestLines`（现为死数据）真正喂给 B/C/E 阶段做缺口判断。
- 新增 `Application/CurriculumValidator`（按分层原则修正 E12-A 中写在 Infrastructure 的安排：业务规则归 Application，落表归 `CurriculumRepository`）。输出 `ValidationReport{qualityScore, gaps[], evidenceCoverage}`。
- 检查项：核心缺失、空洞节点、重复、父子不合理、前置缺失、只有理论无实践、只有基础无进阶、跨领域跳跃、证据不足。每项给 `gap_id + severity + suggested_action`，最多自动补缺 2 轮，仍有缺口则如实出具清单，不伪造"完整"。
- 质量不足（§4 阈值）→ 本批验收不通过，继续生成/调提示词/补 seed 后重测，不允许用节点总数辩护。

### 3.5 最低可学性门槛（跨批次硬契约）

`LearnabilityGate::check(lesson)` 必需四段：

| 段 | 类型标识 | 最低要求 |
|---|---|---|
| 学习目标 | `objective` | ≥20 字，含可验证动词 |
| 核心原理 | `principle` | ≥80 字或 ≥3 个分步说明 |
| 示例 | `example` | ≥40 字；编程类必须含代码块 + 逐行/逐段解释 |
| 自测 | `self_check` | ≥1 题，含题干、答案、解析、知识点 id（答案默认不对外暴露由 E12-G 实现） |

- 任一不满足 → `status='draft'`；`CurriculumRepository::listReadyLessons()` 只返回 `ready`；E12-E 排课只能查该方法。
- 降级模式课时可学率 <60% → 主题标记 `insufficient_material`，首页显示"资料不足"，**不排课**；用户可以补充资料后重试。
- 单元测试用结构化夹具（允许）；E2E/UI 验收必须用真实流水线数据（禁止手写假数据）。

### 3.6 schema v23（相对 E12-A 的细化说明）

E12-A 写"v23 前 3 张表"；本批细化为 **v23 共 5 表 + 3 列**，原因：门槛与分阶段任务必须在 B 落表才可测。后续批次新增 v24（`lesson_exercises`）、v25（`lesson_progress`/`lesson_notes`），不再一次性建空表。

- 新表：`curriculum_modules`、`curriculum_lessons`（含 `status/content_version/user_modified/origin`）、`lesson_knowledge_mapping`、`lesson_sections`（含 `section_type/content/evidence_json/origin`）、`curriculum_generation_jobs`（含 `stage/retry_count/payload_json/token_used`）。
- 加列：`knowledge_points.curriculum_version`、`daily_tasks.lesson_id`（NULL 兼容）、`discovery_queries.normalized_query/plan_reason/source_type/is_planned`。
- 全部 `CREATE TABLE IF NOT EXISTS` / `ALTER TABLE ADD COLUMN`，事务内执行、失败回滚；`BackupService::coreTables()` 追加 5 张表。
- 提供 `Database::previewMigration(target=23)` 返回变更清单与预计影响行数；`restoreFromBackup()` 回退验证。用户按钮在 E12-C/I 接入。

---

## 4. 验收指标（具体数字与计算方法）

### 4.1 计算方法（评分脚本固化，不允许临时改口径）

节点匹配：先归一化（去空白/大小写/中英文别名表），再按"基准节点别名→生成节点"一对一贪心匹配，已匹配节点不再复用。

```
B = 基准树节点集；G = 生成课程覆盖的知识点集；M = B ∩ G（匹配成功集）
召回率 R = |M| / |B|
精确率 P = |M| / |G|
分类准确率 C = |{m∈M : cat_G(m)==cat_B(m)}| / |M|
父子关系准确率 H = |{m∈M, parent_B(m)存在 : parent_G(m)匹配到parent_B(m)}| / |{m∈M : parent_B(m)存在}|
证据覆盖率 E = 有来源/生成依据的节点数 / |G|
可学率 L = 通过 LearnabilityGate 的课时数 / 应生成课时数
```

额外硬指标：域外主题不得命中任何 pack（`pack_hit=0`）；新任务 `legacy_fallback=0`；进入 `daily_tasks` 的课时 `ready_rate=100%`；新增行 `content_origin` 空值率 = 0。

### 4.2 阈值表（低于任一项即本批不通过）

| 主题 | 模式 | R ≥ | P ≥ | C ≥ | H ≥ | E ≥ |
|---|---|---:|---:|---:|---:|---:|
| C++（场景 A） | AI（Key 已配置） | 0.85 | 0.75 | 0.85 | 0.75 | 0.90 |
| C++ | 降级（无 Key） | 0.75 | 0.70 | 0.80 | 0.70 | 0.80 |
| Python（场景 B） | AI | 0.80 | 0.75 | 0.80 | 0.70 | 0.90 |
| Python | 降级 | 0.70 | 0.70 | 0.75 | 0.65 | 0.80 |
| 机器学习（场景 C） | AI | 0.80 | 0.70 | 0.80 | 0.70 | 0.90 |
| 机器学习 | 降级 | 0.70 | 0.65 | 0.75 | 0.65 | 0.80 |
| 信号处理（域外） | AI | 0.70 | 0.70 | 0.70 | 0.65 | 0.85 |
| 信号处理 | 降级 | 0.60 | 0.65 | 0.65 | 0.60 | 0.75 |

> 以上为**验收阈值**，不是实测值。实测值在 E12-B 验收报告（真实调用/降级各跑一遍）逐项填写；未达标必须补生成后重测，不接受"节点数量多"作为替代论证。

---

## 5. 文件清单（实施时按此清单改动）

**新增（源码）**
- `src/Domain/Curriculum.h`（大纲/课时草稿/缺口/校验报告/门槛结果/枚举）
- `src/Application/DiscoveryPlanService.{h,cpp}`
- `src/Application/CurriculumPlanner.{h,cpp}`
- `src/Application/CurriculumValidator.{h,cpp}`
- `src/Application/CurriculumGenerationJob.{h,cpp}`
- `src/Infrastructure/CurriculumRepository.{h,cpp}`

**修改（源码）**
- `src/Domain/Llm.h`（+4 阶段端口、预算结构）
- `src/Domain/Discovery.h`（`DiscoveryQueryStatus::Planned`）
- `src/Infrastructure/OpenAiCompatibleEnhancer.{h,cpp}`（阶段提示词、按阶段 maxTokens、退避）
- `src/Application/KnowledgeDiscoveryEngine.{h,cpp}`（消费 PlannedQuery、计划字段落库、总预算）
- `src/Presentation/pages/HomePage.{h,cpp}`（删 `planKeywords`、接 DiscoveryPlanService）
- `src/Presentation/pages/AcquisitionPage.cpp`（统一规划入口）
- `src/Infrastructure/Database.{h,cpp}`（v23、索引、previewMigration）
- `src/Application/BackupService.cpp`（纳入 5 张新表）
- `src/Presentation/main.cpp`（装配新服务）

**新增（资源/脚本/测试/文档）**
- `resources/discovery/domain_profiles.json`（+6 pack，清单见独立文档）
- `resources/eval/baseline_{cpp,python,ml,signal_processing}.json`
- `scripts/eval_curriculum.py`
- `src/tests/test_e12b_query_planner.cpp`
- `src/tests/test_e12b_curriculum_planner.cpp`
- `src/tests/test_e12b_validator.cpp`
- `src/tests/test_e12b_perf.cpp`
- `docs/E12_B_PACK_EXPANSION.md`（pack 扩充清单）
- `docs/E12_B_ACCEPTANCE.md`（实施后实测报告）
- `CMakeLists.txt`（显式加入上述源文件与 4 个测试目标；本项目非 glob）

---

## 6. 执行顺序与门禁

1. 基准树 4 棵 → **提交用户确认后冻结** → 评分脚本 + 自测。
2. QueryPlanner 接线（DiscoveryPlanService / 引擎 / 首页 / 采集页）→ 删 `planKeywords` → 测试零回退。
3. v23 迁移 + 索引 + preview/rollback + CurriculumRepository + 迁移测试。
4. Llm 端口与 Enhancer 四阶段 + 预算/重试 + `content_origin` 断言。
5. CurriculumPlanner / Validator / LearnabilityGate / 后台 Job。
6. pack 扩充 6 个；种子覆盖与域外主题专项测试。
7. 性能夹具与 `test_e12b_perf`。
8. 真实跑 A/B/C + 域外主题各两遍（AI / 降级），生成实测报告。
9. 全量门禁：`QT_DIR=/c/msys64/ucrt64 bash scripts/run_tests.sh`（0 warning、全套件通过、无回归）。
10. 门禁通过 → 打 `e12-b-done` → 提交验收报告 → **等待用户确认后再进 E12-C**。

---

## 7. 写入后续批次的硬约束（防止计划漂移）

- **E12-C**：课程结构顺序只能来自依赖 DAG；pack 顺序不得直接落库为 `order_index`。
- **E12-D**：所有章节/题目写 `content_origin`；分阶段生成受同一 token 预算与缓存约束；断点恢复从 `curriculum_generation_jobs` 读。
- **E12-E**：`importance/score` 禁止作为排课顺序；新增 DAG 顺序回归测试；仅 `ready` 课时可入 `daily_tasks`。
- **E12-H**：交付 `src/tests/test_e12h_closed_loop.cpp`——固定答题序列 → 掌握度状态变化 → 复习入队 → PlanDiff → 计划调整，全链路真实服务 + SQLite 夹具，断言调整原因可解释。
- **E12-F/I**：页面只接真实 Application 服务；UI 验收使用真实流水线数据；保留人工交互审查清单，自动化控件测试不替代人工审查。
- **E12-J**：发版 **v0.1.0**；每批完成打 `e12-x-done` 内部 tag。

---

## 8. 风险与回退

| 风险 | 处理 |
|---|---|
| LLM 阶段输出不稳定导致阈值不达标 | 冻结基准树后按缺口清单针对性调提示词/补 seed，最多 2 轮补缺；仍不达标如实报告并暂停本批验收 |
| PlannedQuery 接线后查询量上升、耗时变长 | `maxQueriesPerNode` 默认 2（根/高优先），`maxTotalQueries=200` 总闸；后台 Job + 取消；性能预算测试兜底 |
| v23 迁移破坏老库 | 事务 + 备份 + `previewMigration` + 回滚测试；只加法不改旧列 |
| 域外主题召回偏低 | 这正是要暴露的问题；用 gap 清单驱动补缺，禁止硬编码信号处理结构进算法或 pack |

---

## 9. 待确认事项

请确认：① 本计划范围与 §1 三项澄清答复；② §4 阈值表与"基准树先确认后冻结"流程；③ §3.6 的 v23 拆表调整（5 表用于 B，v24/v25 后续）；④ pack 扩充清单（见 `docs/E12_B_PACK_EXPANSION.md`，域外主题为信号处理）。

确认后开始实施；**未确认前不写任何业务代码**。
