# E11-A 验收记录：知识发现基础设施（Domain + DiscoveryRepository + schema v20 + Provider 元数据接口）

> 日期：2026-12-16
> 代码基线：`606f9ac`（E11-A 审计方案提交）；版本仍 **0.0.4**（D-E11-7，不提前改版本、不打 tag、不发 Release）
> 依据：`docs/E11_MASTER_PLAN.md`（用户确认的 D-E11-1 ~ D-E11-9）、`docs/E11_A_AUDIT_PLAN.md`（E11-A 方案）
> 范围：**仅 E11-A**（发现任务基础设施 + 数据库 v20 + Provider 元数据/能力/健康检查默认接口）
> 状态：**本地 + CI 双验收通过**（44/44 套件、0 warning、637 项用例、`build-e11a`；3/3 变异测试被捕获；CI run `49713969503` 三车道全 success、release skipped，版本保持 0.0.4 未发版）

---

## 1. 本批交付内容

| 交付 | 文件 | 说明 |
|---|---|---|
| 发现任务领域模型 | `src/Domain/Discovery.h`（新增） | 7 组枚举 + 字符串/中文标签映射 + 5 个记录结构 + 计数聚合；纯头文件，不依赖 UI / 网络 / SQL |
| 发现仓储 | `src/Infrastructure/DiscoveryRepository.h/.cpp`（新增） | 5 张发现表的参数化 SQL 仓储：任务 CRUD/状态/计数、节点幂等入队/待扩展排序/状态与重试、查询日志、结果日志、运行记录；统一 `acquireForCurrentThread()` + `AppError` |
| schema v20 | `src/Infrastructure/Database.h/.cpp` | `latestSchemaVersion() == 20`；`kMigrationV20[]`（5 表 + 10 索引）；`applyMigrations()` 增 `current < 20` 分支；纯建表、不改旧表 |
| 备份核心表 | `src/Application/BackupService.cpp` | `coreTables()` 14 → **19**（追加 `discovery_tasks/nodes/queries/results/runs`） |
| Provider 默认接口 | `src/Domain/Acquisition.h` | 新增 `ProviderInfo` / `ProviderCapabilities`；`ISearchProvider` 追加带默认实现的 `providerInfo()` / `capabilities()` / `healthCheck()`（不动 `search/suggest/expand`） |
| 维基元数据覆盖 | `src/Infrastructure/WikipediaSearchProvider.h/.cpp` | 覆盖 `providerInfo()`（`wikipedia` / 百科 / 条款地址 / credibility 0.7）与 `capabilities()`（keywordSearch/suggest/outline/fullText=true、requiresKey=false、语言按端点主机推断）；不新增网络调用 |
| 测试 | `src/tests/test_discovery_repo.cpp`（新增）、`test_database.cpp`、`test_acquisition_service.cpp`、`test_backup.cpp`、22 个既有测试文件 | 新套件 17 项；`kf_database` / `kf_acquisition_service` / `kf_backup` 扩展或增补；25 处硬编码 `schemaVersion() == 19` → 20 |
| 构建 | `CMakeLists.txt` | `kf_core` 加入 `Discovery.h`、`DiscoveryRepository.h/.cpp`；新增 `kf_discovery_repo_tests` 目标与 CTest `kf_discovery_repo`（套件 43 → **44**） |

**明确未改动**：`Presentation/` 全部文件（16 页导航与控件 objectName 不变）、`AcquisitionService` 行为、`WikipediaSearchProvider::search/suggest/expand`、现有表结构与数据、`Relation.h`、`Nlp.h`、`KnowledgeRepository`、`CMakeLists.txt` 的 `project VERSION 0.0.4`、tag / Release。不写任何 LLM 代码。

---

## 2. 数据库 v20

### 2.1 新增表（与 `Domain/Discovery.h` 字符串值逐字对应）

| 表 | 关键列 / 约束 |
|---|---|
| `discovery_tasks` | `subject_id`（外键→`subjects` ON DELETE CASCADE）、`root_topic`、`language`、`profile_json` / `config_json`（默认 `{}`）、`status` CHECK 六态、`stage`（默认 `understanding`）、`stop_reason`、6 个计数列、`error_message`、`started_at/finished_at`（可空）、`created_at/updated_at`；索引 `idx_dtask_subject`、`idx_dtask_status` |
| `discovery_nodes` | `task_id`（→tasks CASCADE）、`subject_id`（→subjects CASCADE）、`parent_node_id`（自引用 CASCADE）、`parent_knowledge_id` / `knowledge_id`（→`knowledge_points` SET NULL）、`keyword`、`normalized_keyword`、`depth >= 0`、`priority`、`status` CHECK 五态、`expand_count` / `retry_count`、`source_origin/reason/last_error`；**`UNIQUE(task_id, normalized_keyword)`**；索引 `idx_dnode_task_status`、`idx_dnode_knowledge` |
| `discovery_queries` | `task_id`（CASCADE）、`node_id`（→nodes SET NULL）、`provider`、`query_text`、`language/dimension/intent`、`priority`、`status` CHECK 四态、`result_count/fetched_count`、`error_message`、`executed_at/created_at`；索引 `idx_dquery_task_node`、`idx_dquery_provider` |
| `discovery_results` | `task_id`（CASCADE）、`node_id`/`query_id`（SET NULL）、`provider`、`source_name`、`source_type`（默认 `other`）、`credibility`、`title/normalized_title`、`url/normalized_url`、`snippet`、`language`、`published_at`（可空）、`content_hash`、`collection_status`（默认 `new`）、`error_message`、`dedup_group_key`、`resource_id`（→`resources` SET NULL）、`fetched_at/created_at`；索引 `idx_dres_task_url`、`idx_dres_task_hash`、`idx_dres_resource` |
| `discovery_runs` | `task_id`（CASCADE）、`run_index`、`status` CHECK 五态、`stop_reason`、`nodes_added/nodes_duplicate/pages_fetched/pages_failed/queries_executed`、`error_message`、`started_at/finished_at`；索引 `idx_drun_task` |

设计口径：纯 `CREATE TABLE IF NOT EXISTS` / `CREATE INDEX IF NOT EXISTS`，不 `ALTER` / 不 `DROP` 任何旧表；v0.0.4 数据目录直接沿用；删除主题级联清任务与子表，删除任务级联清子表，自引用父删级联子树；知识/资料引用 SET NULL 不误删证据链。

### 2.2 迁移 / 回滚验证（已测）

- 新库：`schemaVersion() == 20`，5 表 + 10 索引存在；`CHECK` 拒绝非法任务/节点/查询/运行状态与负深度。
- v19 → v20：模拟 v19 形态（删 5 表 + `user_version=19`）且预置主题/资料/片段/知识点/证据/关系 → 重开自动升 v20，旧行数逐表不变、内容一致，新表可读可写。
- 迁移链：`kf_database` 的 v1→当前、v4→当前升级用例断言版本 20 且 5 张新表存在。
- 失败回滚：注入冲突对象 `discovery_tasks(x INTEGER)` → `open()` 返回 `DatabaseError`（含 `migration v20 failed`）、`user_version` 仍 19、同批后续表均未残留、冲突旧对象保持原样。
- 高版本拒绝：`user_version = 99` 仍被拒绝（既有用例保持）。
- 升级失败对应用降级的说明：不提供自动降级，旧版应用打开 v20 库按现有规则拒绝（「schema newer than app」），需用备份恢复。

---

## 3. DiscoveryRepository 契约与实现要点

- 所有方法命名参数绑定、SQL 失败统一 `DatabaseError`（含上下文与 SQLite 原因）、查/改不到 `NotFound`、非法参数 `InvalidArgument`；连接一律 `Database::acquireForCurrentThread()`（主线程/工作线程各用线程私有连接）。
- NOT NULL 文本列统一 `requiredText()` 归一（默认构造的 `QString` 是 null，直接绑定会变成 SQL NULL 触发 NOT NULL 约束误报）；可空外键/时间列 `nullableId()` / `nullableText()` 写 NULL。
- 任务：`createTask`（校验 `subjectId>0` / `rootTopic` 非空，默认 stage `understanding`、profile/config `{}`）、`findTask`、`listTasks`（新→旧，limit 默认 20 / 上限 200）、`updateTaskStatus`（首次 `running` 写 `started_at`；终态写 `finished_at`；`running/paused` 清空 `finished_at`）、`updateTaskCounters`、`deleteTask`。
- 节点：`addNode` 使用 `INSERT ... ON CONFLICT(task_id, normalized_keyword) DO NOTHING`，冲突时回读既有 id、`inserted=false` 且不改既有行（幂等）；`listNodes` 排序 **`depth ASC, priority DESC, id ASC`**（BFS + 同层优先级），`statusFilter<0` 不过滤，limit 默认 200 / 上限 1000；`setNodeStatus`、`markNodeExpanding`（`expand_count+1`）、`recordNodeRetry`（回 `pending` + `retry_count+1` + `last_error`）、`countNodesByStatus`。
- 查询：`addQuery` / `finishQuery`（写 `executed_at`、结果/抓取计数、错误）/ `listQueries`（id ASC）。
- 结果：`addResult` / `findResult` / `listResults` / `markResultCollection`（写状态、`content_hash`、`resource_id`（0→NULL）、`fetched_at`、错误）。
- 运行：`startRun` 在事务内取 `run_index = COALESCE(MAX(run_index),0)+1`（按任务独立）、`finishRun`、`listRuns`（run_index ASC）。
- 本层不做主题归一、URL 规范化、去重分组等业务判断（属 E11-B/D/E）。

---

## 4. Provider 接口扩展（E11-A 部分）

- `ProviderInfo{id, displayName, sourceType, baseUrl, termsUrl, credibility}`、`ProviderCapabilities{keywordSearch, suggest, outline, fullText, requiresKey, languages}`。
- `ISearchProvider` 新增三个**带默认实现**的虚函数：`providerInfo()`（`id=name()`、`sourceType="other"`、`credibility=0.5`）、`capabilities()`（全 false）、`healthCheck()`（返回 `NotFound` 且不误报健康）；旧 Provider / Fake 无需改动。
- `WikipediaSearchProvider`：`id="wikipedia"`、`displayName="维基百科"`、`sourceType="encyclopedia"`、`baseUrl=m_wikiBaseUrl`、`termsUrl=https://foundation.wikimedia.org/wiki/Policy:Terms_of_Use`、`credibility=0.7`；四项能力 true、`requiresKey=false`；`languages` 按 endpoint 主机推断（`zh.*` → `{"zh"}`、`en.*` → `{"en"}`、本地 fixture → 空=未声明）；不发起任何网络请求。`healthCheck` 保持默认（E11-C 按实际端点实现）。

---

## 5. 测试与验证

### 5.1 新增 / 变更用例

- 新增 `kf_discovery_repo`（`kf_discovery_repo_tests`，**17 项**，Qt Test 输出计 19 含 init/cleanup）：
  `v20SchemaCreatesDiscoveryTablesAndConstraints`、`v19DatabaseUpgradesToV20KeepingExistingData`、`failedV20MigrationRollsBackWithoutBumpingVersion`、`taskCreateFindListAndValidation`、`taskStatusTransitionsSetTimestamps`、`taskCountersUpdateAndDelete`、`nodeEnqueueIsIdempotentPerTaskKeyword`、`pendingNodesOrderedByDepthThenPriority`、`nodeExpansionStateAndCounts`、`queryLogPersistsOutcome`、`resultLogTracksCollection`、`runLifecycleIncrementsRunIndex`、`deleteTaskCascadesDiscoveryChildren`、`deleteSubjectCascadesDiscoveryData`、`transactionRollbackOnDiscard`、`foreignKeysRejectMissingParents`、`repositoryWorksFromWorkerThreadWithOwnConnection`。
- `kf_acquisition_service` 16 → **17**：新增 `providerMetadataDeclaresSourceAndCapabilities`（Fake 默认值 + `healthCheck` NotFound + 维基 zh/en/本地端点元数据与能力，不联网）。
- `kf_backup` 11 → **12**：新增 `discoveryTablesAreCoveredByBackupRoundTrip`（核心表 19 张含 5 张发现表；含任务/节点的备份 → 校验 tableRows → 恢复库读回任务与节点）。
- `kf_database`（21 项口径不变）：`migrationCreatesAllTables` 增加 5 张发现表断言；v1→当前 / v4→当前升级用例补 v20 表与索引存在断言。
- 22 个既有测试文件共 25 处 `schemaVersion(), 19` → `20`（仅版本常量断言，未改任何业务断言）。

### 5.2 本地门禁

```
QT_DIR=/c/msys64/ucrt64 BUILD_DIR=build-e11a bash scripts/run_tests.sh
```

- 结果：**44/44 套件通过、0 failed、0 warning**（`warnings.txt` 0 字节）。
- 用例总数：**616 → 637**（`kf_discovery_repo` +19、`kf_acquisition_service` +1、`kf_backup` +1）。
- 全部 44 个套件逐个运行求和的 Qt Test `Totals:` = 637，与口径一致。

### 5.3 变异测试（3/3 被捕获，逐一执行后恢复）

| # | 变异 | 预期失败用例 | 实测结果 |
|---|---|---|---|
| 1 | 去掉 `discovery_nodes` 的 `UNIQUE(task_id, normalized_keyword)` | `nodeEnqueueIsIdempotentPerTaskKeyword` | 失败（`addNode` 返回非 ok，ON CONFLICT 约束不匹配）；恢复后 19 全过 |
| 2 | `listNodes` 排序改为 `depth ASC, id ASC`（去掉 `priority DESC`） | `pendingNodesOrderedByDepthThenPriority` | 失败（顺序不一致）；恢复后 19 全过 |
| 3 | v20 迁移漏建 `discovery_runs` 表及其索引 | schema / 升级 / 运行生命周期等用例 | 失败（5 项失败：schema 表缺失、升级/回滚前置 DROP 失败、`startRun` 失败）；恢复后 19 全过 |

### 5.4 CI

- commit：`a151bfa`（`feat(E11-A): 发现基础设施（Domain/Discovery + DiscoveryRepository + schema v20 + Provider 元数据接口）`）
- main run：`49713969503`（event `push`，`head_branch=main`，2026-12-16T03:55:19Z ~ 04:15:24Z）→ **completed success**
  - `windows-latest (x64)`：Build + CTest + 打包 success
  - `macos-latest (arm64)`：Build + CTest + 打包 success
  - `macos-15-intel (x64)`：Build + CTest + 打包 success
  - `release` job：skipped（非 tag；本批不打 tag、不发 Release，版本保持 0.0.4）

---

## 6. 已知限制（本批范围）

- 尚无主题理解、专业关键词扩展、查询规划、多来源 Provider、结果融合、递归发现引擎、关系推理、覆盖度评估、LLM 增强、异步 Job 与界面升级——分别属 E11-B ~ E11-J；本批只落基础设施与扩展点。
- 现有「网络采集」页仍为主线程同步、仅维基来源（E11-C/E11-I/E11-J 再改）；现有 `AcquisitionService` 行为未变。
- v20 只增表不提供应用降级；旧版应用打开 v20 库会被拒绝（按既有高版本策略）。
- 工作线程连接须由线程收尾调用 `Database::releaseCurrentThreadConnections()`（既有约定，测试已锁定）。

## 7. 下一步

**E11-B（主题理解与专业关键词扩展）** 待用户确认后开始：`TopicUnderstandingService`、`QueryPlanner`、`DomainProfileStore` + `resources/discovery/domain_profiles.json`（8 个测试主题领域包）、`Domain/Llm.h` 端口 + `NullSemanticEnhancer`、测试 `test_discovery_understanding.cpp`。

> 更新（2026-12-16）：E11-B 已完成本地验收（45 套件 / 656 用例、0 warning、`build-e11b`、4/4 变异测试、无 schema 变更仍 v20），详见 `docs/E11_B_TOPIC_UNDERSTANDING.md`；CI run `49726039935` 三车道全 success、release skipped；E11-C 待用户确认。
