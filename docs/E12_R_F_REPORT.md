# E12-R-F：掌握度与复习闭环（完成报告）

> 日期：2026-12-20
> 范围：知识级掌握度纳入真实练习作答、薄弱知识点与依据展示、SM-2 到期复习进入每日计划、调整记录与原因展示。
> 沿用 schema v29（本批无数据库结构变更）。

## 1. 已修复的问题

| 问题 | 修复 |
|---|---|
| 知识级掌握度（B07）只消费旧 `question_records` / `review_records` / `study_records`，完全不看新课程体系的 `exercise_attempts` 作答流水 | `MasteryRepository::listEvidence` 合并 `exercise_attempts`（未带 `knowledge_id` 时按课时主知识点映射回退）；`partial` 按未答对计入近期表现，与课时闭环口径一致 |
| 薄弱知识点只显示名称/分数/置信度，看不出为什么被判薄弱 | `StatsPage` 显示掌握等级（薄弱/不稳/巩固中…）与 `explanation` 判定依据（截断 70 字，来自真实流水） |
| SM-2 到期复习（`review_states.due_date`）不进入每日计划：`computeCurriculumTasks` 只排「学后第 1/3 个学习日」的通用课时复习 | 排课前按 `ReviewService::dueQueue` 取当日到期/逾期知识点，优先装入复习预算；同一次排课每个知识点只排一次；同一知识点的通用课时复习不重复排；`reviewRatio=0` 时明确不排复习 |
| 自适应重排/重新生成的调整原因只写在 `plan_revisions`，界面看不到 | `PlanPage` 新增「调整记录（原因）」`planRevisionLabel`：选中计划即显示最近 3 条修订（时间 + 摘要），应用重排后的提示附带 `result.summary` 原因 |

## 2. 修改文件清单

- `src/Infrastructure/MasteryRepository.cpp`：`listEvidence` 合并 `exercise_attempts`
- `src/Application/StudyPlanService.h/.cpp`：持有 `ReviewService`；课程排课接入 SM-2 到期复习并去重
- `src/Presentation/pages/StatsPage.cpp`：薄弱知识点等级与依据展示
- `src/Presentation/pages/PlanPage.h/.cpp`：`planRevisionLabel`、`showRevisionHistory()`、重排提示带原因
- `src/tests/test_e12r_f_mastery_review.cpp`（新增，目标 `kf_e12rf_mastery_review_tests`）
- `CMakeLists.txt`：新增测试目标

## 3. 测试（4 槽）

1. `exerciseAttemptsFeedKnowledgeMastery`：5 次真实答对后，知识级掌握度 `quizAttempts ≥ 5`、非「证据不足」、score ≥ 0.75
2. `weakPointsIdentifyAfterRepeatedWrongAnswers`：连续答错后 score < 0.55 判为薄弱，带等级与依据，并进入 `weakPoints()` 列表
3. `dailyPlanSchedulesDueSpacedRepetitionReviews`：到期复习按知识点排入当日计划，`lessonId` 回指可打开课时，只排一次，计入每日预算
4. `planPageShowsAdjustmentReasons`：计划页显示首次生成（课程排课）与自适应重排后的调整记录与原因

**结果**：`kf_e12rf_mastery_review` 通过；`kf_mastery`、`kf_review`、`kf_adaptive`、`kf_e12h_learning_loop`、`kf_e12j_acceptance` 回归全部通过。

## 4. 已知边界

- 知识级掌握度仍为确定性贝叶斯收缩公式（B07），未做真实学习者效度评估；练习作答经规则近似判分（简答/编程）。
- 到期复习在生成/重排计划时排入 `daily_tasks`；计划生成之后才新到期的知识点不会自动改计划（需重排，重排历史会记录原因）。
- 自适应重排仍需用户确认/触发（计划页「预览重排 / 应用重排」），系统不会在答题后静默改写既有计划；学习节奏调整建议由今日页「学习状态」横幅给出依据并需用户确认。
