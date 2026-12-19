# E12-H：掌握度、复习与自适应闭环

> 日期：2026-12-19
> 范围：schema v26 → v27（`exercise_attempts` 作答流水 + `daily_summaries` 每日总结）、
> `Domain/LearningLoop.h`、`LearningLoopRepository`、`LearningLoopService`
> （作答 → 课时掌握度/6 级状态 → SM-2 复习 → 自适应重排 → 每日总结），
> `LessonProgressService::applyEvaluation`。

## 1. 根因（E12-A §1 硬事实 6）

旧流程答题只写 `question_records`，不更新掌握度、不触发复习、不重排计划、没有每日总结；
`MasteryService`/`ReviewService`/`AdaptivePlanService`/`PacingService` 各自孤立存在，
「学完 → 练习 → 验证 → 复习」在完成课时后就断掉。

## 2. 实现

### 2.1 数据层（schema v27）

- `exercise_attempts`（只增不改的作答流水）：
  `lesson_id`（CASCADE）、`exercise_id`（CASCADE）、`knowledge_id`（SET NULL）、
  `correct/partial`（CHECK 0/1）、`score`（CHECK 0–100）、`wrong_reason`、
  `attempt_date`（调用方传入的 yyyy-MM-dd）、`created_at`；
  索引 `idx_attempts_lesson(lesson_id, id)`、`idx_attempts_date(attempt_date)`。
- `daily_summaries`：`(subject_id, summary_date)` 唯一，`payload_json` 落库每日总结；
  索引 `idx_dsummaries_subject(subject_id, summary_date)`。
- `BackupService::coreTables()` 纳入两张新表（28 → 30）。
- `LessonProgressService::applyEvaluation`：闭环写入 6 级状态（不接受 `unvisited`）与 0–100 分数；
  `setMasteryState` 保留为手动入口。

### 2.2 闭环规则（全部确定性、可解释，只消费真实流水）

| 规则 | 行为 |
|---|---|
| 加权正确率 | 最近 10 次作答：正确 100 / 部分正确 50 / 错误 0 取平均（`accuracyPercent`） |
| 连续未答对 | 末尾连续 `!correct`（含部分正确）≥3 次 → `needs_review`，掌握度封顶 35 |
| 低正确率 | 最近 ≥3 次且正确率 <40% → `needs_review` |
| 未学完 | 掌握度封顶 60，状态最高 `learning` |
| 完成 ≠ 掌握 | 只 `finishLesson` 不作答：状态保持 `completed`、掌握度 0；`completed` 后样本 <3 次封顶 80 |
| 验证线 | 已学完 + 最近 ≥3 次正确率 ≥70% 且未超时 → `verified` |
| 掌握线 | 已学完 + 最近 ≥5 次正确率 ≥85%、无连续未答对且未超时 → `mastered` |
| 超时 | 累计真实耗时 > 预估分钟 ×2 → 掌握度封顶 45，不升级 `verified/mastered`（最高 `completed`） |
| 答错复习 | 作答 `!correct` 且知识点已确认 → `ReviewService::grade(knowledgeId, 1, today)`（SM-2 q=1：间隔重置 1 天、EF 下调、lapses+1）；答对不写复习流水，仅更新掌握度 |
| 课后自动 enroll | `finishLesson` 成功后调 `ReviewService::enroll(subjectId, 次日)`（幂等，为所有已确认知识点建初始状态） |
| 长期未复习 | 逾期 ≥7 天：掌握度 ×0.8，`mastered` 降为 `verified`（分数 <60 转 `needs_review`）；逾期 ≥14 天：`needs_review` 且封顶 35；<7 天不衰减 |
| 自适应重排 | `reschedulePlan` 委托 `AdaptivePlanService::apply`（保留已完成与锁定任务、差异与历史 `plan_revisions` 留痕） |
| 知识级掌握度 | 每次作答/完成后调 `MasteryService::compute` 刷新（消费答题/复习/学习记录） |
| 每日总结 | `summarizeDay` 汇总：任务计划/完成数、当日完成课时、当日作答与正确率、到期/逾期复习数、累计 mastered/needs_review、薄弱知识点（`MasteryService::weakPoints`）+ 建议清单，JSON 落库可回查 |

- `LoopEvaluation` 回执含：状态、掌握度、加权正确率、参与判定次数、累计作答数、
  连续未答对次数、是否学完、是否超时、复习是否写入及下次复习日、**`reason` 规则依据**、`notes`。
- 归档主题只读：`recordAttempt` / `finishLesson` / `applyReviewDecay` / `summarizeDay`
  全部过 `requireWritableSubject`；`evaluateLesson` 只读不受限。
- `LearningLoopService::algorithmVersion() = "e12h-learning-loop-v1"`。

### 2.3 已有限制（如实标注）

- 课时级掌握度来自 `exercise_attempts` 流水（确定性规则）；知识级 `MasteryService` 仍消费
  旧答题/复习/学习表，尚未把 `exercise_attempts` 并入 B07 贝叶斯证据集。
- 简答/编程判分沿用 E12-G 的规则近似（要点覆盖 / 结构判定）。
- 自适应重排委托 B08 `AdaptivePlanService`（知识点粒度、保留已完成/锁定、写 `plan_revisions`）；
  本批未改 `StudySessionPage` 界面交互与每日总结展示，界面接入在 E12-I。

## 3. 测试（`src/tests/test_e12h_learning_loop.cpp`，11 槽 + init/cleanup，共 13 项通过）

1. 只完成不作答：`completed`、掌握度 0、`reason` 标明完成≠掌握；自动 enroll 复习状态到期 = 次日
2. 连续答对逐级升级：1–2 次答对 `completed`（封顶 80）→ 3 次 `verified`（100）→ 5 次 `mastered`
3. 连续答错：3 次转 `needs_review`、封顶 35、每次写 SM-2 q=1 复习流水（间隔 1 天，3 条记录）
4. 回顾后恢复：5 对 → `mastered` → 3 错 → `needs_review` → 2 对（最近 10 次 70%）→ `verified`
5. 超时：真实累计秒数 > 预估 2 倍 → 掌握度 45、6 次全对仍 `completed`、reason 标注超时
6. 部分正确：多选漏选记 partial 且按未答对累计连续次数 → 3 次转 `needs_review`；流水 partial=1
7. 长期未复习：逾期 10 天衰减 ×0.8 且 `mastered→verified`；5 天不衰减；20 天转 `needs_review` 封顶 35
8. 归档主题只读：4 个写入口 `PermissionDenied`，只读评估可用
9. 自适应重排：完成任务保留（`keptCompleted`）、写 `plan_revisions` 返回 revisionId
10. 每日总结：计划/完成/课时/作答正确率/到期复习/需回顾/建议齐全、JSON 落库可回查、重复生成覆盖不新增行
11. schema v27 断言、备份核心表 30 张含两张新表、`exercise_attempts` 列与 CHECK（score=101 被拒）
12. 既有 63 槽全部回归通过

## 4. 验证

- 本地全量门禁：**64/64 套件通过、0 warning**（macOS arm64 / Qt 6.9.3 / Ninja）。
- schema v26 → v27；版本保持 0.0.13，未打 tag（E12-J 统一发 v0.1.0）。
- 限制见 §2.3；下一批 E12-I（6 主导航 + 高级工具二级区 + 首页继续学习工作区 + 闭环入口接入）。
