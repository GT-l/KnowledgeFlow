# D03 学习路径界面 · 交付说明

> 批次：D03（阶段四「界面整合」第三批）。依赖 C04（个性化学习路径服务层）、B04（依赖图）、B07（掌握度）。
> 门禁：本地 **39/39 套件、0 warning、559 项用例**（549 → 559，新增 `kf_learning_path_ui` 10 项）；无 schema 变更。CI run `49472621058` 三车道全 success（release skipped，非 tag 不发版）。

## 1. 交付内容

| 层 | 文件 | 说明 |
|---|---|---|
| Presentation | `pages/LearningPathPage.{h,cpp}` | 「学习路径」页：主题选择 + 目标勾选 + 预览 + 应用并保存 + 已保存路径（查看快照 / 撤销） |
| Presentation | `MainWindow.{h,cpp}` | 新增 `PageLearningPath`（导航 12 → 13 项，位于「知识依赖图」与「学习计划」之间）；`AppServices` 增加 `learningPath` |
| Presentation | `main.cpp` | 创建 `LearningPathService` 并注入 |
| 测试 | `src/tests/test_learning_path_ui.cpp` | `kf_learning_path_ui` 10 项（含 init/cleanupTestCase） |
| 测试 | `src/tests/test_ui.cpp`、`src/tests/test_import_ui.cpp` | 导航项 12 → 13 |

**无 schema 变更**：`learning_paths`（v18）及步骤 JSON 快照全部复用。界面只调用 `LearningPathService::{preview, apply, revoke, find, list}` 与 `KnowledgeService::list`、`SubjectService::list`，不自行计算路径、不直接写库。

## 2. 页面行为口径

1. **主题选择**：下拉列出真实学习主题（`SubjectService::list`）；暂停/归档主题附状态后缀（如「（已归档）」）。切换主题时清空预览并重新加载目标与已保存路径。
2. **目标知识点**：只列出本主题 `review_status='confirmed'` 且未合并（`merged_into_id=0`）的知识点（与 B04/C04 同口径）；每行显示名称与约需时长，可多选勾选。没有已确认知识点时提示先去「知识体系」确认。
3. **参数**：「补齐前置」勾选（默认开；取消后只排目标本身）；「路径名称」可留空（服务层回落默认「学习路径」）。
4. **预览路径**：调用 `preview` **只算不落库**。步骤列表每行显示 `序号. 名称 [目标/补齐前置/已掌握（跳过）/循环依赖（阻断）] · 约 N 分钟 · 掌握度 0.xx（不确定）`，跳过与环阻断行用次要色并标注「不排入学习」，下一行显示服务层给出的解释（explain）；摘要与说明（`summary` / `notes`）原样展示，含补齐前置数、跳过已掌握数、环阻断与缺失目标提示。未勾选目标时如实提示「请至少勾选一个目标知识点」。
5. **应用并保存**：调用 `apply` 单事务落一条路径快照；成功后步骤列表显示本次结果、摘要更新、已保存路径刷新并选中新行，状态写明「已保存学习路径 #id：…」。空路径/跨主题目标等由服务层拒绝并显示原因。
6. **已保存路径**：来自 `list(subjectId)`，每行 `#id [进行中/已撤销] 名称 · N 步 · 创建时间` + 摘要。
   - **查看所选快照**：`find` 读取落库快照并显示步骤——知识点改名或依赖变化后旧路径**不漂移**（快照为 C04 既定口径）。
   - **撤销所选**：`revoke` 只改状态为 `revoked` 并写 `revoked_at`，列表行变为「[已撤销]」，历史行保留不删除；未选中时如实提示先选择。
7. **归档主题只读**：预览（读）可用；保存/撤销由服务层 `requireWritableSubject` 拒绝，界面显示「保存路径失败：没有执行此操作的权限（subject N is archived (read-only)）」，不落库。
8. **服务不可用**：`LearningPathService` / `SubjectService` / `KnowledgeService` 任一为 nullptr 时显示「学习路径服务不可用」，不创建任何操作按钮。

## 3. 测试（`kf_learning_path_ui`）

| 用例 | 断言 |
|---|---|
| `pageIsWiredAndNavigable` | 导航 13 项含「学习路径」，真实 `LearningPathPage`，主题下拉含真实主题；目标列表仅 3 个已确认知识点（候选「路径候选 词条」不出现）；预览/应用/查看快照/撤销按钮与步骤、已保存列表齐全 |
| `pageStatesUnavailable` | 仅注入主题服务时显示「不可用」且无预览按钮 |
| `previewShowsOrderAndDoesNotPersist` | A→B→C 链上选目标 C：步骤 3 条按拓扑序 A/B/C，A 标「补齐前置」、C 标「[目标]」，摘要含「补齐前置 2」，状态含「尚未保存」，`list()` 为空（未落库） |
| `applySavesSnapshotAndListsIt` | 路径名「冲刺目标」保存后返回 id>0，状态含「已保存学习路径 #」，已保存列表新行含「[进行中]」「冲刺目标」「3 步」；库内路径 Active、3 步、名称一致 |
| `masteredTargetIsSkipped` | A/B 掌握度 0.95 且非 uncertain、目标 C：步骤 3 条 = 目标在前 + 两条「已掌握（跳过）」，摘要含「需学 1 步」「跳过已掌握 2」 |
| `revokeSelectedPathKeepsHistory` | 保存后列表 +1 行且自动选中；撤销成功后状态含「已撤销路径」，该行仍保留并标「[已撤销]」；库内状态 Revoked、`revokedAt` 非空、步骤仍 3 条 |
| `archivedSubjectCannotApply` | 归档主题下拉标注「已归档」；预览可成功（只读）；保存返回 0 且状态含「保存路径失败」「archived」；该主题无落库路径 |
| `loadSelectedPathShowsSnapshot` | 保存后把知识点 A 改名，查看所选快照仍显示旧名「路径A 基础」、不含「已改名」，状态含「快照」（快照不随改名漂移） |

## 4. 已知缺口与取舍

1. **不支持手工调整步骤顺序或增删步骤**：C04 的 `PathDiff` 服务能力未接入界面；如需变化请重新勾选目标生成新路径，旧路径保留为快照可查看/撤销。
2. 路径页只展示服务层给出的掌握度数字，不提供「已掌握阈值」滑杆（服务默认 0.85，且无灵敏度分析结论）。
3. 目标列表不显示每个知识点的掌握度/难度/依赖数（避免在界面层二次解释算法字段）；如需查看请到「知识依赖图」「学习统计」。
4. 路径保存后不会自动生成学习计划或今日任务（计划仍在「学习计划」页生成）。
5. 阶段三剩余界面（限时考试、报告导出）当时仍为服务层 API，已在 D04 接入（见 `docs/D04_EXAM_REPORT_UI.md`）；D03 未发新版（仍是 v1.0.0）。
