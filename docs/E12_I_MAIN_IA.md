# E12-I：主界面信息架构与整体 UI 简化

> 日期：2026-12-19
> 范围：6 主导航 + 高级工具二级区、首页「继续学习」工作区、`MyLearningPage` 重构
> （课时进度 / 每日总结 / 继续学习）、`Theme` 统一新选择器。
> schema 不变（仍 v27），版本保持 0.0.13（E12-J 统一发 v0.1.0）。

## 1. 根因（E12-A §1 硬事实 5 / 审计 §5 问题）

- 左侧栏 16 个平级一级导航：10 个「高级工具/管理页」与日常学习入口并列，普通用户要在
  「学习计划 → 今日任务 → 内容面板」之间反复跳转，3 步内开始学习做不到。
- 首页没有「继续学习」概念：回来第一眼看到的是空输入框和主题列表，上次学到哪一节、
  今天该学哪节都要自己去今日任务/我的学习翻。
- 「我的学习」只有旧 `study_records` 时间线，看不到 E12-F/G/H 已经落库的课时进度、
  掌握度与每日总结，闭环产出没有回收界面。

## 2. 实现

### 2.1 主导航与高级工具二级区（`MainWindow`）

- `m_navButtons` 改为按 `PageId` 索引存放（`QList<QPushButton *>(PageStudySession, nullptr)`），
  导航顺序与页面索引解耦；`addNavButton` 写入 `m_navButtons[pageIndex]` 并保留
  `pageIndex` 属性；`applyDataAvailability` / `navigateTo` 遍历判空，
  选中态按 `btn->property("pageIndex") == pageIndex` 判定。
- **6 个主导航**（`property("primaryNav") == true`）：
  首页 `PageHome`、学习主题 `PageSubjects`、我的学习 `PageMyLearning`、
  今日任务 `PageToday`、练习与复习 `PageQuiz`、学习报告 `PageReport`。
- **高级工具二级区**：开关按钮 `advancedToolsToggle`（「高级工具 ▸」/「▾」）控制
  `advancedToolsPanel`，默认收起；内含 9 个入口（`property("advancedNav") == true`）：
  知识体系、知识依赖图、学习路径、学习计划、资料导入、网络采集、限时考试、错题本、学习统计。
  设置 `PageSettings` 保留在「系统」组，不随高级区折叠而消失。
- 公开接口：`bool MainWindow::isAdvancedToolsExpanded() const`、
  `void MainWindow::setAdvancedToolsExpanded(bool)`。
- 全部 16 个页面入口一个不丢；数据不可用时除设置外仍统一禁用。

### 2.2 首页「继续学习」工作区（`HomePage`）

- `QuickDiscoveryServices` 新增 `lessonProgress`；新增信号
  `requestContinueLesson(qint64 lessonId)`，由 `MainWindow` 接到 `openStudySession`
  （直达独立沉浸式学习会话）。`HomePage` 新增 `showEvent`：从会话/其他页返回首页时刷新，
  不显示过期的「继续学习」。
- 新增卡片 `homeContinueCard`：
  - `continueSummary`：真实计数「共 X 课时 · 已掌握 A · 已学完 B · 学习中 C · 需复习 D」；
  - `continueLessonTitle` / `continueLessonMeta`：主推课时标题与状态说明
    （学习中：已累计分钟数 + 上次停在第 N 节；需复习：掌握度；未开始：预计分钟；
    已学完：尚未通过自测验证）；
  - `homeContinueButton`：学习中/需复习/已学完显示「继续学习 →」，未开始显示「开始学习 →」；
  - `homeContinueList`：接下来最多 3 条（不含主推），点击任一条直接发出对应 `lessonId`。
- 主推优先级（全部来自 `curriculum_lessons` + `lesson_progress` 真实行）：
  `Learning`（最近 `startedAt`）→ `NeedsReview`（最低掌握度）→ `Unvisited`（课程顺序第一）→
  `Completed`（课程顺序第一）；仅 `Verified`/`Mastered` 时如实显示「所有课时都已通过验证」，
  不硬给继续按钮。
- 诚实空态/不可用：无主题/无课时 →「还没有可继续的课时」；未注入服务/数据库 →
  「暂未接入学习进度服务」（`state=unavailable`）；读取失败 → 显示错误原因（`state=error`）。

### 2.3 「我的学习」重构（`MyLearningPage`）

- 构造签名：`MyLearningPage(SubjectService*, StudyPlanService*, LearningService*,
  LessonProgressService*, infra::Database*, QWidget *parent = nullptr)`；
  新增信号 `requestOpenLesson(qint64 lessonId)`（`MainWindow` 接 `openStudySession`）。
- **课时进度卡** `myLearningProgressCard`：`continueSummary` 真实计数、
  `myLearningProgressNotice`（不可用/空课程/读取失败如实说明）、
  `myLearningLessonList`（每课时：标题 · 状态 [· 掌握度 N] [· 已学 N 分钟/秒]
  [· 上次停在第 N 节]）、`myLearningContinueButton`（选中课时后「开始学习 →」/「继续学习 →」，
  默认选中主推课时；双击列表项同样进入会话）。
- **每日总结卡** `myLearningDailyCard`：读取 `daily_summaries` 最近 7 天（按主题、
  日期倒序、只读查询），逐条展示日期、任务完成数、完成课时、答题正确率或「当日无答题」、
  到期/逾期复习、已掌握/需回顾课时与建议清单；无记录显示「还没有每日总结」，
  数据库缺失显示「每日总结不可用」。
- 保留既有学习记录时间线（`myLearningSummary` / `myLearningList`）与
  `myLearningSubjectCombo` 主题切换；切主题同步刷新三块内容。
- 核心服务缺失时保留原有 `myLearningUnavailable` 提示。

### 2.4 Theme 统一

- 新增 QSS 选择器：`QPushButton#navItem[primaryNav="true"]`、
  `QPushButton#navItem[advancedNav="true"]`、`advancedToolsToggle`、`advancedToolsPanel`、
  `homeContinueCard` / `myLearningProgressCard` / `myLearningDailyCard`、
  `continueLessonTitle` / `continueLessonMeta` / `continueSummary`、
  `myLearningProgressNotice` / `myLearningDailyNotice`、
  主按钮统一 `homeContinueButton` / `myLearningContinueButton`（hover/pressed/disabled 三态）。

### 2.5 已有限制（如实标注）

- 每日总结由页面只读查询 `daily_summaries` 并解析 `payload_json`（与采集页直接持有
  `Database` 读取的既有做法一致），未新增独立仓储端口。
- 首页/我的学习不直接生成或修改学习进度；「今日任务」仍是计划任务的完整清单入口。
- 低分辨率（960×600）下首页与我的学习均置于滚动区；本批新增的 UI 测试只断言控件可见性与
  交互链路，未做像素级视觉回归。

## 3. 测试

### 3.1 新增 `kf_e12i_main_ia`（`src/tests/test_e12i_main_ia.cpp`，9 槽 + init/cleanup，共 11 项通过）

1. `primaryNavCollapsesAdvancedTools`：16 个 `navItem` = 6 主 + 9 高级 + 设置；
   高级区默认隐藏、点开关展开、高级入口可见且可导航、选中态唯一、设置始终可见。
2. `homeContinueCardShowsInProgressLesson`：学习中课时标题/累计分钟/上次章节、
   计数摘要、按钮与「接下来」列表点击都发出正确 `lessonId`。
3. `homeContinueCardStartsFirstUnvisitedWhenNoProgress`：无进度时主推第一节课，
   按钮文案「开始学习 →」、预计分钟真实。
4. `homeContinueCardPrefersNeedsReviewAndHandlesAllMastered`：需复习优先于已掌握；
   全部掌握后如实显示「所有课时都已通过验证」且隐藏继续按钮。
5. `homeContinueCardHonestEmptyAndUnavailableStates`：无课时空态 / 未注入服务不可用态。
6. `myLearningPageShowsProgressSummaryAndContinue`：课时列表状态/掌握度/分钟/章节、
   摘要计数、默认选中学习中课时、继续按钮信号、每日总结真实日期与计数落库读取。
7. `myLearningPageUnavailableAndEmptyCourseStates`：无课时 / 无进度与数据库 / 核心服务缺失三类提示。
8. `homeContinueOpensStudySessionEndToEnd`：首页点「继续学习」→ 独立会话页 + 隐藏侧栏；
   离开恢复侧栏；「我的学习」点继续学习同样直达会话。
9. `themeDefinesPrimaryNavAndContinueCardStyles`：QSS 含新选择器。

### 3.2 既有测试更新

- `test_ui.cpp::customTitleBarAndSidebarScroll`：高级工具默认收起时 960×600 无需滚动；
  展开后 `sidebarScroll` 必须可滚动（>0），收起后回到 0。

## 4. 验证

- 本地全量门禁：**65/65 套件通过、0 warning**（macOS arm64 / Qt 6.9.3 / Ninja）。
- schema 仍 v27；版本保持 0.0.13，未打 tag。
- 下一批：E12-J（全流程集成、场景 A–F 真实使用验收、CI 三车道、发版 v0.1.0）。
