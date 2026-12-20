# E12-R-A 源码审计报告（KnowledgeFlow v0.1.0）

> 批次：E12-R-A（源码审计与修复方案，只审计、不改业务代码）
> 日期：2026-12-20
> 代码基线：`2adf87d`（v0.1.0，E12-B~J 全部已提交，schema v27，66/66 测试套件通过）
> 源码规模：229 个 .cpp / 203 个 .h，全部四层（Domain / Application / Infrastructure / Presentation）逐一走读
> 拉取说明：git pull 遇网络错误，改用 fetch（HTTP/1.1 + openssl 后端）成功后本地快进合并，`9f2309e → 2adf87d`（15 个提交：E12-C~J）

---

## 0. 一句话结论

**v0.1.0 的"课程体系 + 教学内容 + 沉浸学习会话"是一套功能完整、测试全绿、但普通用户从 UI 永远走不到的孤岛系统。** 生产流程只写入 `knowledge_points` 和 `daily_tasks`；`curriculum_lessons` / `lesson_sections` 在真实用户路径下永远为空。`ContentGenerationJob` 与 `CurriculumGenerationJob` 编译进可执行文件，但生产代码 **0 处实例化**，只在测试中调用。这正是 E12-R 任务要求"必须修复实际调用关系，而不是只增加一个调用它的测试"的情形。

---

## 1. 当前真实业务调用流程图（生产实际）

```
用户输入主题（HomePage 一步式发现）
  │
  ├─ DiscoveryPlanService::plan()        主题理解 + QueryPlanner 查询计划（LLM 可选）
  └─ DiscoveryPlanService::persist()     只写 discovery_nodes / discovery_queries
  │
  ▼
HomePage::startDiscovery → m_job = new KnowledgeDiscoveryJob(...); m_job->start(taskId)
  │  （工作线程）
  ▼
KnowledgeDiscoveryEngine::runInternal()
  → 资料检索/校对 → KnowledgeCandidateExtractor → repo.addNode()
  → 【写入】knowledge_points（知识树）+ knowledge_evidence
  → ❌ 不写 curriculum_modules / curriculum_lessons / lesson_sections
  │
  ▼
用户点「生成学习计划」→ MainWindow → PlanPage::generateForSubject(subjectId)
  → PlanPage::generatePlan(false) → StudyPlanService::generate(config)
      ├─ 1' 尝试 computeCurriculumTasks()：先 listReadyLessons()
      │     → 无 ready 课时 → used=false → 跳过（新排课路径永不触发）
      └─ 2 旧路径 computeTasks()：listConfirmedKnowledge() 按 importance/score 排序
            → 【写入】daily_tasks(knowledge_id=K, task_type='new', lesson_id=NULL)
  │
  ▼
TodayPage 读 daily_tasks → task.lessonId == 0
  → LearningContentService::compose(node, ...) 拼「标题 / 内容 / 示例」三栏
  → 空正文节点 → LessonGenerationJob → LearningContentService::generateLesson()
        → 【写入】knowledge_points.content（可选 LLM 微课）
  │
  ▼
❌ StudySessionPage 不可达：所有入口都要求 lessonId > 0
   （HomePage 继续学习 / MyLearningPage / TodayPage::requestOpenStudySession）
```

**结论**：普通用户创建主题后，得到的是「知识点树 + 每日任务标题清单」，没有任何一节带完整教学内容的可学课程。

---

## 2. 当前课程生成流程图（设计 vs 现实）

### 设计（E12-C/D 代码已实现）

```
CurriculumGenerationJob::start() / startFromKnowledge()
  → CurriculumPlanner::build() 或 CurriculumService::preview()（DAG 排序，orderFromDag）
  → CurriculumRepository::saveOutline() / rebuildFromKnowledge()
  → 【写入】curriculum_modules / curriculum_lessons / lesson_knowledge（映射）
  │
  ▼
ContentGenerationJob::start(subjectId)
  → ContentGenerationService::generateForSubject()
      → 按 days×minutes 预算截取近期课时 → generateOne()
      → 组装 LessonMaterial（知识点正文 + evidence + 前置/后继/兄弟节点）
      → 可选 enhancer->generateLesson()
      → composeSections() 生成固定 16 项章节
      → saveSections() → CurriculumValidator::checkLearnability()
      → 【写入】lesson_sections + lesson.status(ready/draft) + curriculum_generation_jobs
```

### 现实（生产运行）

| 检查项 | 结果 |
|---|---|
| `CurriculumGenerationJob` 在 CMakeLists 编入 app target | 是（第 89-90 行） |
| 生产代码实例化 `CurriculumGenerationJob` | **0 处**（仅 test_e12c/e12j） |
| 生产代码实例化 `ContentGenerationJob` | **0 处**（仅 test_e12d） |
| `generateForSubject()` 生产调用 | **0 处** |
| `CurriculumService::preview()` / `rebuildFromKnowledge()` 生产调用 | **0 处** |
| `main.cpp` 注入课程/内容服务到 `AppServices` | **无**（main.cpp:120-143 只有旧服务） |
| E12-J "真实端到端" 验收实际做法 | 测试 fixture 里 `addNode` + `CurriculumService::preview` + `rebuildFromKnowledge` + `generateForSubject` 直接构造课程并写章节 |

→ 直接命中任务书"只有测试代码才能触发的业务功能"与"测试代码直接插入课程章节"两条禁令。

---

## 3. 当前学习页面的数据来源

`StudySessionPage::loadLesson(lessonId)` → `LessonProgressService::loadSession()` → `CurriculumRepository`：

| 数据 | 来源表 | 普通用户路径下的状态 |
|---|---|---|
| 课时标题/预计分钟 | `curriculum_lessons` | **空表**（无人创建课时） |
| 16 项章节 | `lesson_sections` | **空表** → 页面报「该课时还没有生成教学内容（章节为空），请先生成课程内容」 |
| 进度/计时/位置 | `lesson_progress` | 无记录 |
| 笔记 | `lesson_notes` | 无记录 |
| 练习题 | `exercises` | 依赖章节，章节空则无法出题 |

章节为空时的 UI 只有一句错误文字提示，**没有生成状态、进度、失败原因或重试入口**；页面也没有任何"现在生成内容"的按钮。

---

## 4. 当前 AI 调用流程

| 环节 | LLM 是否参与（生产） | 证据 |
|---|---|---|
| 主题理解 / 查询计划 | ✅ 是（配置 Key 时） | `HomePage.cpp:794-809` → `DiscoveryPlanService::setEnhancer` |
| 资料校对 / 关键词抽取 | ✅ 是 | `AcquisitionPage.cpp:1215/1452/1985` |
| 知识点微课写回 | ✅ 是（打开任务时按需） | `LearningContentService::generateLesson` → `LlmConfigStore::makeEnhancer()` |
| 课程大纲规划（分阶段 A~E） | ❌ 生产 0 调用 | 只在 `CurriculumPlanner`（Job/测试路径） |
| **教学讲解/原理/示例/误区/自测生成** | ❌ **生产 0 调用** | `ContentGenerationService` 从未被实例化 |
| 练习题生成 | ❌ 纯规则 | `ExerciseService::generateForLesson` 从章节文本 `extractConcepts/extractStatements` |
| 内容质量验证 | ❌ 纯字数门槛 | `CurriculumValidator::checkLearnability` 只检查 4 项字数（原理≥80/示例≥40/自测≥20/目标≥20） |

**降级事实**：无 AI 时 `composeSections` 的 16 项里只有 Concept/Principle/Example/Pitfall/SelfCheck 有"资料摘录"兜底，其余 11 项是固定字符串模板（"学习步骤：1…2…3…"、"常见误区：只背结论…"等）。资料不足时直接产出「资料不足：暂无…正文或资料依据，无法形成核心原理」——**这是明确标注的空内容，不是伪造，但也不是可学习课程**。

---

## 5. 已实现但没有接入的功能

1. `CurriculumService` / `CurriculumPlanner` / `CurriculumValidator` / `CurriculumGenerationJob` —— 课程组织与 DAG 排序，生产未调用。
2. `ContentGenerationService` / `ContentGenerationJob` —— 16 项章节生成引擎，生产未调用。
3. `StudySessionPage` —— 16 章节导航 + 真实计时 + 笔记 + 断点续学 + 练习面板，UI 完备但普通用户不可达。
4. `ExerciseService` —— 6 种题型判分/错因/重学推荐，只在会话页内、依赖章节存在。
5. `LearningLoopService` / `MasteryService` / `ReviewService` / `AdaptivePlanService` —— 已装配进会话页/计划页，但因会话页不可达而空转。
6. LLM 分阶段端口 `planCurriculumOutline` / `refineModule` / `expandSubtopics` / `validateCurriculum` —— 生产无消费者。

---

## 6. 旧版与新版内容生成系统的关系

| 维度 | 旧系统（生产在用） | 新系统（E12-C/D，孤岛） |
|---|---|---|
| 服务对象 | `LearningContentService`（知识维度） | `ContentGenerationService`（课时维度） |
| 后台任务 | `LessonGenerationJob` | `ContentGenerationJob` / `CurriculumGenerationJob` |
| 写入表 | `knowledge_points.content` | `curriculum_lessons` / `lesson_sections` |
| 内容结构 | 标题/内容/示例（3 栏） | 固定 16 项章节 |
| 排课 | `DailyTask(knowledge_id)` | `DailyTask(lesson_id)` + 四类任务 |
| 消费页面 | TodayPage 三栏面板 | StudySessionPage |
| 桥梁 | 知识点是唯一桥梁 | 知识发现 → 课程构建这一步**在生产中不存在** |

两系统写入不同表，因此不会互相覆盖；但**没有编排层把它们串起来**：发现只产出知识点，无人把知识点组织成课时，也就无人生成章节。旧系统的"按需微课"只是给空正文知识点补一段文字，不能替代完整课程。

---

## 7. 当前最影响用户学习的具体问题（按严重度）

| 级别 | 问题 |
|---|---|
| **P0-1** | 课程/内容生成 Job 未接入生产 → 新体系全链路空转，用户创建主题后没有一节可学的课。 |
| **P0-2** | 普通用户路径只产出知识点树 + 任务标题清单；学习会话页不可达（无 lessonId）。 |
| **P0-3** | 教学内容是 16 项固定模板，领域差异仅体现在几个提示词；无 AI 时大量章节是占位说明，可学性门槛只是字数检查。 |
| **P1-4** | LLM 不参与生产教学内容生成；分阶段生成/验证端口闲置；无 AI 降级把模板当课程展示。 |
| **P1-5** | 任务状态不可见：无 Pending/Generating/Completed/Failed/NeedsRetry 状态展示，无失败原因、无重试入口、无重启后恢复。 |
| **P1-6** | 练习由规则从正文抽取，非围绕"本节课学习目标"设计；答案/解析质量完全依赖正文质量。 |
| **P2-7** | 课程组织 DAG 正确但只在测试生效；域外主题（signal-processing）降级评分全 0，无领域知识源。 |
| **P2-8** | 领域策略是关键词匹配 + 4 个模板动词，不是真正的分领域教学策略；未覆盖用户要求的 6 类领域。 |

---

## 8. 需要修改的文件清单（按批次规划）

### E12-R-B（P0 生产链路）
- `src/Presentation/main.cpp`：实例化课程/内容服务与 Job，注入 enhancer 到 `AppServices`。
- `src/Presentation/MainWindow.h/.cpp`：装配新服务、连接 Job 完成信号、创建课程后启动生成链、完成后刷新页面。
- `src/Presentation/pages/HomePage.cpp`：一步式发现完成后统一触发课程构建（经编排层，不直接碰 Repository）。
- `src/Presentation/pages/PlanPage.cpp` / `TodayPage.cpp`：排课前确保课程就绪；旧 `LessonGenerationJob` 降级为兼容路径。
- **新增** `src/Application/GenerationOrchestrator.h/.cpp`：唯一课程内容生产入口（知识点发现→课程组织→内容生成→计划），带状态机与幂等。
- `src/Infrastructure/CurriculumRepository.h/.cpp`：任务状态扩展（NeedsRetry/stage/progress/error_detail）。
- `src/Presentation/pages/StudySessionPage.cpp`：生成状态/进度/失败原因/重试入口/自动刷新。

### E12-R-C（教学内容引擎）
- `src/Application/ContentGenerationService.h/.cpp`：重构 `composeSections` 为分领域动态结构 + 分阶段 LLM + Schema 验证。
- `src/Domain/Llm.h`：新增"按知识点生成完整教案"与"内容质量验证"端口。
- `src/Infrastructure/OpenAiCompatibleEnhancer.h/.cpp`：对应 Prompt / JSON Schema / 输出校验。
- `src/Application/CurriculumValidator.cpp`：教学质量验证（不止字数）。
- 新增领域教学策略配置（resources/ 或 Domain），核心代码不硬编码主题。

### E12-R-D（课程组织与每日计划）
- `src/Application/StudyPlanService.cpp`：课程排课为默认路径，依赖 DAG，四类任务真实生成。
- `src/Application/CurriculumService.cpp` / `CurriculumPlanner.cpp`：模块组织、前置依赖、难度/理论实践比例。
- `src/Application/AdaptivePlanService.cpp`：调整原因化。

### E12-R-E（学习界面）
- `src/Presentation/pages/StudySessionPage.cpp/.h`、`src/Presentation/widgets/SectionCard.cpp/.h`：自然学习流程、组件化渲染、代码复制、进度恢复、生成状态页。

### E12-R-F（掌握度闭环）
- `src/Application/MasteryService.cpp` / `ReviewService.cpp` / `LearningLoopService.cpp`：6 级状态、薄弱识别、复习计划、原因展示。

### E12-R-G（真实验收）
- 新增 `src/tests/test_e12r_*.cpp`（真实 UI 端到端、三主题教学质量、无 AI、异常恢复）；`scripts/` 验收脚本；报告文档。

---

## 9. 数据库是否需要迁移

- **接线本身不需要新迁移**：v23~v27 已建齐 `curriculum_modules` / `curriculum_lessons` / `lesson_knowledge` / `lesson_sections` / `curriculum_generation_jobs` / `lesson_progress` / `lesson_notes` / `exercises` / `exercise_attempts` / `review_states` / `daily_summaries`，当前 schema v27。
- **建议 v28（可选但推荐）**：
  - `curriculum_generation_jobs` 增加 `stage`、`needs_retry` 状态、进度、错误详情字段（对应任务书四类任务状态）。
  - `lesson_sections` 增加 `teaching_module` / `is_optional` / `order_index`（支持动态教学结构，不再固定 16 项）。
  - `exercises` 增加 `objective_ref` / 题型细分（对应五类练习）。
- 迁移必须版本化，提供 preview/回滚，不破坏 v27 数据。

---

## 10. 修改 ↔ 验收标准映射

| 批次 | 对应验收标准 |
|---|---|
| E12-R-B | 任务书三：UI 创建课程→自动获得可学内容；状态 Pending/Generating/Completed/Failed/NeedsRetry；失败重试；关闭重开恢复；防重复；唯一生产链路 |
| E12-R-C | 任务书四/五：围绕知识点生成；9 类教学模块；分领域策略；分阶段 LLM；证据与降级 |
| E12-R-D | 任务书六/七/八：Subject→Module→Lesson→Unit→Content→Exercise；依赖顺序；真实每日课程 |
| E12-R-E | 任务书七：顶部/中间/底部布局；自然学习流程；进度恢复；代码复制 |
| E12-R-F | 任务书九：6 级掌握度、薄弱识别、复习计划、调整原因 |
| E12-R-G | 任务书十：场景 A~E 真实端到端与三主题教学质量 |

---

## 11. 待用户确认的开放决策

1. **唯一生成链路的实现方式**：是否同意新增 `GenerationOrchestrator` 作为唯一编排入口，并让旧 `LessonGenerationJob` 降级为"仅对无课程的旧主题按需补微课"的兼容角色？
2. **16 项固定章节**：是否允许改为按知识类型动态模块（会改变现有 UI 导航与部分测试断言）？
3. **v28 迁移**：是否同意本轮引入，还是尽量在 v27 表结构内完成接线？
4. **LLM 真实验证**：本机无 Key，AI 模式无法联网实测；是否接受报告如实标注"未执行"，还是用户提供测试 Key？
5. **域外降级**：signal-processing 无领域知识源，是否接受"明确标注不完整"而非硬编码凑分？
6. **教学策略覆盖**：用户要求 6 类领域（编程/数学/自然科学/理论人文/工程技术/实践技能），当前只有 4 类模板；是否全部纳入本轮？

---

> 审计完成，等待用户确认后再进入 E12-R-B；本轮未修改任何业务源码、schema，未发版。
