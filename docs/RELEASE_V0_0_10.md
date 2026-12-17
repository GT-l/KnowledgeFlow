# v0.0.10 发版说明（UI / 交互缺陷修复补丁）

发布日期：2026-12-17。本版针对用户反馈的 6 个 UI / 交互问题逐项定位根因并修复；不涉及业务逻辑重写与数据库 schema 变更（仍 v22）。

## 1. 修复与新增内容

| 问题 | 根因 | 修复 | 证据 |
|---|---|---|---|
| 左侧层级字体大小反了 | `Theme.cpp` 分组标题 `navSection` 10px < 导航项 `navItem` 13px，父级标题比子级条目还小 | 分组标题改 14px/700/深灰，导航项加左缩进 22px，恢复视觉层级 | offscreen 截图：分组标题明显大于并区分于导航项 |
| 生成计划后点任何地方没反应、看不了每天计划 | `PlanPage` 生成计划后无任何下一步入口，任务列表只读 | 新增 `planGoStudyButton`「开始今天的学习 →」+ 信号 `requestStartLearning(subjectId, planId)`；MainWindow 接收后跳「今日任务」页，`TodayPage::focusPlan` 预选主题与计划 | `kf_analysis` 新增 UI 断言：点击后 currentPageIndex=PageToday 且主题/计划预选正确 |
| 没有删除计划的位置 | `StudyPlanService` 只暴露 `cancelPlan`（改状态为已取消），无物理删除；界面也无入口 | 服务层新增 `deletePlan` / `deleteAllForSubject`（带归档只读门禁；外键 CASCADE 清任务，`study_records.task_id` SET NULL 保留历史）；界面加「删除所选计划」「清空该主题全部计划」两个二次确认按钮 | `kf_plan` +2 项服务测试（删计划保留学习记录、清空全部）；`kf_analysis` +1 项 UI 断言 |
| 部分组件布局样式异常 | 首页创建按钮、网络采集页「分析主题」「开始发现」按钮用内联 `setStyleSheet` 只写背景/颜色，覆盖全局 QSS 的圆角、内边距与悬停/按下/禁用三态 | 首页创建按钮改用统一 `secondaryButton` 样式；采集页两按钮去掉内联，走全局主按钮 QSS | Theme QSS 三态一致性；offscreen 截图确认按钮圆角/描边统一 |
| 缺少软件图标 | 项目无任何图标资源，窗口/任务栏/Dock 用 Qt 默认图标 | 代码绘制与主题一致的靛蓝知识树图标，产出多尺寸 PNG / macOS `.icns` / Windows `.ico`+RC；qrc 嵌 `:/icons/appicon.png`，`main.cpp` 与 `MainWindow` 设窗口图标，CMake 配 macOS bundle 图标与 Windows RC | 图标源 `resources/icons/`；offscreen 截图标题栏图标与主题一致 |
| 系统标题栏与软件主题不一致 | 原生标题栏（尤其 Windows 深色模式）与软件浅色主题割裂；本机 Qt 6.9.3 的 `QMainWindow` 无 `setTitleBar`，自绘无边框会牺牲窗口贴靠/系统菜单 | 保留原生框架：`MainWindow::showEvent` 调 `applyLightTitleBar()`，Windows 下用 DWM `DwmSetWindowAttribute(DWMWA_USE_IMMERSIVE_DARK_MODE=FALSE)` 强制浅色标题栏（CMake 链 `dwmapi`）；macOS 由系统外观管理 | 条件编译，非 Windows 空操作；需 Windows 真机复核 |

## 2. 变更文件
- `CMakeLists.txt`：版本 0.0.9 → 0.0.10；新增 `TitleBar` 已回退（未纳入）；macOS bundle 图标、Windows RC、dwmapi 链接。
- `resources/icons/`：新增 `appicon-{16,32,48,64,128,256,512,1024}.png`、`appicon.icns`、`appicon.ico`、`appicon.rc`。
- `resources/kf_resources.qrc`：嵌入 `:/icons/appicon.png`。
- `src/Application/StudyPlanService.{h,cpp}`：`deletePlan` / `deleteAllForSubject`。
- `src/Presentation/MainWindow.{h,cpp}`：窗口图标、`showEvent` / `applyLightTitleBar`、计划页跳转接线。
- `src/Presentation/Theme.cpp`：侧栏分组标题字号、导航项缩进、统一 `secondaryButton` 样式。
- `src/Presentation/main.cpp`：应用窗口图标。
- `src/Presentation/pages/PlanPage.{h,cpp}`：开始学习 / 删除 / 清空按钮与信号。
- `src/Presentation/pages/TodayPage.{h,cpp}`：`focusPlan` 预选接口。
- `src/Presentation/pages/HomePage.cpp`、`src/Presentation/pages/AcquisitionPage.cpp`：去掉内联样式覆盖。
- `src/tests/test_plan.cpp`、`src/tests/test_analysis.cpp`：4 项新用例。
- `README.md` / `docs/USER_GUIDE.md` / `PROJECT_PLAN.md`：版本、下载链接与 D100 决策记录。

## 3. 验证
- 本地全量门禁（`BUILD_DIR=build-fix`）：**0 warning、54/54 套件通过**（63.62s）。
- 新增用例：`kf_plan` +2、`kf_analysis` +2；相关套件与全量门禁均通过。
- offscreen 实渲染截图核对：首页字体层级、计划页按钮组与样式一致。

## 4. CI 与 GitHub Release（回填）
- 提交：`794a023`（fix(UX)，v0.0.10 六项修复 + 版本升级 + 图标资源）。
- tag：`v0.0.10`（附注 tag，对象 `b646016`）→ `794a023`（解引用 `v0.0.10^{commit}` 已核对）。
- main push run：`50083101712`（head `794a023`）：macOS Intel x64 success、Windows x64 success、macOS arm64 **cancelled**（D30 runner 容量排队，0 步执行，非代码失败），整体 failure。
- tag push run：`50083124331`（head `794a023`，event push）：同上三车道，release job 走到「Skip release because arm64 lane is not verified」→ 未建 Release（F-10 门禁：arm64 未验证且未 force）。
- 放行 run：`50086620935`（event **workflow_dispatch**，ref `v0.0.10`，inputs `force_release_without_arm64=true`）：Windows x64 success、macOS Intel x64 success、macOS arm64 仍被 runner 容量取消；release job 的「Create GitHub Release」步骤 **success**（force 放行 arm64 跳过）。run 整体因 arm64 job cancelled 判 failure，但 Release 已成功创建。
- **Release v0.0.10**（2026-12-17T15:39:34Z 发布，仅 2 个安装包）：
  - `KnowledgeFlow-0.0.10-macOS-x64.dmg` — 28,796,871 字节
  - `KnowledgeFlow-0.0.10-Windows-x64.zip` — 40,418,465 字节
  - **本版无 macOS arm64 DMG**：arm64 车道连续 3 次被 GitHub runner 容量取消（D30 已知风险），按 FIX-02 F-10 经人工确认 force 放行；Release 说明已自动标注「本次 arm64 产物未验证」。Apple Silicon 用户请下载 macOS x64 DMG（Rosetta 2 可运行）或等待 arm64 容量恢复后补发。
- 产物验证：macOS x64 与 Windows x64 两车道均通过编译 + 0 warning + 全量回归门禁；本地 `BUILD_DIR=build-release` 门禁 0 warning + 54/54；本地 DMG（`package_mac.sh`）产出成功且 bundle 内含 `appicon.icns`。

## 5. 已知限制
- **本版无 macOS arm64 DMG**：arm64 车道连续 3 次被 GitHub runner 容量取消（非代码失败），按 F-10 人工 force 放行；Apple Silicon 请用 x64 DMG（Rosetta 2）或等后续补发。
- macOS 安装包未签名 / 未公证（首次打开需右键 → 打开）；Windows 便携包未做真机人工验收。
- Windows 浅色标题栏经 DWM 实现，本机 macOS 无法真机验证，需 Windows 包上人工确认。
- macOS 标题栏跟随系统外观（浅色模式下即为浅色），不做强制改写。
