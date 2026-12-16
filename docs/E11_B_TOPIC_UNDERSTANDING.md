# E11-B 验收记录：主题理解、专业关键词扩展与查询规划（领域包数据 + 语义增强端口）

> 日期：2026-12-16
> 代码基线：`a151bfa`（E11-A 验收提交）；版本仍 **0.0.4**（D-E11-7，不提前改版本、不打 tag、不发 Release）
> 依据：`docs/E11_MASTER_PLAN.md`（用户确认的 D-E11-1 ~ D-E11-9，尤其 D-E11-4 领域包数据驱动）、`docs/E11_A_AUDIT_PLAN.md` §7 下一步
> 范围：**仅 E11-B**（主题理解、专业关键词扩展、查询规划、领域包数据、LLM 语义增强端口与 Null 实现）
> 状态：**本地 + CI 双验收通过**（45/45 套件、0 warning、656 项用例、`build-e11b`；4/4 变异测试被捕获；CI run `49726039935`（head `98753a0`，2026-12-16T05:23:29Z ~ 05:32:16Z）三车道（macOS arm64 / macOS Intel x64 / Windows x64）全 success、release skipped（非 tag，版本保持 0.0.4））

---

## 1. 本批交付内容

| 交付 | 文件 | 说明 |
|---|---|---|
| 领域值对象扩展 | `src/Domain/Discovery.h`（修改，新增 388 行起的 E11-B 区段） | `KeywordRelationKind`（root/synonym/broader/narrower/sibling/related/subtopic）+ `KeywordValidationStatus`（unverified/verified/failed）+ `KeywordSource`（template/domain-pack/source-structure/user/llm）+ 字符串/中文标签映射；`QueryTemplate` / `DiscoveryDimension` / `DomainProfile` / `TopicProfile` / `ExpandedKeyword` / `DiscoveryConfig` / `SourceStructureHints` / `TopicUnderstandingRequest` / `TopicUnderstandingResult` / `QueryProviderTarget` / `PlannedQuery`。保留 E11-A 全部 7 组枚举与 5 表记录结构不动 |
| 领域包数据 | `resources/discovery/domain_profiles.json`（新增） | schema `kf.discovery.domain-profiles` version `"1"`：通用 12 维度模板（49 条中/英查询模板）+ 8 个测试领域包（C++ / Python / 数据结构 / 操作系统 / 机器学习 / Qt / 神经网络 / 数据库）；每包含画像字段、领域维度（含 `root` 标记、`knowledgeType`、`queryTemplates`、`keywords`）与 13 类语义词表。共 614 个领域包词（其中维度种子词 375 + 画像字段词 239） |
| 资源嵌入 | `resources/kf_resources.qrc`（新增）+ `CMakeLists.txt`（`CMAKE_AUTORCC` + `kf_core` 增 `resources/kf_resources.qrc`） | 编译进可执行文件的 Qt 资源 `:/discovery/domain_profiles.json`；不依赖运行目录 |
| 领域包存储 | `src/Infrastructure/DomainProfileStore.h/.cpp`（新增） | 读取内置资源 + 可选用户覆盖文件 `<AppPaths::dataDir()>/discovery/domain_profiles.json`（同 id 覆盖内置、新 id 追加，用户文件的 generic 维度也可覆盖）；通用边界匹配 `match(topic)`；损坏用户文件只记 warning、内置数据仍可用；内置资源缺失/解析失败记 `loadError` |
| 主题理解与关键词扩展 | `src/Application/TopicUnderstandingService.h/.cpp`（新增） | 规则 + 领域包 + 来源结构线索 → `TopicProfile` + `DiscoveryDimension` 列表 + 去重后的 `ExpandedKeyword` 列表（带来源/原因/优先级/与主题关系/验证状态/推荐查询） |
| 查询规划 | `src/Application/QueryPlanner.h/.cpp`（新增） | 按「维度模板 × 意图 × 语言 × 来源」生成 `PlannedQuery`；根主题查询、关键词推荐查询、同语言维度模板；语言能力过滤、来源内去重、每关键词预算与来源均衡、确定性排序 |
| LLM 语义增强端口 | `src/Domain/Llm.h`（新增） | `LlmConfig`、`SemanticNodeRef`、`SemanticRelationSuggestion`、纯虚接口 `ISemanticEnhancer`（`available/name/enhanceTopic/suggestDimensions/suggestKeywords/summarize/suggestRelations`）；注释声明 Key 仅环境变量、默认关闭、真实 OpenAI 兼容客户端留 E11-H |
| 空实现 | `src/Infrastructure/NullSemanticEnhancer.h/.cpp`（新增） | `available()==false`、`name()=="null"`；所有方法先清空输出再返回 `AppError(LlmUnavailable, 说明)`；null 输出参数返回 `InvalidArgument` |
| 测试 | `src/tests/test_discovery_understanding.cpp`（新增，17 个槽 / Qt Test 计 19 项）、`CMakeLists.txt`（新增 `kf_discovery_understanding_tests` 与 CTest `kf_discovery_understanding`） | 套件 44 → **45** |

**明确未改动**：`Presentation/` 全部文件（16 页导航与控件 objectName 不变）、`AcquisitionService`、`WikipediaSearchProvider`、`DiscoveryRepository`、`Database`（**schema 仍 v20，无迁移**）、现有表结构与数据、`CMakeLists.txt` 的 `project VERSION 0.0.4`、tag / Release。**未写任何真实 LLM 客户端代码**（仅端口 + Null 实现）。

---

## 2. 领域包数据（`resources/discovery/domain_profiles.json`）

### 2.1 通用维度（12 项，所有主题可用）

| key | 中文名 | 权重 | 模板数（中/英） |
|---|---|---|---|
| `definition` | 定义 | 1.2 | 5 |
| `composition` | 组成 | 1.0 | 4 |
| `classification` | 分类 | 1.0 | 4 |
| `mechanism` | 原理 | 1.15 | 5 |
| `process` | 流程 | 0.95 | 4 |
| `tools` | 工具 | 0.9 | 4 |
| `standards` | 标准与规范 | 0.85 | 4 |
| `advanced` | 进阶 | 0.9 | 4 |
| `practice` | 实践 | 0.95 | 4 |
| `pitfalls` | 常见误区 | 0.8 | 4 |
| `comparison` | 对比 | 0.8 | 3 |
| `history` | 历史 | 0.6 | 4 |

模板占位符：`{keyword}`、`{keyword_en}`、`{topic}`、`{topic_en}`、`{dimension}`；缺值或残留 `{`/`}` 的模板整条丢弃，不产半成品查询。

### 2.2 八个领域包（内置测试数据）

| id | 名称 | 领域/方向 | 维度数 | 维度 seed 词 | 画像字段词 |
|---|---|---|---|---|---|
| `cpp` | C++ | 计算机科学 / 程序设计语言 / C++ 与系统级编程 | 7（memory/templates/stl/oop/concurrency/compile/modern） | 51 | 32 |
| `python` | Python | 计算机科学 / 程序设计语言 / Python 编程与生态 | 8（syntax/data/oop/modules/concurrency/testing/performance/engineering） | 51 | 30 |
| `data-structures` | 数据结构 | 计算机科学 / 算法与数据结构 / 线性结构、树、图与算法分析 | 8（linear/tree/graph/hash/sort/search/complexity/advanced） | 49 | 31 |
| `operating-system` | 操作系统 | 计算机科学 / 计算机系统 / 操作系统原理与实现 | 8（process/scheduling/sync/memory/filesystem/io/virtualization/security） | 45 | 28 |
| `machine-learning` | 机器学习 | 人工智能 / 机器学习 / 监督/无监督学习与模型评估 | 7（supervised/unsupervised/optimization/evaluation/feature/deep/practice） | 43 | 28 |
| `qt` | Qt | 软件开发 / 桌面应用框架 / Qt C++ 与 Qt Quick 应用开发 | 8（core/widgets/qml/modelview/network/threads/build/testing） | 44 | 29 |
| `neural-network` | 神经网络 | 人工智能 / 深度学习 / 神经网络结构与训练 | 8（basics/architecture/training/regularization/optimizer/frameworks/applications/theory） | 43 | 29 |
| `database` | 数据库 | 计算机科学 / 数据库系统 / 关系数据库、事务与存储引擎 | 8（relational/sql/index/transaction/storage/optimization/nosql/distributed） | 49 | 32 |

每个包包含：`primaryDomain` / `direction` / `specificField` / `aliases` / `knowledgeTypes` / `relatedFields` / `synonyms` / `englishNames` / `abbreviations` / `broader` / `narrower` / `adjacent` / `basics` / `advanced` / `practical` / `confusable` / `dimensions`（含 `seedKeywords` 与 `queryTemplates`）；每个维度含 `key/name/description/weight/knowledgeType/root/appliesToRoot`（JSON 字段名为 `root`，`false` 表示不参与根主题查询）。

> 业务代码（`TopicUnderstandingService` / `QueryPlanner` / `DomainProfileStore`）中**没有任何具体领域分支**；8 个主题只是内置测试数据，用户可在数据目录放同名文件覆盖或追加新包。

---

## 3. 主题理解与关键词扩展（`TopicUnderstandingService`）

### 3.1 输入与输出

- 输入 `TopicUnderstandingRequest{topic, language, sourceHints, llmEnhanced}`；`sourceHints{sourceCategories, sectionTitles, relatedTerms, suggestionTerms}` 可空。
- 输出 `TopicUnderstandingResult{profile, dimensions, keywords, warnings}`。
- `analyze()`：`out == nullptr` 或 `topic` 空白 → `InvalidArgument`（同时清空输出）。

### 3.2 规则流程（不依赖网络）

1. `DomainProfileStore::match(topic)`：主题归一后在 `id / name / aliases / englishNames` 上做通用边界匹配（全等 300+长度、前缀 200+长度、边界子串 100+长度，ASCII 词边界防止 `C` 误中 `C++`、`Qt` 误中 `QThread` 类片段）。命中填充 `TopicProfile` 语义字段并置 `confidence = 0.72`；未命中字段全部留空、`confidence = 0.25`，**不编造画像**、回退通用 12 维度。
2. 维度集合：通用 12 维度 → 领域包同 `key` 维度合并（覆盖名称/描述/权重/模板/种子词，`origin = "domain-pack"`）→ 新 `key` 追加并继承通用模板；`sourceHints.sourceCategories` 去重追加进 `profile.knowledgeTypes`。
3. 根主题关键词：`keyword = topic`、`source = User`、`relation = Root`、`validation = Verified`、`priority = 1.0`、`dimension = "core"`、`reason = "根主题（用户输入）"`。
4. 领域包画像字段词：`synonyms / abbreviations / englishNames → Synonym`（definition）、`broader → Broader`（classification）、`narrower → Narrower`（classification）、`adjacent → Sibling`（comparison）、`basics → Subtopic`（definition）、`advanced → Subtopic`（advanced）、`practical → Subtopic`（practice）、`confusable → Related`（comparison）；`source = DomainPack`、`validation = Unverified`。
5. 领域包维度种子词：`Subtopic`、`source = DomainPack`、`validation = Unverified`、`reason = "领域包维度示例词：<维度名>"`。
6. 来源结构线索：
   - `sectionTitles` → 若与现有维度同名则复用该维度，否则新建 `source-<归一化标题>` 维度（`origin = "source-derived"`、`appliesToRoot = false`、沿用 definition 模板）；关键词 `Subtopic`、`source = SourceStructure`、`validation = Unverified`；
   - `relatedTerms` → 归入维度 `source-related`（名称「来源关联术语」），`Related`、`Unverified`，`reason` 明示「未验证与主题的相关性」；
   - `suggestionTerms` → 归入维度 `source-suggestion`（名称「来源搜索建议」），`Related`、`Unverified`。
7. 去重：按 `normalizedKey`（`TermNormalizer::normalize(text, false)`，大小写/全半角/空白归一）去重，同键保留更高优先级者（相同时保留先入者）；总上限 **160**，达到上限后追加一条 warning，后续候选忽略。
8. 优先级公式：`priority = round3(clamp(0.05, 0.95, 0.85 × relationFactor × sourceFactor × dimFactor))`；`relationFactor`：Root/Synonym 1.0 / Subtopic 0.92 / Narrower 0.88 / Broader 0.8 / Sibling 0.72 / Related 0.62；`sourceFactor`：DomainPack 与 User 1.0 / SourceStructure 0.85 / Template 0.75 / Llm 0.55；`dimFactor = clamp(0.6, 1.1, dimWeight / 1.2)`。
9. 推荐查询：按关键词语言与所属维度取首条同语言模板渲染；无可用模板时退化为关键词文本；`algorithmVersion = "e11-topic-v1"`、`generatedBy = "rule-v1"`（未启用 LLM 时）。

### 3.3 可选 LLM 增强（默认关闭）

- 仅当 `request.llmEnhanced == true` 且注入的 `ISemanticEnhancer::available() == true` 才调用；未注入或 `available() == false` 只记 warning「LLM 增强未启用（未配置），已使用规则结果」，直接返回规则结果。
- 可用时依次：`enhanceTopic`（只补空字段，不覆盖规则/领域包已有值）→ `suggestDimensions`（跳过已有 key；新维度 `origin = "llm"`、`appliesToRoot = false`、空模板补通用模板）→ `suggestKeywords`（强制 `source = Llm`、非 Root、`validation = Unverified`、`priority ≤ 0.5`、`reason` 带「LLM 建议（未验证）」前缀；空 dimension 归入自动新建的 `llm` 维度）。
- 任一阶段返回错误 → 记录对应 warning 并保留此前已有结果，不中断；成功应用后 `generatedBy = "llm+rule-v1"`、`confidence = min(0.95, confidence + 0.08)`。
- 所有 LLM 词一律 `unverified`、优先级被上限压低；LLM 不影响已生成规则关键词的验证状态。

### 3.4 语义关系与知识树父子分离

- `KeywordRelationKind` 只描述「关键词与根主题的语义关系」，与知识树父子（`parent_id`）无关；`ExpandedKeyword` 不携带任何树父子字段。
- 并列（sibling）、相关（related）、上位/下位（broader/narrower）均不等于「树父子」；E11-F 建树时只有目录/包含/分类等显式关系才挂父子（本批不改 `KnowledgeRepository` / `Relation.h`）。

---

## 4. 查询规划（`QueryPlanner`）

`plan(understanding, targets, config, outPlan)`：

- 参数校验：`outPlan == nullptr`、topic 为空、`maxQueriesPerNode <= 0` → `InvalidArgument`（`outPlan` 先清空）。
- 来源：`targets` 中 `keywordSearch == true` 的条目参与；`targets` 非空但全部 `keywordSearch == false` → 返回 ok 且计划为空；`targets` 为空 → 使用一个虚拟默认来源（`keywordSearch = true`、`credibility = 0.5`）。
- 根主题（归一化后与 topic 相同或 `relationToRoot == Root`）：
  - 原始查询 `queryText = topic`（主题语言；非中文主题额外追加同文本 zh 查询）；`dimension = "core"`、`intent = "topic"`、`reason = "根主题查询"`；
  - 所有 `appliesToRoot == true` 的维度模板：按模板语言渲染，中文模板用 `keyword = topic`、`{topic} = topic`；英文模板要求存在非中文英文名，`{keyword} = {topic} = {topic_en}`，否则跳过；
  - 若结果中缺少根主题关键词，自动补一个 Root 关键词参与规划。
- 非根关键词：
  - `recommendedQuery`（若存在）：`intent = "recommended"`、`reason = "关键词推荐查询"`、优先级 `kwPriority × 0.9`；
  - 所属维度的同语言模板：英文关键词仍需英文主题名；中文关键词用自身文本渲染；`reason = "维度模板：<维度名>"`。
- 模板优先级：`clamp(0.01, 0.99, kwPriority × (0.6 + 0.25 × dimNorm + 0.15 × tplNorm))`，其中 `dimNorm = clamp(0.2, 1.1, dimWeight/1.3)`、`tplNorm = clamp(0.2, 1.0, tplWeight/1.2)`。
- 来源过滤与展开：来源 `languages` 为空表示接受任意语言，否则只保留语言匹配的候选；`priority = clamp(0.01, 0.99, localP × (0.9 + 0.1 × credibility))`；`reason` 为来源 id 非空时 `<本地原因> → <providerId>`；`sourceType` 取自来源目标。
- 去重：同来源（`providerId | normalizedQuery`）只保留高优先级者。
- 每关键词预算：`budget = clamp(1, maxQueriesPerNode, 100)`；按优先级降序选取，同优先级优先当前已选条数更少的来源，再按 `providerId → normalizedQuery → 原始顺序` 打破平局。
- 全局排序：`priority 降序 → providerId 升序 → normalizedQuery 升序 → normalizedKeyword 升序 → dimension 升序`，同输入完全确定性可复现。

---

## 5. 测试与验收

### 5.1 新增套件 `kf_discovery_understanding`（17 个测试槽 / Qt Test 计 19 项）

1. `genericTemplatesAndEightDomainPacksAreLoaded`：内置资源加载成功、版本 `1`、12 通用维度 key/名称/权重/来源、8 个领域包 id 齐全、每包维度与模板非空、无 warning。
2. `eightTopicsMatchExpectedDomainPacksWithoutCrossTopicConfusion`：C++/Python/数据结构/操作系统/机器学习/Qt/神经网络/数据库 8 个主题（含别名/中英混写样本）各自命中预期包且不串包；C#、C、量子力学、空主题不误命中。
3. `unmatchedTopicFallsBackToGenericDimensionsWithoutFabricatingProfile`：未匹配主题只保留通用维度、画像字段为空、置信度 0.25，不编造领域/方向。
4. `cppProfileContainsSemanticFieldsAndMetadata`：C++ 画像领域/方向/知识类型/同义词/英文名/缩写/上下位/相邻/基础进阶实践/易混淆字段与验证状态、优先级、原因完整。
5. `keywordPlanCoversMultipleDimensionsRelationsAndMetadata`：关键词覆盖多个维度与多种关系（Root/Synonym/Broader/Narrower/Sibling/Related/Subtopic）；未验证词标 `unverified`；根主题标 `verified`；来源/原因/优先级/维度/知识类型字段齐全。
6. `keywordDeduplicationNormalizesCaseWidthAndSpaces`：大小写、全半角、多空白归一后同键只保留一条且保留高优先级者。
7. `sourceStructureHintsDeriveDimensionsAndUnverifiedKeywords`：来源分类并入知识类型；章节标题复用/新建维度；关联术语与搜索建议归入独立维度且全部 `unverified`、未验证原因明示。
8. `relationAndValidationMappingsAreDistinctFromTreeParentChild`：枚举字符串/中文标签映射完整；同义/上下位/并列/相关与「根/子主题」互不混用，且 `ExpandedKeyword` 无树父子字段。
9. `nullSemanticEnhancerReturnsUnavailableAndClearsOutputs`：`NullSemanticEnhancer` `available()==false`、`name()=="null"`；各方法返回 `LlmUnavailable` 且预置输出被清空；空输出指针返回 `InvalidArgument`。
10. `nullEnhancerCanBeInjectedAndOptOutSkipsEnhancer`：注入 Null 且未启用时调用 0 次、结果与不注入一致；请求启用但不可用时记 warning「未启用」且回退规则结果。
11. `llmSuggestionsAreMarkedUnverifiedAndFailuresFallBack`：注入 Fake 增强器验证成功应用路径（补空字段、追加维度/关键词均强制 `Llm/Unverified`、优先级上限、`generatedBy = "llm+rule-v1"`、置信度 +0.08）与失败回退路径（各阶段报错记 warning、保留规则结果）。
12. `domainProfileStoreUserFileOverridesAndExtends`：用户文件覆盖内置 Qt 包维度、新增量子包与通用维度；无效包（缺 id）跳过并记 warning；损坏用户文件回落内置并记 warning；默认路径为 `<AppPaths::dataDir()>/discovery/domain_profiles.json`。
13. `queryPlannerGeneratesMultiDimensionQueriesWithinBudget`：根主题与多个关键词在多维度下生成查询，每条查询带关键词/维度/语言/意图/来源/原因/优先级；每关键词条数不超过预算；根主题含原始查询与维度模板。
14. `queryPlannerAdaptsToProviderLanguagesCapabilitiesAndSourceMetadata`：来源语言能力过滤（只支持 zh 的来源不分配英文查询）；`keywordSearch=false` 不参与；`targets` 全不可用返回空计划；`credibility` 影响优先级；`reason` 含来源 id；`sourceType` 透传。
15. `queryPlannerDeduplicatesBudgetAndIsDeterministic`：同来源归一化查询去重保留高优先级；预算内优先高优先级并均衡多来源；重复调用输出完全一致。
16. `queryPlannerValidatesArgumentsAndHandlesEmptyInputs`：空指针/空主题/非正预算返回 `InvalidArgument`；`targets` 为空走虚拟默认来源；缺少根关键词时自动补充。
17. `discoveryConfigDefaultsAreReasonable`：`DiscoveryConfig` 默认值（语言 zh、maxDepth 3、maxNodes 80、maxPages 60、maxQueriesPerNode 8、maxResultsPerQuery 10、maxRuntimeSeconds 300、minPriority 0、staleRoundsToStop 2、minNewNodesPerRound 1、useLlmEnhancement false 等）。

### 5.2 本地门禁

```
QT_DIR=/c/msys64/ucrt64 BUILD_DIR=build-e11b bash scripts/run_tests.sh
```

- 结果：**45/45 套件通过、0 failed、0 warning**（`warnings.txt` 0 字节）。
- 用例总数：**637 → 656**（仅新增 `kf_discovery_understanding` 19 项；既有 44 套件未改动）。
- 全部 45 个套件逐个运行求和的 Qt Test `Totals:` = 656，与口径一致。

### 5.3 变异测试（4/4 被捕获，逐一执行后恢复并 `diff -q` 确认还原）

| # | 变异 | 预期失败用例 | 实测结果 |
|---|---|---|---|
| 1 | `TopicUnderstandingService.cpp` 关键词去重命中后不 `return`（重复追加） | 去重/元数据/查询规划相关用例 | 4 项失败；恢复后全过 |
| 2 | `DomainProfileStore.cpp` `match()` 直接 `return nullptr`（禁用领域包匹配） | 领域包匹配/画像/关键词/查询规划相关用例 | 11 项失败；恢复后全过 |
| 3 | `QueryPlanner.cpp` 预算改为 `99999`（无视每关键词预算） | `queryPlannerGeneratesMultiDimensionQueriesWithinBudget`、`queryPlannerDeduplicatesBudgetAndIsDeterministic` | 2 项失败；恢复后全过 |
| 4 | `QueryPlanner.cpp` 语言过滤条件改为 `if (false && ...)`（移除语言能力过滤） | `queryPlannerAdaptsToProviderLanguagesCapabilitiesAndSourceMetadata` | 1 项失败；恢复后全过 |

全量门禁在恢复后复跑：45/45、0 warning。

### 5.4 CI

- commit：`98753a0`（`feat(E11-B): 主题理解与专业关键词扩展 + 领域包数据 + 查询规划 + LLM 端口/Null 实现`）
- main run：`49726039935`（run_number 94，event `push`，head_branch `main`，2026-12-16T05:23:29Z ~ 05:32:16Z）→ **completed success**
  - `windows-latest (x64)`：Build + CTest + 打包 success（05:23:31Z ~ 05:30:13Z）
  - `macos-latest (arm64)`：Build + CTest + 打包 success（05:23:35Z ~ 05:27:06Z）
  - `macos-15-intel (x64)`：Build + CTest + 打包 success（05:23:32Z ~ 05:32:15Z）
  - `release` job：skipped（非 tag；本批不打 tag、不发 Release，版本保持 0.0.4）

---

## 6. 已知限制（本批范围）

- 尚无真实多来源 Provider、结果融合、递归发现引擎、关系推理、覆盖度评估、异步 Job 与界面升级——分别属 E11-C ~ E11-J。
- `QueryPlanner` 只产出查询计划，不执行网络请求、不写 `discovery_queries` 表（E11-C/E11-E 接入调度与落库）。
- 未写真实 OpenAI 兼容客户端（仅 `ISemanticEnhancer` 端口 + `NullSemanticEnhancer`）；`LlmConfig` 只定义字段，无 Key 读取与 HTTP 调用。
- `TopicUnderstandingService` 的置信度为规则启发式（命中包 0.72 / 未命中 0.25 / LLM 应用后 +0.08 ≤ 0.95），**未做准确率评估**（无人工标注金标准，归 E11-J 基准）。
- 领域包覆盖 8 个测试主题；其他主题仅通用 12 维度 + 来源结构派生，属于设计口径（D-E11-4「无匹配回落通用」），并非缺陷。
- 关键词上限 160，超出部分忽略并记 warning；来源结构派生维度不参与根主题查询。
- 领域包匹配为文本边界匹配，不做词形还原/语义消歧（如「Python 的 GIL」按含 Python 匹配）。

## 7. 下一步

**E11-C（多来源 Provider 与统一注册/检索）** 待用户确认后开始（见 `docs/E11_MASTER_PLAN.md` §8）：Wikipedia 既有 Provider 复用 + StackExchange / arXiv / Crossref / GitHub / 数据驱动官方文档目录等无 Key 来源 + 可选 Key Provider 仅环境变量默认关闭、统一注册与能力声明、查询执行与 `discovery_queries` 落库。
