# E11-E 验收记录：递归式知识发现引擎

> 日期：2026-12-16
> 代码基线：`f26f6d4`（E11-D 文档回填后）；版本仍 **0.0.4**（D-E11-7/9：不提前改版本、不打 tag、不发 Release）
> 依据：`docs/E11_MASTER_PLAN.md`（D-E11-1~9；第 8 节 E11-E 行）
> 范围：**仅 E11-E**（`KnowledgeCandidateExtractor` + `KnowledgeDiscoveryEngine` + `DiscoveryControl` + `DiscoveryRepository::setNodeKnowledgeId`；递归 BFS 多层发现、预算/停止条件、暂停/取消与断点续跑）
> 状态：**本地验收通过**（48/48 套件、0 warning、708 项用例、`build-e11d`；E11-E 4/4 变异测试被捕获；CI run `49784276436`（head `61c9662`）三车道 success、release skipped）

---

## 1. 本批交付内容

| 交付 | 文件 | 说明 |
|---|---|---|
| 候选提取器 | `src/Application/KnowledgeCandidateExtractor.{h,cpp}`（新增） | 算法 `e11-extract-v1`。HTML 移除注释/`<script>`/`<style>`，抽取 `<h1>`–`<h6>`（优先级 h1/h2=1.0、h3=0.9、h4+=0.8）、`HtmlLinkExtractor` 同源内链（0.65，跳过空/通用文本如 点击这里/here/more/登录 等）、`<strong>/<b>`（0.45）；纯文本支持 `#` Markdown 标题（0.85）与短行非句子（0.7）；过滤模板标题（概述/简介/概览/历史/背景/参见/另见/相关条目/参考文献/参考资料/外部链接/注释/备注/目录/来源 等中英文）；关键词长度 [2,40]、须含字母、归一后不等于父关键词；按优先级稳定排序后归一去重、上限 `maxCandidates=30`；`normalizeKeyword` 复用 `TermNormalizer` |
| 发现引擎 | `src/Application/KnowledgeDiscoveryEngine.{h,cpp}`（新增） | 算法 `e11-engine-v1`。`run` / `expandSingleNode`：解析任务 `configJson`（maxDepth/maxNodes/maxPages/maxQueriesPerNode/maxTotalQueries/maxResultsPerQuery/maxRuntimeSeconds/minPriority/staleRoundsToStop/providers）；根节点入队（priority=1.0、reason=根主题）→ 取 pending 节点（depth ASC, priority DESC, id ASC）→ 搜索（`DiscoverySourceCallbacks::search`）→ `SearchFusion` 融合 + `DiscoveryRepository::addResultsBatch` 落库 → 抓取（`DiscoverySourceCallbacks::fetch`，失败落 `fetch_failed`）→ 候选提取 → 子节点入队（`addNode` 幂等，重复计数 `nodesDuplicate`）→ 候选知识点 `upsertCandidate`（`setNodeKnowledgeId` 回填）→ 节点 `expanded`；每节点记录 `discovery_runs` 统计；续跑时跳过已 expanded 节点，并把本节点此前落库但未采集（`new`）的结果继续抓取 |
| 控制对象 | `src/Application/DiscoveryControl.h`（新增） | header-only：`pause()/resume()/cancel()/isPaused()/isCancelled()/waitWhilePaused()`；`std::atomic<int>` 三态，暂停时 10ms 轮询，取消返回 false |
| 仓储扩展 | `src/Infrastructure/DiscoveryRepository.{h,cpp}`（修改） | 新增 `setNodeKnowledgeId(nodeId, knowledgeId)`（0 写空/NULL；0 行 → NotFound） |
| 值对象 | `src/Domain/Discovery.h`（修改） | 新增 `DiscoveredCandidate`、`DiscoveryProgress`、`DiscoveryRunSummary`；`DiscoveryConfig` 增 `maxTotalQueries=200`；`DiscoveryStopReason` 增 `NoNewKnowledge/Cancelled/Failed` 等取值与字符串映射 |
| 构建 | `CMakeLists.txt`（修改） | `kf_core` 增 `DiscoveryControl.h`、`KnowledgeCandidateExtractor.{h,cpp}`、`KnowledgeDiscoveryEngine.{h,cpp}`；新增测试目标 `kf_discovery_engine_tests`（add_test `kf_discovery_engine`） |
| 测试 | `src/tests/test_discovery_engine.cpp`（新增，12 项） | 10 个测试槽 + init/cleanupTestCase；全量用例 686 → **698**（E11-F 后 708） |

**明确未改动**：`Presentation/*`（本批不做发现 UI）、真实 LLM 客户端、各 Provider、`AcquisitionService`、`resources/*`、`project VERSION 0.0.4`、tag / Release。E11-E 单独完成时 schema 仍 v20（v21 由 E11-F 引入）。

---

## 2. 引擎流程语义

### 2.1 根节点与队列

- 完整 `run` 且任务无节点时，创建根节点：keyword=rootTopic、depth=0、priority=1.0、sourceOrigin=`root`、reason=`根主题`、status=pending；后续一律从 `discovery_nodes` 取 `pending` 节点按 `depth ASC, priority DESC, id ASC` 扩展（BFS 深度优先层内按优先级）。
- `expandSingleNode(taskId, nodeId, ...)` 只处理指定节点（供 UI 单节点重新扩展）；参数非法 → `InvalidArgument`，不存在 → `NotFound`。
- 配置校验：`maxDepth>=0`、`maxNodes>=1`、`maxPages>=0`、`maxTotalQueries>=1`、`staleRoundsToStop>=1`，否则 `InvalidArgument`。

### 2.2 单节点处理

1. `markNodeExpanding`；确保节点自身知识点：`upsertCandidate`（父知识点 = 父节点的 knowledgeId）→ `setNodeKnowledgeId`（`Created` 时 `candidatesCreated++`）。
2. 若注入 `search`：写 `discovery_queries`（provider=`multi`、dimension=`discovery`、intent=`expansion`）→ 调 `search(keyword, language, maxResultsPerQuery, providers, token, &items)`；失败：`finishQuery(Failed)` + 节点 `failed`（不致命，继续下一个节点；单节点模式退出）；成功：`finishQuery(Done)` → `SearchFusion::makeInput` 构造输入 → `SearchFusion::fuse(inputs, existing, ...)`（与既有结果判重）→ `addResultsBatch` 落库并累计 `resultsUnique/resultsDuplicate/resultsSkipped`。
3. 若注入 `fetch`：构造待抓取页面列表（本次新建的 `new` 唯一组 + 本节点此前落库未采集的 `new` 结果，按 recordId 去重）→ 逐页检查取消/预算 → `fetch(url, token, &content, &title, &effectiveUrl)`；失败：`++pagesFailed` + `updateResultStatus(recordId, FetchFailed, msg)`；成功：`++pagesFetched`、`contentHash`、`markResultCollection(Fetched)` → `KnowledgeCandidateExtractor::extract(content, effectiveUrl, node.keyword, options, &candidates)` → 每个候选：
   - `childDepth = node.depth + 1`；`> maxDepth` → `depthLimited=true` 并跳过；
   - `totalNodes >= maxNodes` → `nodesBudgetHit=true` 并停止本节点候选循环；
   - 构造子节点（parentNodeId=node.id、parentKnowledgeId=nodeKnowledgeId、priority、sourceOrigin、reason=`候选来源原因`）→ `addNode`（UNIQUE(task_id, normalized_keyword) 幂等）；`!inserted` → `nodesDuplicate++` 跳过；`inserted` → `nodesAdded++`、`totalNodes++`、更新 `maxDepthReached`；
   - 子节点候选知识点 `upsertCandidate`（证据文本 `"<候选证据>（来源页面：<pageUrl>）"`、summary=`来自知识发现任务（<rootTopic>）`、confidence=0.4、score=priority）→ `setNodeKnowledgeId`（`Created` 时 `candidatesCreated++`）。
4. 节点收尾：取消 → 节点回 `pending`（reason=`cancelled`），保留已落库结果与已入队候选，停止原因 `Cancelled`；搜索失败 → 进度 `failed`；否则 `expanded`、进度 `extracting`；比较节点前后 `nodesAdded` 更新 `staleRounds`（无新增则 +1，否则清零）。

### 2.3 停止条件与顺序

每节点结束后按下述顺序判断：

1. `nodesBudgetHit` 或 `totalNodes >= maxNodes` → `MaxNodes`；
2. `pagesBudgetHit` 或 `pagesFetched >= maxPages` → `MaxPages`；
3. `queriesExecuted >= maxTotalQueries` → `MaxQueries`；
4. `maxRuntimeSeconds > 0` 且已超时 → `MaxRuntime`；
5. `staleRounds >= staleRoundsToStop` → `NoNewKnowledge`；
6. `depthLimited` 且无 pending 节点 → `MaxDepth`；
7. 否则继续。

运行结束：任务状态更新（`Cancelled`/`Failed`/`Completed`，stage=`done`，写 stopReason/errorText）→ `finishRun` 记录运行统计（nodesAdded/nodesDuplicate/pagesFetched/pagesFailed/queriesExecuted/errorText）→ 进度阶段 `done` → 回填 `DiscoveryRunSummary`。`Failed` 返回错误（`fatalError` 或 `DatabaseError`），其余返回成功。

### 2.4 进度事件

`DiscoveryProgress` 阶段字符串：`understanding`（开始）、`searching`（节点开始）、`fetching`、`extracting`、`failed`、`cancelled`、`done`；携带 currentKeyword/currentNodeId/depth/nodesTotal/nodesExpanded/nodesPending/nodesDiscovered/nodesDuplicate/pagesFetched/pagesFailed/queriesExecuted。测试断言：首条为 `understanding`、末条为 `done`、总节点/已扩展/待扩展/页数一致、阶段单调推进。

### 2.5 暂停 / 取消 / 续跑

- `DiscoveryControl::waitWhilePaused()` 在安全点阻塞（每 10ms 轮询，取消唤醒返回 false）；取消时节点回 pending 且保留结果，任务状态 `cancelled`。
- 续跑：再次 `run` 同一 taskId，只处理 pending 节点；已 expanded 不重复扩展；此前落库为 `new` 的结果继续抓取；新建一次 `discovery_runs` 记录（run_index 自增）。

---

## 3. 测试与验收

- 新增 `kf_discovery_engine` 套件（12 项 = 10 槽 + init/cleanupTestCase）：
  1. `extractorFiltersTemplateTitlesAndExtractsStructure`：模板标题过滤、标题层级权重、内链/加粗候选、纯文本 Markdown 标题、长度与父关键词排除；
  2. `engineBuildsLayeredDiscoveryTreeWithParents`：fixture 五页逐层链 C++→内存管理→智能指针→shared_ptr→引用计数（depth 0..4），父子关系、知识点均为 Candidate/auto、证据含来源页 URL、任务计数（totalNodes/expandedNodes/discoveredNodes/pagesFetched）与 run 统计一致；
  3. `engineRerunIsIdempotent`：重复运行不新增节点/知识点/查询；
  4. `engineProtectsUserConfirmedAndAdjustedNodes`：已确认/用户调整的知识点不被发现引擎覆盖；
  5. `engineStopsAtMaxDepth`：maxDepth=1 时停止原因 `MaxDepth`、节点数 2；
  6. `engineStopsAtMaxNodesQueriesPagesAndStaleRounds`：maxNodes→`MaxNodes`、maxTotalQueries=1→`MaxQueries`、maxPages=1→`MaxPages`、staleRoundsToStop=1 且根页无候选→`NoNewKnowledge`；
  7. `engineCancelKeepsResultsAndResumeContinues`：抓取到 `/memory` 时取消 → 停止原因 `Cancelled`、节点回 pending、已完成结果 `Fetched` 保留；续跑继续完成 3 个节点，5 节点全 expanded，runs 为 Cancelled/Completed 两条；
  8. `engineEmitsMonotonicProgress`：首 `understanding`、末 `done`、含 searching/fetching/extracting、末态计数一致；
  9. `engineExpandsSingleNodeWithoutDuplicates`：`expandSingleNode` 已有节点不新增节点/不抓页、不影响树规模，非法参数/不存在报错；
  10. `engineWorksOfflineAndValidatesArguments`：无回调时离线可运行、配置校验。
- 本地全量门禁：**48/48 套件通过、0 warning、708 项用例**（`build-e11d`，`warnings.txt` 0 字节）。
- 变异测试 **4/4 被捕获**（备份 `/tmp/e11ef_mut_backup/`，恢复后 `diff -q` 一致并复跑全绿）：
  1. 移除子节点 `maxDepth` 判断 → 1 项失败（`engineStopsAtMaxDepth`）；
  2. 移除 `staleRounds` 停止判定 → 1 项失败（`engineStopsAtMaxNodesQueriesPagesAndStaleRounds`）；
  3. 移除模板标题过滤 → 8 项失败（含提取器与多层树用例）；
  4. 禁用取消后未采集 `new` 结果续跑补抓 → 1 项失败（`engineCancelKeepsResultsAndResumeContinues`）。
- E11-E 单独验证时无 schema 变更（仍 v20）；版本保持 0.0.4、未打 tag、未发 Release。

### CI 记录

- commit：`61c9662`（E11-E 与 E11-F 同提交）
- main run：`49784276436`（2026-12-16T11:18:46Z ~ 11:29:12Z，conclusion **success**）
- 三车道（macOS arm64 / macOS Intel x64 / Windows x64）：全 **success**（macOS arm64 11:18:50Z ~ 11:25:21Z；macOS Intel x64 11:18:50Z ~ 11:29:11Z；Windows x64 11:18:49Z ~ 11:28:13Z）
- release job：skipped（非 tag，本批不打 tag、不发 Release，版本保持 0.0.4）

---

## 4. 已知限制

- 页面抓取与搜索通过回调注入（`DiscoverySourceCallbacks`），引擎本身不直接拼网络请求；`fetch` 不自动解析落 `resources`/`resource_segments`（候选证据以页面 URL 回指；完整采集落库复用既有 `collectItems` 属后续 UI/任务编排接线范围）。
- 候选提取是基于结构与关键词清单的启发式，非语义模型；模板标题过滤为确定性词表（可扩展）。
- `SearchFusion` 相似判重与节点唯一键（归一关键词）决定去重；不做跨任务/跨主题去重。
- 单节点失败不致命但不会自动重试（`recordNodeRetry` 已有仓储能力，引擎本批未自动重试）。
- 进度为阶段级回调，非每页细粒度流式推送；暂停只在节点/页面检查点生效。

---

## 5. 下一步

**E11-F 知识分类、关系推理与树构建**（v21、`KnowledgeTreeBuilder`、`DiscoveryRelationInferrer`、关系类型扩展与别名），随后 E11-G 覆盖度评估。
