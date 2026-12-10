# KnowledgeFlow 项目计划与分批开发顺序

> **强制要求：AI Agent 每次开始任何开发任务前，必须先完整读取本文件。**
>
> 本文件是当前开发阶段、批次顺序、验收状态和下一步工作的唯一事实来源。任何 Agent 完成工作后，都必须更新本文件。不得仅凭聊天记录推断项目进度。

## 1. 项目目标

开发一款 Windows/macOS 跨平台桌面学习软件。用户输入学习主题，系统从允许访问的网络来源和用户本地资料中获取内容，完成知识提取、分类、组织、学习计划生成、测试和复习。核心知识提取、分类、组织由**传统 NLP 算法**完成，结果可追溯、可离线复现；生成式模型仅用于**表达增强与计划编排**，不参与判定知识点是否存在（D12 选项 A，2026-12-09 确认）。

### 不可违反的产品约束

- 核心学习流程**默认不依赖**大语言模型。LLM 为**用户显式启用的可选增强**，未配置或调用失败时自动回落纯算法路径，功能不得中断（D12 选项 A）。LLM 产出必须回指原文证据锚点，无锚点即丢弃。
- 知识内容必须记录来源、定位和处理状态。
- 算法推断必须区分“自动建议”与“用户确认”。
- 题目必须有可验证答案及依据；低置信度内容不得自动发布为正式题目。
- 学习计划必须解释容量不足，不得静默丢弃任务。
- 自动重排不得覆盖已完成任务和历史记录。
- 网络采集遵守网站条款、robots.txt、访问频率和版权要求。
- 本地优先，网络服务不可用时仍可使用已导入资料完成学习。

## 2. 技术基线

> 以下为 **A00 环境审计实测值**（2026-12-09，macOS 26.7.3 arm64）。详见 `docs/A00_环境审计报告.md`。
> 未实测项已标注，不得当作已知事实使用。

| 项 | 实测基线 |
|---|---|
| 语言标准 | C++17 |
| UI 框架 | Qt 6.9.3 / Qt Widgets |
| Qt 路径（macOS） | `~/Qt/6.9.3/macos`（**构建必须显式 `CMAKE_PREFIX_PATH`，禁止依赖 PATH**） |
| Qt（Windows） | 待 A13 环境验证 |
| CMake | 3.21+（本机实测 4.5.1） |
| 生成器 | Ninja |
| 编译器（macOS） | Apple clang 21.0.0 |
| 编译器（Windows） | 待验证 |
| 数据库 | SQLite via Qt SQL |
| **FTS5** | **实测可用**（macOS，Qt 6.9.3；Windows 待验证） |
| 测试框架 | Qt Test + CTest |
| 网络 | Qt Network |
| 最低 macOS | **14.0**（D4 已确认） |
| 最低 Windows | 10 x64（待 A13 实测确认） |
| CI | GitHub Actions：`macos-latest` + `windows-latest` 编译门禁（D1） |
| 中文分词 | **未选型**，A07 前完成评估（候选：cppjieba 等，须核许可证） |

### 已知环境风险

- **R1 双 Qt 版本并存**：PATH 中 `qmake6` 指向 Homebrew Qt 6.12.1，与项目使用的 6.9.3 不同。所有构建命令必须显式指定路径。
- **R2 CMake 4.5.1 版本偏高**：`cmake_minimum_required` 统一写 3.21，不使用 4.x 专有特性。
- **B1 Windows 无法在本机验证**：已定方案（D1）—— CI 编译门禁 + A13 人工验证 UI 相关项（文件对话框 / DPI / 退出清理）。CI 通过**不得**替代跨平台验收。详见 `docs/decisions/0000-session-checklist.md`。

## 3. 阶段总览

| 阶段 | 目标 | 核心交付 | 进入下一阶段条件 |
|---|---|---|---|
| 阶段一：基础学习闭环 | 从主题到学习、测试、记录可完整运行 | 主题、资料、知识点、手动知识树、计划、学习、题库、错题 | 阶段一验收全部通过 |
| 阶段二：智能知识与自适应学习 | 提升分类、关系、计划和复习能力 | 聚类、知识关系、DAG、SM-2、掌握度、自适应计划 | 阶段二验收全部通过 |
| 阶段三：完整学习平台 | 扩展资料导入、多主题、学习路径、报告和备份 | 多主题、文件导入、考试、报告、备份恢复、同步扩展接口 | 阶段三验收全部通过 |

## 4. 批次开发顺序

### 阶段一：基础学习闭环

| 批次 | 名称 | 主要工作 | 依赖 | 状态 |
|---|---|---|---|---|
| A00 | 仓库与环境审计 | 检查仓库、工具链、Qt、CMake、目标平台、现有代码；确定实际技术基线 | 无 | 未开始 |
| A01 | 项目骨架与工程规范 | 建立目录、CMake、应用入口、日志、配置、错误处理、基础 CI/构建脚本 | A00 | 验收通过 |
| A02 | 数据库基础 | SQLite 初始化、迁移版本、连接管理、事务、Repository 基础、首批表 | A01 | 验收通过 |
| A03 | 主窗口与导航 UI | 主窗口、侧边栏、首页空状态、页面路由、主题和 DPI 基础 | A01、A02 | 验收通过 |
| A04 | 学习主题管理 | 新建、编辑、归档/删除、主题列表和详情 | A02、A03 | 验收通过 |
| A05 | 网络资料搜索与采集 | 搜索 Provider 接口、采集队列、HTTP、超时、取消、重试、来源记录 | A02、A04 | 验收通过 |
| A06 | 网页解析与内容清洗 | 正文抽取、标题/段落结构、编码、去噪、内容哈希、去重 | A05 | 验收通过 |
| A07 | 基础 NLP 与候选知识点 | 分词、停用词、TF-IDF/TextRank 或规则提取、证据片段定位 | A06 | 未开始 |
| A08 | 知识点人工整理与知识树 | 候选确认、编辑、合并、分类、树结构和来源查看 | A02、A07 | 未开始 |
| A09 | 学习计划生成 V1 | 学习周期、每日时长、每日上限、任务估时、容量检查、任务分配 | A08 | 未开始 |
| A10 | 每日学习与学习记录 | 今日任务、知识详情、开始/完成、耗时和状态持久化 | A09 | 未开始 |
| A11 | 题库与随堂测试 V1 | 经过审核的题目模板、单选/多选/判断/填空、作答记录和解析 | A08、A10 | 未开始 |
| A12 | 错题与基础统计 | 错题本、重复练习、正确率、学习时长、进度统计 | A11 | 未开始 |
| A13 | 阶段一集成与验收 | 端到端测试、异常测试、数据迁移测试、双平台构建和问题修复 | A00-A12 | 未开始 |

### 阶段二：智能知识体系与自适应学习

| 批次 | 名称 | 主要工作 | 依赖 | 状态 |
|---|---|---|---|---|
| B00 | 阶段二数据与算法评估 | 检查阶段一数据质量，建立算法评估样本和指标 | 阶段一验收 | 未开始 |
| B01 | 知识点去重与相似度 | 术语归一、相似度、重复候选、人工合并工作流 | B00 | 未开始 |
| B02 | 自动分类与聚类 | 文档向量、TF-IDF、聚类、分类置信度、人工确认 | B01 | 未开始 |
| B03 | 知识关系抽取 | 前置、后续、包含、相似、对比、应用关系及证据来源 | B00、B01 | 未开始 |
| B04 | 知识依赖图与 DAG | 图校验、环检测、拓扑排序、孤立节点和可视化 | B03 | 未开始 |
| B05 | 难度与工作量评估 | 难度特征、重要性、预计时长校准和可配置权重 | B00、B04 | 未开始 |
| B06 | SM-2 复习引擎 | 评分、间隔、EF、到期任务、算法版本和测试 | 阶段一学习记录 | 未开始 |
| B07 | 掌握度模型 | 多次作答、近期表现、复习表现、置信度与掌握状态 | B06 | 未开始 |
| B08 | 自适应计划 V2 | 前置约束、薄弱项优先、容量重排、保留已完成任务 | B04-B07 | 未开始 |
| B12 | 学习状态识别与动态调量 | 识别倦怠/学习吃力（纯算法、可解释、离线可用）；动态调整每日任务量；知识点简化建议（用户确认制）；算法文档 `docs/ALGO_ADAPTIVE_PACING_V1.md` | B07、B08 | 未开始 |
| B09 | 测试引擎增强 | 专项、章节、综合、错题强化、难度与覆盖率组卷 | 阶段一题库 | 未开始 |
| B10 | 学习分析可视化 | 热力图、薄弱项、掌握趋势、复习统计 | B07-B09 | 未开始 |
| B11 | 阶段二集成与验收 | 算法评估、回归、数据升级、双平台测试 | B00-B10 | 未开始 |

### 阶段三：完整学习平台

| 批次 | 名称 | 主要工作 | 依赖 | 状态 |
|---|---|---|---|---|
| C00 | 多主题与数据隔离 | 多主题管理、跨主题引用、权限和数据一致性 | 阶段二验收 | 未开始 |
| C01 | 本地文件导入框架 | 文件识别、导入队列、解析状态、错误报告 | C00 | 未开始 |
| C02 | PDF/TXT/Markdown/HTML 导入 | 文本、章节、页码/段落定位及来源追溯 | C01 | 未开始 |
| C03 | DOCX/EPUB 等扩展格式 | 依赖评估、格式解析、异常处理 | C01 | 未开始 |
| C04 | 个性化学习路径 | 目标、路径、跳过已掌握、补齐前置知识 | B04、C00 | 未开始 |
| C05 | 高级考试与组卷 | 限时考试、题目蓝图、知识覆盖、考试历史 | B09 | 未开始 |
| C06 | 学习报告与导出 | 日/周/月报告、PDF/CSV 导出 | B10 | 未开始 |
| C07 | 备份与恢复 | 自动备份、手动备份、完整性校验、恢复演练 | C00 | 未开始 |
| C08 | 同步扩展设计 | 同步接口、冲突模型、离线队列；是否实现服务端需单独确认 | C00、C07 | 未开始 |
| C09 | 体验与性能优化 | 大数据量、无障碍、快捷键、启动、内存和响应优化 | C01-C08 | 未开始 |
| C10 | 最终发布验收 | Windows/macOS 安装包、升级、回滚、文档和发布检查 | C00-C09 | 未开始 |

## 5. 当前项目状态（每次必须更新）

> Agent 只能根据仓库实际情况和测试结果更新，不得猜测。

- 当前阶段：阶段一
- 当前批次：**A07 基础 NLP 与候选知识点**（下一批次，未开始）
- 当前批次状态：**待开始**（A06 已验收通过；按批次纪律等待用户/指令进入 A07）
- 已通过批次：A00、A01、A02、A03、A04、A05、A06
- 当前阻塞项：无
- 最近一次构建结果：**成功**（2026-12-10，GitHub Actions run 48493206814，macOS/Windows 双平台 Release 编译链接通过）；**合并后本机复验同样成功**（2026-12-10，`bash scripts/build.sh`，47 个编译单元全部链接通过，仅 1 条 `test_ui.cpp:111` 未使用变量 warning）
- 最近一次测试结果：**6/6 套件全过**（kf_smoke、kf_database、kf_ui、kf_subjects、kf_acquisition、kf_parsing；A06 的 `kf_parsing` 9 个用例全过；CI 双平台 CTest 全过）；**合并后本机 ctest 复验 6/6 全过**（总耗时 6.53s）
- 发版能力：**v0.2.0 已发布**（Release 含 `KnowledgeFlow-0.2.0-macOS-arm64.dmg` 与 `KnowledgeFlow-0.2.0-Windows-x64.zip`）；A06 尚未发新版本
- 本地与云端一致性：**已合并对齐**（2026-12-10）。本地分叉的 A05 独立实现已并入云端版本并退出代码树，云端的 A05 验收 + A06 验收成果全部进入本地；本地独有的 `docs/decisions/0005-搜索来源与采集方案.md` 保留
- 最近更新日期：2026-12-10（A05 验收与发包；A06 验收通过；本地/云端分叉合并，见 D26）

### 当前批次详细记录

| 字段 | 内容 |
|---|---|
| 批次 | A07 基础 NLP 与候选知识点（下一批次，未开始） |
| 前置 | A06 已验收通过；中文分词选型须在 A07 前完成评估（PROJECT_PLAN §2 R5） |
| 已完成 | 无（A07 尚未开工） |
| 未完成 | A07 全部实现与测试：分词、停用词、TF-IDF/TextRank 或规则提取、证据片段定位、可重复样本集 |
| 断点 | 从 `docs/PHASE_EXECUTION_PROMPTS.md` A07 提示词开始；先完成分词选型评估并记录许可证 |
| 验证状态 | 未验证（A07 尚未构建/测试） |

**用户确认记录（2026-12-09）**

| 决策 | 内容 |
|---|---|
| D1 | 采用方案三：CI `windows-latest` 编译门禁 + A13 人工验证 UI 相关项 |
| D2 | 6 个规范文档已移入 `docs/`，根目录只留 `README_FIRST.md` 与 `PROJECT_PLAN.md`，引用已同步修正 |
| D3 | `PROJECT_PLAN.md` §2 的 "B00 环境审计" 笔误已修正为 A00 |
| D4 | 最低 macOS **14.0**，最低 Windows 10 x64（待 A13 实测） |
| D5 | 改为「即将中断时补充进度」：中断前把 已完成 / 未完成 / 断点 / 验证状态 四项写入本文件 §5 |
| D6 | **暂不进入 A01**，等后续明确指示（已被「开干」推翻） |
| D17 | （2026-12-09 用户规则）① 每次开工先检查模型用量/凭据（`docs/tools/check_usage.sh`），不足以完成一次改动即停止并把进度写入 PROJECT_PLAN §5 与 Agent 记忆；② 从 Pixora 与少花点儿总结发版/记忆流程作为项目流程参考（`docs/decisions/0004-发版与记忆流程参考.md`）；③ 先搭建项目 = 续做 A01 |
| D18 | （2026-12-09 用户指令「开干吧做到可以发包发版」）① **授权连续推进批次**：不再逐批等待确认，但仍必须按批次顺序执行、每批真实构建+测试、不得跳批/虚报；A01 因实测全过 + 用户放行，视为验收通过。② **新增算法需求**：识别用户倦怠/学习吃力 → 动态调整每日任务量 + 优化简化知识点；立为阶段二批次 **B12**（依赖 B07/B08），算法文档先行：`docs/ALGO_ADAPTIVE_PACING_V1.md`。③ **打包/发版管线提前**（跨批次指令，按 §5 纪律记录：原因=用户要求尽早具备发包能力；影响=packaging 脚本与 CI 发布作业提前建立，C10 时再补升级/回滚/签名完善） |
| D19 | （2026-12-10 用户决策）① 提供智谱凭据并完成等效探活（HTTP 200；原 `check_usage.sh` 在本机因 Windows Schannel 吊销检查离线返回 000，需 `--ssl-no-revoke`，属环境问题而非凭据无效）。② 明确选择「只用 CI 门禁」替代本机构建/测试：A05 源码与测试文件可以落盘，但本地构建/测试结果必须标注未执行，CI 首次运行结果出来前 A05 只能是「待验收」，不得进入 A06 |
| D20 | （2026-12-10 用户指令「按 A05 测试用例跑一遍，能过就 push 并发版」+ 追问「不可以用 GitHub CI 自动测试吗」）① 允许用 MSYS2 补本机工具链做预检（Qt 6.9.1 与基线 6.9.3 的小版本差异如实记录）；② 预检全过后按 README 维护清单将版本从 0.1.0 升到 **0.2.0**（CMake + README 同步，tag 用 `v0.2.0`）；③ CI 为最终门禁：先 push 触发 workflow，确认双平台全绿后再打 tag 发版；CI 失败则修完重推，不发版 |
| D21 | （2026-12-10 跨批次修复）首次 CI：macOS 通过、Windows 链接失败，根因是 CI 的 Qt 为 MSVC 构建而 CMake 在 Git Bash 下选了 MinGW 编译器（A01 起隐藏的跨批次 CI 配置缺陷，A05 首次触发）。按 §5 纪律记录：原因=发版门禁必须双平台通过；影响=`.github/workflows/ci.yml` 构建配置，不涉及业务代码；处理=Windows 步骤先 `ilammy/msvc-dev-cmd@v1` 初始化 MSVC，并在 configure 中 `export CC=cl CXX=cl`。修复后重跑 CI，未全绿前不打 tag 不发版 |
| D22 | （2026-12-10 CI 复验）run 48488617163：macOS/Windows 双平台 build + CTest 全 success。A05 标记验收通过；按 README 维护清单打 tag `v0.2.0` 触发自动 Release；用户要求随后继续推进 A06 |
| D23 | （2026-12-10 发版门禁实测）tag 触发的 run 48489314769：build 双平台 success，但 release job 因 `GITHUB_TOKEN` 默认 `contents:read` 被 403 拒绝。修复 `ci.yml`：release job 增加 `permissions: contents: write`，并把 `v0.2.0` tag 移到含修复的提交后重跑。原因=发版必须真实产出资产；影响=仅 CI 权限配置 |
| D24 | （2026-12-10 发版完成）run 48491526456：双平台 build + CTest success，Release job success；GitHub Release `v0.2.0` 已发布，资产 `KnowledgeFlow-0.2.0-macOS-arm64.dmg` 与 `KnowledgeFlow-0.2.0-Windows-x64.zip`。按用户 D20 指令开始 A06 |
| D25 | （2026-12-10 A06 验收）run 48493206814：macOS/Windows 双平台 build + CTest 全 success，`kf_parsing` 9 用例通过。A06 标记验收通过；A06 未单独发版（仍是 v0.2.0）；按批次纪律下一批次为 A07，未擅自进入 |
| D26 | （2026-12-10 用户指令「合并本地文件和云端文件，然后更新当前进度」）**本地与云端分叉合并**：本地 `523b68d`（A05 独立实现，因 GitHub 写权限受限未推送）与云端 `edbd78e…6b67794`（A05 重做并通过 CI、v0.2.0 发版、A06 验收通过）在 `89decf6` 处分叉。处理原则：**以云端为准**（CI 双平台全绿为先验事实），`git merge origin/main` 后 8 处 add/add 与内容冲突一律取云端版本；本地独有的 A05 文件（`CollectService.*`、`Domain/Resource.h`、`Domain/SearchTypes.h`、`CollectDialog.*`、`tests/test_network.cpp`）被云端同能力实现（`CollectResourcesUseCase` / `Acquisition.h` / `AcquisitionQueue` / `tests/test_acquisition.cpp`）取代，从树中删除；`docs/decisions/0005-搜索来源与采集方案.md` 为本地唯一有效资产，保留。合并后源码树与 `origin/main` **逐文件一致**（唯一差异即该决策文档）。安全网：合并前已建分支 `backup/local-a05-20261210` 与 tag `local-a05-snapshot-20261210`，本地那份 A05 实现可随时取回。原因=两条并行线重复实现了同一批次，进度事实必须单一；影响=不改动任何批次结论，A05/A06 验收状态沿用云端 CI 结论；验证=合并后本机 `scripts/build.sh` 构建成功 + `ctest` 6/6 全过 |

落地文档：`docs/decisions/0000-session-checklist.md`（开工检查清单 + 构建命令 + 中止续做规则）

**审计关键结论**

1. 仓库为空（仅 8 个 .md），非 git 仓库，无任何源码。
2. Qt 6.9.3 官方安装器完整可用，阶段一所需模块（Core/Widgets/Network/Sql/Test/Concurrent/Svg）全部具备。
3. **SQLite FTS5 实测可用**，A02 可直接设计全文索引，无需回落 LIKE。
4. 存在双 Qt 版本共存风险（R1），构建必须显式指定 `CMAKE_PREFIX_PATH`。
5. Windows 侧无环境验证（B1），需用户决策验证方案。

**本批次未完成/未验证**

- Windows 构建与运行（无环境）
- UI 渲染、DPI、深色模式（无代码，属 A03）
- 中文分词选型（属 A07 前置）

## 6. 批次状态定义

只允许使用以下状态：

- 未开始
- 进行中
- 待验收
- 验收通过
- 阻塞
- 返工

只有所有验收项均通过，并且有实际测试结果，才允许标记“验收通过”。

## 7. 批次完成记录模板

每次完成批次后追加记录：

### [批次编号] 批次名称

- 完成日期：
- 状态：
- 实际交付：
- 新增文件：
- 修改文件：
- 数据库迁移：
- 接口变化：
- 构建命令与结果：
- 测试命令与结果：
- 未完成项：
- 已知风险：
- 是否允许进入下一批次：
- 用户确认情况：

### [A00] 仓库与环境审计

- 完成日期：2026-12-09
- 状态：**验收通过**
- 实际交付：`docs/A00_环境审计报告.md`（实测基线、7 项缺口、5 项风险、1 项阻塞、3 项文档冲突）；`docs/decisions/0000-session-checklist.md`（开工检查清单）
- 新增文件：`docs/A00_环境审计报告.md`、`docs/decisions/0000-session-checklist.md`
- 修改文件：`PROJECT_PLAN.md`（§2 基线、§5 状态、§7 本条）；`README_FIRST.md`（引用补 `docs/` 前缀）；`docs/PHASE_EXECUTION_PROMPTS.md`（引用补 `../` 前缀）；`docs/A00_环境审计报告.md`（C1–C3 状态更新、B1 落地方案、§11 改为 D5 机制）
- 移动文件：`docs/PRODUCT_REQUIREMENTS.md`、`docs/ARCHITECTURE.md`、`docs/UI_UX_SPEC.md`、`docs/ENGINEERING_RULES.md`、`docs/ACCEPTANCE_TESTS.md`、`docs/PHASE_EXECUTION_PROMPTS.md` → `docs/`
- 数据库迁移：无
- 接口变化：无
- 变更原因（跨批次外操作）：D2 文档整理与 D3 笔误修正由用户在 2026-12-09 明确确认，非 Agent 自行推进
- 构建命令与结果：
  - FTS5 验证工程：`cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH="$HOME/Qt/6.9.3/macos"` → 成功
  - `cmake --build build` → 成功
  - 项目本体无代码，**未执行本体构建**
- 测试命令与结果：
  - `./build/fts5test` → `FTS5_CREATE: OK` / `FTS5_MATCH_COUNT: 1`
  - 项目本体无测试，**未执行本体测试**
- 未完成项：Windows 真机验证（按 D1 推迟到 A13）；CI workflow 建立（按 D1 纳入 A01）
- 已知风险：R1 双 Qt 并存、R2 CMake 4.5.1、R3 macOS 26 兼容性（基础已验证）、R4 无 Windows（方案已定）、R5 分词未选型
- 是否允许进入下一批次：**否**（D6 明确暂不进入 A01）
- 用户确认情况：**已确认**（D1–D5 于 2026-12-09 拍板，D6 明确暂不进入 A01）

### [A01] 项目骨架与工程规范

- 完成日期：2026-12-09
- 状态：**验收通过**（2026-12-09 用户指令「开干吧做到可以发包发版」放行；CI 未运行作为已知限制移交 A13 前补验）
- 实际交付：
  - 分层骨架（src/Domain、Application、Infrastructure、Presentation、tests）可编译运行
  - 统一错误类型 `AppError`（含 ENGINEERING_RULES 八类错误 + LlmUnavailable 静默回落）
  - 标准路径 `AppPaths`（测试可覆盖根目录）
  - 滚动日志 `Logger`（按天文件 + stderr，线程安全）
  - 键值配置 `Config`（QSettings，显式文件路径支持测试隔离；不持静态实例）
  - 占位主窗口（明确标注 A03 落地，无伪装业务页面）
  - 冒烟测试 `kf_smoke`（9 用例）+ CTest 接入
  - 双平台 CI（`.github/workflows/ci.yml`：macos-latest + windows-latest，Qt 6.9.3，编译门禁 + Qt Test，D1 方案）
  - 构建脚本 `scripts/build.sh`（显式 CMAKE_PREFIX_PATH，防 R1）
  - 用量检查脚本 `docs/tools/check_usage.sh`（D17 规则）
  - 流程参考 `docs/decisions/0004-发版与记忆流程参考.md`（D17 ②）
- 新增文件：`src/Infrastructure/Config.h`、`src/Infrastructure/Config.cpp`、`src/tests/test_smoke.cpp`、`.github/workflows/ci.yml`、`scripts/build.sh`、`.gitignore`、`docs/tools/check_usage.sh`、`docs/decisions/0004-发版与记忆流程参考.md`
- 修改文件：`CMakeLists.txt`（kf_core 增补 Config）、`PROJECT_PLAN.md`、`docs/decisions/0000-session-checklist.md`（新增 §2.5 用量检查、§3 构建入口）
- 数据库迁移：无（A02 范围）
- 接口变化：kf_core 新增 Config 类；无既有调用点修改
- 构建命令与结果：`bash scripts/build.sh` → 配置成功（Qt 6.9.3 显式路径）→ Ninja 14/14 全部编译链接成功，`-Wall -Wextra -Wpedantic` 0 告警
- 测试命令与结果：`ctest --test-dir build --output-on-failure` → `kf_smoke Passed`（100% tests passed out of 1）；测试二进制详单：**9 passed, 0 failed, 0 skipped**；另做启动冒烟：进程存活 ≥2s、日志落盘正确后终止
- 未完成项：CI 尚未实际运行（本仓库还不是 git 仓库、无远端——首次 push 后自动生效，届时补 CI 运行结果）；Windows 本地构建无环境，按 D1 由 CI 门禁 + A13 人工验证覆盖
- 已知风险：R1 双 Qt 并存（已用显式路径缓解）、R2 CMake 4.5.1（`cmake_minimum_required` 3.21 兼容写法）
- 是否允许进入下一批次：**是**（D18 授权连续推进）
- 用户确认情况：**已确认**（2026-12-09「开干吧做到可以发包发版」）

### [A02] 数据库基础

- 完成日期：2026-12-09
- 状态：**验收通过**（D18 连续推进，ctest 真实全过）
- 实际交付：`Database`（具名连接、PRAGMA foreign_keys/WAL/busy_timeout、`user_version` 版本化迁移、新版本库拒绝打开）、`DbTransaction`（RAII 回滚）、v1 初始迁移 13 张表（subjects/resources/resource_segments/knowledge_points/knowledge_sources/knowledge_relations/study_plans/daily_tasks/questions/question_records/study_records/review_records/user_settings，含 CHECK/索引/级联规则）、`SubjectRepository`（参数绑定 CRUD + 重名预检）
- 新增文件：`src/Domain/Subject.h`、`src/Infrastructure/Database.h/.cpp`、`src/Infrastructure/SubjectRepository.h/.cpp`、`src/tests/test_database.cpp`
- 数据库迁移：v1（初始 13 表）
- 接口变化：kf_core 新增 Database/DbTransaction/SubjectRepository；应用入口接入真实数据库打开（失败弹窗+日志，不静默）
- 构建命令与结果：`bash scripts/build.sh` → 成功
- 测试命令与结果：`kf_database` 8 用例全过（迁移建表、重启持久化、外键强制、事务回滚、CRUD、重名拒绝、级联删除、新版本拒绝）；期间修复 Qt6 无 `QSqlError::ConstraintError`（改用 nativeErrorCode+预检）与 null QString 绑定 NOT NULL 冲突
- 未完成项：无
- 已知风险：迁移框架 v1 单版本，v2 起需补逐级迁移分支
- 是否允许进入下一批次：是
- 用户确认情况：D18 授权

### [A03] 主窗口与导航 UI

- 完成日期：2026-12-09（与 A04 同一构建周期验证，测试断言各自独立）
- 状态：**验收通过**（D18 连续推进）
- 实际交付：`Theme` DesignToken（色彩/字号/尺寸/全局 QSS，页面禁止自定颜色）、`MainWindow`（左侧导航 224px + 页面容器 QStackedWidget + 导航选中态）、首页（分时段问候 + 空状态"创建学习主题"入口 → 实际打开新建对话框；有数据时展示真实主题列表）、6 个未实现页面的显式"开发中"占位（标注批次号，无假数据假按钮）、导航新增"学习主题"项（A04 验收所需，对 spec §2 的扩展已记录）
- 新增文件：`src/Presentation/Theme.h/.cpp`、`MainWindow.h/.cpp`、`pages/HomePage.h/.cpp`、`pages/PlaceholderPage.h/.cpp`、`src/tests/test_ui.cpp`
- 修改文件：`main.cpp`（接入 MainWindow）、`CMakeLists.txt`（kf_presentation 静态库）
- 数据库迁移：无
- 接口变化：MainWindow/HomePage/SubjectsPage 公开类
- 构建命令与结果：成功（0 告警）
- 测试命令与结果：`kf_ui` 6 用例全过（窗口结构、导航切换、空状态入口、占位页诚实性、9 导航按钮全可点且单选互斥）；修复模态对话框 exec() 挂死测试的问题（0ms 定时器在模态循环内关闭）
- 未完成项：搜索/头像等顶部元素未放（对应批次落地，避免死按钮）
- 已知风险：无
- 是否允许进入下一批次：是
- 用户确认情况：D18 授权

### [A04] 学习主题管理

- 完成日期：2026-12-09
- 状态：**验收通过**（D18 连续推进）
- 实际交付：`SubjectService`（名称必填/≤60 字符/去空白/重名拒绝、edit 不改状态、pause/archive/resume、remove 物理删除、deletionImpact 真实统计）、`SubjectsPage`（列表/新建/编辑/暂停恢复/归档/删除，删除前 QMessageBox 展示影响计数）、`SubjectDialog`（新建/编辑复用，错误就地显示）
- 新增文件：`src/Application/SubjectService.h/.cpp`、`pages/SubjectsPage.h/.cpp`、`dialogs/SubjectDialog.h/.cpp`、`src/tests/test_subjects.cpp`
- 数据库迁移：无（用 A02 v1）
- 接口变化：Application 层首类 SubjectService；SubjectsPage::dataChanged → 首页刷新联动
- 构建命令与结果：成功（0 告警）
- 测试命令与结果：`kf_subjects` 10 用例全过（输入校验、重名、编辑保持状态、状态转换持久化、删除级联、影响统计真实计数、页面真实数据联动、首页有数据状态、重启持久化）
- 未完成项：无
- 已知风险：删除级联依赖外键 ON DELETE CASCADE（已在 A02 外键测试覆盖）
- 是否允许进入下一批次：是
- 用户确认情况：D18 授权

### [A05] 网络资料搜索与采集

- 完成日期：2026-12-10
- 状态：**验收通过**（本地 5/5 + GitHub Actions run 48488617163 双平台全绿）
- 实际交付：
  - 搜索来源方案：Wikimedia/Wikipedia 公开 API，无 API Key、可配置 endpoint、固定合规 User-Agent；Provider 可插拔，不把搜索服务写死进业务层。
  - `CancellationToken` 跨线程取消令牌；`Acquisition.h` 定义 SearchRequest/SearchResultItem/ResourceRecord/AcquisitionProgress/配置值对象与 `ISearchProvider`。
  - `HttpFetcher`：显式超时、取消、重定向策略、HTTP 状态（含 statusCode）、内容类型/编码/单页大小校验；空正文与非 UTF-8 明确失败。
  - `ResourceRepository`：全部参数绑定、URL 与内容哈希去重、来源/作者/发布时间/采集时间/哈希落 `resources` 表；失败写 `status='failed'` + 真实 `error_message`。
  - `AcquisitionQueue`：限流、有上限重试（可重试仅 NetworkError/429/5xx）、进度事件、取消；重试失败不伪造成功。
  - `CollectResourcesUseCase` 编排搜索→抓取→去重→落库；`AcquisitionJob` 用 QtConcurrent 后台执行并发出进度/完成信号。
  - `Database::acquireForCurrentThread()` 保证后台线程使用独立 SQLite 连接。
  - `kf_acquisition_tests`：10 个用例覆盖 200/403/404/429/500、超时/取消、重试上限、进度事件、URL+哈希去重、空正文、非 UTF-8、Provider fixture、异步任务；全部基于本地 `QTcpServer`，不访问外网。
- 新增文件：`src/Domain/CancellationToken.h`、`src/Domain/Acquisition.h`、`src/Application/CollectResourcesUseCase.h/.cpp`、`src/Application/AcquisitionJob.h/.cpp`、`src/Infrastructure/HttpFetcher.h/.cpp`、`src/Infrastructure/WikipediaSearchProvider.h/.cpp`、`src/Infrastructure/ResourceRepository.h/.cpp`、`src/Infrastructure/AcquisitionQueue.h/.cpp`、`src/tests/test_acquisition.cpp`
- 修改文件：`CMakeLists.txt`（kf_core 接入 Network/Concurrent，新增 kf_acquisition_tests/CTest）、`src/Domain/AppError.h`（新增 HttpStatusError/ParseError/UserCancelled 与 statusCode）、`src/Infrastructure/Database.h/.cpp`（acquireForCurrentThread）、`PROJECT_PLAN.md`
- 数据库迁移：无（复用 A02 v1 的 `resources` 表，未新增列）
- 接口变化：新增 `ISearchProvider`、`HttpFetcher`、`ResourceRepository`、`AcquisitionQueue`、`CollectResourcesUseCase`、`AcquisitionJob`、`Database::acquireForCurrentThread`；`AppError` 增字段（默认参数，既有调用点无需改）
- 构建命令与结果：**本地预检成功**。MSYS2 安装 Qt 6.9.1/CMake 4.0.2/Ninja 1.12.1；原中文工作区路径触发 moc 目录创建限制，复制源码到 `C:/kf-preflight` 后执行 `cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH=/c/msys64/ucrt64` + `cmake --build build --parallel` → 全部目标编译链接成功。修复了 3 个本地预检暴露的问题：`wikiUrlForTitle` 对 const QString 调用 replace、原始字符串分隔符错误、空 QString 绑定 NOT NULL 列。
- 测试命令与结果：**本地预检 + CI 双平台均全过**。本地 `ctest --test-dir build --output-on-failure` → 5/5；`kf_acquisition_tests` 10 个业务用例全过；GitHub Actions run 48488617163 的 `windows-latest` / `macos-latest` jobs 均 success，CTest 全过。
- 未完成项：v0.2.0 tag/Release 待触发；A06 正文解析及后续批次未开始（用户指令：CI 通过后继续 A06）。
- 已知风险：① Wikimedia API 条款要求合规 User-Agent 与访问频率，已按 800ms 最小间隔实现；② 非 UTF-8 页面明确失败而非猜测解码；③ `check_usage.sh` 在本机因 Schannel 吊销检查离线需 `--ssl-no-revoke`（D19 已记录）；④ Windows 真机 UI 验收仍属 A13。
- 是否允许进入下一批次：**是**（A05 验收通过；按用户 D20 指令进入 A06）
- 用户确认情况：D19/D20/D21（D21 为 CI Windows ABI 缺陷修复的记录）

### [A06] 网页解析与内容清洗

- 完成日期：2026-12-10
- 状态：**验收通过**（本地 6/6 + GitHub Actions run 48493206814 双平台全绿）
- 实际交付：`HtmlContentParser-v1` 规则化正文抽取（无第三方依赖、可复现）；去噪覆盖 head/script/style/nav/header/footer/aside/注释；标题、语言、段落/标题/列表/引用/代码块结构；HTML 实体与空白规范化；保留原始 HTML 字符偏移作为证据定位；SHA-256 清洗后内容哈希。`ParseResourcesUseCase` 只处理 raw 资料，保护已清洗/已确认内容，失败写 status='failed' + 真实原因，重复清洗内容标记 deprecated，原子提交段落片段。
- 新增文件：`src/Domain/Parsing.h`、`src/Infrastructure/HtmlContentParser.h/.cpp`、`src/Application/ParseResourcesUseCase.h/.cpp`、`src/tests/test_parsing.cpp`
- 修改文件：`CMakeLists.txt`（kf_core 新增解析类、新增 kf_parsing_tests/CTest）、`src/Infrastructure/ResourceRepository.h/.cpp`（A06 查询/状态/片段/原子清洗方法）、`PROJECT_PLAN.md`
- 数据库迁移：无（复用 A02 v1 的 `resources` 与 `resource_segments` 表）
- 接口变化：新增 `IDocumentParser`、`CleanDocument`、`DocumentSegment`、`HtmlContentParser`、`ParseResourcesUseCase`；`ResourceRepository` 扩展 6 个方法
- 构建命令与结果：`cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH=/c/msys64/ucrt64` + `cmake --build build --parallel` → 成功（ASCII 预检路径，Qt 6.9.1）
- 测试命令与结果：本地 `ctest --test-dir build --output-on-failure --timeout 120` → **6/6 套件全过**；`kf_parsing` 9 个用例全过；GitHub Actions run 48493206814 的 macOS/Windows jobs 均 success，CTest 全过
- 未完成项：未发新版本；A07 未开始
- 已知风险：解析器为规则式轻量实现，对复杂/畸形 HTML 的正文边界可能不准；非 UTF-8 仍由 A05 明确失败，A06 不猜测编码
- 是否允许进入下一批次：**否**（按批次纪律等待明确指令；当前批次 A07）
- 用户确认情况：D20（用户明确要求「测试成功后继续推进 A06」）

### [D18③] 打包/发版管线（跨批次提前落地）

- 完成日期：2026-12-09
- 状态：**macOS 本地实测完成；CI 待首次 push 验证**
- 实际交付：`scripts/package_mac.sh`（Release 构建→**测试门禁→macdeployqt→DMG**，产物 `dist/KnowledgeFlow-0.1.0-macOS-arm64.dmg` 25MB）；knowledgeflow 改为 MACOSX_BUNDLE（版本号单源 CMake PROJECT_VERSION）；`ci.yml` 扩展：双平台打包 artifact（macOS dmg / Windows 便携 zip）+ `v*` tag 触发 `softprops/action-gh-release` 自动建 Release（Pixora/少花点儿模式）；**发版用 README**（根目录 `README.md`：下载安装/数据与隐私/已知限制/路线图/源码构建/维护者发版清单——版本两处同步 + tag 一致性规则，用户确认 2026-12-09）
- 验证：DMG 产出并实际验证——.app 含 `libqsqlite.dylib`、独立启动打开 DB schemaVersion=1；macdeployqt 的 odbc/psql ERROR 行为无关插件（应用仅用内置 QSQLITE）
- 未完成项：① CI 打包作业未实际运行（仓库无远端）② Windows 安装器（Inno Setup）按计划属 C10 ③ 签名/公证未做（与 Pixora 同为 ad-hoc，发布说明需含 Gatekeeper 提示）
- 是否允许进入下一批次：是（A05）

### [跨批次] 本地与云端分叉合并

- 完成日期：2026-12-10
- 状态：**已完成并本机复验**
- 实际交付：本地 `main` 由 `523b68d` 推进为「云端 A06 验收版本 + 0005 决策文档」；源码树与 `origin/main` 逐文件一致
- 新增文件：无（`docs/decisions/0005-搜索来源与采集方案.md` 由本地带入，云端原无）
- 修改文件：`CMakeLists.txt`、`src/Infrastructure/{HttpFetcher,ResourceRepository,WikipediaSearchProvider}.*`（取云端实现）；`PROJECT_PLAN.md`
- 删除文件：`src/Application/CollectService.{h,cpp}`、`src/Domain/Resource.h`、`src/Domain/SearchTypes.h`、`src/Presentation/dialogs/CollectDialog.{h,cpp}`、`src/tests/test_network.cpp`（被云端同能力实现取代，见 D26）
- 数据库迁移：无
- 接口变化：无（合并后接口即云端 A06 版本）
- 构建命令与结果：`bash scripts/build.sh`（`CMAKE_PREFIX_PATH=~/Qt/6.9.3/macos`）→ **成功**
- 测试命令与结果：`ctest --test-dir build --output-on-failure` → **6/6 全过**（kf_smoke / kf_database / kf_ui / kf_subjects / kf_acquisition / kf_parsing，6.53s）
- 未完成项：合并提交**未推送**（GitHub 写权限受限，需用户自行 push）；云端已含同等内容，推送仅为记录合并线
- 已知风险：本地历史里那条 A05 实现不在主线（留在 `backup/local-a05-20261210`），若后续要复用其中设计细节需回该分支取
- 是否允许进入下一批次：否（批次结论不变，当前批次仍为 A07 待开始）
- 用户确认情况：用户指令原文「合并本地文件和云端文件，然后更新当前进度」

## 8. 进入下一批次的规则

- 当前批次验收通过后，先更新本文件。
- 输出验收报告。
- 等待用户明确同意。
- 用户同意后才开始下一批次。
- 若发现缺陷，优先修复当前批次，不得带着已知严重缺陷推进。
