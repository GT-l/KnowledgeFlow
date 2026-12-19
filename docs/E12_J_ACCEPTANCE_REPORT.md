# E12-J 全流程集成与真实使用验收报告（v0.1.0）

> 批次：E12-J（全流程集成、回归与真实使用验收 / 发版 v0.1.0）
> 日期：2026-12-19
> 代码基线：E12-I（`290714f`）+ 本批练习面板接入、验收测试与版本号
> 环境：macOS arm64 / Qt 6.9.3 / AppleClang 16 / Ninja；schema v27（本批无 schema 变更）
> 门禁：`bash scripts/run_tests.sh` → **66/66 套件通过、0 warning**（新增 `kf_e12j_acceptance` 7 项通过，含 init/cleanup）

## 0. 本批改动范围

- `StudySessionPage`：接入 E12-G `ExerciseService` 与 E12-H `LearningLoopService`——顶部「练习与自测」按钮打开练习面板（自动读取 / 按需生成题目、六种题型作答控件、提交判分、下一题），判分反馈展示错因 / 解析 / 参考答案 / 建议重学章节 / 课时状态与掌握度；「完成本课」走 `LearningLoopService::finishLesson`（完成 → 自动排次日复习 → 按已有作答重评）。
- `MainWindow` / `main.cpp`：`AppServices` 新增 `exercise` / `learningLoop` 并装配进 `StudySessionPage`；数据不可用时置空（不假装可用）。
- `Theme`：新增练习面板 QSS（`sessionPracticeCard` / `Meta` / `Stem` / `Feedback` / `SubmitButton` / `NextButton` / `CloseButton`）。
- 新增 `src/tests/test_e12j_acceptance.cpp`（`kf_e12j_acceptance`）：场景 D 正向全链路、场景 D 错题闭环、场景 E 30 天模拟、场景 F 紧凑窗口与无 LLM 降级、无闭环服务降级。
- 版本号：`CMakeLists.txt` `0.0.13 → 0.1.0`；README / USER_GUIDE / 本报告 / `docs/RELEASE_V0_1_0.md`。
- 未改 schema（仍 v27）、未改备份表清单（30 张）。

## 1. 场景 A / B / C：课程体系发现质量评分（降级模式）

评分脚本：`scripts/eval_curriculum.py`（固定公式，不按运行调整）；产物来自 E12-B 生成的任务输出（`build/actual_<topic>_degraded.json`），本批复测命令：

```bash
python3 scripts/eval_curriculum.py --baseline resources/eval/baseline_cpp.json \
    --actual build/actual_cpp_degraded.json --mode degraded
# python / machine-learning / signal-processing 同理
```

| 主题 | 模式 | 基准/生成/匹配节点 | 召回 R | 精确 P | 分类 C | 父子 H | 证据 E | 判定 |
|---|---|---|---|---|---|---|---|---|
| C++（A） | degraded | 96 / 97 / 86 | 0.8958（≥0.75） | 0.8866（≥0.70） | 0.9535（≥0.80） | 0.9459（≥0.70） | 1.0（≥0.80） | **通过** |
| Python（B） | degraded | 72 / 73 / 69 | 0.9583（≥0.70） | 0.9452（≥0.70） | 1.0（≥0.75） | 1.0（≥0.65） | 1.0（≥0.80） | **通过** |
| 机器学习（C） | degraded | 78 / 74 / 56 | 0.7179（≥0.70） | 0.7568（≥0.65） | 0.8393（≥0.75） | 0.8043（≥0.65） | 1.0（≥0.80） | **通过** |
| signal-processing（域外） | degraded | 54 / 24 / 0 | 0.0（≥0.60） | 0.0（≥0.65） | 0.0（≥0.65） | 0.0（≥0.60） | 1.0（≥0.75） | **不通过（已知根因 G）** |

- C++ 基准树 12 类全部进入匹配统计（按节点名/别名一对一贪心匹配，分类与父子关系分别计准）。
- Python 为独立领域 pack，未复用 C++ 结构。
- 机器学习覆盖数学基础 → 统计 → 监督/无监督 → 特征 → 训练 → 评估 → 算法 → 深度学习 → 优化 → 项目链（召回 0.7179 压线通过）。
- **已知不达标**：域外主题 signal-processing 在无 LLM / 无真实证据链时不能凭空得到领域术语，禁止硬编码凑分；根因 G 仍开放。
- **AI 模式未实测**（本机无 LLM 凭据），以上均为降级模式（规则 + 资料 + 领域包）结果；不声称 AI 模式指标。
- 基准树 4 棵尚未经用户确认冻结（沿用 E12-B 说明）。

## 2. 场景 D：开始学习（端到端闭环，真实服务与真实页面）

自动化证据：`kf_e12j_acceptance` → `endToEndLessonToPracticeToHome`、`wrongAnswersLandInNeedsReviewWithReviewQueue`、`practicePanelHonestWithoutLoopService`。

流程（全部调用真实服务 / 真实页面，无假数据、无手动跳页）：
1. 主题「C++ 端到端全链路」→ 2 个知识点（含证据）→ `CurriculumService::preview` + `rebuildFromKnowledge` → `ContentGenerationService::generateForSubject`（无 LLM，降级）→ 每课时 16 项 `lesson_sections`、课时 `ready`。
2. `StudySessionPage::loadLesson` 真实加载课时：章节导航下一节、真实计时（1.1 秒后暂停落库，DB 累计秒 ≥ 1）。
3. 点「练习与自测」→ 自动读取 / 按需生成练习题（测试断言 ≥3 题、≥3 种题型）→ 按题型驱动界面控件（单选 `sessionPracticeOption*`、多选 `sessionPracticeCheck*`、判断 `sessionPracticeOption0/1`、填空 `QLineEdit sessionPracticeText`、简答 / 编程 `QPlainTextEdit sessionPracticeText`）→ 逐题提交 → 反馈含「回答正确」与已答题数 → 下一题。
4. 作答流水校验：`exercise_attempts` 行数 = 题数、`correct` 总和 = 题数。
5. 完成前校验：课时状态「学习中」、掌握度 ≤ 60（未完成封顶，不虚增）。
6. 点「完成本课」→ `LearningLoopService::finishLesson`：`completedAt` 落库、状态升为「已通过自测」或「已掌握」（全对且 ≥3 题）、掌握度 ≥ 70；知识点建立复习状态且 `due_date = 次日`。
7. `summarizeDay`：当日作答数 / 答对数 / 正确率 100% / 完成课时 1 / 建议非空 / payload 含 `e12h-learning-loop-v1`；**当日到期与逾期复习如实为 0**（首次复习排在次日，不伪造「今日到期」）。
8. 主界面：首页「继续学习」摘要显示「已学完 1」；点击主推按钮进入独立学习会话页（侧栏隐藏）；主窗口装配的会话页「练习与自测」可打开出题；「我的学习」每日总结列表显示「答题正确率 100%」「完成课时 1」。

错题闭环（`wrongAnswersLandInNeedsReviewWithReviewQueue`）：
- 完成课时后，连续 3 次经页面提交错误答案 → 反馈含「参考答案」「解析」、不含「回答正确」；第 3 次后课时状态 = 「需要重学」（`NeedsReview`），掌握度 ≤ 35，反馈含「需要重学」；`review_records` ≥ 3 条且 `MIN(quality)=1`（SM-2 q=1），复习状态 `due_date = 次日`。

无闭环服务降级（`practicePanelHonestWithoutLoopService`）：
- 仅注入 `LessonProgressService`（无练习服务）：练习按钮隐藏、`openPractice` 不打开面板；
- 注入 `ExerciseService` 但 `LearningLoopService = nullptr`：仍可判分并显示反馈，但不写 `exercise_attempts`、不显示「课时状态」，不冒充闭环。

## 3. 场景 E：长期 30 天模拟

自动化证据：`kf_e12j_acceptance` → `thirtyDaySimulation`（单次运行 ~1.5 秒，全离线）。

- 5 个知识点（智能指针 / 移动语义 / 模板与泛型 / 并发与线程 / RAII 资源管理）→ 16 项章节 → 每个 ready 课时预生成练习 → `StudyPlanService::generateSimplified(subjectId, 45, 30)`（课时级排课 `usedCurriculum=true`，计划起始 = 今日，跨 30 天）。
- 逐日推进 30 天（真实 QDate 参数）：读取当日 pending 任务 → `New` 任务：`start` + `accumulateSeconds(300)` + `finishLesson(day)`；每个课时任务用真实题目作答（`recordAttempt`）；每 5 天模拟薄弱日（该天全部答错）；`completeTask` 落完成；每日 `applyReviewDecay(subject)`；第 5/10/15/20/25 天调用 `reschedulePlan`（`AdaptivePlanService::apply`，完成保留、重排留痕）；每日 `summarizeDay`。
- 真实数据断言（全部通过）：
  - `daily_summaries` 该主题 30 行（每日唯一）；
  - `plan_revisions` 中 `algorithm_version='b08-adaptive-v1'` 行数 = 5（另含建计划时初始留痕 1 行，共 6）；
  - `exercise_attempts` 行数 = 模拟作答次数（>0）；`review_states` ≥ 1；
  - 至少 1 个课时学完；多次重排后所有已完成任务的 id 仍在 `daily_tasks` 且状态为 `Completed`（已完成记录不丢）。
- 限制（如实声明）：模拟只推进业务日期参数（不涉及真实等待或系统时钟改写）；每天作答取该课时第一道真实题；自适应重排内部按真实当前日期在计划窗口内重排，因此对「已过去」的模拟日可能重新生成 pending 任务——测试只断言不变量（完成保留、留痕、总结落库），不宣称复现真实用户的全部分布；「薄弱加练 / 掌握减量」由 `AdaptivePlanBuilder` 规则与 `reschedulePlan` 留痕覆盖（其规则正确性由 `kf_adaptive` / `kf_e12h_learning_loop` 套件验证），本模拟未单独统计每类 diff 数量。

## 4. 场景 F：界面体验（自动化覆盖部分）

- `compactViewportOfflineDegradeAndNoLlm`：960×600 紧凑窗口加载 16 章节课时并逐章翻到最后；示例章节渲染围栏代码块且含 `unique_ptr`（真实资料）；打开练习面板后卡片宽高均不超出窗口，作答并得到「回答正确」反馈；`allowLlm=false` 且未注入增强器（等价断网 / 无 Key）时 `llmUsed=0`、编程模板仍产出 ≥16 项章节。
- 既有回归套件覆盖：首次启动与导航（`kf_ui` / `kf_e12i_main_ia`）、低分辨率侧栏滚动（`kf_ui`）、长文本代码与断点续学（`kf_e12f_study_session`）、练习六题型控件与服务（`kf_e12g_exercise`）、闭环规则（`kf_e12h_learning_loop`）、首页继续学习 / 我的学习 / 高级工具二级区（`kf_e12i_main_ia`），以及 66/66 全量回归。
- **未人工覆盖**：真实断网环境与真实 LLM Key 下的界面表现、Windows 真机 DPI / 输入法、多主题手动切换的人工走查（单容器无 GUI 人工验收条件）；本报告不声称这些项已通过。

## 5. 门禁与 CI

- 本地：`bash scripts/run_tests.sh` → 66/66 套件通过、0 warning（`build/test-results`）；`kf_e12j_acceptance` 7 项通过。
- push run `50490948348`（#144，`a593913`）三车道 success、release skipped（10m18s）；tag run `50495135702`（#146，`a593913`）三车道 + release job 全 success（13m52s），GitHub Release v0.1.0 于 2026-12-19T14:03:24Z 发布（macOS arm64 DMG 29,555,160 B / macOS x64 DMG 29,327,233 B / Windows x64 zip 40,736,151 B + 源码包）。
- 过程说明：tag 首次重跑 run `50491043134`（#145）Windows x64 车道在回归门禁步骤长时间未完成（同一提交 push run 的 Windows 车道正常通过，判定 runner 异常），删除并重建 tag 触发 #146，旧 run 被并发组取消（43m43s）。
- E12-H run `50483871046`（`de95792`）三车道 success、release skipped；E12-I run `50484858446`（`290714f`）三车道 success、release skipped。
- E12-J 首轮 push run `50487591593` / tag run `50487620979`（commit `9063d77`）：macOS arm64 与 Intel x64 车道 success，**Windows x64 车道失败**——0-warning 门禁命中 MSVC C4456（`StudySessionPage.cpp` 练习作答控件查找处两个 `edit` 局部变量遮蔽），tag release job 因此被阻断未发版。
- 修复 `e189a6d`（重命名 `lineEdit` / `plainEdit`，不改行为）后重新 push + 强推移动 tag `v0.1.0` → push run `50488788974`、tag run `50488794835`（2026-12-19T12:43Z 创建）：Windows x64、Intel x64 success；**macOS arm64 失败**——`kf_ui` 的 `TestUi::homeEmptyStateNavigatesToSubjects` 在 `QTest::qWaitForWindowExposed(&win)` 默认 5s 超时（冷启动首个窗口未及时 expose，测试基础设施抖动，非业务断言失败），release job 被阻断。
- 修复：新增 `src/tests/TestUiUtils.h`（分片等待 + 显式泵事件，默认 30s），替换 15 个 UI 测试文件共 99 处窗口暴露等待；不改业务逻辑与业务断言；本地 `bash scripts/run_tests.sh` 66/66、0 warning；tag `v0.1.0` 再次移动至 `a593913` 并强推。

## 6. 结论

- 本地验收通过：真实服务链「主题 → 课程 → 16 项讲解 → 六题型练习/判分 → 真实计时 → 完成与自动复习 → 掌握度/状态 → 每日总结 → 首页/我的学习展示」已打通并有自动化证据；30 天模拟与降级 / 紧凑窗口场景通过；**B 部分通过**（域外主题 signal-processing 降级不达标、AI 模式未测，沿用 E12-B 已知限制）。
- 发版：版本号升至 **v0.1.0**，GitHub Release v0.1.0 已发布（tag `v0.1.0` → `a593913`，三车道 + release job 全 success；资产大小与 SHA-256 见 `docs/RELEASE_V0_1_0.md` §5）。
