# v0.1.0 发版说明（课程体系：从主题到课程、学习、练习、掌握度与复习闭环）

发布日期：2026-12-19。本版汇总 E12 十个批次（A 审计 → J 集成验收），把 v0.0.13 的「知识点 + 微课」升级为一条可走通的**课程学习闭环**：输入主题 → 生成知识体系与课程模块 → 每课时 16 项教学章节 → 课时级每日计划 → 独立沉浸式学习界面 → 六种题型练习/自测与判分 → 掌握度 / 复习 / 自适应重排 / 每日总结 → 首页「继续学习」与「我的学习」。默认不依赖 LLM（规则 + 资料 + 领域包）；LLM 仍只作可选增强。版本号从 0.0.13 直接跳升 **0.1.0**（按 E12-A 决策 4 于 E12-J 统一发版）。

## 1. E12 各批交付总览

| 批次 | 交付 |
|---|---|
| E12-B | 专业知识体系发现与质量验证升级：`CurriculumPlanner` / `CurriculumValidator` / 领域 pack 扩充 / 离线课程基准（`resources/eval/baseline_*.json` + `scripts/eval_curriculum.py`）；schema v22 → v23 |
| E12-C | 知识体系 → 课程模块自动组织：`CurriculumService`（树 → Module / Lesson，按依赖 DAG 拓扑序，环 / 孤立如实报告不裁剪）、`CurriculumRepository`、`CurriculumGenerationJob` |
| E12-D | 课程内容结构与微课生成引擎：`SectionType` 扩到 16 项（概念卡 / 目标 / 为什么学 / 核心原理 / 公式要点 / 步骤 / 示例 / 逐段解释 / 对比 / 常见误区 / 依赖关系 / 练习 / 自测 / 小结 / 延伸 / 来源依据）；分领域教学模板（编程 / 数学 / 理论 / 工程）；`ContentGenerationService`（16 项章节、可学性门槛 → ready/draft、缓存 / 断点 / 用户修改保护、days × 分钟预算预生成）；`ContentGenerationJob` |
| E12-E | 每日课程编排与智能计划：schema v23 → v24，`StudyPlanService::computeCurriculumTasks`（课时级排课：new / practice / quiz / review，计入每日预算，未完成顺延，`plan_revisions` 修改留痕）、`generateSimplified(subjectId, dailyMinutes, days)` |
| E12-F | 独立沉浸式学习界面：schema v24 → v25，`LessonProgressService`（真实计时、暂停 / 继续、断点续学、笔记与重点标记、完成进度，归档只读）、`SectionCard` 六类章节组件（代码可复制、自测卡默认隐藏答案）、`StudySessionPage`、`MainWindow::openStudySession`（隐藏侧栏） |
| E12-G | 练习、自测与结果反馈：schema v25 → v26，`ExerciseService`（从真实章节内容派生六种题型、不足不出题、自测默认隐藏答案；判分给错因 / 解析 / 参考答案 / 建议重学章节；简答与编程为规则近似判分，不编译执行） |
| E12-H | 掌握度、复习与自适应闭环：schema v26 → v27（`exercise_attempts` 作答流水 + `daily_summaries` 每日总结，备份核心表 28 → 30）；`LearningLoopService`（判分 → 流水 → 课时掌握度与 6 级状态；完成 ≠ 掌握；连续 3 次未答对 → 需要重学且掌握度封顶 35；超时封顶 45；未完成封顶 60；答错写 SM-2 q=1；完成自动排次日复习；逾期 ≥7 天 ×0.8、≥14 天「需要重学」；`reschedulePlan`；`summarizeDay`） |
| E12-I | 主界面信息架构与 UI 简化：6 个主导航（首页 / 学习主题 / 我的学习 / 今日任务 / 练习与复习 / 学习报告）+ 「高级工具」二级区（默认收起，9 个入口不丢）+ 设置独立保留；首页「继续学习」工作区（学习中 → 需复习 → 未开始 → 已学完优先级、真实计数摘要）；`MyLearningPage` 重构（课时进度、继续学习、最近 7 天每日总结） |
| E12-J | 全流程集成与验收：`StudySessionPage` 接入练习面板（六种题型作答控件、判分反馈、下一题；「完成本课」走 `finishLesson`）；`MainWindow` / `main.cpp` 装配 `ExerciseService` / `LearningLoopService`；新增 `kf_e12j_acceptance`（端到端闭环 / 错题闭环 / 30 天模拟 / 960×600 与无 LLM 降级 / 无闭环降级）；验收报告 `docs/E12_J_ACCEPTANCE_REPORT.md`；版本 0.0.13 → **0.1.0** |

## 2. 升级说明

- 数据库 schema 自动迁移 v22 → **v27**（旧数据目录可直接沿用；迁移失败自动回滚，不破坏旧库）。本批 E12-J 无 schema 变更。
- 备份核心表清单 20 → 30 张（新增 `daily_tasks` 等既有表 + `exercise_attempts` / `daily_summaries` 等 E12 新表；备份校验按 30 张表执行）。
- 导航结构变化：左侧默认只显示 6 个主导航；知识体系 / 知识依赖图 / 学习路径 / 学习计划 / 资料导入 / 网络采集 / 限时考试 / 错题本 / 学习统计 收进「高级工具 ▸」二级区（点开即用，一个不少）。
- 旧主题兼容：没有 ready 课时的主题，计划生成走原知识点排课路径（`usedCurriculum=false`）；已确认知识点保留。

## 3. 验收证据摘要

- 本地全量门禁：`bash scripts/run_tests.sh` → **66/66 套件通过、0 warning**（新增 `kf_e12j_acceptance` 7 项通过含 init/cleanup）。详见 `docs/E12_J_ACCEPTANCE_REPORT.md`。
- 场景 A / B / C（降级模式课程评分）：C++ R 0.8958 / P 0.8866 / C 0.9535 / H 0.9459 / E 1.0（通过）；Python R 0.9583 / P 0.9452 / C 1.0 / H 1.0 / E 1.0（通过）；机器学习 R 0.7179 / P 0.7568 / C 0.8393 / H 0.8043 / E 1.0（通过）；域外 signal-processing 0 匹配（不达标，已知根因 G）。
- 场景 D（端到端）：真实服务链「主题 → 知识点 → 课程 → 16 项章节 → 按需出题 → 六题型作答 → 判分 → 真实计时 → 完成并自动排次日复习 → 状态升级 / 需要重学 → 每日总结 → 首页继续学习 / 我的学习展示」自动化通过；无闭环服务时诚实降级（只判分不写流水）。
- 场景 E（30 天模拟）：30 条每日总结、5 次自适应重排留痕（`b08-adaptive-v1`）、作答与复习落库、重排后已完成任务保留完成状态，全部通过。
- 场景 F（界面体验）：960×600 紧凑窗口 16 章节翻页、示例代码块渲染、练习面板不超窗、无 LLM（`allowLlm=false`）降级生成 16 项章节通过；人工 GUI 走查与真实断网 / 真实 LLM Key 未覆盖（如实声明）。

## 4. 主要变更文件（E12 汇总）

- 新增 Domain：`Curriculum.h`、`LessonProgress.h`、`Exercise.h`、`LearningLoop.h`
- 新增 Application：`CurriculumService`、`ContentGenerationService`、`ContentGenerationJob`、`LessonProgressService`、`ExerciseService`、`LearningLoopService`
- 新增 Presentation：`pages/StudySessionPage.*`、`widgets/SectionCard.*`、`pages/HomePage.*`（重构）、`pages/MyLearningPage.*`（重构）
- 修改 Infrastructure：`Database.cpp`（v23~v27 迁移）、`CurriculumRepository.*`、`LessonProgressRepository.*`、`ExerciseRepository.*`、`LearningLoopRepository.*`、`BackupService.cpp`（核心表 30）
- 测试：E12-B~J 新增套件（`kf_e12b_*`、`kf_e12c_curriculum`、`kf_e12d_content_generation`、`kf_e12e_curriculum_plan`、`kf_e12f_study_session`、`kf_e12g_exercise`、`kf_e12h_learning_loop`、`kf_e12i_main_ia`、`kf_e12j_acceptance`）与 `test_ui.cpp` 更新
- 文档：`docs/E12_A_AUDIT_PLAN.md` ~ `docs/E12_J_ACCEPTANCE_REPORT.md`、`README.md`、`docs/USER_GUIDE.md`、`docs/KNOWN_LIMITATIONS.md`、`PROJECT_PLAN.md`、本文件

## 5. CI 与 GitHub Release

- 首轮发版提交 `9063d77`（release(e12-j)：版本 0.0.13 → 0.1.0）：push run `50487591593` / tag run `50487620979` 中 macOS arm64 与 Intel x64 success，**Windows x64 失败**——0-warning 门禁命中 MSVC C4456（`StudySessionPage.cpp` 练习作答控件查找处两个 `edit` 局部变量遮蔽）；release job 按规则阻断，未创建 Release。
- 修复提交 `e189a6d`（fix(e12-j)：`lineEdit` / `plainEdit` 重命名，不改行为），tag `v0.1.0` 移动至 `e189a6d` 并强推；本地门禁 66/66、0 warning 复验通过。
- 第二轮（`e189a6d`）：push run `50488788974` / tag run `50488794835` 中 Windows x64、Intel x64 success；**macOS arm64 失败**——`kf_ui` 的 `TestUi::homeEmptyStateNavigatesToSubjects` 在 `QTest::qWaitForWindowExposed(&win)` 超时（默认 5s，冷启动首个窗口未在时限内 expose，属测试基础设施抖动，非业务断言失败）；release job 被阻断，未创建 Release。
- 修复：新增 `src/tests/TestUiUtils.h`（`kf::testutil::waitForWindowExposed`：最多 30s、分片 5s 等待并显式泵事件循环），替换 15 个 UI 测试文件共 99 处 `QTest::qWaitForWindowExposed`；不改业务逻辑、不放宽任何业务断言；本地门禁 66/66、0 warning 复验通过；提交 `a593913`，tag `v0.1.0` 移动并强推。
- 第三轮（`a593913`）：push run `50490948348`（#144）三车道 success、release skipped，耗时 10m18s；tag run `50495135702`（#146）三车道 + release job 全 success，耗时 13m52s。
- 过程记录：tag 首次重跑 run `50491043134`（#145，13:06–13:49Z）Windows x64 车道在「Full regression gate」步骤持续未完成（>36 分钟；同一提交 push run #144 的 Windows 车道正常通过，属 runner 异常），删除并重建 tag 触发 #146 后旧 run 被并发组取消（cancelled，43m43s）。
- **Release v0.1.0**（2026-12-19T14:03:24Z 发布，tag `v0.1.0` → `a593913`）资产：
  - `KnowledgeFlow-0.1.0-macOS-arm64.dmg` — 29,555,160 B，SHA-256 `cc3001d5e67f2350dd97df6546aff398e5b8354eb0cc5d19f8d1ff070d76a3fa`
  - `KnowledgeFlow-0.1.0-macOS-x64.dmg` — 29,327,233 B，SHA-256 `b60d813af70852360cea49bb058c03b204b308ca6830f36cc210f354aa7f93ab`
  - `KnowledgeFlow-0.1.0-Windows-x64.zip` — 40,736,151 B，SHA-256 `0ff24928a1c70f3121e9d0ec3c5a50e4665ec4d0c5600698dce81b99146c8a2f`
  - 另有 GitHub 自动生成的 Source code (zip)/(tar.gz)。

## 6. 已知限制（与 `docs/KNOWN_LIMITATIONS.md` §6 一致）

- 离线 / 无 LLM 降级模式下 C++ / Python / 机器学习三主题课程评分达标，域外主题（如 signal-processing）不达标（不硬编码领域术语）；**AI 模式课程发现未实测**（无凭据）。
- 无 LLM 时课程讲解为规则 + 资料模板生成，资料不足或缺少可运行示例的编程课时保持 draft，不冒充可学。
- 简答与编程题为规则近似判分（关键词覆盖 / 必需标识符与括号结构），不编译、不运行代码。
- 掌握度 / 6 级状态 / 复习 / 衰减 / 重排 / 每日总结均为可解释规则，未做真实学习者效度评估。
- 「完成本课」只置为已学完（完成 ≠ 掌握）；首次复习排在次日；学习计时为页面活跃秒数，关闭应用期间不补记。
- macOS 安装包未签名 / 未公证（首次打开需右键 → 打开）；Windows 真机仍未人工验收。
