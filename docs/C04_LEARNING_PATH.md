# C04 个性化学习路径 · 交付说明

> 后续更新：**D03** 已把预览/保存快照/查看快照/撤销接入「学习路径」页（`docs/D03_LEARNING_PATH_UI.md`），本文件保留服务层口径。

> 批次：C04（阶段三第五批）。依赖 B04（依赖图）、B05（估时）、B07（掌握度）、C00（主题隔离）。
> 门禁：本地 **31/31 套件、0 warning、478 项用例**（464 → 478，新增 `kf_learningpath` 14 项）；schema v17 → **v18**（`learning_paths`）。

## 1. 交付内容

| 层 | 文件 | 说明 |
|---|---|---|
| Domain | `LearningPath.h` | `PathStep`/`PathReason`/`PathOptions`/`PathResult`/`LearningPath`/`PathDiff`（全带字符串词表，可落库可回读） |
| Infrastructure | `LearningPathBuilder.{h,cpp}` | 纯计算：前置闭包 + 已掌握剪枝 + Kahn 拓扑序 + 环阻断 + 截断计数 |
| Infrastructure | `LearningPathRepository.{h,cpp}` | `learning_paths` 读写（insert/find/list/revoke/count），步骤存 JSON 快照 |
| Application | `LearningPathService.{h,cpp}` | 取数编排 + preview/apply/revoke/list + SubjectGuard 归档只读 |
| Database | `Database.{h,cpp}` | v18 迁移：`learning_paths` + 两个索引 |
| 测试 | `src/tests/test_learningpath.cpp` | `kf_learningpath` 14 项 |

## 2. 核心口径（批次提示词逐条落地）

1. **目标导向**：用户指定一个或多个目标知识点，系统沿依赖补齐全部前置；目标 id 不在主题内计入 `missingTargets` 并说明，不静默丢、不跨主题拉数据（C00 硬隔离）。
2. **跳过已掌握**：非 uncertain 且 mastery ≥ 阈值（默认 0.85）的节点视为已掌握，**连同其整条上游一并跳过**——掌握就意味着前置已具备，再补是浪费时间；跳过项仍出现在清单里（`skip=true`）并给出人话解释，用户能看清「跳过了什么、为什么」。
3. **补齐前置**：依赖边复用 B04 的准入结果（confirmed / 高可信规则），pending 关系不进路径；每条前置步骤标注「为达到目标必须先掌握」。
4. **拓扑序可解释**：Kahn 排序，同层按 id 升序保证确定性；每步带 `order`、`reason`、`explain`。
5. **环如实阻断**：B04 检出的环上节点及被环阻塞的节点不硬排，计入 `cycleBlocked`、置 `hasCycle`，路径清单标记「循环依赖（阻断）」，让用户先去修复依赖图。
6. **可预览 / 可撤销**：`preview` 只算不落库；`apply` 单事务落一条**路径快照**（步骤 JSON 随路径存，不随知识点改名漂移）；`revoke` 只改 `status=revoked` + `revoked_at`，历史行不删不改。

## 3. 估时与掌握度来源

- 预计时长取 B05 有效值：人工覆盖 > 算法估计 > 知识点自身字段。
- 掌握度取 B07：无记录 = 0.5 + uncertain（不猜测已掌握）。
- 只纳入 `confirmed` 知识点（候选/归档不进路径，与 B04 同口径）。

## 4. schema v18

```sql
learning_paths(
  id, subject_id → subjects ON DELETE CASCADE,
  name, goal, target_ids_json, status CHECK(active|revoked),
  step_count, algorithm, algorithm_version, summary,
  created_at, revoked_at NOT NULL DEFAULT '', steps_json)
idx_path_subject(subject_id, created_at)
idx_path_status(status)
```

- 主题删除 → 路径级联消失（`cascadingDeleteRemovesPaths` 覆盖）。
- `revoked_at` 是 NOT NULL：仓储显式绑空串而非 NULL（C00 同类教训：null QString 被 Qt 绑成 SQL NULL 会触发约束失败）。

## 5. 测试（`kf_learningpath` 14 项）

纯 Builder：目标 + 前置闭包（A→B→C 拓扑序与 reason）、已掌握目标跳过整条上游、关闭前置补齐、环阻断、缺失目标报告、同输入逐字节确定。
Service：preview 不落库、apply 落快照可回读（含目标 JSON）、revoke 软删除不改快照、跨主题目标拒绝（零步骤不落库）、归档主题 apply 被拒、主题删除级联清路径。

## 6. 已知缺口与取舍

1. **路径是快照，不自动更新**：知识点改名或依赖变化后旧路径保持生成时的样子——这是刻意的（可复查），用户如需最新路径可重新 preview/apply。
2. **界面范围**：D03 已接入「学习路径」页（预览/保存/查看快照/撤销）；仍不支持手工调序/增删步骤（`PathDiff` 未接入界面）。
3. **不做路径有效性评估**：没有真实学习结果金标准，不报「这条路径好不好」，只承诺「规则按说明执行、每步都能指回数字」。
4. **已掌握阈值可配置但未做灵敏度分析**：默认 0.85 沿用 B08，用户可调，但不承诺某阈值的准确率。
5. **环只能报告并阻断，不自动修复**：修复入口在 B04 依赖图，本批次不重复实现。
