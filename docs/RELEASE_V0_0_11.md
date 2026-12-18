# v0.0.11 发版说明（学习内容 / 任务细节 / 交互修复）

发布日期：2026-12-18。本版在 v0.0.10 基础上合入用户反馈的 6 项界面与内容问题修复；不涉及数据库 schema 变更（仍 v22，可直接沿用旧数据目录）。

## 1. 修复与改进

| 问题 | 根因 | 修复 |
|---|---|---|
| 所有下拉框箭头异常 | Qt QSS 不支持 CSS `border` 三角形写法，箭头显示为色块/缺失 | 新增 `chevron-down.png` / `chevron-up.png` / `check.png` 资源（`kf_resources.qrc`），`QComboBox` / `QDateEdit` / `QSpinBox` / `QDoubleSpinBox` 的箭头改为 `image: url(:/icons/...)` 并留出右侧内边距；展开时翻转、悬停反馈正常 |
| 点「开始今天的学习」后不知道学什么 | 题库知识点描述多为「知识发现候选（任务主题：…）」、正文为空，界面只能显示「知识点 #175」 | 新增 `LearningContentService` + `LearningContentPanel`：内容按「正文 > 有效简介 > 知识发现资料摘要（经 `discovery_results` 反查）> 证据 > 通用学习要点」生成，自动提取示例；固定以 **标题 / 内容 / 示例** 三段展示，底部列出资料来源 |
| 看不到每天的任务细节 | 任务列表只有一行摘要，没有明细 | 今日任务页与学习计划页的任务列表改为每项显示「标题 + 预计时间（附类型与状态）」，选中后下方立即展示该任务的标题 / 内容 / 示例；计划页列出该计划每天的任务明细（日期、类型、预计分钟、状态） |
| 首页组件堆叠、示例 chip 点击无效 | 最小窗口（960×600）下固定布局把控件压叠；示例 chip 未接线 | 首页 / 今日任务 / 学习计划整页放入滚动区，控制条改用 `FlowLayout` 自动换行，主题列表按条数定高；首页「试试：」chip 点击后直接填入主题输入框并触发生成 |
| 学习计划页缺少开始入口与任务内容 | 生成计划后只有配置表单与只读列表 | 合并保留 v0.0.10 的「开始今天的学习 →」「删除所选计划」「清空该主题全部计划」入口；计划页同样接入学习内容面板，重新生成时应用界面当前的时长/天数设置并同步写回计划行 |
| 系统标题栏不符合软件主题 | 系统原生标题栏（尤其 Windows 深色模式）与浅色主题割裂 | 改为无边框自绘标题栏：KF 徽标 + KnowledgeFlow + 副标题 + 最小化/最大化/关闭，全部由主题 QSS 控制（关闭按钮悬停变红）；支持拖动、双击最大化、Windows 边缘缩放；保留 v0.0.10 的窗口/任务栏应用图标 |

附带修复：知识候选抽取过滤 `github.com` 页面框架文本（Navigation Menu / About / Stars 等），避免污染知识点；计划重新生成按新设置生效（`StudyPlanService::regenerate(planId, config, out)` + `PlanRepository::updatePlanSettings`）。

## 2. 主要变更文件

- 新增：`src/Domain/LearningContent.h`、`src/Application/LearningContentService.{h,cpp}`、`src/Presentation/widgets/LearningContentPanel.{h,cpp}`、`src/Presentation/UiKit.{h,cpp}`、`resources/icons/{chevron-down,chevron-up,check}.png`、`src/tests/test_learning_content.cpp`。
- 修改：`Theme.{h,cpp}`、`MainWindow.{h,cpp}`、`main.cpp`、`pages/{HomePage,PlanPage,TodayPage}.{h,cpp}`、`pages/AcquisitionPage.cpp`、`Application/{StudyPlanService,KnowledgeCandidateExtractor}.cpp`、`Infrastructure/{DiscoveryRepository,PlanRepository}.{h,cpp}`、`resources/kf_resources.qrc`、`CMakeLists.txt`、`src/tests/{test_ui,test_quick_discovery}.cpp`。
- 文档：`README.md`、`docs/USER_GUIDE.md`、`PROJECT_PLAN.md`、本文件。

## 3. 验证

- 本地全量门禁：**55/55 套件通过、0 warning**（`kf_learning_content` 新增 7 项用例，含学习内容生成、今日/计划页任务与内容面板、GitHub 页面框架过滤；`test_ui` 新增自定义标题栏与侧栏滚动；`test_quick_discovery` 新增 chip 点击生成）。
- 与 v0.0.10 合并后重新执行全量测试：55/55 通过。

## 4. CI 与 GitHub Release（回填）

- 发版提交：`6b13432`（release(v0.0.11)，含版本 0.0.10 → 0.0.11 与发布说明）；首轮 tag run 暴露 macOS x64 门禁失败后追加 `54009d6`（首页生成结果后自动滚动到结果卡，见下），最终 tag 指向 `54009d6`。
- 首轮 tag run `50190223565`（head `6b13432`）：Windows x64 success、macOS arm64 success、macOS Intel x64 failure —— `kf_quick_discovery::oneClickBuildsCppKnowledgeSystem` 的 `QCOMPARE` 不一致（首页加入滚动区后，结果卡「生成学习计划 →」在 macOS x64 默认窗口尺寸下落在视口外，点击未命中）；release job 因阻断车道失败而拦截，未创建 Release。
- 修复：`HomePage::showResult` 显示结果卡后用 `QScrollArea::ensureWidgetVisible` 自动把结果卡滚动进视口（事件循环下一拍执行）；本地 `kf_quick_discovery` / `kf_learning_content` / `kf_ui` 3/3 通过。
- tag `v0.0.11`（附注 tag，指向 `54009d6`）→ tag run `50192405723`（2026-12-18T00:27Z 起，耗时 10m15s）：**macOS arm64 / macOS Intel x64 / Windows x64 三车道全部 success，release job success**。
- main push run `50192306699`（head `54009d6`）：Windows x64 / macOS Intel x64 success；arm64 车道受 runner 容量排队影响收尾较慢（非代码失败；同一提交的 tag run arm64 已 success）。
- **Release v0.0.11**（2026-12-18T00:37:17Z 发布）仅 3 个安装包：
  - `KnowledgeFlow-0.0.11-macOS-arm64.dmg` — 29,148,664 字节
  - `KnowledgeFlow-0.0.11-macOS-x64.dmg` — 29,363,195 字节
  - `KnowledgeFlow-0.0.11-Windows-x64.zip` — 40,449,621 字节
- 产物验证：三车道均通过编译 + 0 warning + 全量回归门禁；Windows 包含 `platforms/qwindows.dll`、`sqldrivers/qsqlite.dll` 硬校验与 6 秒启动冒烟；macOS 包含 `appicon.icns`。

## 5. 已知限制

- macOS 安装包未签名 / 未公证（首次打开需右键 → 打开）；Windows 便携包仍以自动化冒烟与门禁为准，真机界面需人工验收。
- 学习内容优先取知识点正文/简介；若该知识点没有任何已有资料，会显示通用学习要点与自测示例，并提示来源不足。
- 自绘标题栏暂未实现 Windows 贴靠分屏（Aero Snap）等系统原生标题栏手势，支持拖动、双击最大化与边缘缩放。
