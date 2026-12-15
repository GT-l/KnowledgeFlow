# D04 限时考试与学习报告界面 · 交付说明

> 批次：D04（阶段四 · 界面整合第四批：阶段三剩余服务层能力接入）。
> 门禁：本地 **41/41 套件、0 warning、576 项用例**（559 → 576：`kf_exam` +1、`kf_exam_ui` +9、`kf_report_ui` +7）；**无 schema 变更**（仍为 v19）；`-Wshadow` 探测无告警。CI run `49476795071` 三车道（Windows x64 / macOS Intel x64 / macOS arm64）全 success（release skipped，非 tag 不发版）。

## 1. 交付内容

| 层 | 文件 | 说明 |
|---|---|---|
| Application | `ExamService.{h,cpp}` | 增补 `find(examId, Exam*)` 与 `paper(examId, ComposedPaper*)` 读取接口（供界面恢复进行中考试 / 展示原卷，不改既有语义） |
| Presentation | `pages/ExamPage.{h,cpp}` | D04 限时考试页（开考 / 作答 / 交卷 / 超时 / 成绩分桶 / 历史 / 趋势） |
| Presentation | `pages/ReportPage.{h,cpp}` | D04 学习报告页（预览 / 样本不足 / CSV、PDF 导出） |
| Presentation | `MainWindow.{h,cpp}`、`main.cpp` | `AppServices` 增 `exam`/`report`；导航 13 → 15 项（组卷测试后加「限时考试」、学习统计后加「学习报告」）；数据不可用时置空注入 |
| 测试 | `test_exam.cpp` | 新增 `findAndPaperReturnExamQuestions`（13 → 14 项） |
| 测试 | `test_exam_ui.cpp` | 新增 `kf_exam_ui` 9 项 |
| 测试 | `test_report_ui.cpp` | 新增 `kf_report_ui` 7 项 |
| 测试 | `test_ui.cpp`、`test_import_ui.cpp`、`test_learning_path_ui.cpp` | 导航数量断言 13 → 15 |

## 2. 限时考试页交互口径

1. **界面只接线，不重造**：开考 / 交卷 / 超时 / 成绩 / 历史 / 趋势全部调用 `ExamService`；逐题提交调用 `QuizService::submitAnswer`（判分只在服务层发生）。
2. **开考参数**：主题（暂停 / 归档会标注）、名称（可空）、题量 1–100、时限 1–240 分钟、种子（可随机），沿用 C05 `ExamOptions`。组卷走 B09 主题范围题池（专项默认口径），不提供章节 / 错题范围筛选。
3. **题库不足如实标注**：`ExamService::start` 返回 `shortfall != none` 时按实际题量开考，页面状态显示「题库不足：已按实际 N 题开考（请求 M 题；缺口：…）」。
4. **作答期间不提示单题对错**：提交后只标「已作答」，卷面行加 `[已答]`，答题区回显作答并禁止重复提交；对错与分数在交卷 / 超时后统一给出（与 C05「成绩来自真实答题流水」一致）。
5. **限时语义**：页面每秒刷新「剩余 mm:ss」，按 `startedAt + timeLimitMinutes`（UTC）与当前 UTC 时间比较；到期自动调用 `ExamService::expire()` 并按超时交卷（未作答算错）。`checkTimeout()` 每次先以服务层落库记录为准，历史 / 另一窗口已结束的考试不会被页面误当成进行中。它不是后台强制计时器：关闭应用期间不判超时，重新载入该场考试时按开始时间判定。
6. **成绩与分桶**：交卷 / 超时后展示成绩摘要、按难度分桶、按知识点分桶（`kp_<id>` 用本主题知识点名翻译，失败保留原键；未关联知识点原样显示）。若 `result.withinTimeLimit == false` 且服务层摘要未包含「超时」字样，界面补注「（超时交卷）」。
7. **历史与恢复**：下拉列出本主题最近 30 场考试（`#id [进行中/已交卷/已超时] 名称 · 得分 · 正确 x/y 题 · 开始时间`）；「查看 / 继续所选」对进行中考试恢复原卷并回显已答（来自 `QuizService::getSession`），对已结束考试只读展示成绩且禁用提交。某场已结束的考试不能再交卷（服务层拒绝，界面如实提示）。
8. **趋势**：显示 `ExamService::analytics` 的摘要；少于 3 场显示「少于 3 场，趋势仅供参考」，并说明成绩是绝对正确率、不做跨场标准分比较。
9. **诚实失败**：归档主题开考被服务层 `PermissionDenied` 拒绝并显示原因（`archived`）；无主题时禁用开始按钮；服务缺失（`exam/subjects/quiz` 任一为空）时显示「限时考试服务不可用」且不创建任何操作按钮。

## 3. 学习报告页交互口径

1. **数字不重算**：预览调用 `ReportService::generate(subjectId, period, QDate::currentDate())`，周期为固定窗口日报 1 / 周报 7 / 月报 30 天（含今天，UTC 日期聚合）。
2. **先预览再导出**：切换主题或周期立即清空旧预览并禁用导出按钮；「生成预览」成功后启用「导出 CSV… / 导出 PDF…」。导出使用与预览**同一份** `StudyReport`（不重新查询），保证文件与屏幕一致。
3. **空数据不编造**：无答题时总正确率与单日正确率均显示「样本不足」（服务层 -1），摘要保留「区间内没有答题记录，正确率不计算」；不出现 0% 误导。
4. **预览内容**：摘要 + 元信息（主题、周期、窗口天数、区间、总学习分钟、完成任务、答题 / 正确 / 正确率、活跃天数、薄弱知识点、数据缺口）+ 每日明细行（日期 / 学习分钟 / 完成任务 / 答题 / 正确 / 正确率）。
5. **导出**：CSV 带 UTF-8 BOM（服务层负责）；PDF 由 `ReportExporter` 用 QtGui 渲染（系统字体）；状态栏显示导出格式、绝对路径、字节数、行数；失败（不可写路径 / 空路径）如实显示「导出失败：…」且不覆盖上一次成功路径。归档主题只读：报告仍可生成（读操作），主题下拉标注「（已归档）」。
6. **诚实失败**：服务缺失（`report/subjects` 为空）时显示「学习报告服务不可用」且不创建按钮。

## 4. 测试（新增 16 项 + 服务层 1 项）

**`kf_exam`（13 → 14）**：`findAndPaperReturnExamQuestions` 验证 `ExamService::find` 回读开始时间 / 时限 / `paperSessionId`，`ExamService::paper` 按原卷还原 2 道题且题 id 一致。

**`kf_exam_ui`（9 项）**：
- `examPageIsWiredAndNavigable`：导航 15 项含「限时考试」、真实 `ExamPage`、主题含真实主题与「（已归档）」标注、控件齐全、无不可用提示。
- `examPageStatesUnavailable`：仅注入主题服务时显示不可用且无开始按钮。
- `startExamReportsShortfallAndListsPaper`：请求 5 题实际 2 题 → 状态含「题库不足 / 按实际 2 题开考」；试卷 2 行；进行中计时；历史行 `[进行中] … 0/2`。
- `submitAnswersAndFinishComputesScore`：答对 1 题（作答期间不泄露「回答正确」且标 `[已答]`）、故意答错 1 题 → 交卷 `[已交卷] 正确 1 得分 50`；分桶含难度与知识点名「知识点甲」；历史 `得分 50`；趋势「少于 3 场，仅供参考」；再次交卷被拒并提示「当前没有进行中的考试」。
- `expiredExamIsAutoFinalized`：把 `started_at` 改到 2 小时前后 `checkTimeout()` → `[已超时] 得分 0`、状态与历史均标超时、交卷按钮禁用、库内状态 Expired。
- `openFinishedHistoryShowsResultAndActiveResumes`：历史已交卷考试显示 `得分 100`、只读且提示已结束；进行中考试答 1 题后换新窗口恢复显示「已答 1/2」、卷面 `[已答]` 且可继续。
- `archivedSubjectCannotStart`：下拉标注「已归档」；开考失败状态含 `archived`，历史 0 行。

**`kf_report_ui`（7 项）**：
- `reportPageIsWiredAndNavigable`：导航 15 项含「学习报告」、真实 `ReportPage`、三周期下拉、导出按钮初始禁用、摘要「尚未生成预览」。
- `reportPageStatesUnavailable`：仅注入主题服务时显示不可用且无生成按钮。
- `previewShowsRealStatsAndInsufficientAccuracy`：真实记录（10 分钟 + 3 题 2 对）→ 日报 1 行、`正确率 66.7%`、明细一致；切周期立即失效并禁用导出；周报 7 行；空主题正确率「样本不足」且不含 `0.0%`。
- `archivedSubjectIsLabelledAndReportStillWorks`：归档主题标注「已归档」，报告仍可生成。
- `exportRequiresPreviewAndWritesConsistentFiles`：未预览导出被拒且不产生文件；CSV 带 UTF-8 BOM 且含主题 / 学习分钟 10 / 答题 3 / 正确率 66.7%；PDF 以 `%PDF-` 开头且含 `%%EOF`；不可写路径与空路径如实失败且不覆盖上次成功路径。

## 5. 已知缺口与取舍

1. **限时仍是记录语义**：无后台进程、无强制自动交卷；关闭应用期间不会到期，需页面运行或重新载入该场考试时判定。作答区未做切题保存草稿（未提交的选项切换题目后不保留）。
2. **组卷范围固定**：考试页只按主题组卷（B09 默认专项题池 + 数量 / 种子），不暴露章节、错题强化、难度蓝图等 B09 参数；题目不足的缺口细节沿用 `shortfall` 原文，不展开七态解释。
3. **考试页未在切主题时锁定进行中考试**：切换主题只刷新历史 / 趋势，不丢弃当前页面正在进行的考试；同一主题下可同时存在多场 active 考试（服务层允许），需在历史中逐场继续或超时。
4. **报告导出在主线程同步生成 PDF**：7 / 30 天明细一般很小；超大区间 PDF 渲染期间界面会短暂阻塞；导出对话框路径未自动化测试（对外暴露 `exportCurrent` 由用例直接驱动）。
5. **界面仍未做**：自动备份定时触发、导入后台线程 / 进度条、学习路径手工调序（`PathDiff`）；同步仅有协议设计（无服务端）。
6. **未发新版**：版本仍为 v1.0.0（阶段四为非发版批次）。
