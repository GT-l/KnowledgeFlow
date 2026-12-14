# B08 自适应计划 V2

> 批次：B08 ｜ 算法版本：`b08-adaptive-v1` ｜ schema：v12（`plan_revisions`）
> 代码：`src/Domain/AdaptivePlan.h`、`src/Infrastructure/AdaptivePlanBuilder.*`、`PlanRepository`（applyAdaptive / listRevisions）、`src/Application/AdaptivePlanService.*`
> 测试：`src/tests/test_adaptive.cpp`（14 项，`kf_adaptive` 套件）

## 1. 目标

在 B04 依赖图、B05 有效估时、B06 到期复习、B07 掌握度的基础上重排每日任务，并满足：

1. **保留**已完成任务与用户锁定任务（不改期、不删除）；
2. 依赖约束：前置必须已完成、已掌握，或排在**更早**的日期；
3. 到期复习优先，复习排不下时**硬排并标记超载**（不静默丢复习）；
4. 掌握度已达标（非不确定且 ≥ 0.85）不再排新学；
5. 重排**之前**能拿到差异预览，预览与应用结果一致；
6. 每次应用留一条 `plan_revisions` 历史，只增不改。

## 2. 输入

| 输入 | 来源 |
|---|---|
| 计划区间 / 每日分钟 / 复习比例 / 每周学习日 / 每日新学上限 | `study_plans`（用户设置已持久化） |
| 现有任务（含 completed / locked） | `daily_tasks` |
| 知识点与有效估时 | `knowledge_points` + B05 `COALESCE(user, algorithm, 原值)` |
| 掌握度 | B07 `knowledge_mastery`（无记录 → 0.5 且不确定） |
| 到期复习 | B06 `review_states.due_date <= 计划结束日` |
| 依赖边 | B04 `DependencyGraphBuilder`（只含 confirmed 或规则 ≥0.60） |

## 3. 算法步骤

```
1. 固定：completed / locked 任务占住原日期与预算，并计入差异的「保留」；
2. 复习：按到期日 → 重要性排序；排进第一个还有复习预算的日期；
   全排不下 → 排到目标日并记入 overloadedDates；
3. 新学候选：排除已完成、已锁定、当天已复习、掌握已达标、循环依赖节点；
   排序：重要性降序 → 掌握度升序 → 时长升序 → id 升序；
4. 逐日填新学：预算 = dailyMinutes×(1−reviewRatio) − 已占用；
   前置必须 已完成 / 已掌握 / 排在更早日期；装不下就留到后面；
5. 剩余候选必须解释：前置不满足 → blockedByDependency；否则 unscheduledNew；
6. 差异：旧 pending 与新任务按 knowledgeId 对齐 → 新增/移除/改期/不变；
   completed/locked 单独计「保留」，不参与对齐。
```

`maxNewPerDay`（计划配置与选项取较严者）与 `maxReviewsPerDay` 均生效。

## 4. 差异预览与历史

- `preview(planId)`：只计算，不写库（测试断言任务 id/日期/状态与 revision 数量不变）；
- `apply(planId)`：单事务 = 删除「未完成且未锁定」任务 → 写入新任务 → 写入 `plan_revisions`；
- `PlanDiff`：`added / removed / moved / keptCompleted / keptLocked / unchanged`、新增与复习分钟数、超载日期、中文摘要；
- `listRevisions(planId)`：按时间倒序，含每次的计数与摘要，历史只增不减。

## 5. 保留规则（硬约束）

| 对象 | 处理 |
|---|---|
| completed 任务 | 永久保留，原日期不动，并占用当日预算 |
| locked_by_user 任务 | 永久保留，原日期不动，并占用当日预算 |
| 其他 pending/in_progress/skipped | 可被重排（删除后按新结果写入） |
| `review_records` / `study_records` / `plan_revisions` | 不删除、不改写 |

## 6. 边界与降级

- 计划不是 `active`（已完成/已取消）→ `InvalidArgument`，不重排；
- 循环依赖节点不排，`blockedByCycle` 计数并在摘要提示「需先在依赖图页修复」；
- 依赖边指向的节点不在计划范围（如已归档）→ 由 B04 过滤，不产生死锁；
- 无每日预算（`newCap=0`）→ 新学全部 `unscheduledNew`，不强行超载；
- 复习预算不足 → 超载而非丢弃（复习有时效性，丢一次等于打乱 SM-2 节奏）。

## 7. 验证

- 本地门禁：22/22 套件、0 warning、327 项用例（新增 `kf_adaptive` 14 项）；
- 覆盖：已完成/锁定保留且不改期、前置强制先后、已掌握跳过、到期复习只排一次且不重复新学、复习超载如实标记、差异计数自洽、apply 写任务+历史、preview 不改库、循环依赖阻塞、容量不足如实计数、每日上限、锁定任务占预算、非 active 计划拒绝、二次 apply 幂等且历史累加。

## 8. 已知限制

- **未做学习效果评估**：重排是否让学生学得更快/更牢，缺对照实验数据；
- 依赖只覆盖同一主题（跨主题前置属 C00/C04）；
- 复习排在「到期日或之后」，不考虑用户当天实际空闲时段（没有日历集成）；
- 学习进度为 0 的新计划也会重排（结果通常与初始生成一致）；
- 应用后若用户手动改任务，下一轮重排会以其为新基线（没有版本回滚，仅保留历史摘要）。
