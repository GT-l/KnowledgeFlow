# E12-A：KnowledgeFlow 产品级重构 · 完整审计、架构差距分析与实施方案（待确认）

> 日期：2026-12-19
> 代码基线：`428b408`（v0.0.13 文档回填提交），版本 **0.0.13**，schema **v22**，本地全量门禁 55/55 套件、0 warning
> 范围：**仅 E12-A（审计 + 差距分析 + 实施方案）**。本批次只阅读真实源码与文档，不改任何业务代码、不改 schema、不发版。
> 依据：本报告全部结论均来自对 `src/` 全量代码的逐文件走读，凡与 README/PROJECT_PLAN/发版说明的"声称"不一致处，一律以代码为准并明确标注。
> 状态：**等待用户确认**。确认后方可进入 E12-B。

---

## 0. 一页结论（先看这里）

**一句话判断：当前 KnowledgeFlow 是一个"关键词 → 资料采集 → 知识点树 + 每日任务清单"的工具，不是"输入主题就能学会一门专业领域"的学习平台。目标闭环里最关键的 4 层——专业课程体系、真正的教学内容、可交互学习会话、掌握度→复习→自适应闭环——目前要么不存在，要么只有算法孤岛、没有被主流程接通。**

代码级证据支撑的 6 个硬事实：

| # | 硬事实 | 代码证据 |
|---|---|---|
| 1 | **没有"课程"这一层数据结构**。知识树节点 = 学习任务，没有 Module/Lesson/知识单元/教学章节的持久化实体。 | schema v1~v22 共 32 张表，`CREATE TABLE` 清单中无任何 curriculum/lesson 表（`Database.cpp:92-790`）；`daily_tasks.knowledge_id` 直接指向知识点（`Database.cpp:200`） |
| 2 | **QueryPlanner 是死代码**。它生产 `PlannedQuery`，但生产代码里没有任何消费者；首页用私有的 `planKeywords()` 替代。 | `grep -rn QueryPlanner src --include=*.cpp` 仅命中 `QueryPlanner.cpp` 自身与 `test_discovery_understanding.cpp`；`HomePage.cpp:67` 自定义 `planKeywords()`，`:533` 调用 |
| 3 | **领域知识结构靠 8 个手写领域包 + 12 个通用模板维度**，不是"从主题自动发现专业体系"。主题不在包里就退回通用模板。 | `resources/discovery/domain_profiles.json` 仅 8 个 pack（cpp/python/data-structures/operating-system/machine-learning/qt/neural-network/database）；`TopicUnderstandingService.cpp:340-370` 命中则用 pack、否则 `confidence=0.25` 且领域字段留空 |
| 4 | **计划排课不依赖知识依赖图**。`LearningPathBuilder`（DAG 拓扑）与 `StudyPlanService` 之间零调用关系；排课只按 importance/score/sort_order 排序后装箱。 | `PlanRepository.cpp` 的 `listConfirmedKnowledge` 用 `ORDER BY k.importance DESC, k.score DESC, k.sort_order ASC`；`grep -rn LearningPath src/Application/{StudyPlanService,AdaptivePlanService}.cpp` 无命中 |
| 5 | **每日任务只生成 `new` 一种**，`review`/`quiz` 类型虽在枚举里，但排课代码从不产出；用户完成靠手填分钟数点"完成"，没有真实学习会话。 | `StudyPlanService.cpp:322-333` 全部 `t.taskType = TaskType::New`；`TodayPage.cpp:709` `seconds = m_minutesSpin->value() * 60`，`:710` 直接 `completeTask` |
| 6 | **掌握度/复习/自适应的服务存在但没接进学习闭环**。答题只写 `question_records`，不更新掌握度、不触发复习；`ReviewService::enroll/grade`、`MasteryService::compute`、`AdaptivePlanService` 只在各自的页面/测试里被手动调用。 | `QuizService.cpp:324-365` `submitAnswer` 只 `m_repo.submitRecord`；`grep -rn 'review\.grade\|mastery.*compute' src/Presentation` 无命中；`ReviewService.cpp:144` enroll 仅自身调用 |

**因此，E12 不是"加功能"，而是补上缺失的 4 层 + 打通 3 处断链。** 好消息是：底层"采集—融合—候选—树—估时—DAG—SM-2—掌握度"的算法零件大多已实现且有测试，E12 的价值主要在于**重新编排这些零件并新增课程/教学/会话层**，而不是推倒重来。

---

## 第一部分：完整审计（阶段一）

### 1. 当前产品实际功能流程图（代码级）

```
用户主路径（首页一键式，HomePage.cpp:487-756）：
  输入主题
    → TopicUnderstandingService::analyze（规则领域包 + 可选 LLM 丰富关键词）
    → HomePage::planKeywords（私有函数：按 priority 截断到 12/24 个词）
    → 建 Subject（同名复用）+ DiscoveryTask + 1 个根 node + N 个 depth=1 关键词 node
    → KnowledgeDiscoveryJob（后台）→ KnowledgeDiscoveryEngine::runInternal
        → 逐 node：search(node.keyword) → SearchFusion 去重 → fetch 页
        → LLM 校对(proofreadResource) 或 规则抽取(KnowledgeCandidateExtractor)
        → 生成子节点（depth+1）→ 写 discovery_nodes + knowledge_points 候选
        → 直到 maxDepth/maxNodes/maxPages/maxQueries/maxRuntime/staleRounds
    → KnowledgeTreeBuilder::build（把 discovery_nodes 映射成 knowledge_points 父子树）
    → 自动 confirm 全部候选（无需人工确认）
    → 结果卡：显示"N 个知识点 / M 类来源" + 两个按钮
         ├─「查看知识体系」→ 跳 KnowledgePage
         └─「生成学习计划」→ 跳 PlanPage 并 generateForSubject

次要路径：
  网络采集页（AcquisitionPage.cpp）：主题理解/关键词计划/进度/树预览/覆盖度 五区，
    但同样的 understanding + 手工勾选，候选仍需人工确认（与首页一键式并存、重复实现）
  知识体系页：人工确认/改父级/合并/重新扩展；关系/依赖图/学习路径页各自独立
  计划页：生成计划/自适应预览应用/删除 → 「开始今天的学习」→ 今日页
  今日页：选任务 → LearningContentPanel 显示"标题/内容/示例" → 开始/完成/放弃
  组卷/考试/错题/统计/报告/设置：各自独立功能页
```

**断链点（ coded 事实）**：
- 首页一键式完全绕过 QueryPlanner、覆盖度评估、人工确认；`CoverageService` 的评估只在采集页/测试里出现。
- 从今日页"完成"一个任务后：不写掌握度、不 enroll 复习、不重排计划、不弹自测、不进入下一节。闭环在这里断掉。

### 2. 当前知识发现的真实数据流

```
TopicUnderstandingRequest(topic, language, sourceHints, llmEnhanced)
  → TopicUnderstandingService::analyze
      [1] DomainProfileStore::match(topic) ── 8 个手写 pack，命中 confidence=0.72
          未命中 → 领域字段留空、只用 12 个通用维度（definition/composition/classification/
          mechanism/process/tools/standards/advanced/practice/pitfalls/comparison/history）
      [2] dimensions = 通用维度 + pack 维度（同 key 覆盖）
      [3] sourceHints.categories 追加到 knowledgeTypes
      [4] 关键词扩展：根主题(User/verified) + pack 的 10 类字段 + 维度 seedKeywords
          + 来源结构派生 + (可选) LLM 的 enhanceTopic/suggestDimensions/suggestKeywords
      → TopicUnderstandingResult{ profile, dimensions, keywords[], warnings[] }

  → 【生产路径】HomePage::planKeywords：按 priority 排序、LLM 词留 2-8 配额、截断 12/24 个
  → 【死代码路径】QueryPlanner::plan → PlannedQuery[]（仅测试消费）

  → 每个关键词建一个 discovery node（depth=1），交给引擎
  → KnowledgeDiscoveryEngine::runInternal 主循环（每轮取 1 个 pending node，按 depth/priority 排序）：
      search(node.keyword, language, maxResults, providers)  ← 注意：直接用 node.keyword，不是 PlannedQuery.queryText
      → SearchFusion::fuse → 去重（url/hash/相似/别名）→ discovery_results
      → 逐页 fetch → HtmlContentParser 清洗正文
      → 若 LLM 可用且正文≥20字：proofreadResource → 2-5 条带正文/示例/误区/自测的知识点
          每条 → 新建子节点(depth+1, source='llm_proofread') + upsertCandidate(带正文)
        否则：KnowledgeCandidateExtractor::extract（规则：heading/link/term/text）
          → DiscoveredCandidate[] → 新建子节点 + 候选
      → 停止判定：MaxDepth / MaxNodes / MaxPages / MaxQueries / MaxRuntime / staleRounds
      → 每轮 learnedDigestLines 累计（最多 80 条）供后续 learn 提示（当前未真正用于递归规划）

  → KnowledgeTreeBuilder::build：discovery_nodes(parent 关系) → knowledge_points.parent_id
      无正文节点写占位简介"知识发现候选（任务主题：X）"，difficulty=1+depth、minutes=15+5*depth
  → HomePage 自动 confirm 全部 → 知识体系页可见
```

真实质量口径（来自发版说明实测，非夸大）：v0.0.12 真实智谱验收 C++ 21 节点/10 条带正文/4 条含示例、耗时约 230 秒；v0.0.13 C++ 19 节点/7 条带正文（373–802 字）、耗时约 223 秒。**即一次完整发现，几十个节点里只有个位数有实质教学内容，其余是占位节点**——这正是用户反馈"学不到东西"的根，也是 E12 必须解决的第一性问题。

### 3. 当前课程生成的真实数据流

**结论：不存在"课程生成"链路。** 系统里唯一接近"课程"的概念是"学习计划里的每日任务"，其生成路径如下：

```
PlanPage 用户填写：subject / startDate / days / dailyMinutes / reviewRatio / maxNewPerDay
  → StudyPlanService::generate(config)
      → PlanRepository::listConfirmedKnowledge（ ORDER BY importance DESC, score DESC, sort_order ASC ）
      → computeTasks：把知识点按 estimated_minutes 顺序装箱到各学习日
          dailyNewMinutes = dailyMinutes * (1 - reviewRatio)
          逐日塞入 pending[i]，装不下就标记 overloaded，剩余进 unscheduled
          ← 全程 taskType = New，没有 review/quiz 任务，没有前置依赖判断，没有阶段复习
      → createPlanWithTasks（事务落库）
      → 回执含 skippedCount / extendedDays / dailyMinutesNeeded（给 UI 提示调整时长）
```

- `LearningPathService`（B04 DAG + B07 掌握度 + B05 估时）能产出拓扑序快照，但**只服务"学习路径"页**，与排课零集成。
- `AdaptivePlanService`/`AdaptivePlanBuilder`（B08）能从答题/复习数据算 PlanDiff，但**只在计划页手动点"预览/应用"**时执行，且改的是 daily_tasks，不是课程结构。
- **没有任何"教学章节/讲解/示例/练习/自测/总结"的结构化内容实体**。最接近的是 `LearningContent`（标题/内容/示例 3 个字符串，见 `Domain/LearningContent.h:21-30`）和一次 LLM 调用拼出的"微课文本"（`formatLessonContent` 把 content/example/pitfalls/selfCheck 用换行拼成一个大字符串，写进 `knowledge_points.content`）。

### 4. 当前每日学习的真实数据流

```
今日页（TodayPage.cpp）：
  → 选主题/计划 → 列出当日 tasks（标题 + 预计时间/类型/状态）
  → 选中 task → showContentForTask：
      LearningContentService::forKnowledge → compose：
        正文 > 有效简介 > 公开资料摘要 > 证据 > 通用"学习要点"模板
      （若正文是旧版一句话简介/占位）→ LessonGenerationJob 后台 generateLesson
        → enhancer->generateLesson（一次 LLM，300-600 字，含示例/误区/自测）
        → KnowledgeRepository::applyGeneratedLesson 写回 content_origin=model_generated
        → 面板 showGenerating 进度态 → 完成自动刷新
  → 面板用 3 个 QLabel 显示：标题 / 内容 / 示例（LearningContentPanel.cpp）
  →「开始学习」→ LearningService::startTask（写 study_record + task=in_progress）
  → 学完用户手填分钟 →「完成」→ LearningService::completeTask（回填时长 + task=completed）

  没有：章节导航、暂停/恢复、笔记、重点标记、练习题提交、自测判分、答案解析交互、
       掌握度更新、复习入队、下一节引导、每日总结。
```

**关键缺陷**：`completeTask` 的 `durationSeconds` 是用户在 SpinBox 里填的估计值（`TodayPage.cpp:709`），不是真实计时；自测题的"参考答案"混在正文文本里直接可见（`formatLessonContent`），未提交就能看到答案，无法作为测评。

### 5. 当前 UI 导航和页面依赖关系

左侧栏 16 个一级导航（`MainWindow.cpp:552-578`，放在 QScrollArea 里以防 960×600 堆叠）：

| 组 | 入口 |
|---|---|
| 主 | 首页、学习主题 |
| 资料 | 资料导入、网络采集 |
| 知识 | 我的学习、知识体系、知识依赖图、学习路径 |
| 学习 | 学习计划、今日任务 |
| 测评 | 组卷测试、限时考试、错题本 |
| 数据 | 学习统计、学习报告、设置 |

依赖结构：`MainWindow::AppServices` 把所有 Application 服务注入各页（main.cpp:108-140）。主要跳转：
- 首页「生成知识体系」→ KnowledgePage；「生成学习计划」→ PlanPage.generateForSubject；「开始今天的学习」→ TodayPage.focusToday
- PlanPage「开始学习」→ TodayPage.focusPlan（经 MainWindow 转发）
- AcquisitionPage `candidatesReady` → KnowledgePage.focusSubject

问题：16 个平级入口里 10 个是"高级工具/管理页"（导入、采集、依赖图、路径、组卷、考试、错题、报告、统计、设置），普通学习路径被淹没；"开始学习"没有独立界面，只是 TodayPage + 一个内容面板。

---

## 第二部分：差距分析（阶段一 §2.6）

按用户"不能再出现"的 10 条逐条对照（✅已具备 / ⚠️部分 / ❌缺失）：

| 用户禁止项 | 现状 | 判定 |
|---|---|---|
| 输入关键词只得到几个相关定义 | LLM 校对能产出带正文节点，但一次发现仅个位数节点有正文，其余占位 | ⚠️ |
| 关键词之间缺少逻辑关系 | 有亲子树 + 9 类关系推理，但关系抽取只在独立页/测试跑，未参与课程编排 | ⚠️ |
| 只生成几层简单知识点，无法形成完整专业体系 | 8 个手写 pack + 通用模板，非 pack 主题无专业体系；LLM 只做关键词/维度建议，不做大纲规划 | ❌ |
| 知识树有名称但没有实际教学内容 | 大量占位节点，靠"打开任务时按需生成"补救 | ❌ |
| 每日任务只有几个标题和简单介绍 | 任务 = 知识点引用 + 估时，无课程/章节结构 | ❌ |
| 学习内容只有一段概述，没有完整讲解 | 微课文本 300-600 字算改进，但仍是单一文本域，不是结构化教学单元 | ⚠️ |
| 没有实际学习示例 | 有 example 字段，但示例多为文字，代码未做成可复制/可执行区 | ⚠️ |
| 没有独立学习界面 | 无 StudySessionPage；复用 TodayPage + 3-QLabel 面板 | ❌ |
| 用户必须在多个页面反复跳转 | 生成→计划→今日在 3 页，且"开始学习"仍停在今日页 | ❌ |
| 用户必须配置大量参数才能开始 | 首页一键式已简化，但计划页仍有 7 个参数、采集页更多 | ⚠️ |

按用户第三阶段"完整闭环"的 14 步，当前真正连通的只有 6 步（输入→理解→发现→树→计划→打开任务），断在"教学→练习→自测→评估→自适应→复习"。

---

## 第三部分：可复用 / 必须重构 / 架构调整

### 6. 现有功能可以复用的部分（不要推翻）

| 现有能力 | 文件 | E12 中的新角色 |
|---|---|---|
| 主题理解 + 领域包 + 可选 LLM 关键词丰富 | `TopicUnderstandingService`、`DomainProfileStore`、`domain_profiles.json` | 升级为"知识体系大纲规划"的输入，保留 pack 作为"专业基础框架"而非唯一来源 |
| 多来源检索 + 融合去重 + 异步可取消 + 断点续跑 | `ProviderRegistry`、`SearchFusion`、`KnowledgeDiscoveryEngine`、`DiscoveryRuntime`、`KnowledgeDiscoveryJob` | 作为"资料采集层"继续服务课程生成；分层递归的骨架已具备 |
| LLM 增强端口 + 智谱实现（校对/微课/关系建议） | `Domain/Llm.h`、`OpenAiCompatibleEnhancer`、`LlmConfigStore`、`NetworkProxy` | 扩展为分阶段教学生成器（大纲/细化/内容/审查），保留降级与 Key 本机存储 |
| 知识树 / 关系 / 依赖图 / 环检测 | `KnowledgeTreeBuilder`、`DiscoveryRelationInferrer`、`DependencyGraphBuilder` | 作为课程依赖 DAG 的数据源 |
| 估时 / SM-2 / 掌握度 / 自适应 / 组卷 | `EffortEstimator`、`Sm2Scheduler`、`MasteryCalculator`、`AdaptivePlanBuilder`、`QuizComposer` | 作为闭环算法零件接入课程与会话 |
| 备份/恢复/多主题隔离/迁移框架 | `BackupService`、`SubjectGuard`、`Database::runMigration` | 课程表纳入备份；新增 v23 迁移沿用既有机制 |

### 7. 必须重构的部分

1. **新增课程组织层（Subject→Module→Lesson→Knowledge Unit）**——目前完全缺失，是"树≠课程"的根因。
2. **重写主题理解：从"关键词扩展"升级为"知识体系大纲规划"**——分阶段 LLM 调用（大纲→一级细化→二级扩展→完整性审查→补缺），领域包降为框架输入之一；必须有 `KnowledgeCurriculumValidator` 与缺口清单。
3. **打通 QueryPlanner 或删除它**——它是死代码；课程生成应使用规划后的带维度/意图查询，而不是裸 node.keyword。
4. **教学内容结构化**——把"一个大字符串"拆成 lesson_sections（学习目标/原理/示例/误区/练习/自测/总结），分领域模板（编程/数学/理论/工程）。
5. **新增独立沉浸式学习会话**——StudySessionPage，隐藏侧栏、章节导航、进度、笔记、练习/自测交互与解析。
6. **重做每日计划**——以课程课时为排课单位，三类任务（new/practice/quiz/review）都排，纳入复习预算与阶段测试。
7. **打通学习闭环**——答题→掌握度→复习入队→自适应→每日总结，把散落的服务串成一条主流程。
8. **信息架构简化**——6 个主导航 + 高级工具二级入口；首页成为"继续学习"工作区。

### 8. 架构是否需要调整（用户要求：解释原因/影响/迁移成本/兼容方案）

**结论：需要一次"增量式架构调整"，分层原则不变（Presentation→Application→Domain，Infrastructure 实现端口），但要新增一个横切主流程的编排层。**

- **原因**：现有 Application 层是"每个功能一个 Service"，没有"学习流程编排者"。首页把理解/计划/任务/树构建全写在 Widget 回调里（`HomePage.cpp:487-756`），课程生成若要复用会被迫继续堆在 UI 层，违反 `ARCHITECTURE.md` §1"业务规则不散落在页面回调中"。
- **影响范围**：新增 `Application/CurriculumService`（课程体系构建/大纲/内容生成编排）与 `Application/StudySessionService`（会话/练习/自测/掌握度/复习编排），把首页的责任收敛为"发起 + 展示"。现有 Service 基本不动，只加调用点。
- **迁移成本**：中。主要是新增 2~3 个 Application 服务 + 1 个 Validator + v23 schema 迁移 + 1 个新页面；不改动现有 8 个 pack 的数据格式，不重写采集引擎。
- **兼容方案**：① 课程表与旧 knowledge_points 并存，旧主题仍走"知识树→任务"老路径，新主题走"课程"路径，按 subject 标记渐进迁移；② schema 只 `CREATE TABLE IF NOT EXISTS` + `ALTER ADD COLUMN`，不动旧列（沿用 v20-v22 口径）；③ 老 v22 数据目录可直接打开，无破坏性迁移；④ 保留 16 页导航 objectName 与信号契约，旧 UI 测试不回归；⑤ LLM 默认关闭策略不变，无 Key 时课程用规则/资料降级并明确标记"资料不足"。

---

## 第四部分：数据架构变更（阶段一 §2.9）

### 9. 需新增的数据结构与数据库字段（schema v23）

复用优先：不新建与现有表重复的库。`knowledge_points` 继续作为"知识单元"的落地实体（课程的知识点引用它），`knowledge_relations` 继续作为依赖边来源，`questions` 作为题库，`study_records` 作为学习记录。新增 **7 张表 + 3 个字段**（均为 `IF NOT EXISTS` / `ADD COLUMN`，保留旧数据）：

| 新表 | 关键字段 | 用途 |
|---|---|---|
| `curriculum_modules` | id, subject_id, title, description, order_index, learning_goal, source(llm/rule/user), version, created_at | 课程模块（对应一级分类） |
| `curriculum_lessons` | id, module_id, subject_id, title, order_index, goals_json, estimated_minutes, difficulty, prerequisite_lesson_ids_json, status(draft/ready/generating/failed), content_version, user_modified | 课时（一节课），含前置课时、生成状态、用户修改保护 |
| `lesson_knowledge_mapping` | id, lesson_id, knowledge_id, is_core_goal, teaching_role(primary/related), sort_order | 知识点→课时映射（主教学归属唯一） |
| `lesson_sections` | id, lesson_id, section_type(objective/why/principle/steps/example/example_walkthrough/pitfall/relation/practice/self_check/summary/further/source), content, order_index, domain_template, evidence_json, origin | 结构化教学章节（替代"一个大字符串"） |
| `lesson_exercises` | id, lesson_id, knowledge_id, question_type(single/multiple/judge/blank/short_answer/coding), stem, options_json, answer_json, explanation, wrong_reason, difficulty, source(generated/user/verified) | 课时练习/自测题（支持简答、编程题） |
| `lesson_progress` | id, lesson_id, subject_id, status(unvisited/learning/completed/verified/mastered/needs_review), started_at, last_position, accumulated_seconds, completed_at, mastery_score | 课时级真实进度与耗时（累计计时，非手填） |
| `lesson_notes` | id, lesson_id, knowledge_id, section_id, content, is_key_point, created_at, updated_at | 笔记/重点标记 |
| `curriculum_generation_jobs` | id, subject_id, stage(outline/refine/content/validate/gap_fill), status, retry_count, payload_json, error_message, created_at | 分阶段生成任务缓存 + 断点恢复 |

字段追加：`knowledge_points.curriculum_version`（知识体系的课程版本）、`daily_tasks.lesson_id`（任务指向真实课时，兼容 NULL）、`daily_tasks.task_type` 扩展枚举值 `practice/summary`（CHECK 同步迁移）。

约束与迁移：事务内逐级执行、失败回滚；`BackupService::coreTables()` 追加 8 张表；新增迁移测试 v22→v23 与回滚验证；所有新表 `subject_id` 外键 `ON DELETE CASCADE`，遵守 C00 主题隔离与 SubjectGuard。

---

## 第五部分：完整实施计划（阶段一 §2.10）

批次纪律沿用项目现有规则：每批 ①读码 ②实施计划 ③明确文件 ④真实代码 ⑤测试 ⑥编译+门禁 ⑦回归 ⑧文档 ⑨验收报告 ⑩**等用户确认再进下一批**。版本在 E12 全部批次完成后统一从 0.0.13 升版（E12-J 发版），中途不提前打 tag。

| 批次 | 目标 | 关键交付（新增/修改文件） | 验收要点 |
|---|---|---|---|
| **E12-B** | 专业知识体系发现与质量验证升级 | 新增 `Application/CurriculumPlanner`、`Infrastructure/CurriculumValidator`；扩展 `Domain/Llm.h`（大纲/细化/审查端口）、`OpenAiCompatibleEnhancer`（分阶段提示词）；`TopicUnderstandingService` 升级；`domain_profiles.json` pack 保留为框架输入；v23 前 3 张表（modules/lessons/mapping） | 输入 C++/Python/机器学习 → 产出大纲 + 缺口清单；pack 不写死在算法里；无 LLM 降级可见 |
| **E12-C** | 知识体系→课程模块自动组织 | `CurriculumService`（树→Module/Lesson、知识点映射、依赖 DAG、环检测）；接入 `DependencyGraphBuilder`；`LessonGenerationJob` 扩展为批量预生成 | 三级结构入库；每知识点有主教学归属；学习顺序基于 DAG 且可解释 |
| **E12-D** | 课程内容结构与微课生成引擎 | `lesson_sections` 结构化内容；分领域教学模板（编程/数学/理论/工程）；`ContentGenerationService`；预生成最近 3-7 天 + 后台续生成 + 缓存；`curriculum_generation_jobs` | 每节有 16 项教学结构；示例代码可复制；断点恢复；不重复请求 |
| **E12-E** | 每日课程编排与智能计划 | 重构 `StudyPlanService` 以 lesson 为单位排课；四类任务（new/practice/quiz/review）；复习与测试计入预算；简化参数（主题+时长+周期） | 30 天模拟：依赖顺序、时长分配、阶段复习、未完成顺延、修改留痕 |
| **E12-F** | 独立沉浸式学习界面 | 新增 `Presentation/pages/StudySessionPage.{h,cpp}` + widgets（概念卡/代码区/公式区/步骤/对比表/自测卡）；`MainWindow` 加会话导航与"隐藏侧栏"态；`LessonProgress` 真实计时 | 从首页/今日「开始学习」直达；章节导航/进度/笔记/暂停恢复；低分辨率与长文本代码验证 |
| **E12-G** | 练习、自测与结果反馈 | `lesson_exercises` + `ExerciseService`（判定/解析/错因/针对性重学推荐）；题型扩到简答/编程；自测默认不显示答案 | 六种题型；答错给针对性解释 + 推荐重学知识点 |
| **E12-H** | 掌握度、复习与自适应闭环 | 串接 `MasteryService`/`ReviewService`/`AdaptivePlanService`/`PacingService`；课后自动 enroll、答题自动更新掌握度、自适应重排、每日总结；掌握状态 6 级 | 闭环可解释；完成≠掌握；连续答错/超时/长期未复习各有正确处理 |
| **E12-I** | 主界面信息架构与整体 UI 简化 | 6 主导航 + 高级工具二级区；首页改为"继续学习"工作区；`MyLearningPage`/课程页重构；Theme/UiKit 统一 | 普通用户 3 步内开始学习；高级功能不丢、下沉二级 |
| **E12-J** | 全流程集成、回归与真实使用验收 | 全量门禁 55+ 套件、CI 三车道；场景 A-F 真实验收（C++/Python/ML/学习/30天/UI）；召回率/准确率/分类与父子关系统计；发版 v0.1.0 | 交付"真能学会一门领域"的软件；发布说明与文档回填 |

### 必须执行的真实场景（E12-J 逐条跑，禁止假数据）
- **A** C++：覆盖人工基准树 12 类，统计召回/精确/分类/父子准确率，不以节点数论成败。
- **B** Python：独立领域分类，不复用 C++ 结构。
- **C** 机器学习：数学基础→统计→监督/无监督→特征→训练→评估→算法→深度学习→优化→项目的合理顺序。
- **D** 开始学习：输入 C++→生成课程→首页显示今日→点击直达独立界面→讲解/代码/解析/练习/自测/判分→完成计时→更新掌握度→排复习，全程不手动跳页。
- **E** 长期 30 天：依赖顺序、时间分配、阶段复习、测试影响计划、薄弱加练、掌握减量、顺延、修改留痕。
- **F** 界面体验：首次启动/新建/生成/学习/中断续学/查看体系/改计划/统计/多主题切换/低分辨率/长文代码/生成失败/断网/无 LLM。

### 风险与需用户拍板的决策（确认 E12-B 前一并答复）
1. **LLM 定位**：需求要求"充分利用智谱"，而项目铁律是"默认关闭/不依赖 LLM"。建议：**LLM 增强仍默认关闭，但一旦用户配置 Key，课程大纲/内容/审查走分阶段 LLM；无 Key 用规则+资料降级并明确标记资料不足**。是否接受？
2. **课程包策略**：C++/Python/ML 可继续用手写 pack 作"专业框架种子"，但通用主题靠 LLM 大纲规划。是否允许 pack 从 8 个逐步扩充（E12-B 增补更多专业 pack）？
3. **旧数据处理**：v22 老主题是否要"一键升级为课程"（我建议提供按钮、不自动迁移，避免破坏用户已改内容）？
4. **版本与发版**：E12 跨 10 批，建议中途只 push 不发版，E12-J 统一发 **v0.1.0**（从 0.0.13 跳升，体现产品级升级）。是否同意？
5. **本次确认范围**：请先只确认 E12-A 报告本身；E12-B 需在你回复上述 1-4 后另起确认。

---

## 交付与验证（E12-A 本批）

- 本批**未修改任何业务源码、未改 schema、未发版**；仅新增本报告 `docs/E12_A_AUDIT_PLAN.md`。
- 审计方法：逐文件走读 `src/Domain`、`src/Application`、`src/Infrastructure`、`src/Presentation`（约 30,000+ 行实现）及 `resources/discovery/domain_profiles.json`；对关键结论用 `grep` 交叉验证调用点（如 QueryPlanner 死代码、LearningPath 与排课零集成）。
- 未执行：编译与测试（本批无代码改动，无需门禁；E12-B 起每批执行 `bash scripts/run_tests.sh` 全量门禁）。
- 下一批：**E12-B**（待确认 + 上述决策答复）。
