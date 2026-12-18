# v0.0.12 发版说明（免费大模型关键词丰富与资料校对 / 剩余布局修复 / 贡献者清理）

发布日期：2026-12-18。本版在 v0.0.11 基础上处理用户四项反馈；不涉及数据库 schema 变更（仍 v22，可直接沿用旧数据目录）。

## 1. 修复与改进

| 问题 | 根因 | 修复 |
|---|---|---|
| 知识体系不可用：下载/抓取的资料被切成碎片 | 发现引擎用规则抽取把网页里的导航、页脚、仓库文件列表都当成候选；LLM 增强默认关闭且缺少资料校对能力 | 接入智谱 BigModel **免费**大模型 API（默认 `glm-4-flash-250414`，备用 `glm-4.7-flash`）：设置页新增「AI 增强（免费大模型 API）」配置区（启用开关 / Base URL / 模型 / 备用模型 / API Key / 「保存并测试连接」）；首页与采集页在启用时用大模型丰富关键词，并为 LLM 词预留计划名额；发现引擎抓页后用 `HtmlContentParser` 清洗正文，再由 `proofreadResource` 抽取 2–5 条带「标题 / 简介 / 正文 / 示例 / 依据」的知识点（过滤导航/页脚/菜单噪声、校验依据必须原文出现、禁止页面外 URL、去重），写入知识点正文与示例并生成根主题总览；未配置或调用失败时自动回退规则算法 |
| 为什么 Claude 出现在项目 contributors | v0.0.9 提交 `5850231` 带有 `Co-Authored-By: Claude <noreply@anthropic.com>` 合著尾注，GitHub 据此把 Claude 计入贡献者 | 用 `git filter-branch --msg-filter` 移除 `661a70d..main` 范围内的该尾注，重打 v0.0.9 / v0.0.10 / v0.0.11 标签并强推 main 与三个标签（代码内容未变，仅提交说明变化） |
| 仍有部分组件布局异常 | ① 空状态/短文本下拉框被压缩到只剩箭头；② 采集页把主题输入框与 5 个控件塞进同一 FlowLayout，输入框和来源列表被挤窄截断；③ 组卷/考试页控制条是不可换行的 QHBoxLayout；④ 知识体系页右侧 8 行表单在 960×600 下被压扁重叠 | ① `QComboBox` / `QDateEdit` 全局最小宽度（150px / 130px）；② 采集页「根主题 + 分析按钮」独立成行、预算参数单独换行，来源列表改为单列纵向列表（每项 32px 高，名称完整显示）；③ 组卷/考试页控制条改 `FlowLayout`、标签与控件成组换行，整页包入滚动区；④ 知识体系页右侧表单包入 `QScrollArea`；逐页 1280×800 与 960×600 截图核对 |
| 免费模型调用超时 / 生成过慢 | 关键词请求要求 8–20 个词且带长原因，免费模型单次生成约 1400 token 耗时 ~45 秒，超过 30 秒超时；LLM 模式下发现预算过大 | 关键词提示词收紧为 6–10 个词、原因 ≤ 8 字、`max_tokens` 800；资料校对正文截取 3500 字、2–5 个知识点、`max_tokens` 1400；默认超时 30s → 60s；LLM 模式发现预算自动收紧为最多 6 页 / 26 节点 / 150 秒、关键词预置 12 个，首页生成约 1–4 分钟 |
| 代理环境下联网请求挂起 | Qt 在 Windows 上默认只读系统 IE 代理，不读 `HTTP_PROXY` / `HTTPS_PROXY` 环境变量 | 新增 `Infrastructure/NetworkProxy`，启动时读取环境代理并让回环地址直连；发现流程对失败的搜索来源在本轮内短路，避免不可达站点反复等待超时 |

附带修复：`upsertCandidate` 支持写入知识点正文（更新路径用 `:c1/:c2` 规避 QSQLITE 重复命名占位符问题），`KnowledgeTreeBuilder` 保护已有正文不被占位简介覆盖，`KnowledgeRepository::removeEmptyDiscoveryNodes` 在重新生成前清理旧版无正文空壳候选；LLM 模式页面正文门槛从 60 字降到 20 字，短页面也能进入校对。

## 2. 主要变更文件

- 新增：`src/Infrastructure/LlmConfigStore.{h,cpp}`、`src/Infrastructure/NetworkProxy.{h,cpp}`、`docs/RELEASE_V0_0_12.md`。
- 修改：`src/Domain/Llm.h`、`src/Domain/Nlp.h`、`src/Infrastructure/OpenAiCompatibleEnhancer.{h,cpp}`、`src/Infrastructure/KnowledgeRepository.{h,cpp}`、`src/Application/KnowledgeTreeBuilder.cpp`、`src/Application/KnowledgeDiscoveryEngine.{h,cpp}`、`src/Application/DiscoveryRuntime.cpp`、`src/Presentation/main.cpp`、`src/Presentation/Theme.cpp`、`src/Presentation/pages/{HomePage,AcquisitionPage,SettingsPage,QuizPage,ExamPage,KnowledgePage}.cpp`、`src/tests/{test_discovery_llm,test_quick_discovery}.cpp`、`CMakeLists.txt`。
- 文档：`README.md`、`docs/USER_GUIDE.md`、`PROJECT_PLAN.md`、本文件。

## 3. 验证

- 本地全量门禁：**55/55 套件通过、0 warning**（`kf_discovery_llm` 新增 3 项用例并通过；`kf_quick_discovery` 真实联网验收默认跳过，设置 `KF_LIVE_LLM_TEST=1` 与 `KF_LLM_API_KEY` 后运行）。
- 真实智谱大模型端到端验收（`liveZhipuDiscoveryProducesReadableKnowledge`，2026-12-18，主题「C++」）：通过，耗时约 230 秒；产出 21 个知识点节点，其中 **10 条带正文、4 条含示例**，无导航/页脚碎片标题，根主题「C++」获得总览正文；示例节点：「智能指针（现代 C++）」（141 字正文 + 示例）、「RAII（资源获取即初始化）」（132 字）、「C++ 标准库 (STL)」（80 字）、「空间配置器」（116 字）。
- 界面布局：临时截图工具在 1280×800 与 960×600 下逐页截取 16 页核对，修复并复验：设置页 AI 区、采集页发现区与来源列表、组卷页、考试页、知识体系页、学习路径页、我的学习/今日任务/资料导入/错题本/统计等主题下拉框。
- 代理环境说明：本机验收环境出站需经 `HTTP_PROXY`，`NetworkProxy` 生效后 Qt 的大模型请求、搜索与抓取均正常（本机实测 `zh.wikipedia.org` 不可达时 0.5 秒内失败并自动跳过，其余来源正常）。

## 4. CI 与 GitHub Release（回填）

- 发版提交：`5e654d3`（release(v0.0.12)，含版本 0.0.11 → 0.0.12、功能与布局修复、发布说明）；首轮 tag run 暴露 macOS Intel x64 失败后追加 `e8d0995`（结果卡显示后立即滚动到视口，见下），最终 tag 指向 `e8d0995`。
- 首轮 tag run `50239906712`（head `5e654d3`）：Windows x64 success、macOS arm64 success、macOS Intel x64 failure —— `kf_quick_discovery::oneClickBuildsCppKnowledgeSystem` 的 `QCOMPARE(spy.count(), 1)` 失败（结果卡显示后只靠 `QTimer::singleShot(0)` 滚动，测试在定时器触发前点击「生成学习计划 →」，按钮仍在滚动区视口外导致点击未命中）；release job 未创建 Release。
- 修复：`HomePage::showResult` 先激活布局并立即 `ensureWidgetVisible` 滚动一次，再保留下一拍补滚；`kf_quick_discovery` 测试点击前先 `ensureWidgetVisible` 并处理事件。本地 55/55 套件、0 warning 复验通过。
- tag `v0.0.12`（附注 tag，指向 `e8d0995`）→ tag run `50242131016`（2026-12-18T06:42Z 起，耗时约 11 分钟）：**macOS arm64 / macOS Intel x64 / Windows x64 三车道全部 success，release job success**。
- main push run `50242105146`（head `e8d0995`）：Windows x64 / macOS arm64 success；macOS Intel x64 与 tag run 同一提交（tag run 已 success）。
- **Release v0.0.12**（2026-12-18T06:54:01Z 发布）仅 3 个安装包：
  - `KnowledgeFlow-0.0.12-macOS-arm64.dmg` — 29,216,586 字节
  - `KnowledgeFlow-0.0.12-macOS-x64.dmg` — 29,367,205 字节
  - `KnowledgeFlow-0.0.12-Windows-x64.zip` — 40,508,891 字节
- 产物验证：三车道均通过编译 + 0 warning + 全量回归门禁；Windows 包含 `platforms/qwindows.dll`、`sqldrivers/qsqlite.dll` 硬校验与启动冒烟；macOS 包含 `appicon.icns`。

## 5. 已知限制

- 免费模型（`glm-4-flash-250414`）生成速度约 30 token/秒，单页资料校对约 10–30 秒；一次首页生成约 1–4 分钟，进度条会显示当前阶段与处理的关键词。模型偶发限流或超时会自动重试并回退规则算法，此时知识点质量退化为规则抽取结果。
- 免费模型输出质量仍受网页正文质量影响；校对只依据抓取到的页面正文（最多 3500 字），不会访问页面外链接。
- API Key 只保存在本机 `%APPDATA%/KnowledgeFlow/data/llm.json`（macOS 为 `~/Library/Application Support/KnowledgeFlow/data/llm.json`），不会进入仓库、日志或安装包；设置页留空保存表示沿用已保存的 Key。
- macOS 安装包未签名 / 未公证（首次打开需右键 → 打开）；Windows 便携包以自动化冒烟与门禁为准。
