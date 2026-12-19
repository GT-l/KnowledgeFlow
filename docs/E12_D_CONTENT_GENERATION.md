# E12-D：课程内容结构与微课生成引擎

> 基线：`main` @ `9059837`（E12-C 修复后，59/59 套件、0 warning，CI run `50466840778` 三车道全绿）。
> 版本仍 0.0.13，schema 仍 v23（本批无 schema 变更：`lesson_sections` 与 `curriculum_generation_jobs` 已在 v23 建好）。

## 1. 目标与边界

把 E12-C 产出的「主题 → 模块 → 课时」课程结构，落成**每节课 16 项结构化教学章节**（lesson_sections），
按领域模板调整写法与可学性门槛，并提供预生成、缓存与断点续跑。

**本批做**：`SectionType` 扩到 16 项；分领域教学模板（编程/数学/理论/工程）；`ContentGenerationService`；
`ContentGenerationJob`（后台预生成 + 续生成）；`curriculum_generation_jobs(stage='content')` 缓存与断点恢复；专项测试。

**本批不做**（后续批次）：每日排课与四类任务（E）、学习界面（F）、练习题与判分（G）、掌握度闭环（H）、UI 接入（I）。

**顺序纪律**（E12-C 写入的硬约束）：内容生成按 `CurriculumRepository::listLessons` 返回的课程顺序消费课时——
`curriculum_modules.order_index → curriculum_lessons.order_index`（由 E12-C 的依赖 DAG 拓扑序派生）；
生成过程不读 pack 顺序、不改任何排序字段。

## 2. 16 项教学结构

`Domain/Curriculum.h` 的 `SectionType` 由 13 项扩到 16 项（新增 `concept` 概念卡、`formula` 公式/形式化要点、`comparison` 对比理解），
固定顺序由 `allSectionTypes()` 给出，`kLessonSectionCount = 16`：

| # | section_type | 内容 | 可学性门槛 |
|---|---|---|---|
| 1 | `concept` | 概念卡：一句话定义/摘要 | — |
| 2 | `objective` | 学习目标（可验证动词） | **≥20 字** |
| 3 | `why` | 为什么学（在主题知识体系中的位置 + 前置） | — |
| 4 | `principle` | 核心原理（知识点正文 + 原文证据整理） | **≥80 字** |
| 5 | `formula` | 公式/语法接口/规范约束/形式化表述（按模板） | — |
| 6 | `steps` | 学习步骤（4 步） | — |
| 7 | `example` | 示例（可复制代码块 / 资料示例） | **≥40 字**；编程模板必须含可运行代码 |
| 8 | `example_walkthrough` | 示例逐段解释（准备→执行→验证→变式） | — |
| 9 | `comparison` | 与同主题相近概念的对比理解 | — |
| 10 | `pitfall` | 常见误区 | — |
| 11 | `relation` | 依赖关系（前置/后续，来自依赖 DAG） | — |
| 12 | `practice` | 练习（按模板：写代码/计算推导/工程落地/解释） | — |
| 13 | `self_check` | 自测题 + 参考答案 | **≥20 字且含「答案/参考」** |
| 14 | `summary` | 小结 | — |
| 15 | `further` | 延伸学习（后续课时） | — |
| 16 | `source` | 资料与依据（来源列表 / system_summary 声明） | — |

门槛判定沿用 `CurriculumValidator::checkLearnability(sections, requireCodeExample)`：
通过 → `curriculum_lessons.status='ready'`；不通过 → 保持 `draft`（不伪造内容凑门槛）。

## 3. 分领域教学模板

`DomainTemplate{Programming, Math, Theory, Engineering}`，`ContentGenerationService::detectTemplate(topic, contentHint)`
按主题名与课时标题线索判定（`ContentGenerationOptions::templateOverride` 可显式覆盖）：

| 模板 | 判定关键词示例 | 差异 |
|---|---|---|
| 编程 `programming` | C++ / Python / 编程 / 代码 / 算法 / Linux | `formula`=语法接口要点；`practice`=写代码运行；**示例必须含可复制代码块（门槛 `requireCodeExample=true`）** |
| 数学 `math` | 数学 / 线性代数 / 微积分 / 概率 / 矩阵 / 公式 | `formula`=摘录资料中的公式/关系式；`practice`=计算或推导 |
| 工程 `engineering` | 工程 / 架构 / 网络 / 协议 / 部署 / 数据库 | `formula`=规范约束要点；`practice`=工程场景四要素（输入/步骤/验证/回退） |
| 理论 `theory` | 默认兜底 | `formula`=形式化表述；`practice`=举例说明适用/不适用 |

## 4. 生成流程与数据来源

`ContentGenerationService::composeSections(material, tmpl, llmLesson)` 是纯函数：
- 资料输入：课时映射知识点（`lesson_knowledge_mapping`，primary 优先）的 `description/content` +
  `knowledge_sources` 原文证据 + 同主题其他知识点标题（仅用于对比/延伸）+ 依赖 DAG 的前置/后续名称；
- 无资料时不编造：`principle`/`example` 写「资料不足」，可学性门槛不通过 → 课时保持 `draft`；
- 示例代码只从资料中抽取（``` 围栏或代码行特征），资料中无代码时编程模板不给假代码 → `draft`；
- 证据引用（`knowledge:<id>`、来源 URL）写入 `lesson_sections.evidence_json`；
- LLM 可用时调用 `ISemanticEnhancer::generateLesson`：`summary/content/example/pitfalls/selfCheck` 覆盖对应小节（origin=`model_generated`），
  其余小节仍由规则补齐；失败/未配置自动回落规则与证据，不中断生成，课时 `content_origin=hybrid`（未用 LLM 时为 `system_summary`）。

`CurriculumRepository::saveSections(lessonId, sections, origin, domainTemplate)` 把 16 项按固定顺序落 `lesson_sections`，
`domain_template` 列真实记录命中的模板（不再写死 `generic`）；`listSections` 用 `sectionTypeFromString` 解析全部 16 种类型。

## 5. 预生成、缓存与断点恢复

- **预生成范围**：`generateForSubject(subjectId, options)` 按课程 DAG 顺序取课时——
  `days`（默认 3，钳制到 1–7）× `minutesPerDay`（默认 60）为分钟预算，累计 `estimated_minutes` 超预算即停；
  `maxLessons>0` 时直接按条数截取（测试/手动用）。预算内外的划分写进 `report.notes`。
- **缓存 / 不重复请求**：`curriculum_generation_jobs(stage='content', payload_json={"lessonId":N})` 记录每课时任务。
  已有 ≥16 项章节且最新任务为 `done`（或课时本来 `ready`），且 `force=false` → `skippedCached++`，不重新生成、不调 LLM、不新建任务。
- **断点恢复**：上次运行崩溃留下的 `running`（或 `failed`）任务行被复用，`retry_count` 递增后重生成；
  `force=true` 强制重生成同样复用任务行而不重复建行。
- **用户修改保护**：`user_modified=1` 的课时直接跳过（`skippedUserModified++`），不覆盖用户内容。
- **归档主题只读**：`generateForSubject` / `generateLesson` 对 archived 主题返回 `PermissionDenied`。
- **后台 Job**：`ContentGenerationJob::start(subjectId, options)` 在 QtConcurrent 工作线程执行，`finished` 信号回传
  `status="lessons=N processed=N cached=N ready=N draft=N sections=N template=T"`、写入章节数与可学率（ready / (ready+draft)）。

## 6. 关键决策

- **16 项 = 13 项原有 + concept/formula/comparison**：新增三项对应 E12-F 的概念卡/公式区/对比表界面，且不破坏既有 4 段硬门槛与 E12-B 的 13 类数据。
- **编程模板严格要代码**：宁可 `draft` 也不伪造可运行代码；用户可用 `templateOverride=theory` 或补资料后 `force=true` 重生成。
- **缓存以「任务 done + 16 项章节」为准，不以 lesson.status 为准**：`draft` 也是已生成结果（只是没通过门槛），重复运行不应反复请求 LLM；
  资料补充后由 `force=true` 显式重生成。
- **不新增 schema 列/表**：v23 的 `lesson_sections.domain_template` 与 `curriculum_generation_jobs` 已够用，schema 仍 v23，老数据兼容。

## 7. 验证与门禁

新增 `kf_e12d_content_generation` 测试套件（9 槽 + init/cleanup）：
1. `everyLessonHasSixteenSections`：落库 16 行、顺序与 `allSectionTypes()` 一致、`domain_template=programming`、示例含可复制代码块、课时 ready；
2. `programmingWithoutCodeStaysDraft`：资料无代码 → 编程模板示例不合格 → `draft`；`templateOverride=theory` + `force` → `ready`；
3. `detectTemplateByDomain`：五个主题分别命中 programming / math / engineering / theory；
4. `cachedLessonNotRegenerated`：二次运行 `processed=0, skippedCached=2`、job 数不变；`force` 复用任务行且 `retry_count=1`；
5. `resumeFromInterruptedJob`：预置 `running` 任务模拟崩溃 → 复用该行续跑、`retry_count=1`、事后全命中缓存；
6. `prewarmRespectsDaysBudget`：3 天 × 15 分钟只预生成 3/6 节；`days=30` 钳到 7 天后 6 节全生成；
7. `userModifiedLessonNotOverwritten`：`user_modified=1` 课时被跳过、不建任务、不写章节；
8. `llmEnhancementMapsToSections`：stub 增强器 → `llmUsed=1`、principle/pitfall/self_check/example 来自模型、`content_origin=hybrid`；
9. `backgroundJobRunsContentGeneration`：`ContentGenerationJob` 后台跑完、status/sectionsWritten/readyRate 正确。

- 本地全量门禁：`BUILD_DIR=build-e12d-fix bash scripts/run_tests.sh`（结果见 PROJECT_PLAN.md 状态块）。
- CI 三车道 run 号回填 PROJECT_PLAN.md。

## 8. 写入后续批次的硬约束

- **E12-E**：排课只能用 `CurriculumRepository::listReadyLessons`（本批门槛通过才 ready），且复课时长取 `estimated_minutes`；
  不得绕过可学性门槛把 `draft` 课时排进计划。
- **E12-F**：学习界面消费 `lesson_sections` 的 16 种 `section_type` 与 `domain_template`，不再解析「一个大字符串」；
  示例代码块（``` 围栏）必须支持一键复制。
- **E12-G**：练习/自测题在 `lesson_exercises` 落地时，`self_check` 小节只作课前自测，不替代判分题库；
  答案默认不展示由 G 实现。
- **E12-I**：UI 接入 `ContentGenerationJob`（后台续生成）与 `grade`/状态展示，不用手写假数据。
