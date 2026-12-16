# E11-F 验收记录：知识分类、关系推理与树构建

> 日期：2026-12-16
> 代码基线：`f26f6d4`（E11-D 文档回填后）；版本仍 **0.0.4**（D-E11-7/9：不提前改版本、不打 tag、不发 Release）
> 依据：`docs/E11_MASTER_PLAN.md`（D-E11-1~9；第 8 节 E11-F 行；D86/D87 关系与范围约定）
> 范围：**仅 E11-F**（schema v21 `origin_type`/`content_origin`、`RelationType` 扩展与别名、`KnowledgeRepository` 新列写入、`KnowledgeTreeBuilder` 树构建与用户数据保护、`DiscoveryRelationInferrer` 关系推理与持久化）
> 状态：**本地验收通过**（48/48 套件、0 warning、708 项用例、`build-e11d`；E11-F 4/4 变异测试被捕获；CI run `49784276436`（head `61c9662`）三车道 success、release skipped）

---

## 1. 本批交付内容

| 交付 | 文件 | 说明 |
|---|---|---|
| 关系类型扩展 | `src/Domain/Relation.h`（修改） | 追加 `IsA`/`Implements`/`Uses`/`Extends`（`is_a/implements/uses/extends`，标签 是一种/实现/使用/扩展）；`relationTypeFromString` 兼容旧别名 `related_to→Similar`、`contrasts_with→Contrast`、`application_of→AppliesTo`；不迁移旧数据；`relationTypeIsSymmetric` 仍仅 Similar/Contrast |
| 知识点/证据字段 | `src/Domain/Nlp.h`、`src/Domain/Knowledge.h`（修改） | `CandidateEvidence::originType`（默认 `source_quote`）；`KnowledgeCandidate` 增 `contentOrigin`/`difficulty`/`importance`/`estimatedMinutes`；`KnowledgeNode::contentOrigin` |
| 仓储新列写入 | `src/Infrastructure/KnowledgeRepository.cpp`（修改） | 证据 INSERT 增 `origin_type`（空 resourceId 写 NULL）；知识点 INSERT/UPDATE 写 `content_origin/difficulty/estimated_minutes/importance`（clamp 1..5 / 1..3 / 1..1440）；`fillNode` 读 `content_origin` |
| schema v21 | `src/Infrastructure/Database.{h,cpp}`（修改） | `latestSchemaVersion()==21`；`ALTER TABLE knowledge_sources ADD COLUMN origin_type TEXT NOT NULL DEFAULT 'source_quote'`、`ALTER TABLE knowledge_points ADD COLUMN content_origin TEXT NOT NULL DEFAULT ''`；旧库自动升级、失败回滚；历史行默认值 |
| 关系图兼容 | `src/Infrastructure/DependencyGraphBuilder.cpp`（修改） | `switch (relation.type)` 增 `IsA/Implements/Uses/Extends` 忽略分支（不进入学习顺序），0 warning |
| 树构建器 | `src/Application/KnowledgeTreeBuilder.{h,cpp}`（新增） | 算法 `e11-tree-v1`。`build(subjectId, taskId, options, stats)`：校验参数与 `guards::requireWritableSubject`（归档主题 → `PermissionDenied`）；任务不存在或跨主题 → `NotFound`；按节点 `depth ASC, priority DESC, id ASC` 遍历：归一名称合并（精确同名优先不合并）、`upsertCandidate` 写入候选树（summary=`知识发现候选（任务主题：<rootTopic>）`、confidence=0.45、`contentOrigin=system_summary`、难度/重要性/时长规则估计并记录依据、证据 `relationType=discovery_tree`、`originType=system_summary`、resource 0）；仅当已有知识点为 `Candidate` 且 `sourceType=="auto"` 且父级不同才 `setParent` 调整（不覆盖用户确认/手调层级）；回填 `setNodeKnowledgeId`；统计 `examinedNodes/created/updated/protectedCount/mergedDuplicates/parentAssigned` |
| 关系推理器 | `src/Application/DiscoveryRelationInferrer.{h,cpp}`（新增） | 算法 `e11-relations-v1`。`infer`（纯函数）与 `inferAndPersist`（校验主题可写后 `RelationRepository::upsert`）：固定优先级线索词 IsA（是一种/是一个/属于/is a/is an/type of/kind of）> Implements > Extends > Prerequisite > Contains > Uses > Contrast > AppliesTo > Similar；按 `。！？；;!?\n\r.` 分句，同句共现两两节点名，无线索词不生成（`droppedNoCue`），有线索词先出现者为 source（对称类型按 id 小→大交换），置信度 0.78、reason=`线索词：<cue>`、证据截断最大长度、start/end 偏移；名称包含（`normA.contains(normB)` 且 B 长度≥2 且不相等）→ Contains，置信度 0.62；同 key 追加证据至多 `maxEvidencePerRelation` 条；总关系上限 `maxRelations`；低于 `minConfidence` 丢弃（`droppedLowConfidence`）；全部 `sourceType="auto"`、`reviewStatus=Pending`、`algorithm=e11-relations`、`algorithmVersion=e11-relations-v1`；参数校验非法 → `InvalidArgument` |
| 构建 | `CMakeLists.txt`（修改） | `kf_core` 增 `KnowledgeTreeBuilder.{h,cpp}`、`DiscoveryRelationInferrer.{h,cpp}`；新增测试目标 `kf_discovery_relations_tests`（add_test `kf_discovery_relations`） |
| 测试 | `src/tests/test_discovery_relations.cpp`（新增，10 项） | 8 个测试槽 + init/cleanupTestCase；全量用例 698 → **708**；`test_database.cpp`/`test_discovery_repo.cpp` 等 22 个测试同步 schema 断言 20 → 21；`kf_database` 21 项、`kf_discovery_repo` 19 项、`kf_discovery_engine` 12 项、`kf_backup` 12 项全过 |

**明确未改动**：`Presentation/*`、Provider、`AcquisitionService`、真实 LLM 客户端、`resources/*`、`project VERSION 0.0.4`、tag / Release。

---

## 2. 语义说明

### 2.1 schema v21 迁移

- v21 仅追加列，不修改旧数据：`knowledge_sources.origin_type` 默认 `'source_quote'`；`knowledge_points.content_origin` 默认 `''`（未知）。
- 迁移事务内执行，任一语句失败整体回滚且 `user_version` 不提升；v19 旧库升级测试覆盖 5 张发现表/旧数据保留、`user_version` 最终 21；v1/v4 降级测试同步删除 v21 新列后重放迁移全过。

### 2.2 树父子与关系图分离

- `KnowledgeTreeBuilder` 只决定知识点的 `parent_id`（候选树父子）；`DiscoveryRelationInferrer` 只写 `knowledge_relations` + 证据，不挂父子、不自动确认。相关链接/侧栏共现仅产生关系（Similar 等），不进入树；`DependencyGraphBuilder` 学习顺序图忽略新关系类型。
- 树构建遇到同名归一知识点合并到已有知识点（`mergedDuplicates++`），精确同名不合并而是 `upsertCandidate` 更新；命中用户确认/合并/归档或同名 user 节点时 `Protected` 计数且不改内容/父级。

### 2.3 关系推理约束

- **禁止仅凭共现生成关系**：无显式线索词的同句共现只计入 `examinedPairs` 并 `droppedNoCue`，不产出关系；前置（Prerequisite）同样必须有线索词（前置/先修/前提/prerequisite/requires/depends on）。
- 证据必填：每条关系的 `RelationEvidence` 携带文本、resourceId/segmentId（可 0）、start/end（名称包含为 -1）、cue、weight。
- 幂等与保护：`inferAndPersist` 重跑 `RelationRepository::upsert` 只更新 pending+auto 关系并追加证据、不覆盖已确认/用户关系；归档主题返回 `PermissionDenied`；外键约束要求 resourceId 真实存在（测试用 0/NULL）。

---

## 3. 测试与验收

- 新增 `kf_discovery_relations` 套件（10 项 = 8 槽 + init/cleanupTestCase）：
  1. `schemaV21AddsOriginColumnsAndRepositoryWritesThem`：schema=21、v21 两列存在并带默认值、知识点/证据写入后读回一致；
  2. `treeBuilderBuildsCandidateTreeWithRuleMetrics`：候选树构建、父子/深度/证据/`contentOrigin`、难度/重要性/时长规则估计、统计计数；
  3. `treeBuilderMergesNormalizedNamesAndProtectsUserNodes`：归一名称合并、精确同名不合并、用户确认节点 `Protected` 且父级/内容不变；
  4. `relationTypesRoundTripWithLegacyAliases`：旧六类 + 新四类字符串/标签往返，`related_to/contrasts_with/application_of` 别名映射与对称性；
  5. `relationInferrerEmitsCueBasedRelationsWithEvidence`：2 文档 4 节点命中 8 种关系类型，证据文本/偏移/resourceId/segmentId/weight/reason 字段完整；
  6. `relationInferrerRequiresCueAndHonorsMinConfidence`：仅共现不生成、`droppedNoCue`/`examinedPairs` 计数；`minConfidence=0.9` 全部丢弃；名称包含 → Contains 及证据；
  7. `relationPersistIsIdempotentAndProtectsConfirmedRelations`：首次保存 inserted 全量、重跑 updated 且 inserted=0、确认后重跑 protectedCount≥1 且状态仍 Confirmed、归档主题 `PermissionDenied`；
  8. `invalidArgumentsAreRejected`：空指针/负 subjectId/阈值越界/证据长度过短等 `InvalidArgument`。
- 本地全量门禁：**48/48 套件通过、0 warning、708 项用例**（`build-e11d`，`warnings.txt` 0 字节）；`kf_database` 21 项、`kf_discovery_repo` 19 项、`kf_discovery_engine` 12 项、`kf_discovery_relations` 10 项、`kf_backup` 12 项全过。
- 变异测试 **4/4 被捕获**（备份 `/tmp/e11ef_mut_backup/`，恢复后 `diff -q` 一致并复跑全绿）：
  1. 绕过 `KnowledgeTreeBuilder` 用户节点父级保护（`isAutoCandidate=true`）→ 1 项失败；
  2. 移除 `DiscoveryRelationInferrer` 线索词必需判断 → 1 项失败；
  3. 移除最低置信度过滤 → 1 项失败；
  4. `KnowledgeRepository::fillNode` 不读回 `content_origin` → 2 项失败。
- schema v20 → **v21**；版本保持 0.0.4、未打 tag、未发 Release。

### CI 记录

- commit：`61c9662`（E11-E 与 E11-F 同提交）
- main run：`49784276436`（2026-12-16T11:18:46Z ~ 11:29:12Z，conclusion **success**）
- 三车道（macOS arm64 / macOS Intel x64 / Windows x64）：全 **success**（macOS arm64 11:18:50Z ~ 11:25:21Z；macOS Intel x64 11:18:50Z ~ 11:29:11Z；Windows x64 11:18:49Z ~ 11:28:13Z）
- release job：skipped（非 tag，本批不打 tag、不发 Release，版本保持 0.0.4）

---

## 4. 已知限制

- 树构建的父级归并基于归一名称与精确名，不做向量语义归并；已知同名但不同义（如不同领域同名术语）仍需人工调整。
- 难度/重要性/时长估计为规则启发式（深度/优先级映射），非学习数据驱动。
- 关系推理为线索词规则 + 同句共现/名称包含，不做跨句指代、否定/条件语义或 LLM 语义推理（LLM 关系建议端口留 E11-H，默认关闭）。
- 关系证据偏移对 HTML 为剥离后纯文本坐标而非原始 HTML 字节坐标。
- 未做 `knowledge_duplicates` 建议生成（仅合并到已有知识点并计数）。

---

## 5. 下一步

**E11-G 完整度评估与知识缺口发现**（`Domain/Coverage.h`、`CoverageService`、`CoverageRepository`、schema v22 `coverage_assessments`），随后 E11-H LLM 增强、E11-I 异步 Job、E11-J UI 与基准验收。
