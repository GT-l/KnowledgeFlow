# v0.1.3 发版说明（补全 C++ 离线课程与正文匹配，简化课程预览和学习界面）

发布日期：2026-12-24。本版为 C++ 课程内容与阅读界面的修复批次（基线 `61bac47` / v0.1.2，提交 `b4fe61c`）：内置 C++17 中文讲义，修复带章节标题的正文在资料匹配时被忽略的问题，并简化课程预览与学习页。版本号从 0.1.2 升为 **0.1.3**（修复/内容补全类批次，按补丁版本发布）。**无 schema 迁移，沿用 v29**。

## 1. 更新总览

| 方向 | 改前问题 | v0.1.3 变更及验收依据 |
|---|---|---|
| 离线课程 | 首页输入 `C++` 时只有目录，缺少可学习的正文；需要联网或自备资料 | 内置 C++17 讲义（`resources/courses/cpp17.json`）：4 个阶段、12 课，含原理、完整示例、预期输出、练习、参考答案与来源；`kf_quick_discovery` 与 `kf_e12rb_ui_e2e` 覆盖离线 12 课、重复加载与归档保护 |
| 正文匹配 | 匹配资料时跳过所有带标题的片段，连继承章节标题的普通段落也被排除 | 只跳过标题行本身，并把段落所属章节纳入匹配；没有可核对内容的候选标为「缺正文」不可勾选 |
| 首页与课程预览 | 课程预览与发现结果布局复杂，难以快速核对与选课 | 首页输入 `C++` → 查看课程即可预览讲义与证据，勾选可学内容（或全选）并设定天数与每日时间后生成计划；生成后可打开所选课时 |
| 学习界面 | 学习页信息密集 | 折叠笔记，保留练习、自测与进度入口；使用系统标题栏、可调宽度的目录与正文预览 |
| 示例可运行性 | 示例缺少自动核对 | `python3 scripts/check_cpp_course.py` 逐个编译运行 12 个示例并核对输出，全部 OK |

## 2. 升级说明

- 数据库 schema **无迁移**（沿用 v29）；旧库、旧课程与已确认/归档数据照常读取。
- 内置讲义不依赖 API Key，也不作为外部检索的证据；其他主题仍需导入或检索可读资料。
- 旧版自动发现留下的空白候选在首页隐藏（仍可在知识体系页查看）；用户修改正文后生成器按实际资料重新整理。
- 无新增第三方依赖。

## 3. 验收证据摘要

- 本地全量门禁（Windows / Qt 6.9.1 / MSYS2 UCRT64 GCC / Ninja / Release）：`bash scripts/run_tests.sh` → **73/73 套件通过、0 warning**（Total 137.10s；报告 `build-release-e12r/test-results/`；中文仓库路径经 `subst K:` 映射后从 `/k` 执行）。
- CI 首轮 macOS x64 车道在 `kf_ui` 的 `nativeTitleBarAndSidebarScroll` 失败：新测试假定展开高级工具后侧栏必然出现滚动条，但 macOS 字号下内容刚好放入 600px 视口（`maximum()==0` 属合法状态）。测试改为校验真正的不变量——侧栏内容高度不小于布局最小高度（不被压缩），视口不足时滚动范围足够，否则滚动范围为 0；同时用 `QTRY_*` 条件等待替代固定 `qWait(20)`。调整后本地全量门禁 → **73/73 通过、0 warning**。
- 示例核对：`python3 scripts/check_cpp_course.py` → 12/12 示例编译运行并输出 OK。
- 重点用例：`kf_quick_discovery`、`kf_e12rb_ui_e2e`、`test_ui`、`test_e12i_main_ia`（离线课程、正文匹配、课程预览与学习界面）。
- 本地 Windows 便携包 `dist/KnowledgeFlow-0.1.3-Windows-x64.zip`（见 §5），隔离 PATH 启动冒烟通过（`schemaVersion=29`）。
- CI 与 GitHub Release：见 §4。

## 4. CI 与 GitHub Release

（待 CI 完成后回填）

## 5. 本地打包产物（Windows x64 便携包，用于本机验收）

- 文件：`dist/KnowledgeFlow-0.1.3-Windows-x64.zip`
- 大小：36,692,788 字节；SHA-256：`bf06143157919247f916318f9aa9ed54ca4f5d8b3887186e163cff207bbc7738`
- 内容：46 个文件（87 MB 解压后）—— `KnowledgeFlow.exe`、Qt 6.9.1 运行库（Core / Gui / Network / Sql / Widgets）、`platforms/qwindows.dll`、`sqldrivers/qsqlite.dll`（仅保留 SQLite 驱动），以及 `styles` / `imageformats` / `tls` / `networkinformation` / `generic` 插件与 MSYS2 UCRT64 运行库闭包；ldd 检查无缺失依赖，zip CRC 校验通过。
- 构建环境：Qt 6.9.1（`/c/msys64/ucrt64`）/ Ninja / Release；门禁命令 `cd /k && QT_DIR=/c/msys64/ucrt64 BUILD_DIR=build-release-e12r bash /k/scripts/run_tests.sh`。
- 启动冒烟：将 `PATH` 限制为「包目录 + `System32` + `Windows`」、`APPDATA` 指向临时目录后启动 `KnowledgeFlow.exe`，进程保持运行 8 秒（exit 124）；日志显示 `KnowledgeFlow starting` 与 `opened ... knowledgeflow.db (schemaVersion=29)`，无 Qt 平台插件错误。
- 使用：解压到可写目录 → 双击 `KnowledgeFlow.exe`；请保留同目录 DLL 与插件子目录，勿单独拷贝 exe。

## 6. 已知限制

- 真实在线服务与大规模公网资料未在本机验证；其他主题仍需要可读资料或本地导入。
- Windows / macOS 实机的高 DPI、字体渲染与人工操作体验建议最终人工复核。
- macOS 包未签名未公证，首次打开需右键 → 打开。
- 其余与 `docs/KNOWN_LIMITATIONS.md` 一致。

## 7. 主要修改文件

- 应用层：`src/Application/StarterCourse.h/.cpp`、`ContentGenerationService.cpp`、`KnowledgeDiscoveryEngine.cpp`
- 领域：`src/Domain/TeachingStrategy.cpp`
- 基础设施：`src/Infrastructure/CurriculumRepository.h/.cpp`、`ResourceRepository.h/.cpp`
- 表现层：`src/Presentation/MainWindow.h/.cpp`、`Theme.cpp`、`pages/HomePage.h/.cpp`、`pages/MyLearningPage.cpp`、`pages/StudySessionPage.cpp`、`widgets/SectionCard.cpp`
- 资源与脚本：`resources/courses/cpp17.json`、`resources/kf_resources.qrc`、`scripts/check_cpp_course.py`
- 测试：`test_e12i_main_ia.cpp`、`test_e12r_b_ui_e2e.cpp`、`test_quick_discovery.cpp`、`test_ui.cpp`
- 文档：`docs/CPP_LEARNING.md`、`README.md`、`docs/USER_GUIDE.md`、本文件、`PROJECT_PLAN.md`
