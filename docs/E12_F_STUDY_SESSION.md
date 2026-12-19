# E12-F：独立沉浸式学习界面与真实课时进度

> 日期：2026-12-19
> 范围：schema v24 → v25（`lesson_progress` + `lesson_notes`）、`LessonProgressRepository`、
> `LessonProgressService`（真实计时/状态机/笔记）、`SectionCard`（按 16 项章节类型渲染）、
> `StudySessionPage`（隐藏侧栏的独立学习会话）、`MainWindow`/`TodayPage` 直达入口。

## 1. 根因（E12-A §1 硬事实 6 + §4）

旧流程没有独立学习界面：今日页只有一个 3 个 `QLabel` 的内容面板，「完成」靠用户在
SpinBox 里手填分钟数（`TodayPage.cpp` `seconds = minutes * 60`），记的是估计值不是真实
学习时长；没有章节导航、没有笔记、没有断点续学；学与没学在数据库里没有课时级记录。

## 2. 实现

### 2.1 数据层（schema v25）

- `lesson_progress`：每课时一行（`lesson_id UNIQUE`），`status` 6 级
  （`unvisited/learning/completed/verified/mastered/needs_review`）、`started_at`、
  `completed_at`、`last_position`、`accumulated_seconds`（CHECK ≥ 0）、`mastery_score`（0–100）。
- `lesson_notes`：`lesson_id`、`knowledge_id`（可空）、`section_id`、`content`、
  `is_key_point`、时间戳。
- `BackupService::coreTables()` 纳入两张新表（25 → 27）。

### 2.2 应用层 `LessonProgressService`

- `start`：无记录 → 新建 `learning` 并记 `started_at`；`needs_review` → 重新进入 `learning`；
  `completed/verified/mastered` 不降级；重复 `start` 不新建重复行、不清零计时。
- `accumulateSeconds`：只允许 `learning` 状态，秒数 `< 0` 直接 `InvalidArgument`；
  未开始不能计时。**真实秒数由界面用 `QElapsedTimer` 测量后提交，服务不接受「预计分钟数」。**
- `pause(seconds)`：先累计再返回（状态保持 `learning`）。
- `complete`：`learning → completed`，记 `completed_at`。**完成 ≠ 掌握**——`complete`
  只表示学完一遍，`mastered` 只能由 `setMasteryState`（`verified/mastered/needs_review`，
  分数 0–100）写入，留给 E12-H 的练习/自测/复习闭环调用。
- `setPosition` / 笔记 CRUD；全部写操作过 `guard::requireWritableSubject`（归档主题只读，
  读路径不受影响）。
- `loadSession`：一次取齐课时、16 项章节、进度、笔记（会话页唯一取数入口）。

### 2.3 界面层

- **`SectionCard`**（`Presentation/widgets/SectionCard.{h,cpp}`）：按章节类型渲染 6 类组件——
  概念/正文卡、代码区（``` 围栏代码块 → 等宽只读 `QPlainTextEdit` + 「复制代码」按钮）、
  公式区、步骤列表、对比表（`|` 行 → HTML 表格）、自测卡（题目与「参考答案」分离，
  **默认隐藏答案**，点击「显示参考答案」才展开）。
- **`StudySessionPage`**：顶部标题/状态/实时计时（`已学 m 分 s 秒`）/暂停·继续/完成本课/返回；
  进度条 + `n / 16`；左侧 16 项章节导航列表 + 上一节/下一节；右侧 `SectionCard`；
  底部笔记输入 + 「标为重点」+ 保存 + 笔记列表。
  - 计时：`QElapsedTimer` 只在「活跃学习中」走秒，暂停/隐藏/完成时 `flushSeconds` 把秒数
    提交 `accumulateSeconds` 并刷新显示；每秒 `QTimer` 仅刷新标签。
  - 断点续学：加载时恢复 `lastPosition` 到对应章节。
  - 完成：先 flush 真实秒数 → `complete` → 按钮置灰并提示「完成不等于掌握」。
- **`MainWindow`**：新增 `PageStudySession`（隐藏侧栏的专注模式）；`openStudySession(lessonId)`
  加载成功后进入并隐藏侧栏，切回其他页面自动恢复；`AppServices.lessonProgress` 注入。
- **`TodayPage`**：点「开始学习」时若任务带 `lessonId` → 发 `requestOpenStudySession` 直达会话页；
  首页「开始今天的学习」在今日页存在课时任务时直接打开该课时的学习会话。

## 3. 测试（`src/tests/test_e12f_study_session.cpp`，11 槽）

1. 开始学习创建 `learning` 记录且不重复、不重置计时
2. 计时规则：未开始/负数/完成后拒绝；多次累计与暂停正确
3. 完成 ≠ 掌握：`complete` → `completed`；`setMasteryState` 限 `verified/mastered/needs_review` 与 0–100
4. 章节位置与笔记 CRUD、空笔记拒绝
5. 归档主题只读（写被拒、读放开）
6. `loadSession` 返回 16 项章节 + 进度 + 笔记
7. `SectionCard` 六类组件渲染：代码区可复制、自测答案默认隐藏
8. 会话页章节导航/进度条/断点续学/笔记保存
9. 真实计时：等待 1150ms → 暂停后 `accumulatedSeconds >= 1` → 完成落库 `completed`
10. 主窗口打开会话进入 `PageStudySession` 且隐藏侧栏，返回恢复侧栏；服务缺失时返回 false
11. 既有 61 槽全部回归通过

## 4. 验证

- 本地全量门禁：**62/62 套件通过、0 warning**（macOS arm64 / Qt 6.9.3 / Ninja）。
- schema v24 → v25；版本保持 0.0.13，未打 tag（E12-J 统一发 v0.1.0）。
- 限制：自测/练习题型与判分在 E12-G；掌握度→复习→自适应闭环在 E12-H；
  `verified/mastered/needs_review` 状态已在 schema 与服务就绪，待 E12-H 实际推动。
