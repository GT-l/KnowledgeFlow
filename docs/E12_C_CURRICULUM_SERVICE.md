# E12-C：知识体系 → 课程模块自动组织

> 基线：`main` @ `0586538`（E12-B 修复后，58/58 套件、0 warning，CI run `50452917885` 三车道全绿）。
> 版本仍 0.0.13，schema 仍 v23（本批无 schema 变更），按 E12-A 决策 4 在 E12-J 统一发 v0.1.0。

## 1. 目标与边界

把已确认的知识体系（知识点 + 依赖 DAG）组织成三级课程结构：主题 → 模块 → 课时。

**本批做**：`CurriculumService`（纯规划）、`CurriculumRepository::rebuildFromKnowledge`（事务化重建）、`CurriculumGenerationJob::startFromKnowledge`（后台批量预生成）、DAG 顺序回归测试。

**本批不做**（后续批次）：学习内容写作与分领域模板（D）、以课时为单位重排课与四类任务（E）、独立学习界面（F）、练习判分（G）、界面接入（I）。本批不新增 UI 按钮——按 E12-A 决策 3，v22 老主题升级为课程的按钮在 E12-C/I 提供，本批先把服务与 API 做实。

## 2. 顺序纪律（E12-B §1.3 冻结契约的落地）

| 约束 | 实现 | 验证 |
|---|---|---|
| 课程先后只能来自依赖 DAG | `CurriculumService::preview` 按 `DependencyGraph::topologicalOrder` 遍历，模块 order_index / 课时 order_index 全部由此派生 | `dagOrderOverridesImportance`：低 importance 的前置排在高 importance 后继之前；落库后复查真实 `order_index` |
| pack 顺序不得落库为 order_index | 本批不读 pack；E12-B 的 `CurriculumPlanner` 仍按 pack 顺序建课，但其结果不进入 E12-C 重建路径 | `moduleOrderFollowsDagLevels` |
| importance/score 不得影响先后 | `preview` 从不读取 `KnowledgeNode::importance/score`；测试用 importance 1 vs 3 反向设置 | 同上 |
| 环/缺前置不静默裁剪 | 环内/被环阻塞节点排在可排序部分之后（按 id 升序），写入 `CurriculumBuildReport.cycleCount` / `cycleExplanations` / `notes` | `cyclicNodesAreReportedNotDropped`：3 个知识点都有课时，环有解释 |
| 每知识点主教学归属 | 每个课时写 `knowledgeKeys=[知识点id]`，`saveOutline`/`insertOutline` 落 `lesson_knowledge_mapping(teaching_role='primary')` | `everyLessonHasPrimaryKnowledgeMapping` |

## 3. 数据结构与 API

### `Domain/Curriculum.h` 新增
- `CurriculumBuildOptions`：`dependency`（依赖图准入选项）、`includeIsolated`、`lessonsPerModule`（每模块课时数，0=单模块）、`algorithmVersion`。
- `CurriculumBuildReport`：`knowledgeNodeCount` / `scheduledCount` / `moduleCount` / `cycleCount` / `blockedByCycleCount` / `isolatedCount` / `missingPrerequisiteCount` / `skippedPendingCount` / `orderFromDag` / `cycleExplanations` / `notes`。

### `Application/CurriculumService`
- `preview(subjectId, options, QList<ModuleDraft>*, CurriculumBuildReport*)`：只算不落库。复用 `DependencyService::build` 做准入门槛，不自行判定关系有效性（避免两套顺序来源）。
- 模块分组：按 `lessonsPerModule` 切片；切片只影响展示分组，不改变全局拓扑序。

### `Infrastructure/CurriculumRepository`
- `rebuildFromKnowledge(subjectId, modules, algorithmVersion, outLessonIds)`：事务内先检查主题状态（归档只读拒绝）与 `user_modified=1` 课时（存在即拒绝，不覆盖用户修改），再 `DELETE curriculum_modules`（外键 CASCADE 级联清课时/章节/映射），最后按入参顺序写入。
- 内部抽出 `insertOutline`，`saveOutline`（追加）与 `rebuildFromKnowledge`（替换）共用，避免重复 SQL。

### `Application/CurriculumGenerationJob`
- `startFromKnowledge(subjectId, options)`：工作线程调用 `preview` + `rebuildFromKnowledge`，UI 线程零阻塞；环/孤立数量通过 `finished` 信号的 `status` 与 gap 列表回传。

## 4. 关键决策

- **模块按拓扑层切片，不按领域分类**：领域分类（pack 维度）是 E12-B 的生成输入，不是学习顺序来源。按拓扑层切片保证"先修在前"，且切片的边界不影响课时全局顺序。
- **用户修改课时保护**：只要主题里有 `user_modified=1` 的课时就拒绝重建（返回 `PermissionDenied`），不做"保留用户课时 + 重建其余"的复杂合并——那会产生难以解释的混合课程。按 E12-A 决策 3 的精神，破坏性操作必须用户显式确认。
- **环处理**：不自动删关系（`DependencyService::excludeRelation` 需用户点），只报告 + 把环内节点排到末尾。这与 B04 的"修复必须由用户点"纪律一致。
- **J 的 status 回传格式**：`modules=N lessons=N cycles=N isolated=N orderFromDag=1`，供 UI 与测试断言。

## 5. 验证与门禁

- 新增 `kf_e12c_curriculum` 测试套件（7 槽）：DAG 顺序覆盖 importance、模块分层、环报告不裁剪、primary 映射、preview 不落库、用户修改保护、后台 Job 真跑通。
- 本地全量门禁：`BUILD_DIR=build-e12c-fix bash scripts/run_tests.sh`（结果见 PROJECT_PLAN.md 状态块）。
- CI 三车道 run 号回填 PROJECT_PLAN.md。

## 6. 写入后续批次的硬约束

- **E12-D**：`lesson_sections` 生成必须按本批 DAG 顺序消费课时；不得重新引入 pack 顺序。
- **E12-E**：`StudyPlanService` 排课只能用本批重建出的课时 order_index；`importance/score` 禁止作为顺序来源；`test_e12e_dag_order.cpp` 必须复用 `CurriculumService` 的 DAG 序断言。
- **E12-F/I**：UI 接入 `CurriculumService::preview` 与 `CurriculumGenerationJob::startFromKnowledge`，不用手写假数据。
