# E12-R-D：课程组织与每日计划（完成报告）

> 日期：2026-12-20
> 范围：课程模块组织 / 真实元数据 / 先修依赖落库与校验 / 内容体量估时 / 每日计划显示具体课程。
> 不改数据库结构（沿用 v28）。

## 1. 已修复的问题

| 问题（审计/实测） | 修复 |
|---|---|
| `CurriculumService` 模块名恒为「课程体系 / 第N阶段」，说明与学习目标全是通用模板 | 按知识树层级聚类：多根 → 按根模块；单根 → 按根下第一章；层级不可用或分组键交织时回落 DAG 层（level）分组。模块名/说明/学习目标全部取自真实知识点 |
| 课时目标/难度/估时全部写死（`掌握「x」的核心概念与实践方法`、15 分钟、难度 1） | 学习目标取自知识点真实简介首句；`estimatedMinutes` 取知识点估时（5–90）；`difficulty` 取知识点难度（1–5） |
| 先修依赖只存在于 DAG 计算中，课程表 `prerequisite_lesson_ids_json` 恒为 `[]` | 由 DAG 边生成 `LessonDraft.prerequisiteKeys`，`insertOutline` 全部课时插入后回填先修课时 id |
| 无先修顺序校验 | 新增 `CurriculumValidator::checkDependencyOrder()`：先修必须排在前面；环/缺失如实报告 `orderViolationCount`，不静默 |
| 课时估时固定 15 分钟，与实际内容无关 | `ContentGenerationService` 生成后按真实章节字数推导并写回（`5 + 总字数/180`，钳制 8–90 分钟，不覆盖用户修改课时） |
| 今日/计划任务列表对课程任务仍显示知识点标题 | `StudyPlanService::lessonTitleFor()` + `TodayPage`/`PlanPage` 优先显示课时标题 |

## 2. 兼容性

- `CurriculumBuildOptions::lessonsPerModule > 0` 时保留原按数量切片与「第N阶段」命名（既有测试契约不变）。
- 多模块下课时 `order_index` 改为全局连续（跨模块不回绕），既有 e12c 顺序断言保持成立。
- 旧课程数据（16 项章节 / 旧模块名）仍可正常读取，不需要迁移。

## 3. 修改文件清单

- `src/Domain/Curriculum.h`：`LessonDraft.prerequisiteKeys`、`CurriculumBuildReport.orderViolationCount`、（R-G 同文件）`ContentGenerationReport.professionalCoverageLimited`
- `src/Application/CurriculumService.h/.cpp`：课程组织重写（真实元数据 / 知识树模块 / 先修 / 顺序校验）
- `src/Application/CurriculumValidator.h/.cpp`：`checkDependencyOrder()`
- `src/Infrastructure/CurriculumRepository.h/.cpp`：先修课时 id 回填、全局课时 order_index、`updateLessonEstimate()`
- `src/Application/ContentGenerationService.cpp`：内容体量估时写回
- `src/Application/StudyPlanService.h/.cpp`：`lessonTitleFor()`
- `src/Presentation/pages/TodayPage.cpp` / `PlanPage.cpp`：课程任务显示课时标题
- `src/tests/test_e12r_d_curriculum_plan.cpp`（新增，目标 `kf_e12rd_curriculum_plan_tests`）
- `src/tests/test_e12d_content_generation.cpp`、`src/tests/test_e12i_main_ia.cpp`：夹具/断言随真实估时更新
- `CMakeLists.txt`：新增测试目标

## 4. 测试（6 槽）

1. `modulesFollowKnowledgeTree`：模块标题/说明/目标来自知识树根节点，非占位名
2. `lessonsCarryRealMetadataAndPrerequisites`：目标/难度/估时来自知识点，先修课时 id 真实落库
3. `dependencyOrderRejectsMisorderedLessons`：错序、缺失先修均被校验拒绝并给出原因
4. `cyclesReportedAsOrderViolations`：依赖环不丢课时，先修违约如实计数
5. `contentBasedEstimateUpdatesLessonMinutes`：生成后估时 = 内容体量推导公式，内容多的课时更长
6. `dailyPlanUsesLessonTitlesAndEstimates`：计划任务按课程顺序、估时取内容推导值、课时标题可解析

**结果**：`kf_e12rd_curriculum_plan` 通过；全量 70 项测试通过、0 失败。

## 5. 已知边界

- 模块命名依赖知识树 `parent_id`（发现链路 `KnowledgeTreeBuilder` 会写入）；无层级数据时回落 DAG 层分组（阶段 + 首个知识点名）。
- 内容体量估时是通用公式（不含真实用户阅读速度建模）；用户实际速度调整仍由学习节奏评估（B12）负责。
