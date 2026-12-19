# E12-E：每日课程编排与智能计划

> 日期：2026-12-19
> 范围：以课时为单位的排课（new/practice/quiz/review 四类任务）、复习与测试计入预算、
> 未完成顺延、修改留痕、简化参数入口。schema v23 → v24（重建 `daily_tasks` 扩展 task_type CHECK）。

## 1. 根因（E12-A §1 硬事实 4/5）

旧 `StudyPlanService` 以 `knowledge_points` 为排课单位，只产出 `new` 一种任务，
不读课程课时、不读依赖 DAG、不排复习/测试，`Practice` 等类型在 `daily_tasks.task_type`
的 CHECK 约束里根本不存在。E12-C/D 落库的课程（模块 → 课时 → 16 项教学章节）在排课时
完全没被消费——课程与每日计划之间仍是断的。

## 2. 实现

### 2.1 数据层（schema v24）

- `daily_tasks.task_type` CHECK 扩为 `('new','practice','quiz','review','summary')`。
  SQLite 无法 ALTER CHECK，迁移 `kMigrationV24` 重建表：建 `daily_tasks_v24` → 原样拷贝
  （含 v23 的 `lesson_id`）→ 删旧表 → 改名 → 重建索引。
- 外键处理：`PRAGMA foreign_keys` 只能在事务外切换。迁移期间临时关闭，重建完成后恢复
  并做 `PRAGMA foreign_key_check`；`study_records.task_id` 的历史引用在删旧表瞬间不会
  被 `ON DELETE SET NULL` 清空，改名后仍指向同名新表。
- `Domain/StudyPlan.h`：`TaskType` 增加 `Practice`、`Summary`；`DailyTask.lessonId`；
  `PlanGenerationResult` 增加 `usedCurriculum`、四类任务计数、`rescheduledCount`、`algorithm`。
- `PlanRepository`：任务读写 `lesson_id`；新增 `recordRevision`（写 `plan_revisions`）
  与 `listCompletedLessonIds`。

### 2.2 课程排课（`StudyPlanService::computeCurriculumTasks`）

适用条件：主题存在 `ready` 课时（`CurriculumRepository::listReadyLessons`）。
没有课时的旧主题原样走旧知识点排课（兼容旧数据，`usedCurriculum=false`）。

- **唯一顺序来源**：`ready` 课时按模块 `order_index` → 课时 `order_index`（E12-C 由依赖
  DAG 拓扑序落库）。不读 importance/score，不跳着挑小课时。
- **每日预算**：`dailyMinutes × reviewRatio` 用于到期的复习/练习/测试
  （`reviewRatio=0` 明确表示不排复习类任务），其余用于新课时。
- **四类任务**：
  | 类型 | 触发 | 估算时长 |
  |---|---|---|
  | `new` | 按课程顺序取未完成课时 | 课时 `estimated_minutes` |
  | `review` | 学后第 1 个学习日 | `max(5, est/4)` |
  | `practice` | 学后第 3 个学习日 | `max(8, est/2)` |
  | `quiz` | 每学满 3 个课时，下一学习日 1 次阶段测试 | `max(10, 窗口总时长/4)` |
- **预算执行**：每日先排到期复习类（按 `dueDay`、生成序确定性排序），装不下的顺延到
  下一个学习日；再排新课时，装不下就停下留到明天；单日总时长超过 `dailyMinutes`
  时如实写入 `overloadedDates`，不隐藏。
- **未完成顺延**：重排时起点早于今天 → `rollForwardForToday` 以今天重新起算（保留原跨度），
  未完成课时重新进入待学队列；`rescheduledCount` 记录被顺延的过期未完成任务数；
  已完成任务保留不删。
- **修改留痕**：首次生成与重排各写一条 `plan_revisions`（`algorithm=e12e-curriculum-plan`,
  version `e12e-curriculum-v1`），摘要含「新学 / 练习 / 测试 / 复习」数量与顺延数。
- **简化参数**：`generateSimplified(subjectId, dailyMinutes, days)`——主题 + 时长 + 周期三参数，
  从今天起连续每天学习（含周末），复习比例默认 0.3。

## 3. 测试（`src/tests/test_e12e_curriculum_plan.cpp`，9 槽）

1. `lessonsScheduledInCourseOrder`：new 任务课时顺序 == 课程落库顺序（DAG 拓扑序）
2. `fourTaskTypesAndBudgetHonored`：四类任务均产出；每天不超预算或如实标超载；任务类型落库读回
3. `reviewShopTasksUseReviewBudgetNotNewBudget`：复习任务只占复习预算
4. `simplifiedPlanStartsTodayAndCoversCycle`：三参数入口从今天起、只在周期内
5. `incompleteTasksRollForwardToToday`：过去日期的未完成任务顺延到今天及以后，`rescheduledCount` 一致
6. `regenerationWritesExplainableRevision`：生成与重排都写 `plan_revisions`
7. `lessonIdPersistsThroughFindTask`：`lesson_id` 落库读回
8. `v24CheckAllowsPracticeAndSummaryTypes`：重建后的 DDL 含 practice/review/summary/lesson_id
9. 既有 61 槽全部回归通过

## 4. 验证

- 本地全量门禁：**61/61 套件通过、0 warning**（macOS arm64 / Qt 6.9.3 / Ninja）。
- schema v23 → v24；版本保持 0.0.13，未打 tag、未发版（E12-J 统一发 v0.1.0）。
- 限制：`summary` 任务类型已可落库，但每日总结生成在 E12-H 闭环里接入；
  排课不读取 `lesson_progress`（E12-F 引入），只按 `daily_tasks` 的 completed 判定已完成课时。
