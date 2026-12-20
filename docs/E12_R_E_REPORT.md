# E12-R-E：独立学习界面（完成报告）

> 日期：2026-12-20
> 范围：学习页顶部课程/模块/剩余时间、底部「标记本节重点 / 完成本节」、已完成模块持久化与恢复、代码复制与自测交互验证。
> 数据库 schema v28 → v29（`lesson_progress` 新增一列，不改既有列与数据）。

## 1. 数据库迁移 v29

- 唯一变更（非破坏性）：
  ```sql
  ALTER TABLE lesson_progress ADD COLUMN completed_sections_json TEXT NOT NULL DEFAULT '[]'
  ```
- 原因：现有 `lesson_progress` 只有 `last_position`（停在哪一节）与计时/状态，没有「已完成哪些教学模块」。E12-R-E 要求记录已完成模块并在关闭重开后恢复。
- 存储内容：章节类型键（`objective` / `principle` / `example` …），内容重生成后仍可按类型恢复。
- 旧数据：默认 `'[]'`，自动兼容；不新增表、不改备份核心表清单（仍 31 张）。
- 验证：`v29AddsCompletedSectionsColumnWithDefault` 验证列存在、旧写法（不写新列）UPDATE 正常工作、读取默认空列表；全部 32 个测试文件的 `schemaVersion()` 断言同步更新到 29。

## 2. 界面与交互

| 需求 | 实现 |
|---|---|
| 顶部：当前课程 / 当前模块 / 学习进度 / 预计剩余时间 / 退出 | `sessionTitle`（课时名）；`sessionMetaLabel` 显示 `模块：<真实模块名> · 预计 N 分钟 · 状态`；`sessionRemainingLabel`（`sessionRemainingLabel`）按累计真实秒数动态显示「预计还需 N 分钟 / 已超过预计时长」；进度条与 `n / m` 保留；`返回` 退出并落库 |
| 底部：上一节 / 标记重点 / 完成当前部分 / 下一节 | 新增 `sessionMarkKeyButton`（标记/取消本节重点，写入 `lesson_notes.is_key_point` 并关联 `section_id`）、`sessionCompleteSectionButton`（完成/取消本节，持久化到 v29 列）；导航列表显示 `✓` 已完成 / `★` 重点 |
| 自然学习流程与不同内容组件 | 沿用 E12-R-C 策略动态模块 + `SectionCard`：概念/目标/原理/公式/步骤/示例代码（等宽 + 复制按钮）/逐段解释/对比表/误区/关联/实践/自测（参考答案默认收起，点击展开）/总结/来源 |
| 记录与断点恢复 | 真实计时（`accumulated_seconds`）、最后章节（`last_position`）、已完成模块（`completed_sections_json`）、练习作答与掌握度（E12-H 闭环）、笔记/重点（`lesson_notes`）；重新加载后恢复位置、完成标记、重点标记与按钮状态 |
| 练习与自测交互 | 既有 `openPractice / submitPractice / nextPractice / closePractice` 保留并通过回归；练习面板打开时隐藏底部章节导航按钮，关闭恢复 |

## 3. 修改文件清单

- `src/Infrastructure/Database.h` / `Database.cpp`：`latestSchemaVersion() = 29`、`kMigrationV29` 与迁移执行
- `src/Domain/LessonProgress.h`：`LessonProgressRecord.completedSections`、`LessonSessionView.moduleTitle`
- `src/Infrastructure/LessonProgressRepository.cpp`：`completed_sections_json` 读写
- `src/Application/LessonProgressService.h/.cpp`：`loadSession` 填充真实模块标题、`completeSection()`
- `src/Presentation/pages/StudySessionPage.h/.cpp`：顶部模块与剩余时间、底部重点/完成按钮、章节状态标记与恢复
- `src/tests/test_e12r_e_study_ui.cpp`（新增，目标 `kf_e12re_study_ui_tests`）
- `src/tests/*.cpp`（32 个文件）：schema 版本断言 28 → 29
- `src/tests/test_database.cpp` / `test_discovery_repo.cpp`：旧库降级模拟补充移除 v29 列（否则重跑迁移会重复加列）
- `CMakeLists.txt`：新增测试目标

## 4. 测试（5 槽 + 相关回归）

1. `v29AddsCompletedSectionsColumnWithDefault`：v29 列与默认值、旧写法兼容
2. `v29FailedMigrationRollsBackWithoutBumpingVersion`：模拟 v28 但保留新列 → v29 迁移失败返回错误、`user_version` 仍为 28、既有 `lesson_progress` 行完好（失败回滚，不静默跳过）
3. `sessionShowsModuleAndRemainingTime`：`loadSession` 返回真实模块名；页面显示模块与预计剩余时间
4. `completeSectionPersistsAcrossReload`：完成/取消本节跨页面重载持久化，导航显示 `✓`
5. `keyPointTogglePersistsToNotes`：标记/取消本节重点写入 `lesson_notes` 并在重载后恢复

**结果**：`kf_e12re_study_ui` 通过；`kf_e12f_study_session`、`kf_e12g_exercise`、`kf_e12j_acceptance` 回归全部通过；`kf_database` / `kf_discovery_repo` 的旧库降级升级测试补充移除 v29 列后通过。

## 5. 已知边界

- 重点标记以 `lesson_notes` 行为载体（`is_key_point=1` + 当前 `section_id`），内容重生成产生新 section id 后旧重点仍显示在笔记列表但不再对应新章节；已完成状态按章节类型键存储，不受重生成影响。
- 「完成本节」是阅读进度标记，不等于掌握；掌握仍由练习/自测闭环（E12-H）判定。
