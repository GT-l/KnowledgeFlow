# E11-G 验收记录：估计覆盖度评估与知识缺口发现

> 日期：2026-12-16
> 代码基线：`f26f6d4` 后（E11-E/F 已提交 `61c9662`）；版本仍 **0.0.4**（E11 开发期保持，全部批次完成发版 v0.0.5）
> 依据：`docs/E11_MASTER_PLAN.md`（E11-G 行；§7 v22 DDL）
> 范围：**仅 E11-G**（`Domain/Coverage.h`、`CoverageService`、`CoverageRepository`、schema v22 `coverage_assessments` + 2 索引、备份核心表纳表、缺口转扩展任务）
> 状态：**本地验收通过**（49/49 套件、0 warning、718 项用例、`build-e11d`；E11-G 4/4 变异测试被捕获；CI run `49787182707` Windows/arm64 success、macOS Intel 被后续 push 按 concurrency 取消，同代码由 run `49791112068` 三车道 success 复验）

---

## 1. 本批交付内容

| 交付 | 文件 | 说明 |
|---|---|---|
| 覆盖度值对象 | `src/Domain/Coverage.h`（新增） | 9 维度枚举 `CoverageDimension`（领域/基础/进阶/核心/实践/来源/证据/父子/前置）与字符串/标签映射；缺口类型常量（`dimension_zero`/`dimension_low`/`empty_content`/`missing_prerequisite`/`single_source`）；`CoverageWeights`（9 项权重默认 1.0）、`CoverageOptions`（低覆盖阈值 0.5、各维度目标值）、`CoverageRequest`/`CoverageDimensionScore`/`CoverageGap`/`CoverageAssessment`/`CoverageAssessmentRecord` |
| 评估服务 | `src/Application/CoverageService.{h,cpp}`（新增） | `assess`（纯计算，不落库）、`assessAndSave`（校验主题可写后评估并落库）、`createExpansionTask`（缺口 → 新发现任务 + pending 节点）、`disclaimer()`（固定「估计覆盖度」声明，不宣称全覆盖/穷尽）、`algorithmVersion()`（`e11-coverage-v1`） |
| 仓储 | `src/Infrastructure/CoverageRepository.{h,cpp}`（新增） | `save`/`find`/`listBySubject`/`remove`；`task_id` 可空（<=0 写 NULL）；参数校验与 NotFound/DatabaseError 语义 |
| schema v22 | `src/Infrastructure/Database.{h,cpp}`（修改） | `latestSchemaVersion()==22`；新增 `kfMigrationV22`：`coverage_assessments` 表（id/subject_id/task_id/topic/overall_score/weights_json/scores_json/gaps_json/algorithm/algorithm_version/created_at，外键 subject DELETE CASCADE、task SET NULL）+ `idx_cov_subject(subject_id, created_at)` + `idx_cov_task(task_id)` |
| 备份纳表 | `src/Application/BackupService.cpp`（修改） | `coreTables()` 19 → **20**，纳入 `coverage_assessments`（备份/校验/恢复逐表核行数） |
| 构建 | `CMakeLists.txt`（修改） | `kf_core` 增 `CoverageService.{h,cpp}`、`CoverageRepository.{h,cpp}`；新增测试目标 `kf_discovery_coverage_tests`（add_test `kf_discovery_coverage`） |
| 测试 | `src/tests/test_discovery_coverage.cpp`（新增，10 项） | 8 个测试槽 + init/cleanup；全量 708 → **718**；22 个测试文件 schema 断言 21 → 22，`test_database`/`test_discovery_repo` 降级脚本补 `DROP TABLE coverage_assessments`，`test_backup` 核心表数 19 → 20 |

**明确未改动**：`Presentation/*`、Provider、`AcquisitionService`、真实 LLM 客户端、`resources/*`、`project VERSION 0.0.4`、tag / Release。

---

## 2. 评分语义（统一口径「估计覆盖度」）

### 2.1 九维度公式（得分 ∈ [0,1]，明细写入 `scores_json`）

| 维度 | 公式 | detail 示例 |
|---|---|---|
| `domain` 领域覆盖 | 知识点数 / `targetNodes`（默认 8） | 知识点 5 个，目标 8 个 |
| `foundation` 基础覆盖 | 难度 ≤2 节点数 / `targetFoundation`（3） | 基础知识点（难度≤2）2 个，目标 3 个 |
| `advanced` 进阶覆盖 | 难度 ≥4 节点数 / `targetAdvanced`（2） | 进阶知识点（难度≥4）3 个，目标 2 个 |
| `core` 核心覆盖 | 重要性=3 节点数 / `targetCore`（2） | 核心知识点（重要性=3）1 个，目标 2 个 |
| `practice` 实践内容 | 正文 ≥20 字的节点数 / 节点总数 | 具备详细正文（≥20 字）知识点 4 个，共 5 个 |
| `source` 来源多样性 | 证据涉及不同来源数（resourceId 或 URL 去重）/ `targetSources`（3） | 证据来源 2 个，目标 3 个 |
| `evidence` 证据完整度 | 至少 1 条证据的节点数 / 节点总数 | 带证据知识点 2 个，共 5 个 |
| `hierarchy` 父子完整度 | 有父级节点数 / 节点总数（单节点视为 1.0，空主题 0） | 有父级知识点 4 个，共 5 个 |
| `prerequisite` 前置完整度 | 参与非 rejected 前置关系（source 或 target）的节点数 / 节点总数 | 关联前置关系的知识点 2 个，共 5 个 |

- 空主题（0 节点）：全部维度 0.0，总分 0.0。
- **总分（0–100，两位小数）** = 100 × Σ(weightᵢ × scoreᵢ) / Σweightᵢ；权重可逐项配置（非负、总和必须 >0，否则 `InvalidArgument`）；证据缺失时 `evidence` 维度为 0 且进入加权平均，不会因为缺证据而被忽略/抬高。
- `weights_json` 记录 9 项权重；`scores_json` 记录每个维度 `{score, weight, detail}`；`gaps_json` 记录缺口数组 `{type, dimension, nodeId, keyword, description, severity}`。

### 2.2 缺口规则

1. **维度零覆盖** `dimension_zero`：权重 >0 且得分 = 0（严重度 1.0，建议词「<主题> <维度标签>」）。
2. **维度低覆盖** `dimension_low`：权重 >0 且 0 < 得分 < `lowThreshold`（默认 0.5，严重度 `1 - score`）。
3. **只有名称无内容** `empty_content`：节点 `description` 与 `content` 均 trim 为空（关联 `nodeId`，建议词=节点名，严重度 0.8）。
4. **缺少前置** `missing_prerequisite`：难度 ≥3 且未参与任何前置关系的节点逐个生成（建议词「<节点名> 前置知识」）；若主题有节点但完全没有前置关系，至少补一条主题级缺口（「<主题> 前置知识」）。
5. **来源单一** `single_source`：有节点且不同来源数 ≤1（建议词「<主题> 更多来源」）。

### 2.3 缺口转扩展任务

- `createExpansionTask(assessment, &taskId)`：校验 `subjectId>0`、topic 非空、`gaps` 非空（否则 `InvalidArgument`）与主题可写（归档 → `PermissionDenied`）。
- 创建 `discovery_tasks`（`rootTopic="<topic> · 覆盖度补全"`、language=`zh`、默认 config `maxDepth=2,maxNodes=50,maxPages=20,maxTotalQueries=50`、状态 `queued`），每个缺口生成一条 `discovery_nodes` pending 节点（keyword=缺口建议词，normalized 经 `TermNormalizer`，priority=`1 - 0.5*severity` ∈ [0.5,1]，`source_origin="coverage_gap"`，`reason`=缺口说明）；重复归一关键词由节点唯一键幂等跳过。
- 任务可由 E11-E `KnowledgeDiscoveryEngine::run` 直接续接消费。

### 2.4 声明文案

`CoverageService::disclaimer()` 固定返回「估计覆盖度：基于当前已采集内容与规则估算，仅用于提示学习盲区与补充方向，实际知识范围以学习目标为准。」——包含「估计覆盖度」，不含「完整覆盖」「全网」「穷尽」等过度承诺字样（测试断言）。

---

## 3. schema v22 与备份

- `coverage_assessments`：`subject_id` NOT NULL → subjects ON DELETE CASCADE；`task_id` 可空 → discovery_tasks ON DELETE SET NULL；JSON 文本列默认 `{}`/`[]`；`created_at` 由 `Database::nowIsoUtc()` 写入。
- 迁移事务内建表建索引，失败整体回滚且 `user_version` 不提升；v1/v4/v19 降级测试脚本补充 `DROP TABLE coverage_assessments` 后重放迁移全过。
- `BackupService::coreTables()` 纳入 `coverage_assessments`（19 → 20），`kf_backup` 断言同步。

---

## 4. 测试与验收

- 新增 `kf_discovery_coverage` 套件（10 项 = 8 槽 + init/cleanup）：
  1. `schemaV22CreatesCoverageTableAndRepositoryRoundTrip`：schema=22、表与两索引存在、save/find/list/remove 往返、task_id 可空、参数校验与 NotFound；
  2. `emptySubjectScoresZeroAndDisclaimerAvoidsOverclaim`：空主题 9 维全 0/总分 0、9 条 `dimension_zero` 缺口、算法标识、声明文案含「估计覆盖度」且不含「完整覆盖/全网/穷尽」；
  3. `assessComputesDimensionScoresAndHonorsWeights`：5 节点 fixture 逐维度得分断言、总分=加权平均、只保留证据权重 → 40.0、只保留领域权重 → 62.5、detail 非空；
  4. `missingEvidenceDoesNotInflateOverallScore`：证据维度权重独占时无证据 0 分有证据 50 分、默认权重下有证据总分更高、无证据主题 evidence=0；
  5. `gapsDetectEmptyContentMissingPrerequisiteAndSingleSource`：孤立知识点同时命中 `empty_content`（nodeId/keyword/severity）、`missing_prerequisite`、`single_source`、`dimension_zero(prerequisite)`、`dimension_low(domain)`；
  6. `lowThresholdProducesDimensionLowGaps`：lowThreshold=0.8 时领域 0.5 产生 `dimension_low`（严重度 0.5、说明含维度标签、建议词含主题）；放宽阈值后消失；非法阈值/目标值 `InvalidArgument`；
  7. `expansionTaskCreatesPendingNodesAndProtectsArchivedSubject`：缺口转任务（rootTopic 含「覆盖度补全」与主题、Queued、节点数=缺口数、全部 pending、`coverage_gap` 来源、优先级范围、含前置知识建议词）；空缺口/非法参数；归档主题评估可读但保存与转任务 `PermissionDenied`；
  8. `assessAndSavePersistsJsonLinkTaskAndValidatesArguments`：关联任务时 topic 取 rootTopic、落库回读字段/algorithm/version/createdAt、三个 JSON 结构校验（9 权重/9 维度含 detail/缺口数组）、listBySubject、非法参数（subjectId=0/不存在、权重全 0/负、跨主题任务 NotFound）、不关联任务用自定义主题且 task_id 存 NULL。
- 本地全量门禁：**49/49 套件通过、0 warning、718 项用例**（`build-e11d`，`warnings.txt` 0 字节）；`kf_database` 21、`kf_discovery_repo` 19、`kf_backup` 12、`kf_perf` 7 等同步通过。
- 变异测试 **4/4 被捕获**（备份 `/tmp/e11ef_mut_backup/CoverageService.cpp`，恢复后 `diff -q` 一致并复跑全绿）：
  1. 不统计带证据知识点 → 3 项失败；
  2. 移除维度零覆盖缺口分支 → 2 项失败；
  3. 移除来源单一缺口 → 1 项失败；
  4. 移除扩展任务的归档主题保护 → 1 项失败。
- schema v21 → **v22**；版本保持 0.0.4、未打 tag、未发 Release。

### CI 记录

- commit：`6e91e64`
- main run：`49787182707`（2026-12-16T11:35:06Z ~ 11:46:36Z，conclusion **cancelled**：后续 E11-H 提交 `df56e7e` 的 push 触发新 run，按仓库 `concurrency`（`cancel-in-progress: true`）取消了本次 run）
- 三车道（macOS arm64 / macOS Intel x64 / Windows x64）：Windows x64 **success**（11:35:09Z ~ 11:42:40Z）、macOS arm64 **success**（11:35:10Z ~ 11:40:59Z）、macOS Intel x64 **cancelled**（11:35:10Z ~ 11:46:36Z 被取消，未完成）；macOS Intel 车道由后续累计代码的 run `49791112068`（head `5c5941a`，含 E11-G 全部改动）三车道 success 复验
- release job：cancelled（非 tag，本批不打 tag、不发 Release，版本保持 0.0.4）

---

## 5. 已知限制

- 评分是**规则启发式估计**，不是完整度证明；维度目标值（8/3/2/2/3）为经验默认，可按主题调整 `CoverageOptions`；本批不做自动标定。
- 来源多样性以证据关联的 resourceId/URL 去重统计，不评估来源权威性/可信度差异。
- 缺口转任务只生成顶层 pending 节点（不自动预填维度查询模板）；任务仍需由引擎/界面启动执行。
- 未接入界面（覆盖率展示留 E11-J）；无定时自动重评。
- v22 表纳入备份核心表，旧版本应用打开 v22 库会因 schema 版本较高而拒绝（符合既有版本升级策略）。

---

## 6. 下一步

**E11-H 可选 LLM 增强与无 AI 降级**（`OpenAiCompatibleEnhancer` 真实 OpenAI 兼容客户端、环境变量配置默认关闭、JSON/证据校验、失败回落规则、`kf_discovery_llm` 本地 fixture 测试）。
