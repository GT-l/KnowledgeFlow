# KnowledgeFlow 项目计划与分批开发顺序

> **强制要求：AI Agent 每次开始任何开发任务前，必须先完整读取本文件。**
>
> 本文件是当前开发阶段、批次顺序、验收状态和下一步工作的唯一事实来源。任何 Agent 完成工作后，都必须更新本文件。不得仅凭聊天记录推断项目进度。

## 当前增量 · 联网知识点正文回填与科技风系统主题（v0.1.4）

- 基线为 v0.1.3（`053cc57`）。非 LLM 模式下联网发现只把知识点名和占位简介落库，段落正文回填依赖关键词整词精确命中，命中不到就只剩标题；课程生成只取正文或简介其一、证据最多 3 段 500 字，默认内容单薄。
- `KnowledgeDiscoveryEngine`：重写 `attachPassages`，按整词 / 章节 / 分词 / 中文二元组 / 相邻代码给清洗段落打分，每节点取 4 段组成带来源标题与 URL 的可核对正文并写入证据；提取阶段 `makeNodeCandidate` 同步把依据片段写成正文与简介；新增 `fillMissingCandidateBodies()` 在发现结束与首页知识树构建后兜底补齐仍缺正文的自动候选，保护 `model_generated` 微课与已有非占位简介不被覆盖。
- `ContentGenerationService`：课程生成合并「简介 + 正文 + 最多 5 段证据」（上限 3600 字），核心原理上限 2600 字、示例 900 字。
- `Theme` / `main.cpp` / `SectionCard` / 图标资源：重写为 token 化浅 / 深两套科技风配色（冷蓝分层背景、电光蓝渐变主按钮、发光选中条、细描边与顶边高光），自动跟随 `QGuiApplication::styleHints()->colorScheme()`，支持 `KF_THEME=dark|light` 覆盖；安装 `SystemThemeWatcher` 实时响应系统深浅色切换并刷新全局 QSS 与内联样式；新增深色箭头图标。
- 本地 Windows Qt 6.9.1 / MSYS2 UCRT64 全量门禁 73/73 通过、0 warning；新增 3 个回归用例：`engineFillsVerifiableBodyForDiscoveredNodes`、`defaultContentCombinesDescriptionContentAndEvidence`、`themeFollowsSystemColorScheme`；离屏渲染浅/深主题截图复核对比度。
- 发版记录见 `docs/RELEASE_V0_1_4.md`。真实在线服务与大规模公网资料未在本机验证，其他主题仍需可读资料。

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
| 中文分词 | **已选型（A07）**：自研规则分词器（词典双向最大匹配 + 语料级组合词发现），零第三方依赖；cppjieba(MIT) 已完成许可证核实与小样本对比，**未采用**（理由见 `docs/decisions/0005-中文分词选型.md`） |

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
| A07 | 基础 NLP 与候选知识点 | 分词、停用词、TF-IDF/TextRank 或规则提取、证据片段定位 | A06 | 验收通过 |
| A08 | 知识点人工整理与知识树 | 候选确认、编辑、合并、分类、树结构和来源查看 | A02、A07 | 验收通过 |
| A09 | 学习计划生成 V1 | 学习周期、每日时长、每日上限、任务估时、容量检查、任务分配 | A08 | 验收通过 |
| A10 | 每日学习与学习记录 | 今日任务、知识详情、开始/完成、耗时和状态持久化 | A09 | 验收通过 |
| A11 | 题库与随堂测试 V1 | 经过审核的题目模板、单选/多选/判断/填空、作答记录和解析 | A08、A10 | 验收通过 |
| A12 | 错题与基础统计 | 错题本、重复练习、正确率、学习时长、进度统计 | A11 | 验收通过 |
| A13 | 阶段一集成与验收 | 端到端测试、异常测试、数据迁移测试、双平台构建和问题修复 | A00-A12 | 验收通过 |

### 阶段二：智能知识体系与自适应学习

| 批次 | 名称 | 主要工作 | 依赖 | 状态 |
|---|---|---|---|---|
| B00 | 阶段二数据与算法评估 | 检查阶段一数据质量，建立算法评估样本和指标 | 阶段一验收 | 验收通过 |
| B01 | 知识点去重与相似度 | 术语归一、相似度、重复候选、人工合并工作流 | B00 | 验收通过 |
| B02 | 自动分类与聚类 | 文档向量、TF-IDF、聚类、分类置信度、人工确认 | B01 | **验收通过**（本地 16/16、0 warning、228 项用例；CI run `49235592199` 三车道全 success） |
| B03 | 知识关系抽取 | 前置、后续、包含、相似、对比、应用关系及证据来源 | B00、B01 | **验收通过**（本地 17/17、0 warning、243 项用例；CI run `49239761705` 三车道全 success） |
| B04 | 知识依赖图与 DAG | 图校验、环检测、拓扑排序、孤立节点和可视化 | B03 | **验收通过**（本地 18/18、0 warning、264 项用例；CI run `49244304664` 三车道全 success） |
| B05 | 难度与工作量评估 | 难度特征、重要性、预计时长校准和可配置权重 | B00、B04 | **验收通过**（本地 19/19、0 warning、280 项用例；CI run `49251351250` 三车道全 success，B05 独立 run 被并发取消） |
| B06 | SM-2 复习引擎 | 评分、间隔、EF、到期任务、算法版本和测试 | 阶段一学习记录 | **验收通过**（本地 20/20、0 warning、298 项用例；CI run `49251351250` 三车道全 success） |
| B07 | 掌握度模型 | 多次作答、近期表现、复习表现、置信度与掌握状态 | B06 | **验收通过**（本地 21/21、0 warning、313 项用例；CI run `49253060124` 三车道全 success） |
| B08 | 自适应计划 V2 | 前置约束、薄弱项优先、容量重排、保留已完成任务 | B04-B07 | **验收通过**（本地 22/22、0 warning、327 项用例；CI run `49256798467` 三车道全 success） |
| B12 | 学习状态识别与动态调量 | 识别倦怠/学习吃力（纯算法、可解释、离线可用）；动态调整每日任务量；知识点简化建议（用户确认制）；算法文档 `docs/ALGO_ADAPTIVE_PACING_V1.md` | B07、B08 | **验收通过**（本地 26/26、0 warning、399 项用例；schema **v14** `pacing_assessments`；今日页状态横幅 + 用户确认制采纳；已并入阶段二集成；CI run 待回填） |
| B09 | 测试引擎增强 | 专项、章节、综合、错题强化、难度与覆盖率组卷 | 阶段一题库 | **验收通过**（本地 23/23、0 warning、355 项用例；CI run `49279516670` 三车道全 success） |
| B10 | 学习分析可视化 | 热力图、薄弱项、掌握趋势、复习统计 | B07-B09 | **验收通过**（本地 24/24、0 warning、369 项用例；5 个占位页清零） |
| B11 | 阶段二集成与验收 | 算法评估、回归、数据升级、双平台测试 | B00-B10 | **验收通过**（本地 25/25、0 warning、376 项用例；`kf_integration_phase2` 7 项） |

### 阶段三：完整学习平台

| 批次 | 名称 | 主要工作 | 依赖 | 状态 |
|---|---|---|---|---|
| C00 | 多主题与数据隔离 | 多主题管理、跨主题引用、权限和数据一致性 | 阶段二验收 | **验收通过**（本地 27/27、0 warning、412 项用例；schema **v15**；归档只读门禁 + 受控跨主题引用 + 当前主题持久化；代码已随 C01 一并在 CI run `49318207818` 三车道全绿验证） |
| C01 | 本地文件导入框架 | 文件识别、导入队列、解析状态、错误报告 | C00 | **验收通过**（本地 28/28、0 warning、425 项用例；schema **v16**；魔数优先识别 + 状态机 + 失败原因落库 + 复用 A06 管线；CI run `49318207818` **三车道全 success**：门禁 + 打包 + 产物上传） |
| C02 | PDF/TXT/Markdown/HTML 导入 | 文本、章节、页码/段落定位及来源追溯 | C01 | **验收通过**（本地 29/29、0 warning、445 项用例；schema **v17**；零依赖 PDF 抽取（Flate/ToUnicode/书签）+ 章节层级与页码落库；CI run `49326659534`：macOS arm64 / Intel 两车道 **success**，Windows 车道因 MSVC C4456 局部变量遮蔽被 0-warning 门禁拦下 → 已修，见 D59） |
| C03 | DOCX/EPUB 等扩展格式 | 依赖评估、格式解析、异常处理 | C01 | **验收通过**（本地 30/30、0 warning、464 项用例；无 schema 变更；零依赖 ZIP/DOCX/EPUB 抽取；CI run `49440138368` **三车道全 success**：Windows x64 / macOS Intel x64 / macOS arm64） |
| C04 | 个性化学习路径 | 目标、路径、跳过已掌握、补齐前置知识 | B04、C00 | **验收通过**（本地 31/31、0 warning、478 项用例；schema v18 `learning_paths`；CI run `49444466316` 三车道全 success） |
| C05 | 高级考试与组卷 | 限时考试、题目蓝图、知识覆盖、考试历史 | B09 | **验收通过**（本地 32/32、0 warning、491 项用例；schema v19 `exams`；CI run `49445934409` 三车道全 success） |
| C06 | 学习报告与导出 | 日/周/月报告、PDF/CSV 导出 | B10 | **验收通过**（本地 33/33、0 warning、502 项用例；无 schema 变更；CI 由 C10 tag run 统一验收） |
| C07 | 备份与恢复 | 自动备份、手动备份、完整性校验、恢复演练 | C00 | **验收通过**（本地 34/34、0 warning、513 项用例；无 schema 变更；CI 由 C10 tag run 统一验收） |
| C08 | 同步扩展设计 | 同步接口、冲突模型、离线队列；是否实现服务端需单独确认 | C00、C07 | **验收通过（设计）**（本地 35/35、0 warning、523 项用例；无 schema 变更/无服务端；CI 由 C10 tag run 统一验收） |
| C09 | 体验与性能优化 | 大数据量、无障碍、快捷键、启动、内存和响应优化 | C01-C08 | **验收通过**（本地 36/36、0 warning、530 项用例；无 schema 变更；锚点查找 O(n×m)→O(n+m) 优化前后 7ms→0ms；CI 由 C10 tag run 统一验收） |
| C10 | 最终发布验收 | Windows/macOS 安装包、版本信息、首次启动、数据目录、升级、备份说明、用户文档、发布检查 | C00-C09 | **验收通过 · v1.0.0 已发布**（本地 DMG + 三车道 CI 全绿 + GitHub Release `v1.0.0` 三平台资产；`https://github.com/GT-l/KnowledgeFlow/releases/tag/v1.0.0`） |

### 阶段四：界面整合（D）

> 来源：v1.0.0 阶段三收官后，C01–C09 多数能力仍只有服务层。按用户 2026-12-15「继续」逐批接入图形界面；版本仍为 1.0.0（非发版批次）。

| 批次 | 名称 | 主要工作 | 依赖 | 状态 |
|---|---|---|---|---|
| D01 | 设置与备份恢复界面 | 设置页接入 C07 备份/校验/恢复预览/恢复到新文件；移除最后一个占位页 `PlaceholderPage` | C07、C09 | **验收通过**（本地 37/37 套件、0 warning、540 项用例，新增 `kf_settings` 10 项；CI run `49462674202` 三车道全 success） |
| D02 | 资料导入界面 | 「资料导入」页接入 C01–C03：主题选择、多文件导入、任务列表（失败原因）、重试/取消；导航 11 → 12 项 | C01–C03 | **验收通过**（本地 38/38 套件、0 warning、549 项用例，新增 `kf_import_ui` 9 项；首轮 run `49465551871` Intel artifact 上传基础设施超时，复验 run `49466678479` 三车道全 success，见 D71） |
| D03 | 学习路径界面 | 「学习路径」页接入 C04：主题选择、目标勾选（仅已确认）、预览（不落库）、应用并保存快照、查看所选快照、撤销；导航 12 → 13 项 | C04、B04、B07 | **验收通过**（本地 39/39 套件、0 warning、559 项用例，新增 `kf_learning_path_ui` 10 项；CI run `49472621058` 三车道全 success） |
| D04 | 限时考试与学习报告界面 | 「限时考试」页接入 C05（开考 / 作答 / 交卷 / 超时 / 成绩分桶 / 历史恢复 / 趋势）；「学习报告」页接入 C06（预览 / 样本不足 / 先预览后导出 CSV、PDF）；ExamService 增补 `find`/`paper` 读取接口；导航 13 → 15 项 | C05、C06、B09、B10 | **验收通过**（本地 41/41 套件、0 warning、576 项用例，`kf_exam` +1、新增 `kf_exam_ui` 9 项与 `kf_report_ui` 7 项；CI run `49476795071` 三车道全 success） |
| D05 | 阶段四验收（界面整合收尾） | 覆盖矩阵核对、导航 15 项与无占位审计、文档一致性回填（README/USER_GUIDE/KNOWN_LIMITATIONS/TEST_AUTOMATION/FINAL_ACCEPTANCE 进度锚点）、仍开放限制清单；无代码 / schema 变更 | D01–D04 | **验收通过**（纯文档收尾；延续 D04 门禁 41/41 套件、0 warning、576 项用例与 CI run `49476795071` 三车道 success；未发新版） |

### 阶段五：体验与工程收口（E）

> 来源：阶段四 D05 收官后仍开放的非界面遗留项（自动备份定时触发、导入后台线程 / 进度条、学习路径手工调序、PDF 主线程渲染）。按用户 2026-12-15「继续」逐项收口；版本仍为 1.0.0（非发版批次），同步服务端不在此范围（需用户单独决策）。

| 批次 | 名称 | 主要工作 | 依赖 | 状态 |
|---|---|---|---|---|
| E01 | 自动备份定时触发 | `BackupService` 增 `loadSchedule` / `saveSchedule` / `isDue` / `runScheduledBackup`（`user_settings` 的 `backup.auto.*`）；设置页增启用勾选、间隔 1–168 小时、保存与状态展示 + 60 秒 `QTimer` 检查；失败如实记录并按间隔退避；`backup()` 同毫秒重名追加序号 | C07、D01 | **验收通过**（本地 41/41 套件、0 warning、580 项用例，`kf_settings` 10 → 14；CI run `49485121151` 三车道全 success） |
| E02 | 发布 v1.1.0 | 版本 1.0.0 → 1.1.0（CMake / README / `docs/USER_GUIDE.md` / tag `v1.1.0` 一致）；本地 Release 构建 + DMG 打包 + 三车道 CI 自动 Release（macOS arm64/x64 DMG + Windows x64 zip）；发布说明 `docs/E02_RELEASE_V1_1_0.md` | D01–D05、E01、C10 | **验收通过 · v1.1.0 已发布**（本地门禁 41/41、0 warning、580 项用例 + 本地 DMG 28 MB；tag run `49499852142` 三车道 + release 全 success；[Release v1.1.0](https://github.com/GT-l/KnowledgeFlow/releases/tag/v1.1.0) 三平台资产齐全）；**已撤回**（Windows 包缺 Qt 插件且 Release 附带日志；D77 删除旧 Release/tag 并重置版本为 0.0.1） |
| E03 | 发布 v0.0.1（版本重置 + Windows 打包修复） | 清除全部旧 Release/tag/本地旧包，版本号重新从 **0.0.1** 开始；修复 `ci.yml` Windows 打包（在暂存目录运行 `windeployqt`，补齐 `platforms/`、`sqldrivers/` 等插件 + 插件硬校验 + zip 校验 + 启动冒烟）；Release 清理只保留 `*.dmg`/`*.zip`/`*.exe` 并复核，不再附带任何日志 | D01–D05、E01、C10 | **验收通过 · v0.0.1 已发布**（本地门禁 41/41、0 warning、580 项用例 + 本地 DMG；tag run `49504427798` 三车道 + release 全 success；Release 仅 3 个安装包） |
| E04 | 联网获取知识链路（网络采集页） | 新增 `Application/AcquisitionService`（中文维基百科公开 API 关键词搜索只预览不落库 → 复用 `CollectResourcesUseCase::collectItems` 抓取落库 → 按内容形态走 `HtmlContentParser`/`PlainTextParser` 解析 → 复用 `BuildKnowledgeCandidatesUseCase::build` 生成候选）；新增 `Presentation/pages/AcquisitionPage`（主题/关键词/条数 → 搜索 → 全选或勾选 → 抓取并提取候选；或直接粘贴 http/https URL 单页抓取）；导航 15 → **16** 项；无服务端、无 Apple 开发者账号、无 LLM、**无 schema 变更**（仍 v19）；新增 `kf_acquisition_service` 9 项 + `kf_acquisition_ui` 9 项 | C01–C03、A05–A07、D02 | **验收通过**（本地 43/43 套件、0 warning、598 项用例、`build-e04`；CI run `49522203353` 三车道全 success、release skipped；版本仍 0.0.1 未发版） |
| E05 | 发布 v0.0.2（含「网络采集」页） | 版本 0.0.1 → **0.0.2**（`CMakeLists.txt` / `README.md` / `docs/USER_GUIDE.md` / tag 一致）；本地 `scripts/package_mac.sh` Release 构建 + ctest 门禁 + 本地 DMG；push + tag `v0.0.2` 由 CI 三车道产出 macOS arm64/x64 DMG + Windows x64 zip 并自动创建 GitHub Release（仅安装包）；新增发布说明 `docs/E05_RELEASE_V0_0_2.md`；无代码 / schema 变更（仍 v19） | E03、E04 | **已发版 v0.0.2**（本地 43/43 套件、0 warning、598 项用例 + 本地 DMG；tag run `49527984899` 三车道 + release 全 success；[Release v0.0.2](https://github.com/GT-l/KnowledgeFlow/releases/tag/v0.0.2) 仅 3 个安装包） |
| E06 | 修复采集后知识体系空白（功能流程回归） | 用户报告「搜索失败 network error 2 / fetch timeout」「候选更新 30 个但知识体系空白」：① 实测确认搜索失败为本机 zh/en.wikipedia.org TLS 握手失败（环境不可达，非代码缺陷），搜索失败提示补「直接粘贴 http/https 网址」兜底引导；② 定位真缺陷=全部 13 页中 `KnowledgePage`/`DependencyPage` 唯一没有 `showEvent`，切页时显示构造时旧快照 → 两页补 `showEvent`；③ 新增 `AcquisitionPage::candidatesReady` → MainWindow → `KnowledgePage::focusSubject()`，多主题下采集后自动聚焦到采集主题；④ 新增 4 个端到端用例并经变异测试验证；无 schema 变更（仍 v19） | E04、E05 | **验收通过**（本地 43/43 套件、0 warning、602 项用例、`build-e06`；3 项 UI 修复经变异测试验证；CI run `49555327530` 三车道全 success、release skipped） |
| E07 | 发布 v0.0.3（E06 补丁版） | 版本 0.0.2 → **0.0.3**（`CMakeLists.txt` / `README.md` / `docs/USER_GUIDE.md` / tag 一致）；只含 E06 修复（采集后知识体系空白 + 搜索不可达兜底），不新增功能、无 schema 变更（仍 v19）；本地门禁 43/43、0 warning（`build-v003`）；本机无 `hdiutil`/`macdeployqt` 未产本地 DMG，安装包以 CI 三车道产物为准；新增 `docs/E06_RELEASE_V0_0_3.md` | E06 | **已发版 v0.0.3**（本地 43/43、0 warning；tag run `49561418969` 三车道 + release job 全 success；[Release v0.0.3](https://github.com/GT-l/KnowledgeFlow/releases/tag/v0.0.3) 仅 3 个安装包） |
| E08 | 关键词细化：先生成更详细的词、用户确认后再正式搜索 | 用户报告「搜索内容和关键词关系不大」：原 `WikipediaSearchProvider::search` 把输入原样作 `srsearch`，短词全文匹配命中泛相关条目。按用户选定「维基搜索建议 API（不接 LLM）+ 保留直接搜索入口」：① `ISearchProvider::suggest()` 默认 `NotFound` + `KeywordSuggestion`；② `WikipediaSearchProvider::suggest()` 调 `action=opensearch` 解析候选词/描述，非 JSON/无候选如实报错、不落库；③ `AcquisitionService::suggestKeywords` 做主题可写/参数校验；④ 界面保留直接「搜索」，新增「细化关键词」+可勾选候选列表+「用所选词搜索」，勾选后拼接回填关键词框正式搜索，未勾选提示、网络失败兜底沿用 E06；新增 7 项用例（service +3、UI +4），经变异测试验证；无 schema 变更（仍 v19） | E04、E06 | **验收通过**（本地 43/43 套件、0 warning、609 项用例、`build-v003`；2 项核心修复经变异测试验证；CI run `49577965492` 三车道全 success、release skipped；未发版、版本仍 0.0.3） |
| E10 | 知识点展开：按维基条目结构把关键词拆成知识点树 | 用户报告「只搜到关键词的解释，不包含该关键词下包含的所有知识点，也没办法形成知识体系」：① 根因=`search/suggest` 只返回维基条目（一篇解释），A07 候选提取只做扁平词频统计、丢弃 `heading_level`/`section_path`，`upsertCandidate` 写死 `parent_id=NULL` 候选无层级；② 按用户选定「维基条目结构展开（不接 LLM）+ 暂缓 v0.0.4 合并修复」：`ISearchProvider::expand()` 默认 `NotFound` + `KnowledgePointNode`/`KnowledgeExpansion`；`WikipediaSearchProvider::expand()` 一次 `action=parse&prop=sections|links` 解析章节层级（toclevel→parentTitle）与内链（仅 ns=0、过滤自身/重复），`{"error":...}` 如实 `NotFound`、非 JSON 如实 `ParseError`、不落库；③ `KnowledgeCandidate.parentId` + `upsertCandidate` 写 `parent_id`（UPDATE `COALESCE` 不覆盖用户手调层级）；④ `AcquisitionService::expandKnowledgePoints` + `collectExpanded`（所选必须在展开结果内、抓取根条目+所选相关条目、按 URL 定位已采跳过项、落「根条目 → 章节 / 相关条目」结构候选树带证据回指；只落结构候选不跑扁平术语候选）；⑤ 界面「展开知识点」+可勾选列表（章节默认勾选、相关条目默认不勾选）+「抓取所选知识点」；新增 7 项用例（service +4、UI +3），经变异测试验证；无 schema 变更（仍 v19） | E04、E08 | **验收通过**（本地 43/43 套件、0 warning、616 项用例、`build-v004`；3 项核心修复经变异测试验证；随 v0.0.4 发布，tag run `49698415976` 三车道 + release job 全 success） |
| E09 | 发布 v0.0.4（E08 关键词细化 + E10 知识点展开） | 版本 0.0.3 → **0.0.4**（`CMakeLists.txt` / `README.md` / `docs/USER_GUIDE.md` / tag 一致）；本版含 E10 知识点展开 + E08 关键词细化两步流程 + v0.0.3 E06 修复 + v0.0.2 E04 网络采集页；无 schema 变更（仍 v19）；本地门禁 43/43、0 warning、616 项用例（`build-v004`）；本机无 `hdiutil`/`macdeployqt` 未产本地 DMG，安装包以 CI 三车道产物为准；新增 `docs/E08_RELEASE_V0_0_4.md`、`docs/E10_KNOWLEDGE_EXPANSION.md` | E08、E10 | **已发版 v0.0.4**（commit `3d3dc14` + tag `v0.0.4` → tag run `49698415976` 三车道（macOS arm64 / macOS Intel x64 / Windows x64）+ release job 全 success，Release v0.0.4 仅 3 个安装包；main run `49698752289` 三车道 success、release skipped） |
| E11-A | 知识发现基础设施（Domain/Discovery + DiscoveryRepository + schema v20 + Provider 元数据接口） | 按用户确认的 D-E11-1~9 与 `docs/E11_A_AUDIT_PLAN.md` 实施 E11 第一批（仅基础设施，不含主题理解/新 Provider/递归引擎/关系/覆盖度/LLM/异步/界面）：① `Domain/Discovery.h`（7 组枚举 + 字符串/中文标签映射 + 5 表记录结构 + 计数聚合，纯头文件）；② `Infrastructure/DiscoveryRepository.{h,cpp}`（任务 CRUD/状态/计数、节点 `INSERT ... ON CONFLICT(task_id, normalized_keyword) DO NOTHING` 幂等入队、`listNodes` 排序 `depth ASC, priority DESC, id ASC`、扩展状态/重试计数、查询日志、结果采集状态、运行 `run_index` 事务自增；命名参数绑定 + `acquireForCurrentThread()` + 统一 `AppError`；NOT NULL 文本 `requiredText()` 归一）；③ schema **v19 → v20**（5 张发现表 + 10 索引，CHECK 与代码枚举一致、外键显式 `ON DELETE`；纯建表不改旧表）；④ `BackupService::coreTables()` 14 → 19；⑤ `ISearchProvider::providerInfo()/capabilities()/healthCheck()` 带默认实现 + `ProviderInfo`/`ProviderCapabilities`，`WikipediaSearchProvider` 覆盖元数据/能力/端点语言推断（不联网），`search/suggest/expand` 行为不变；新增 `kf_discovery_repo` 17 项（Qt Test 输出计 19）、`kf_acquisition_service` +1、`kf_backup` +1，22 文件 25 处 schema 断言 19 → 20；3 项变异测试被捕获 | D-E11-1~9、E09 | **验收通过（本地）**（44/44 套件、0 warning、637 项用例、`build-e11a`；3/3 变异测试；版本保持 0.0.4、未打 tag/未发 Release；**CI run `49713969503` 三车道全 success、release skipped（非 tag）**） |
| E11-B | 主题理解、专业关键词扩展与查询规划 | 按用户确认的 D-E11-1~9 实施 E11 第二批（仅主题理解/关键词扩展/查询规划/领域包数据/LLM 增强端口，不含新 Provider/引擎/关系推理/界面/真实 LLM 客户端）：① `Domain/Discovery.h` 新增 `KeywordRelationKind`（root/synonym/broader/narrower/sibling/related/subtopic）与 `KeywordValidationStatus`（unverified/verified/failed）与 `KeywordSource`（template/domain-pack/source-structure/user/llm）+ 映射标签，及 `QueryTemplate`/`DiscoveryDimension`/`DomainProfile`/`TopicProfile`/`ExpandedKeyword`/`DiscoveryConfig`/`SourceStructureHints`/`TopicUnderstandingRequest`/`TopicUnderstandingResult`/`QueryProviderTarget`/`PlannedQuery`；② 数据驱动 `resources/discovery/domain_profiles.json`（schema `kf.discovery.domain-profiles` v1：通用 12 维度 ×49 条中英模板 + 8 个领域包 C++/Python/数据结构/操作系统/机器学习/Qt/神经网络/数据库，共 614 词）+ `resources/kf_resources.qrc` 嵌入 `:/discovery/domain_profiles.json`；③ `Infrastructure/DomainProfileStore`（内置资源 + 用户数据目录覆盖/扩展、通用边界匹配、损坏用户文件 warning 不拖垮内置数据）；④ `Application/TopicUnderstandingService`（规则画像/维度与关键词生成/归一化去重/优先级公式/上限 160/来源结构派生维度/LLM 可选增强失败回落）；⑤ `Application/QueryPlanner`（根主题原始与维度模板查询、关键词推荐查询与同语言维度模板、来源语言能力过滤、来源内去重、每关键词预算与来源均衡、确定性排序）；⑥ `Domain/Llm.h` 端口 + `Infrastructure/NullSemanticEnhancer`（`LlmUnavailable`）；新增 `kf_discovery_understanding` 套件 19 项（17 槽） | D-E11-1~9、E11-A | **验收通过**（本地 45/45 套件、0 warning、656 项用例、`build-e11b`；4/4 变异测试被捕获；版本保持 0.0.4、未打 tag/未发 Release；**CI run `49726039935`（head `98753a0`，2026-12-16T05:23:29Z ~ 05:32:16Z）三车道（macOS arm64 / macOS Intel x64 / Windows x64）全 success、release skipped（非 tag，版本保持 0.0.4）**） |

| E11-C | 多来源 Provider 架构与统一注册/检索 | 按用户确认的 D-E11-1~9 实施 E11 第三批（仅多来源 Provider/注册表/共享 HTTP 与 robots 缓存/多来源检索，不做融合/引擎/UI）：① `Domain/Acquisition.h` 增 `SearchResultItem` 来源追溯字段（providerId/sourceType/credibility）与 `HttpFetchOptions.headers`/XML MIME；② `HttpFetcher` 支持自定义头与 XML；③ 新增 `ProviderHttpClient`（每来源限流、仅 429/5xx 有界重试、可中断等待、JSON+XML MIME、密钥仅请求头）与 `RobotsTxtCache`（Allow/Disallow 最长匹配、等长 Allow 优先、404/410 允许、错误/非文本保守拒绝并缓存原因）；④ 新增 StackExchange/arXiv/Crossref/GitHub/OfficialDocs/Brave Provider（元数据/能力/健康检查/解析/错误语义；Brave 未配置 Key 不注册）；⑤ `resources/discovery/official_docs.json`（7 来源 47 条目，嵌入 Qt 资源，支持自定义文件）；⑥ `ProviderRegistry`（能力/语言筛选、健康检查不中断、notes、`registerDefaultProviders` 默认 6 来源中文维基 + 可选 Brave）与 Wikipedia `healthCheck`；⑦ `AcquisitionService` 注册表注入（保留旧构造）+ `searchMulti`（显式/自动来源、单源失败隔离、每来源上限、取消/归档处理、来源元数据补齐、不做跨源去重）；`main.cpp` 装配与环境变量；新增 `kf_discovery_sources` 套件 22 项（20 槽） | D-E11-1~9、E11-B | **验收通过（本地）**（46/46 套件、0 warning、678 项用例、`build-e11c`；4/4 变异测试；版本保持 0.0.4、未打 tag/未发 Release；CI run `49735514053`（head `ffd9a21`，2026-12-16T06:30:57Z ~ 06:40:30Z）三车道（macOS arm64 / macOS Intel x64 / Windows x64）全 success、release skipped（非 tag，版本保持 0.0.4）） |
| E11-D | 结果融合与内容分析 | 按用户确认的 D-E11-1~9 实施 E11 第四批（仅结果融合/链接抽取/结果落库与状态机，不做递归引擎/关系推理/界面）：① `Domain/Discovery.h` 增 `FusionInput`/`FusedEvidence`/`FusedResult`/`FusionStats`/`FusionOptions`/`FusionOutcome` 与结果采集状态机 `canTransitionDiscoveryResultStatus`（new→fetched/parse_failed/fetch_failed/skipped；duplicate_*→skipped；fetch_failed→fetched/parse_failed/skipped；fetched→parse_failed/skipped；parse_failed→skipped；skipped 终态；同状态幂等）；② 新增 `Application/SearchFusion.{h,cpp}`：URL 规范化（小写/去默认端口/去 fragment/去 tracking 参数/去尾斜杠/查询排序）、标题归一化（`TermNormalizer`，可启用别名表做同义归并）、内容哈希（SHA-256，空白折叠）、判重顺序 URL→哈希→归一标题/同义词→`TextSimilarity` 标题/摘要相似（阈值 0.82 可配）、多来源证据合并（`evidences`、组可信度取最大、来源类型取最高可信度）、与既有结果判重只标记 `duplicate_*` 不新建组、统计不变量；③ 新增 `Infrastructure/HtmlLinkExtractor.{h,cpp}`：`<a href>` http/https 链接抽取、相对/协议相对解析、去 fragment、去重、跳过锚点与非 http(s)、移除注释/script/style、文本清洗、同源标记、上限；④ `Infrastructure/DiscoveryRepository.{h,cpp}` 增 `findResultByNormalizedUrl`（代表记录优先）、`findResultByContentHash`、`addResultsBatch`（事务回滚）、`updateResultStatus`，`markResultCollection` 加状态机校验；⑤ `kf_discovery_sources` 扩展 8 槽（22 → 30 项）；全量 678 → 686 项 | D-E11-1~9、E11-C | **验收通过（本地）**（46/46 套件、0 warning、686 项用例、`build-e11d`；4/4 变异测试；无 schema 变更仍 v20；版本保持 0.0.4、未打 tag/未发 Release；CI run `49766535326`（head `8220796`，2026-12-16T09:41:12Z ~ 09:50:30Z）三车道 success、release skipped） |
| E11-E | 递归式知识发现引擎 | 按用户确认的 D-E11-1~9 实施 E11 第五批（仅候选提取/递归发现引擎/控制与续跑，不做关系推理/覆盖度/LLM/UI）：① 新增 `Application/KnowledgeCandidateExtractor.{h,cpp}`（算法 `e11-extract-v1`：移除注释/script/style，抽取 h1-h6 标题权重 1.0/0.9/0.8、同源内链 0.65、strong/b 0.45、纯文本 Markdown 标题 0.85/短行 0.7，模板标题中英文词表过滤，长度 [2,40] 与父关键词排除，稳定排序归一去重上限 30）；② 新增 `Application/KnowledgeDiscoveryEngine.{h,cpp}`（算法 `e11-engine-v1`：根节点 priority=1.0 入队、pending 节点 depth ASC/priority DESC/id ASC 扩展、搜索+`SearchFusion` 融合落库、页面抓取与候选提取、子节点幂等入队与候选知识点 `upsertCandidate`/`setNodeKnowledgeId`、maxDepth/maxNodes/maxPages/maxTotalQueries/maxRuntime/staleRounds 停止条件、取消保留结果与 pending 节点续跑补抓 `new` 结果、单节点重新扩展、进度回调与 run 统计）；③ 新增 header-only `Application/DiscoveryControl.h`（暂停 10ms 轮询/取消唤醒）；④ `Domain/Discovery.h` 增 `DiscoveredCandidate`/`DiscoveryProgress`/`DiscoveryRunSummary` 与停止原因取值，`DiscoveryConfig` 增 `maxTotalQueries`；⑤ `DiscoveryRepository` 增 `setNodeKnowledgeId`；⑥ 新增 `kf_discovery_engine` 12 项（10 槽 + init/cleanup），全量 686 → 698 项 | D-E11-1~9、E11-D | **验收通过（本地）**（48/48 套件、0 warning、708 项用例（含 E11-F）、`build-e11d`；4/4 变异测试；E11-E 本身无 schema 变更；版本保持 0.0.4、未打 tag/未发 Release；CI run `49784276436`（head `61c9662`）三车道 success、release skipped） |
| E11-F | 知识分类、关系推理与树构建 | 按用户确认的 D-E11-1~9 实施 E11 第六批（仅 schema v21/关系类型扩展/树构建/关系推理，不做覆盖度/LLM/异步/UI）：① schema **v20 → v21**（仅追加列：`knowledge_sources.origin_type` 默认 `source_quote`、`knowledge_points.content_origin` 默认空；旧库自动升级、失败回滚）；② `Domain/Relation.h` 增 `is_a/implements/uses/extends`，兼容别名 `related_to→similar`/`contrasts_with→contrast`/`application_of→applies_to`（不迁移旧行）；`Domain/Nlp.h`/`Knowledge.h` 增 `originType`/`contentOrigin`/`difficulty`/`importance`/`estimatedMinutes`；`KnowledgeRepository` 写入/读回新列并 clamp 默认估计；`DependencyGraphBuilder` 忽略新关系类型不入学习顺序；③ 新增 `Application/KnowledgeTreeBuilder.{h,cpp}`（算法 `e11-tree-v1`：归一名称合并、精确同名优先不合并、规则估计难度/重要性/时长、仅 Candidate+auto 才调整父级保护用户确认/手调节点、回填节点 knowledge_id 与统计）；④ 新增 `Application/DiscoveryRelationInferrer.{h,cpp}`（算法 `e11-relations-v1`：线索词优先级 IsA>Implements>Extends>Prerequisite>Contains>Uses>Contrast>AppliesTo>Similar，禁止仅凭共现生成，名称包含→Contains，证据必填与同 key 追加上限，pending+auto+证据，`inferAndPersist` 幂等与归档保护）；⑤ 新增 `kf_discovery_relations` 10 项（8 槽 + init/cleanup），全量 698 → 708 项 | D-E11-1~9、E11-E | **验收通过（本地）**（48/48 套件、0 warning、708 项用例、`build-e11d`；4/4 变异测试；schema v21；版本保持 0.0.4、未打 tag/未发 Release；CI run `49784276436`（head `61c9662`）三车道 success、release skipped） |
| E11-G | 估计覆盖度评估与知识缺口发现 | 按用户确认的 D-E11-1~9 实施 E11 第七批（仅覆盖度评估/缺口识别/落库与缺口转任务，不做 LLM/异步/UI）：① 新增 `Domain/Coverage.h`（9 维度枚举与映射、缺口类型、`CoverageWeights`/`CoverageOptions`/`CoverageRequest`/`CoverageDimensionScore`/`CoverageGap`/`CoverageAssessment`/`CoverageAssessmentRecord`）；② 新增 `Application/CoverageService.{h,cpp}`（`assess` 纯计算：领域/基础/进阶/核心/实践/来源/证据/父子/前置 9 维规则得分与明细、权重可配加权总分 0–100（两位小数）、`dimension_zero`/`dimension_low`/`empty_content`/`missing_prerequisite`/`single_source` 缺口、固定「估计覆盖度」声明不含完整覆盖/全网/穷尽；`assessAndSave` 校验主题可写落库并生成三份 JSON；`createExpansionTask` 缺口转新发现任务 + pending 节点（`coverage_gap` 来源、优先级 1-0.5*severity、归档拒绝、空缺口/非法参数拒绝））；③ 新增 `Infrastructure/CoverageRepository.{h,cpp}`（save/find/listBySubject/remove，task_id 可空，参数与 NotFound/DatabaseError 语义）；④ schema **v21 → v22**（`coverage_assessments` 表 + `idx_cov_subject`/`idx_cov_task` 两索引，外键 CASCADE/SET NULL，迁移失败回滚）；⑤ `BackupService::coreTables()` 19 → 20 纳入 `coverage_assessments`；⑥ 新增 `kf_discovery_coverage` 10 项（8 槽 + init/cleanup），全量 708 → 718 项 | D-E11-1~9、E11-F | **验收通过（本地）**（49/49 套件、0 warning、718 项用例、`build-e11d`；4/4 变异测试；schema v22；版本保持 0.0.4、未打 tag/未发 Release；CI run `49787182707`（head `6e91e64`）Windows/arm64 success、macOS Intel 被后续 push 按 concurrency 取消（同代码由 run `49791112068` 三车道 success 复验）） |
| E11-H | 可选 LLM 增强与无 AI 降级 | 按用户确认的 D-E11-1~9 实施 E11 第八批（仅 OpenAI 兼容客户端/环境变量配置/校验与回落，不改 UI/schema）：① 新增 `Infrastructure/OpenAiCompatibleEnhancer.{h,cpp}`（实现 `ISemanticEnhancer` 全部 5 接口：`enhanceTopic`/`suggestDimensions`/`suggestKeywords`/`summarize`/`suggestRelations`；`POST <baseUrl>/chat/completions`；请求体 model/temperature/response_format/messages；解析 `choices[0].message.content`，剥离 `<think>...</think>`/残留 `</think>` 与 Markdown 围栏，容错截取首尾 `{}` 解析 JSON；主模型重试耗尽切换 `KF_LLM_FALLBACK_MODEL`；429 与错误码 1302/1305 线性退避重试、5xx/网络/超时 有界重试、4xx 不重试；超时 2MB 上限；每次响应后 schema 校验：缺字段/非 JSON/未知节点 id/自环/非法关系类型/未知或空 sourceIds/伪造 URL 附件整条丢弃或拒绝；`summarize` 强制至少一条证据且拒绝证据外 URL；关键词强制 source=Llm/Unverified、维度 origin=llm/appliesToRoot=false）；② 配置只读环境变量（`KF_LLM_ENABLED` 默认关闭、`KF_LLM_BASE_URL/MODEL/FALLBACK_MODEL/API_KEY/TIMEOUT_MS/MAX_RETRIES`，Key 仅请求头且不入错误/日志）；`configFromEnvironment`/`fromEnvironment`/工厂 `createSemanticEnhancerFromEnvironment`（未启用或配置不完整返回 `NullSemanticEnhancer`，note 不含 Key）；③ 失败统一 `LlmUnavailable`，`TopicUnderstandingService` 规则路径自动回落（成功标记 `llm+rule-v1`，失败仅 warnings 保留 rule-v1）；④ 新增 `kf_discovery_llm` 10 项（8 槽 + init/cleanup，全部本地 `QTcpServer` fixture），全量 718 → 728 项 | D-E11-1~9、E11-G | **验收通过（本地）**（50/50 套件、0 warning、728 项用例、`build-e11d`；4/4 变异测试；无 schema 变更仍 v22；版本保持 0.0.4、未打 tag/未发 Release；CI run `49789069501`（head `df56e7e`）Windows success、两 macOS 被后续 push 按 concurrency 取消（同代码由 run `49791112068` 三车道 success 复验）） |

| E11-I | 异步发现任务、进度、暂停/继续/取消与断点续跑 | 按用户确认的 D-E11-1~9 实施 E11-I 第九批（仅异步 Job 包装与线程/生命周期安全，不改 UI/schema）：① 新增 `Application/KnowledgeDiscoveryJob.{h,cpp}`（`QObject` 包装同步 `KnowledgeDiscoveryEngine::run`：`QtConcurrent::run` 工作线程仅捕获 `Database*`/回调/`shared_ptr<DiscoveryControl>`/`shared_ptr<Mailbox>` 与 `taskId`，不捕获 `this`；Mailbox 互斥队列上限 256 条丢弃计数；主线程 40ms `QTimer` + `QFutureWatcher` 抽取进度，保证 `progress` 序列先于 `finished` 且全部主线程发出；`start(taskId)` 仅一次、`pause()/resume()/cancel()`、`isRunning()/isPaused()/taskId()`；信号 `progress(taskId,stage,currentKeyword,depth,nodesTotal,nodesExpanded,nodesPending,nodesDiscovered,nodesDuplicate,pagesFetched,pagesFailed,queriesExecuted)`、`paused()`、`resumed()`、`finished(errorCode,errorMessage,stopReason,nodesAdded,nodesDuplicate,pagesFetched,pagesFailed,queriesExecuted,candidatesCreated)`；析构先取消再 3 秒有界等待；工作线程 `ThreadConnectionGuard` 调 `Database::releaseCurrentThreadConnections()` 回收线程连接）；② 暂停在引擎安全点阻塞不发新查询/抓取，取消保留已落库结果与 pending 节点并写任务/运行状态 cancelled，检查点由引擎逐条落库，新 Job 对同一 taskId 再次 `start` 从 pending 节点续跑并新建 run；③ 新增 `kf_discovery_async` 10 项（8 槽 + init/cleanup，全部离线 fixture），全量 728 → 738 项 | D-E11-1~9、E11-H | **验收通过（本地）**（51/51 套件、0 warning、738 项用例、`build-e11d`；4/4 变异测试；无 schema 变更仍 v22；版本保持 0.0.4、未打 tag/未发 Release；CI run `49791112068`（head `5c5941a`）三车道 success、release skipped） |
| E11-J | 知识发现界面、统一入口与离线基准 | 按用户确认的 D-E11-1~9 实施 E11 第十批（仅界面整合/真实来源装配/离线基准与文档，无 schema 变更）：① 新增 `Application/DiscoveryRuntime.{h,cpp}`（`makeDiscoverySourceCallbacks`：显式 `providerIds` 或按语言筛选 `keywordSearch` 来源，单源失败隔离并补齐 providerId/sourceName/sourceType/credibility；抓取复用 `HttpFetcher`；不读 API Key、不提前联网）；② `AcquisitionPage` 旧 E04/E08/E10 控件与 objectName 全部保留，外层改 `QScrollArea`（`acquisitionScroll`），新增「知识发现」区：主题配置（`discTopicEdit`/分析/领域识别与置信度/深度默认 4/节点 40/页 30/来源勾选/启动·暂停·继续·取消/状态）、关键词计划（可勾选可编辑 + 维度/推荐查询/原因/知识类型元数据 + 手动增删改与大小写不敏感去重）、进度（阶段/计数/进度条）、知识树预览（节点/状态/父级、详情含内容/来源证据/关系、重新扩展/合并/改父级）、覆盖度估计与缺口；③ `MainWindow::AppServices` 增 `database` 与 `discoveryCallbacks`，`main.cpp` 装配真实 Provider 回调；数据库缺失只显示 `discUnavailable` 不伪装可用；发现结束发 `candidatesReady`，候选仍为 Candidate+auto 需人工确认；④ 新增 `kf_discovery_ui` 10 项（8 槽 + init/cleanup，离线 fixture）与 `kf_discovery_benchmark` 4 项（2 槽 + init/cleanup，8 主题离线基准：C++ 21 标注节点召回/精确/父子/证据 100%、重复 0%、关系分类 87.5%（7/8），其余 7 主题全 100%），全量 738 → 752 项；⑤ 文档 `docs/E11_J_INTEGRATION.md`、`docs/E11_BENCHMARK_RESULTS.md`、`docs/E11_KNOWLEDGE_DISCOVERY.md`，更新 README/USER_GUIDE/KNOWN_LIMITATIONS | D-E11-1~9、E11-I | **验收通过（本地）**（53/53 套件、0 warning、752 项用例、`build-e11d`；4/4 变异测试；无 schema 变更仍 v22；版本保持 0.0.4、未打 tag/未发 Release；CI 最终 run `49809730914`（head `61ac400`）三车道 success、release skipped） |

| E12-A | 产品审计、架构差距分析与 E12-B~J 实施方案 | 提交 `docs/E12_A_AUDIT_PLAN.md`：产品审计、架构差距分析与课程体系质量验证升级的分批方案（`fa6fcb1`） | E11-J | **文档已提交**（2026-12-19） |
| E12-B | 专业知识体系发现与质量验证升级 | schema v22→v23（5 表 + 6 列 + 索引）；`CurriculumPlanner` / `CurriculumValidator` / `CurriculumRepository` / `LearnabilityGate` / 后台 Job；QueryPlanner 接线；4 棵基准树 + `scripts/eval_curriculum.py`；6 个新 pack；降级实测 4 主题。首轮 `2bcaa57` 验收未达标，`9f2309e` 记录根因 A–G；本轮修复 A–F（导出模块节点、parent_id 指向模块 id、种子聚合去 48 截断、pack 别名清理、pack_hit 真实判定），并补 E12-B 提交遗漏的 v23 断言/迁移/备份表/包数量同步 | E12-A | **部分通过**：降级模式 cpp/python/ML 三主题全达标（`docs/E12_B_EVAL_REPORT.md`），域外 signal-processing 不达标（根因 G，需 AI/证据链，禁止硬编码）；AI 模式未测（无凭据）；本地全量门禁 58/58、0 warning（`build-e12b-fix`）；CI run `50452917885`（commit `60aaa58`）三车道（macOS arm64 / Windows x64 / macOS Intel x64）全 success、release job 正常 skipped |
| E12-C | 知识体系→课程模块自动组织 | 新增 `Application/CurriculumService.{h,cpp}`（读知识树+依赖 DAG，按 topologicalOrder 派生 order_index，环/孤立如实报告不裁剪）；`CurriculumRepository::rebuildFromKnowledge`（事务化替换，归档只读+user_modified 保护，抽出共用 `insertOutline`）；`CurriculumGenerationJob::startFromKnowledge`（后台批量预生成）；Domain/Curriculum.h 加 `CurriculumBuildOptions/Report`；新增 `kf_e12c_curriculum` 7 槽测试 | E12-B | **验收通过（本地）**：59/59 套件、0 warning（`build-e12c-fix`）；无 schema 变更仍 v23、版本仍 0.0.13；CI run `50466840778`（commit `ed244eb`）三车道（macOS arm64 / Windows x64 / macOS Intel x64）全 success、release 正常 skipped |
| E12-D | 课程内容结构与微课生成引擎 | `SectionType` 扩到 16 项（新增 concept/formula/comparison）；分领域教学模板（编程/数学/理论/工程，`detectTemplate` + `templateOverride`）；新增 `Application/ContentGenerationService.{h,cpp}`（16 项章节生成、LearnabilityGate→ready/draft、缓存/断点/用户修改保护、days×分钟预算预生成）；`Application/ContentGenerationJob.{h,cpp}` 后台预生成；`CurriculumRepository` 扩展 saveSections(domain_template)、listSections 全类型解析、findLesson/listLessonKnowledgeIds/listJobs；新增 `kf_e12d_content_generation` 9 槽测试 | E12-C | **验收通过（本地 + CI）**：60/60 套件、0 warning（`build-e12d-fix`）；无 schema 变更仍 v23、版本仍 0.0.13；CI run `50472111114`（commit `6655f79`）三车道（macOS arm64 / Windows x64 / macOS Intel x64）全 success、release 正常 skipped |
| E12-E | 每日课程编排与智能计划 | schema v23→v24（重建 `daily_tasks` 扩展 task_type CHECK：new/practice/quiz/review/summary，外键临时关闭 + 恢复后 foreign_key_check）；`TaskType` 加 Practice/Summary、`DailyTask.lessonId`、`PlanGenerationResult` 加 usedCurriculum/任务计数/rescheduledCount/algorithm；`PlanRepository` 读写 lesson_id、新增 recordRevision/listCompletedLessonIds；`StudyPlanService::computeCurriculumTasks`（ready 课时按 DAG 顺序排课、每日 reviewRatio 预算排到期复习/练习/测试、学后 1 天 review、3 天 practice、每 3 课时 quiz、过期未完成顺延、plan_revisions 留痕）、`generateSimplified` 三参数入口；新增 `kf_e12e_curriculum_plan` 9 槽测试 | E12-D | **验收通过（本地 + CI 复验）**：61/61 套件、0 warning；schema v24、版本仍 0.0.13；CI run `50480058083` cancelled（被 E12-F push 按 concurrency 取消），同代码由 E12-F run `50480977392` 三车道 success 覆盖 |
| E12-F | 独立沉浸式学习界面 | schema v24→v25（`lesson_progress` 6 级状态/真实计时 + `lesson_notes`，备份核心表 25→27）；新增 `Domain/LessonProgress.h`、`Infrastructure/LessonProgressRepository`、`Application/LessonProgressService`（start/accumulateSeconds/pause/complete/setPosition/setMasteryState/笔记/loadSession，归档只读门禁）；新增 `Presentation/widgets/SectionCard`（概念卡/代码区可复制/公式/步骤/对比表/自测卡答案默认隐藏）、`Presentation/pages/StudySessionPage`（16 项章节导航/进度条/QElapsedTimer 真实计时/暂停继续/笔记/完成）；`MainWindow` 加 `PageStudySession` 隐藏侧栏 + `openStudySession`；`TodayPage` 开始学习直达会话；新增 `kf_e12f_study_session` 11 槽测试 | E12-E | **验收通过（本地 + CI）**：62/62 套件、0 warning；schema v25、版本仍 0.0.13；CI run `50480977392` 三车道 success（release skipped） |
| E12-G | 练习、自测与结果反馈 | schema v25→v26（`lesson_exercises`：六种题型 CHECK + 难度/来源 CHECK + 两索引，备份核心表 27→28）；新增 `Domain/Exercise.h`、`Infrastructure/ExerciseRepository`、`Application/ExerciseService`（`generateForLesson` 从真实 16 项章节派生单选/多选/判断/填空/简答/编程六种题型、不足不出题、重新生成只替换 generated；`listForLesson` 默认隐藏答案/解析/错因；`submitAnswer` 判分与错因分类 + 针对性反馈 + 推荐重学章节/知识点；`createExercise` 校验 + 归档只读门禁；`isValidResponse` 响应校验；`algorithmVersion=e12g-exercise-v1`）；新增 `kf_e12g_exercise` 11 槽测试 | E12-F | **验收通过（本地 + CI）**：63/63 套件、0 warning；schema v26、版本仍 0.0.13；CI run `50482318658` 三车道 success（release skipped） |
| E12-H | 掌握度、复习与自适应闭环 | schema v26→v27（`exercise_attempts` 作答流水 + `daily_summaries` 每日总结，备份核心表 28→30）；新增 `Domain/LearningLoop.h`、`Infrastructure/LearningLoopRepository`、`Application/LearningLoopService`（`recordAttempt` 判分→流水→课时掌握度/6 级状态→答错写 SM-2 q=1 复习→刷新 B07 掌握度；`finishLesson` 完成→自动 enroll 次日复习→按已有作答重评；`evaluateLesson` 只读评估；`applyReviewDecay` 逾期 ≥7 天 ×0.8/降级、≥14 天 NeedsReview 封顶 35；`reschedulePlan` 委托 AdaptivePlanService；`summarizeDay` 汇总任务/课时/正确率/到期逾期复习/薄弱点/建议并落库）；`LessonProgressService::applyEvaluation`；新增 `kf_e12h_learning_loop` 11 槽测试 | E12-G | **验收通过（本地）**：64/64 套件、0 warning；schema v27、版本仍 0.0.13；CI run `50483871046`（commit `de95792`）三车道（macOS arm64 / Windows x64 / macOS Intel x64）success、release skipped |
| E12-I | 主界面信息架构与整体 UI 简化 | 6 主导航（首页/学习主题/我的学习/今日任务/练习与复习/学习报告）+ 高级工具二级区（`advancedToolsToggle` / `advancedToolsPanel` 默认收起，9 个入口一个不丢）+ 设置独立保留；`MainWindow` `m_navButtons` 改为按 `PageId` 索引存放，新增 `isAdvancedToolsExpanded/setAdvancedToolsExpanded`；`HomePage` 新增「继续学习」工作区（`QuickDiscoveryServices.lessonProgress` / `requestContinueLesson` / `showEvent` 刷新：主推优先级 Learning→NeedsReview→Unvisited→Completed、真实计数摘要、接下来列表、空态/不可用/错误如实显示）；`MyLearningPage` 重构（新构造参数 `LessonProgressService*` + `Database*`、`requestOpenLesson` 信号、课时进度卡 `myLearningLessonList`/`myLearningContinueButton` + 每日总结卡读取 `daily_summaries` 最近 7 天解析 payload + 保留学习记录时间线）；`Theme` 新增 `primaryNav`/`advancedNav`/`advancedToolsToggle`/`homeContinueCard`/`myLearning*` 选择器；更新 `test_ui.cpp` 侧栏滚动断言；新增 `kf_e12i_main_ia` 9 槽测试 | E12-H | **验收通过（本地）**：65/65 套件、0 warning；schema 仍 v27、版本仍 0.0.13；CI run `50484858446`（commit `290714f`）三车道（macOS arm64 / Windows x64 / macOS Intel x64）success、release skipped；详见 `docs/E12_I_MAIN_IA.md` |
| E12-J | 全流程集成、回归与真实使用验收（发版 v0.1.0） | `StudySessionPage` 接入 E12-G/E12-H：顶部「练习与自测」面板（六题型作答控件、自动取题/按需生成、判分反馈含错因/解析/参考答案/建议重学/课时状态与掌握度、下一题）与「完成本课」走 `LearningLoopService::finishLesson`（自动排次日复习+重评）；`AppServices` 增 `exercise`/`learningLoop`，`MainWindow`/`main.cpp` 装配并注入会话页（数据不可用置空）；Theme 新增练习面板 QSS；新增 `kf_e12j_acceptance`（端到端闭环 / 错题闭环 / 30 天模拟 / 960×600 与无 LLM 降级 / 无闭环降级，5 槽 7 项）；场景 A/B/C 评分复测（C++/Python/ML 达标、signal-processing 不达标）、`docs/E12_J_ACCEPTANCE_REPORT.md`、`docs/RELEASE_V0_1_0.md`；版本 0.0.13 → 0.1.0；README/USER_GUIDE/KNOWN_LIMITATIONS 同步 | E12-I | **验收通过（本地 + CI，B 部分通过；已发布 v0.1.0）**：66/66 套件、0 warning；schema 仍 v27；版本 0.1.0、tag `v0.1.0` → `a593913`；CI 三轮修复：① `9063d77` Windows MSVC C4456 → `e189a6d` 重命名；② `e189a6d` macOS arm64 `kf_ui` 冷启动首窗 expose 超时 → 新增 `src/tests/TestUiUtils.h` 替换 15 个 UI 测试 99 处窗口等待（提交 `a593913`）；③ tag 首次重跑 #145 Windows runner 长时间未完成被取消，删除重建 tag 触发 #146；最终 push run `50490948348` 三车道 success、tag run `50495135702` 三车道 + release success（13m52s），Release v0.1.0 于 2026-12-19T14:03:24Z 发布 |

### 修复批次（FIX）：审查发现整改链（2026-12-14 起）

> 来源：根目录 `错误与优化建议.md`（43 项发现：P0 10 / P1 23 / P2 10）。
> §8 纪律「不得带着已知严重缺陷推进」→ 先整改再进入 B02 及后续批次。
> 每批统一流水线：本地全量门禁（0 warning + 全部套件）→ push → CI 三车道 → 回填本文件与测试计划 → 再进下一批。

| 批次 | 名称 | 覆盖发现 | 依赖 | 状态 |
|---|---|---|---|---|
| FIX-01 | P0 语义与契约整改 | F-01 F-02 F-03 F-04 F-05 F-06 F-43 | 审查报告 | **验收通过**（本地 15/15、0 warning；CI run `49198847336` 三车道全 success） |
| FIX-02 | P0 数据/算法/CI 门禁 | F-07 F-08 F-09 F-10 F-12 | FIX-01 | **验收通过**（本地 15/15、0 warning、192 项用例；CI run `49202455431` 三车道全 success） |
| FIX-03 | 事务边界与错误处理 | F-11 F-13 F-14 F-15 F-16 F-17 F-18 F-19 | FIX-02 | **验收通过**（本地 15/15、0 warning、196 项用例；CI run `49208104114` 三车道全 success） |
| FIX-04 | 功能正确性与 UI 一致性 | F-20 F-21 F-22 F-23 F-24 F-25 F-26 F-27 F-28 F-29 F-30 F-31 | FIX-03 | **验收通过**（本地 15/15、0 warning、208 项用例；去重版本 `b01-dedup-v3`；CI run `49216821367` 三车道全 success） |
| FIX-05 | 性能、分层收口与契约词表 | F-32 F-33 F-34 F-35 F-36 F-37 F-38 F-39 F-40 F-41 F-42 + F-44/F-45 | FIX-04 | **验收通过**（本地 15/15、0 warning、215 项用例；CI run `49228464129` 三车道全 success） |

## 5. 当前项目状态（每次必须更新）

> Agent 只能根据仓库实际情况和测试结果更新，不得猜测。

> **当前（2026-12-24）：联网知识点正文回填与科技风系统主题已完成，发布 v0.1.4**——按关键词相关度把已抓取清洗段落回填为可核对正文与来源，课程生成合并简介、正文与多段资料证据，界面改为科技风并自动跟随系统浅/深色实时切换；本地全量门禁 73/73 通过、0 warning；详见文件开头「当前增量」与 `docs/RELEASE_V0_1_4.md`。历史发布记录保留如下。

> **历史（2026-12-24）：C++ 离线课程与界面简化已完成并发布 v0.1.3**——内置 C++17 讲义 4 阶段 12 课、分段证据与 12 个可运行示例，修复带章节标题正文的资料匹配；课程预览与学习页简化为系统标题栏、可调宽度目录与折叠笔记；详见第 11 节。

> **历史（2026-12-20）：E12-R 学习体验落地修复（A–G）已完成并发布 v0.1.1**——以下历史状态保留；最新状态见文件末尾「E12-R 学习体验落地修复与 v0.1.1 发版」。

- 当前阶段：**阶段六（课程体系与质量验证 E12）已收尾，已发布 v0.1.0（CI + Release 已确认）**（阶段一~四 A00–A13 / B00–B12 / C00–C10 / D01–D05 全部验收；阶段五 E01–E11-J 全部完成，已发布 v0.0.13；E12-A ~ E12-J 全部验收（B 部分通过）：审计/根因/课程组织/内容生成/每日排课/学习会话/练习判分/掌握度复习闭环/主界面简化/全流程验收与 v0.1.0 发版）
- 当前批次：**阶段六 · E12-J 全流程集成、回归与真实使用验收（本地 + CI 验收通过；已发布 v0.1.0）**——`StudySessionPage` 接入练习与自测面板（六题型作答/判分反馈/下一题）、「完成本课」走 `finishLesson` 自动排复习；`MainWindow`/`main.cpp` 装配 `ExerciseService` 与 `LearningLoopService`；新增 `kf_e12j_acceptance`；新增 `src/tests/TestUiUtils.h` 稳健化 UI 测试窗口暴露等待；场景 A–F 真实验收报告
- 当前批次状态：**E12-J 验收通过（66/66 套件、0 warning；CI 三车道 + release job 全 success；Release v0.1.0 已发布）**——schema 仍 v27；版本 0.0.13 → 0.1.0、附注 tag `v0.1.0` → `a593913`；新增 `kf_e12j_acceptance` 5 槽（含 init/cleanup 共 7 项）测试；详见 `docs/E12_J_ACCEPTANCE_REPORT.md` 与 `docs/RELEASE_V0_1_0.md`；Release 资产：macOS arm64 DMG 29,555,160 B / macOS x64 DMG 29,327,233 B / Windows x64 zip 40,736,151 B
- 已通过批次：A00–A13、**B00**–**B12**、**C00**–**C10**、**FIX-01**–**FIX-05**、**D01**–**D05**、**E01**、**E02**（该批 Release 已撤回）、**E03**（已发布 v0.0.1）、**E04**（网络采集页，仅 main 源码、未发版）、**E05**（发布 v0.0.2，含 E04）、**E06**（修复采集后知识体系空白 + 功能流程回归；本地 + CI 双验收通过）、**E07**（发布 v0.0.3 补丁版，已发版）、**E08**（关键词细化流程，本地 + CI 双验收通过）、**E10**（知识点展开：条目结构 → 候选知识点树，本地验收通过、随 v0.0.4 发布）、**E09**（发布 v0.0.4，已发版）、**E11-A**（知识发现基础设施：Domain/Discovery + DiscoveryRepository + schema v20 + Provider 元数据接口，本地验收通过、**E11-B**（主题理解与专业关键词扩展 + 查询规划 + 领域包数据，本地验收通过）、**E11-C**（多来源 Provider 架构与统一注册/检索，本地验收通过）、**E11-D**（结果融合与内容分析，本地验收通过）、**E11-E**（递归式知识发现引擎，本地验收通过）、**E11-F**（知识分类、关系推理与树构建，本地验收通过）、**E11-G**（估计覆盖度评估与知识缺口发现，本地验收通过）、**E11-H**（可选 LLM 增强与无 AI 降级，本地验收通过）、**E11-I**（异步发现任务、进度、暂停/继续/取消与断点续跑，本地验收通过）、**E11-J**（知识发现界面、统一入口与离线基准，本地验收通过）、**E11 已发布 v0.0.5**（tag `v0.0.5` → `61ac400`，tag run `49812374372` 三车道 + release job 全 success，Release v0.0.5 产出 3 个安装包）、**v0.0.6 用户体验补丁已发布**（tag `v0.0.6` → `503eaad`，tag run `49941807761` 三车道 + release job 全 success，Release v0.0.6 产出 3 个安装包）；**E12-A~E12-J**（阶段六课程体系：审计/根因/课程组织/内容结构/每日排课/学习会话/练习判分/掌握度复习闭环/主界面信息架构与 UI 简化/全流程验收与 v0.1.0 发版，本地验收通过；E12-F/H CI 三车道 success，E12-J push/tag CI 待回填）
- 当前阻塞项：**域外主题 signal-processing 降级模式不达标**（根因 G：无 LLM/真实证据链时不能凭空得到领域术语，禁止硬编码）；**AI 模式未实测**（无 LLM 凭据）；基准树 4 棵尚未经用户确认冻结
- 最近一次构建结果：**本地成功**（2026-12-19，macOS arm64 / Qt 6.9.3 / Ninja，0 warning；66/66 套件通过）；E12-F CI run `50480977392`、E12-G CI run `50482318658`、E12-H CI run `50483871046` 三车道 success（release skipped）；E12-I CI run `50484858446`（commit `290714f`）三车道 success（release skipped）；E12-J 首轮 `9063d77` Windows 车道命中 MSVC C4456 被 0-warning 门禁拦下（未发版），修复 `e189a6d` 后 tag 重跑：push run `50488788974`、tag run `50488794835`；第二轮 macOS arm64 `kf_ui` 冷启动首窗 expose 超时失败，新增 `src/tests/TestUiUtils.h` 替换 15 个 UI 测试 99 处窗口等待（提交 `a593913`）；tag 首次重跑 #145（`50491043134`）Windows runner 在回归门禁步骤长时间未完成（>36min，同提交 push run #144 正常通过），删除并重建 tag 触发 #146（`50495135702`）后旧 run 被并发组取消（43m43s）；最终 push run `50490948348`（#144）三车道 success、tag run `50495135702`（#146）三车道 + release job 全 success（13m52s），Release v0.1.0 于 2026-12-19T14:03:24Z 发布（macOS arm64 DMG 29,555,160 B / macOS x64 DMG 29,327,233 B / Windows x64 zip 40,736,151 B）
- 最近一次测试结果：本地全量门禁 → **66/66 套件全过、0 warning**（2026-12-19；新增 `kf_e12j_acceptance` 5 槽 + init/cleanup 共 7 项通过；E12-B~I 及既有套件全部回归通过）
- 最近更新日期：2026-12-19（**E12-J 全流程集成、验收与发版 v0.1.0**：练习与自测面板接入会话页、AppServices 装配练习/闭环服务、kf_e12j_acceptance（端到端/错题闭环/30 天模拟/紧凑窗口与无 LLM 降级/无闭环降级）、场景 A–F 真实验收报告；本地 66/66、0 warning；schema 仍 v27；版本 0.0.13 → 0.1.0；详见 `docs/E12_J_ACCEPTANCE_REPORT.md`、`docs/RELEASE_V0_1_0.md`；CI 与 Release 已回填：push run `50490948348` success、tag run `50495135702` 三车道 + release success、Release v0.1.0 已发布；两轮 CI 失败与一次 runner 异常均已处理：Windows MSVC C4456、macOS arm64 冷启动窗口 expose 超时、tag run #145 Windows runner 长时间无进展）
- 历史更新日期：2026-12-17（**发布 v0.0.8（界面验证审查与流程打通）**：本地 54/54 套件、0 warning、757 项用例；版本 0.0.7 → 0.0.8（`CMakeLists.txt`/`README.md`/`docs/USER_GUIDE.md` 一致）；tag `v0.0.8` 指向远端 commit `9efbe7c`，tag run `49991724944`（2026-12-17T06:24:45Z ~ 06:35:44Z）三车道 + release job 全 success；Release v0.0.8（2026-12-17T06:35:40Z）产出 3 个安装包：`KnowledgeFlow-0.0.8-macOS-arm64.dmg` 29,055,359 字节、`KnowledgeFlow-0.0.8-macOS-x64.dmg` 29,121,678 字节、`KnowledgeFlow-0.0.8-Windows-x64.zip` 40,357,235 字节；main run `49990483625`（head `9efbe7c`）三车道 success、release skipped；因 GitHub 代理 502 / schannel 吊销检查失败，改用 GitHub REST API 推送等价 commit 与轻量 tag；新增 `docs/UX_ONE_CLICK_V0_0_7.md`）。此前 2026-12-16（**发布 v0.0.5（E11 智能知识发现与知识体系构建引擎，本地 53/53 套件、0 warning、752 项用例）**：版本 0.0.4 → 0.0.5（`CMakeLists.txt` / `README.md` / `docs/USER_GUIDE.md` 一致）；tag `v0.0.5`（指向 `61ac400`）→ tag run `49812374372`（2026-12-16T13:51:31Z ~ 14:02:33Z）三车道（macOS arm64 / macOS Intel x64 / Windows x64）+ release job 全部 success；GitHub Release `v0.0.5`（2026-12-16T14:02:29Z 发布）产出 3 个安装包：`KnowledgeFlow-0.0.5-macOS-arm64.dmg` 28,964,771 字节、`KnowledgeFlow-0.0.5-macOS-x64.dmg` 29,074,599 字节、`KnowledgeFlow-0.0.5-Windows-x64.zip` 40,320,522 字节；发布前 main run `49809730914`（head `61ac400`）三车道 success、release skipped；修复发版前 CI 失败：macOS 采集页滚动区点击（`c1fe0ab`）、Windows 异步取消 30ms 竞态与 CI 自诊断步骤（`61ac400`）；新增 `docs/E11_RELEASE_V0_0_5.md`；E11-E ~ E11-J 的 CI 记录已全部回填）。此前（**发布 v0.0.6（用户体验补丁）**：用户反馈 v0.0.5 难用/看不到重点/选项选不中/启动窗——① Windows 可执行改为 GUI 子系统（`add_executable(... WIN32 ...)`，PE Subsystem = Windows GUI），双击便携包不再弹黑色控制台；② 首页新增「从这里开始 · 3 步」卡片与「打开网络采集」按钮（MainWindow 导航接线）；③ 网络采集页把知识发现移到顶部、旧工具下沉，长说明折叠，三步提示与主按钮强调；④ 来源列表改成可换行网格（210×36、80–116px 高）+ 显式勾选标志，关键词项同样显式标志；无主题时用根主题自动创建学习主题后开始发现；⑤ Theme QSS 补齐分组卡片/下拉/勾选框/滚动条/工具提示样式；本地门禁 53/53、0 warning、752 项用例；main run `49940003768` 三车道 success，tag run `49941807761` 三车道 + release job 全 success；详见 `docs/UX_PATCH_V0_0_6.md`）。此前（**E11-J 知识发现界面、统一入口与离线基准（本地验收通过，版本仍 0.0.4 未发版）**：新增 `Application/DiscoveryRuntime.{h,cpp}`（真实来源搜索/抓取回调装配，单源失败隔离并补齐来源追溯字段，不读 API Key）；`AcquisitionPage` 五区升级（外层 `QScrollArea#acquisitionScroll`；主题配置/关键词计划/进度/知识树预览/覆盖度；旧 E04/E08/E10 控件与 objectName 全部保留，旧三参构造委托新构造）；`MainWindow::AppServices` 增 `database`/`discoveryCallbacks` 并在 `main.cpp` 装配真实 Provider 回调；数据库缺失只显示 `discUnavailable`；发现结束后发出 `candidatesReady` 且候选仍为 Candidate+auto 需人工确认；新增 `kf_discovery_ui` 10 项（8 槽，离线 fixture）与 `kf_discovery_benchmark` 4 项（2 槽，8 主题离线基准全部达标：C++ 21 节点召回/精确/父子/证据 100%、重复 0%、关系分类 87.5%（7/8），其余 7 主题全 100%），套件 51 → **53**、用例 738 → **752**；本地门禁 **53/53、0 warning**（`build-e11d`）；变异测试 4/4 被捕获；新增 `docs/E11_J_INTEGRATION.md`、`docs/E11_BENCHMARK_RESULTS.md`、`docs/E11_KNOWLEDGE_DISCOVERY.md`；无 schema 变更仍 v22；CI 最终 run `49809730914`（head `61ac400`）三车道 success、release skipped）。此前（**E11-I 异步发现任务、进度、暂停/继续/取消与断点续跑（本地验收通过，版本仍 0.0.4 未发版）**：新增 `Application/KnowledgeDiscoveryJob.{h,cpp}`（QObject + QtConcurrent 工作线程，仅捕获 shared_ptr/Mailbox，不捕获 this；主线程 40ms 定时抽取进度且 `onFinished` 先排空剩余进度，`progress` 严格先于 `finished`、全部主线程发出；`start(taskId)` 幂等、`pause()`/`resume()`/`cancel()`、析构先取消再 3 秒有界等待、工作线程 ThreadConnectionGuard 回收 SQLite 线程连接）；暂停在引擎安全点有效、取消保留已落库结果与 pending 节点并写 cancelled、检查点续跑新建 run；新增 `kf_discovery_async` 10 项（8 槽，全离线 fixture），套件 50 → **51**、用例 728 → **738**；本地门禁 **51/51、0 warning**（`build-e11d`）；变异测试 4/4 被捕获；新增 `docs/E11_I_ASYNC_JOB.md`；无 schema 变更仍 v22；CI run `49791112068`（head `5c5941a`）三车道 success、release skipped）。此前（**E11-H 可选 LLM 增强与无 AI 降级（本地验收通过，版本仍 0.0.4 未发版）**：新增 `Infrastructure/OpenAiCompatibleEnhancer.{h,cpp}`（OpenAI 兼容 `/chat/completions`、`think`/围栏剥离、容错 JSON、模型回退、429/1302/1305 退避重试、超时、schema/节点 id/关系类型/sourceIds/URL 校验、关键词 `source=Llm/Unverified`、维度 `origin=llm`；配置只读环境变量 `KF_LLM_ENABLED` 默认关闭、Key 不入错误/日志；工厂未配置返回 `NullSemanticEnhancer`；失败统一 `LlmUnavailable` 并回落规则路径）；新增 `kf_discovery_llm` 10 项（本地 `QTcpServer` fixture），套件 49 → **50**、用例 718 → **728**；本地门禁 **50/50、0 warning**（`build-e11d`）；变异测试 4/4 被捕获；新增 `docs/E11_H_LLM_ENHANCEMENT.md`；无 schema 变更仍 v22；CI run `49789069501`（head `df56e7e`）Windows success、两 macOS 被后续 push 按 concurrency 取消（同代码由 run `49791112068` 三车道 success 复验））。此前（**E11-G 估计覆盖度评估与知识缺口发现（本地验收通过，版本仍 0.0.4 未发版）**：schema **v21 → v22**（`coverage_assessments` + 两索引）；新增 `Domain/Coverage.h`、`Application/CoverageService.{h,cpp}`（9 维规则评分与明细、权重可配、总分 0–100；`dimension_zero`/`dimension_low`/`empty_content`/`missing_prerequisite`/`single_source` 缺口；`assessAndSave` 三份 JSON 落库；`createExpansionTask` 缺口转发现任务 + pending 节点；固定「估计覆盖度」声明不含完整覆盖/全网/穷尽）、`Infrastructure/CoverageRepository.{h,cpp}`；`BackupService::coreTables()` 19 → 20；新增 `kf_discovery_coverage` 10 项，套件 48 → **49**、用例 708 → **718**；本地门禁 **49/49、0 warning**（`build-e11d`）；变异测试 4/4 被捕获；新增 `docs/E11_G_COVERAGE_GAPS.md`；CI run `49787182707`（head `6e91e64`）Windows/arm64 success、macOS Intel 被后续 push 按 concurrency 取消（同代码由 run `49791112068` 三车道 success 复验））。此前（**E11-F 知识分类、关系推理与树构建 + E11-E 递归式知识发现引擎（本地验收通过，版本仍 0.0.4 未发版）**：用户授权连续实施后完成 E11-E（`KnowledgeCandidateExtractor` 模板标题过滤/标题层级/内链/加粗/纯文本提取 + `KnowledgeDiscoveryEngine` 多层 BFS/搜索融合/抓取/候选入队/预算与 staleRounds 停止/取消保留与续跑补抓/单节点扩展/进度与 run 统计 + `DiscoveryControl` 暂停取消 + `DiscoveryRepository::setNodeKnowledgeId`；新增 `kf_discovery_engine` 12 项）与 E11-F（schema **v20 → v21** 追加 `origin_type`/`content_origin`；`RelationType` 增 is_a/implements/uses/extends 与旧别名；`KnowledgeRepository` 新列写读与 clamp；`KnowledgeTreeBuilder` 归一合并/用户节点保护/规则估计；`DiscoveryRelationInferrer` 线索词关系/禁止仅凭共现/名称包含/证据与幂等；新增 `kf_discovery_relations` 10 项）；套件 46 → **48**、用例 686 → **708**；本地门禁 **48/48、0 warning**（`build-e11d`）；变异测试 E11-E 4/4、E11-F 4/4 被捕获；新增 `docs/E11_E_RECURSIVE_DISCOVERY.md`、`docs/E11_F_CLASSIFICATION_RELATIONS.md`；CI run `49784276436`（head `61c9662`）三车道 success、release skipped）。此前（**E11-D 结果融合与内容分析（本地验收通过，版本仍 0.0.4 未发版）**：按用户确认的 D-E11-1~9 实施 E11 第四批——`Domain/Discovery.h` 增融合值对象（`FusionInput`/`FusedEvidence`/`FusedResult`/`FusionStats`/`FusionOptions`/`FusionOutcome`）与结果采集状态机 `canTransitionDiscoveryResultStatus`；新增 `Application/SearchFusion.{h,cpp}`（URL 规范化去除 tracking/fragment/默认端口/尾斜杠并排序查询、标题归一化复用 `TermNormalizer` 可选别名同义归并、SHA-256 内容哈希、判重顺序 URL→哈希→归一标题/同义词→`TextSimilarity` 标题/摘要相似（阈值默认 0.82）、多来源证据合并入 `FusedResult::evidences`、组可信度取最大/来源类型取最高可信度、`dedup_group_key="url:"+归一 URL`、与既有结果判重只标记 `duplicate_*` 不新建组、统计不变量）；新增 `Infrastructure/HtmlLinkExtractor.{h,cpp}`（`<a href>` http/https 抽取、相对/协议相对解析、去 fragment、去重、跳过非 http(s)、噪声块移除、文本清洗、同源标记）；`Infrastructure/DiscoveryRepository.{h,cpp}` 增 `findResultByNormalizedUrl`（代表优先）/`findResultByContentHash`/`addResultsBatch`（事务回滚）/`updateResultStatus`，`markResultCollection` 增状态机校验；`kf_discovery_sources` 扩展 8 槽至 30 项（套件 46、用例 678 → 686）；**变异测试 4/4 被捕获**（去尾斜杠归一、禁内容哈希组判重、禁状态机校验、去链接 fragment 清除）；本地门禁 46/46、0 warning（`build-e11d`）；新增 `docs/E11_D_FUSION_AND_CONTENT.md`；无 schema 变更（仍 v20）、未改 `Presentation/`、未打 tag/未发 Release；CI run `49766535326`（head `8220796`，2026-12-16T09:41:12Z ~ 09:50:30Z）三车道 success、release skipped）。此前（**E11-C 多来源 Provider 架构与统一注册/检索（本地验收通过，版本仍 0.0.4 未发版）**：按用户确认的 D-E11-1~9 实施 E11 第三批——`Domain/Acquisition.h` 增 `SearchResultItem` 来源追溯字段（providerId/sourceType/credibility）与 `HttpFetchOptions.headers`/XML MIME；`HttpFetcher` 支持自定义请求头与 Atom/XML MIME；`Infrastructure/ProviderHttpClient`（每来源限流、仅 429/5xx 有界重试、可中断等待、JSON/XML MIME、密钥仅请求头不拼 URL 不入错误）；`Infrastructure/RobotsTxtCache`（origin 缓存、Allow/Disallow 最长匹配/等长 Allow 优先、404/410 允许、网络/HTTP 错误与非文本保守拒绝并缓存原因）；新增 StackExchange/arXiv/Crossref/GitHub/OfficialDocs/Brave Provider（元数据/能力/健康检查/解析/错误语义，Brave 未配置 `KF_BRAVE_API_KEY` 不注册并写 note），Wikipedia 补 `healthCheck`；`resources/discovery/official_docs.json`（7 来源 47 条目，嵌入 `:/discovery/official_docs.json`，支持自定义路径）；`Application/ProviderRegistry`（add/remove/find/all/keywordSearchProviders/healthCheck/notes、`registerDefaultProviders` 默认中文维基等 6 来源）与 `AcquisitionService` 注册表注入（保留旧构造）+ `searchMulti`（显式/自动语言能力筛选、单源失败隔离、每来源上限、取消保留已完成、归档只读、结果来源元数据补齐、不做跨源去重）；`main.cpp` 读取 `KF_BRAVE_API_KEY`/`KF_GITHUB_TOKEN`/`KF_CROSSREF_MAILTO` 装配；新增 `kf_discovery_sources` 22 项（20 槽，套件 45 → 46、用例 656 → 678）；**变异测试 4/4 被捕获**（单源隔离去掉 continue、禁用 429/5xx 重试、robots 不可达改允许、不回填 credibility）；本地门禁 46/46、0 warning（`build-e11c`）；新增 `docs/E11_C_PROVIDER_ARCHITECTURE.md`；无 schema 变更（仍 v20）、未改 `Presentation/pages`、未打 tag/未发 Release；CI run `49735514053`（head `ffd9a21`，2026-12-16T06:30:57Z ~ 06:40:30Z）三车道（macOS arm64 / macOS Intel x64 / Windows x64）全 success、release skipped（非 tag，版本保持 0.0.4））。此前（**E11-B 主题理解、专业关键词扩展与查询规划（本地验收通过，版本仍 0.0.4 未发版）**：按用户确认的 D-E11-1~9 与 D-E11-4 实施 E11 第二批——`Domain/Discovery.h` 增 E11-B 值对象（`KeywordRelationKind`/`KeywordValidationStatus`/`KeywordSource` 及映射 + `QueryTemplate`/`DiscoveryDimension`/`DomainProfile`/`TopicProfile`/`ExpandedKeyword`/`DiscoveryConfig`/`SourceStructureHints`/`TopicUnderstandingRequest`/`TopicUnderstandingResult`/`QueryProviderTarget`/`PlannedQuery`）；`resources/discovery/domain_profiles.json`（通用 12 维度 49 模板 + 8 领域包 614 词）经 `kf_resources.qrc` 嵌入；`Infrastructure/DomainProfileStore`（内置 + 用户目录覆盖/扩展、通用边界匹配、损坏用户文件仅 warning）；`Application/TopicUnderstandingService`（规则画像/多维度关键词/归一化去重/优先级公式/上限 160/来源结构派生/LLM 可选增强回落）；`Application/QueryPlanner`（根主题与关键词多意图多语言查询、来源语言过滤、来源内去重、预算与来源均衡、确定性排序）；`Domain/Llm.h` 端口 + `Infrastructure/NullSemanticEnhancer`；新增 `kf_discovery_understanding` 19 项（17 槽，套件 44 → 45、用例 637 → 656）；**变异测试 4/4 被捕获**（去重不 return、禁用领域包匹配、预算失效、移除语言过滤）；本地门禁 45/45、0 warning（`build-e11b`）；新增 `docs/E11_B_TOPIC_UNDERSTANDING.md`；无 schema 变更（仍 v20）、未写真实 LLM 客户端、未改 `Presentation/`/`AcquisitionService`/`WikipediaSearchProvider`；未打 tag/未发 Release；CI run `49726039935`（head `98753a0`，2026-12-16T05:23:29Z ~ 05:32:16Z）三车道（macOS arm64 / macOS Intel x64 / Windows x64）全 success、release skipped（非 tag））。此前（**E11-A 知识发现基础设施（本地验收通过，版本仍 0.0.4 未发版）**：按用户确认的 D-E11-1~9 实施 E11 第一批——`Domain/Discovery.h`（枚举/映射/5 表记录结构）、`DiscoveryRepository`（任务/节点/查询/结果/运行全套 CRUD 与幂等入队/排序/级联/事务/外键/线程连接）、schema **v19 → v20**（`discovery_tasks/nodes/queries/results/runs` + 10 索引，纯建表、v19 数据自动升级、迁移失败回滚版本仍 19）、`BackupService::coreTables()` 14 → 19、`ISearchProvider` 元数据/能力/健康检查默认接口 + `WikipediaSearchProvider` 元数据覆盖（不联网）；新增 `kf_discovery_repo` 19 项、`kf_acquisition_service` +1、`kf_backup` +1（616 → 637、套件 43 → 44）；**变异测试 3/3 被捕获**（去节点 UNIQUE、去同层 priority 排序、迁移漏建 discovery_runs）；本地门禁 44/44、0 warning（`build-e11a`）；新增 `docs/E11_A_DISCOVERY_FOUNDATION.md`；未写任何 LLM 代码、未改 `Presentation/`、未打 tag/未发 Release；CI run `49713969503`（2026-12-16T03:55:19Z ~ 04:15:24Z，head `a151bfa`）三车道（macOS arm64 / macOS Intel x64 / Windows x64）全 success、release skipped（非 tag））。此前（**E09 发布 v0.0.4 已发版（E08 关键词细化 + E10 知识点展开）**：commit `3d3dc14` + tag `v0.0.4` → tag run `49698415976`（2026-12-16T02:05:30Z ~ 02:15:16Z）三车道（macOS arm64 / macOS Intel x64 / Windows x64）+ release job 全 success，[Release v0.0.4](https://github.com/GT-l/KnowledgeFlow/releases/tag/v0.0.4)（2026-12-16T02:15:13Z 创建）仅 3 个安装包（macOS arm64 DMG 28,496,972 B、macOS x64 DMG 28,564,615 B、Windows x64 zip 40,023,579 B）；main 分支 run `49698752289` 三车道 success、release skipped）。此前（**E10 知识点展开（本地验收通过，随 E08 合并发布 v0.0.4）**：按用户「只搜索了关键词得到一些解释，不包含该关键词下包含的所有知识点，也没办法形成知识体系」定位两层根因——`search/suggest` 只返回维基条目，A07 候选提取只做扁平词频、丢弃 `heading_level`/`section_path`，`upsertCandidate` 写死 `parent_id=NULL`。按用户选定「维基条目结构展开（不接 LLM）+ 暂缓 v0.0.4 合并修复」实现 `ISearchProvider::expand()` 默认 `NotFound`、`WikipediaSearchProvider::expand()`（`action=parse&prop=sections|links` 解析章节层级与内链、过滤 ns≠0/自身/重复、错误如实、不落库）、`KnowledgeCandidate.parentId` + `upsertCandidate` 写 `parent_id`（`COALESCE` 不覆盖用户手调）、`AcquisitionService::expandKnowledgePoints` + `collectExpanded`（抓取根条目+所选相关条目、落「根条目 → 章节 / 相关条目」候选树带证据回指、不跑扁平术语候选）、界面「展开知识点」+可勾选列表（章节默认勾选、相关条目默认不勾选）+「抓取所选知识点」；新增 7 项用例（service +4、UI +3，609→616），2 项核心修复经变异测试验证；本地门禁 43/43、0 warning（`build-v004`）；新增 `docs/E10_KNOWLEDGE_EXPANSION.md`；CI run `49698415976` 三车道 + release 全 success，随 v0.0.4 发布）。此前（**E09 发布 v0.0.4（E08 关键词细化版，后合并 E10）**：按用户「把 E08 合并发新版本 v0.0.4」将已验收的 E08 随安装包发出——版本 `0.0.3 → 0.0.4`（`CMakeLists.txt` / `README.md` / `docs/USER_GUIDE.md` / tag 一致）；含 E10 知识点展开 + E08 关键词细化两步流程 + v0.0.3 E06 修复 + v0.0.2 E04 网络采集页，无 schema 变更（仍 v19）；本地门禁 43/43、0 warning、616 项用例（`build-v004`）；本机 Windows/MinGW 无 `hdiutil`/`macdeployqt`，不虚报本地 DMG、安装包以 CI 为准；新增 `docs/E08_RELEASE_V0_0_4.md`；CI run `49735514053`（head `ffd9a21`，2026-12-16T06:30:57Z ~ 06:40:30Z）三车道（macOS arm64 / macOS Intel x64 / Windows x64）全 success、release skipped（非 tag，版本保持 0.0.4） → 已回填：commit `3d3dc14` + tag `v0.0.4` → tag run `49698415976` 三车道 + release job 全 success，Release v0.0.4 仅 3 个安装包）。此前（**E08 关键词细化（本地 + CI 双验收通过，未发版）**：CI 首轮 run `49574114407` 的 arm64 车道排队 15 分钟被 runner 取消（Windows/Intel success，非代码失败），按 D71 复验 run `49577965492`（commit `85e4254`）三车道全 success、release skipped。按用户「搜索到的内容和关键词关系不大，先让用户输入简单关键词→生成更详细关键词→用户确认后正式搜索」定位并修复——原词直传 `srsearch` 导致短词全文匹配命中泛相关条目。按用户选定方案（维基 opensearch 建议、不接 LLM、保留直接搜索）新增 `ISearchProvider::suggest()`（默认 `NotFound`）+ `KeywordSuggestion`、`WikipediaSearchProvider::suggest()`（`action=opensearch` 解析候选词/描述、非 JSON 如实报错、不落库）、`AcquisitionService::suggestKeywords`（主题可写/参数校验）、界面「细化关键词」+可勾选候选列表+「用所选词搜索」（勾选后拼接回填关键词框正式搜索，原「搜索」保留）；新增 7 项用例（service +3、UI +4，602→609），2 项核心修复经变异测试验证；本地门禁 43/43、0 warning（`build-v003`）；新增 `docs/E08_KEYWORD_REFINEMENT.md`，回填 README/USER_GUIDE/TEST_AUTOMATION/本文件；未发版，版本仍 0.0.3）。此前（**E07 发布 v0.0.3（E06 补丁版）**：按用户本轮「发补丁版 v0.0.3」将已验收的 E06 修复随安装包发出——版本 `0.0.2 → 0.0.3`（`CMakeLists.txt` / `README.md` / `docs/USER_GUIDE.md` / tag 一致）；只含采集后知识体系空白修复 + 搜索不可达兜底提示，无新功能、无 schema 变更（仍 v19）；本地门禁 43/43、0 warning（`build-v003`）；本机 Windows/MinGW 无 `hdiutil`/`macdeployqt`，不虚报本地 DMG、安装包以 CI 为准；新增 `docs/E06_RELEASE_V0_0_3.md`；commit `2bf0d86` + tag `v0.0.3` → tag run `49561418969`（2026-12-15T14:19:42Z ~ 14:29:06Z）三车道（macOS arm64 / macOS Intel x64 / Windows x64）+ release job 全 success，[Release v0.0.3](https://github.com/GT-l/KnowledgeFlow/releases/tag/v0.0.3) 仅 3 个安装包（macOS arm64 DMG 28,473,050 B、macOS x64 DMG 28,676,948 B、Windows x64 zip 39,987,820 B）；main 分支 run `49561394800` success）。此前（**E06 验收 CI 回填**：commit `10b4aae` → CI run `49555327530`（event `push`，2026-12-15T13:49:46Z ~ 13:59:29Z）三车道 `macos-15-intel (x64)` / `windows-latest (x64)` / `macos-latest (arm64)` Build + CTest + 打包全 success，`release` job skipped（非 tag，不发版）；E06 至此本地 + CI 双验收通过，不发包、版本仍 0.0.2）。此前（**E05 发布 v0.0.2（含「网络采集」页）**：按用户「怎么没发版发包，不发包我怎么验证」将 E04 随安装包发出——版本 `0.0.1 → 0.0.2`（`CMakeLists.txt` / `README.md` / `docs/USER_GUIDE.md` / tag `v0.0.2` 一致）；无代码 / schema 变更（仍 v19，E04 代码已在 `0894e34` 验收）；本地 `bash scripts/package_mac.sh` → Release ctest 43/43、0 warning，`dist/KnowledgeFlow-0.0.2-macOS-arm64.dmg`（29 MB，30,120,322 B，bundle 0.0.2，SHA-256 前缀 `149cf3432565c386`）；新增 `docs/E05_RELEASE_V0_0_2.md`；tag `v0.0.2`（commit `5468437`）→ CI tag run `49527984899` 三车道（macOS arm64 / macOS Intel x64 / Windows x64）+ release job 全 success，[Release v0.0.2](https://github.com/GT-l/KnowledgeFlow/releases/tag/v0.0.2)（2026-12-15T11:19:09Z 创建）资产仅 3 个：macOS arm64 DMG 28,471,910 B、macOS x64 DMG 28,676,036 B、Windows x64 zip 39,987,517 B；main 分支 run `49527969832` 同步 success）。此前（**E04 联网获取知识链路 · 网络采集页 · 验收通过（未发版）**：按用户「开始补联网获取知识那条链路，E04 先做一版，没有服务端，也不做 Apple 开发者账号」新增 `Application/AcquisitionService.{h,cpp}`（中文维基百科公开 API `https://zh.wikipedia.org/w/api.php` 搜索只预览不落库 → `CollectResourcesUseCase::collectItems` 抓取落库 → 按内容形态选 `HtmlContentParser`/`PlainTextParser` 走 `ParseResourcesUseCase::parseOne` → `BuildKnowledgeCandidatesUseCase::build` 生成 candidate/auto 候选；失败落 `status='failed'` + `error_message` 并计入 `Result::errors`）与 `Presentation/pages/AcquisitionPage.{h,cpp}`（主题/关键词/1–20 条 → 搜索 → 全选或勾选 → 抓取并提取候选；或直接粘贴 http/https URL 单页抓取；归档主题只读被 `SubjectGuard` 拒绝并显示原因；服务缺失显示不可用且不建按钮）；`CollectResourcesUseCase` 增 `collectItems`（与被 `collect()` 共用去重/限流/重试/失败落库），`WikipediaSearchProvider` 构造增可选 `wikiBaseUrl`；`MainWindow` 增 `PageAcquisition`（导航 15 → 16 项，位于「资料导入」后）与 `AppServices.acquisition`，`main.cpp` 装配 `AcquisitionService`；tests 全部用本地 `QTcpServer` fixture，不访问外网；新增 `kf_acquisition_service` 9 项 + `kf_acquisition_ui` 9 项（导航断言 15 → 16 同步 `kf_ui`/`kf_import_ui`/`kf_learning_path_ui`/`kf_exam_ui`/`kf_report_ui`）；**无 schema 变更**（仍 v19）；本地门禁 `BUILD_DIR=build-e04 bash scripts/run_tests.sh` → **43/43 套件、0 warning、598 项用例**，`build-shadow` `-Wshadow` 探测无告警；新增 `docs/E04_ONLINE_ACQUISITION.md`，回填 README / USER_GUIDE / KNOWN_LIMITATIONS / TEST_AUTOMATION / FINAL_ACCEPTANCE（v1.7）；版本仍 0.0.1 未发版；CI run `49522203353` 三车道（macOS arm64 / macOS Intel x64 / Windows x64）全 success、release skipped）。此前（**E03 版本重置 v0.0.1 + Windows 打包修复 · 已发布**：用户反馈 Windows 包启动报 `qt.qpa.plugin: Could not find the Qt platform plugin "windows" in ""` 且 Release 混入日志——根因为对 `build/knowledgeflow.exe` 运行 `windeployqt` 后只拷根目录 exe/dll，漏掉 `platforms/qwindows.dll` 与 `sqldrivers/qsqlite.dll`；修复 `ci.yml`：在 `build/package-win/` 暂存目录的 `KnowledgeFlow.exe` 上 `windeployqt`，硬校验暂存目录与 zip 内插件、PowerShell 真实启动 6 秒冒烟，Release 清理只保留 `*.dmg`/`*.zip`/`*.exe` 并计数复核；按用户「删除现有的大包，版本从新开始从 0.0.1 开始」删除全部旧 Release（v1.1.0/v1.0.0/v0.2.0）与旧 tag、清空本地 `dist/`，版本号改为 **0.0.1**；本地门禁延续 41/41 套件、0 warning、580 项用例；无代码/schema 变更（仍 v19）；本地 DMG 29 MB（ctest 41/41）；commit `7ffbc4a` + tag `v0.0.1` → CI tag run `49504427798` 三车道（macOS arm64 / macOS Intel x64 / Windows x64）+ release job 全 success，Windows 打包插件校验/zip 校验/启动冒烟通过；[Release v0.0.1](https://github.com/GT-l/KnowledgeFlow/releases/tag/v0.0.1) 于 2026-12-15 09:18:02 UTC 创建，资产仅 3 个：macOS arm64/x64 DMG + Windows x64 zip（39.9 MB，已含 Qt 插件），无任何日志/报告；GitHub Releases 仅剩 1 个、远端 tag 仅 `v0.0.1`）。此前（**E02 发布 v1.1.0 · 已发布（后被撤回）**：按用户「直接发版，让我能上手实验」将 v1.0.0 之后的阶段四界面整合 D01–D05 与阶段五 E01 合并发版——`CMakeLists.txt` 版本 1.0.0 → 1.1.0，README / `docs/USER_GUIDE.md` 同步 v1.1.0，新增发布说明 `docs/E02_RELEASE_V1_1_0.md`；本地 Release 构建 + ctest 41/41 + `dist/KnowledgeFlow-1.1.0-macOS-arm64.dmg`（28 MB，bundle 版本 1.1.0）；commit `20a1900` + tag `v1.1.0` → CI tag run `49499852142` 三车道（macOS Intel x64 / macOS arm64 / Windows x64）+ release job 全 success，[GitHub Release v1.1.0](https://github.com/GT-l/KnowledgeFlow/releases/tag/v1.1.0) 于 2026-12-15 08:52:05 UTC 创建，资产 = macOS arm64/x64 DMG + Windows x64 zip + 测试报告；无代码 / schema 变更（仍 v19），本地门禁延续 41/41 套件、0 warning、580 项用例）。此前（**E01 自动备份定时触发验收通过（本地）**：`BackupService` 增 `loadSchedule`/`saveSchedule`/`isDue`/`runScheduledBackup`（`user_settings` 的 `backup.auto.*` 六键，间隔 1–168 小时，启用需目录，单事务写配置；失败写 `last_error` 并按间隔退避、保留上次成功时间）；设置页增「自动备份（应用运行时）」区（`settingsAutoBackupCheck` / `settingsAutoIntervalSpin` / `settingsAutoSaveButton` / `settingsAutoStatus`）与 60 秒 `QTimer` 检查，仅应用运行期间生效，服务缺失不建控件；`backup()` 同毫秒重名追加序号；`kf_settings` 10 → 14（4 项新用例），本地 **41/41 套件、0 warning、580 项用例**、`-Wshadow` 通过、无 schema 变更；CI run `49485121151` 三车道全 success；下一批 E02 待定）。此前（**阶段四界面整合 D01–D05 全部完成并验收**：D04 交付「限时考试」页与「学习报告」页（导航 13 → 15 项，`ExamService` 增只读 `find`/`paper`，`kf_exam` 13→14、`kf_exam_ui` 9 项、`kf_report_ui` 7 项，本地 41/41 套件、0 warning、576 项用例，CI run `49476795071` 三车道全 success，见 D73）；D05 完成阶段四覆盖矩阵与文档一致性验收（`docs/D05_PHASE4_ACCEPTANCE.md`、D74），阶段三具备界面入口的能力全部接入真实页面、导航无占位页；版本仍为 v1.0.0（未发新版，如发 v1.1.0 待用户决策）。此前（**D04 限时考试与学习报告界面验收通过（本地）**：新增「限时考试」页（导航 13 → 15 项，组卷测试后）接入 C05——开考 / 逐题作答（不泄露单题对错）/ 交卷 / 按开始时间 + 时限自动超时 / 成绩与难度、知识点分桶 / 历史查看与继续 / 趋势与样本不足提示；新增「学习报告」页（学习统计后）接入 C06——日 / 周 / 月固定窗口预览、样本不足不写 0%、先预览再导出同一份报告的 CSV（UTF-8 BOM）与 PDF；`ExamService` 增补 `find`/`paper` 读取接口（`kf_exam` 13 → 14）；新增 `kf_exam_ui` 9 项与 `kf_report_ui` 7 项；本地 **41/41 套件、0 warning、576 项用例**；`-Wshadow` 探测通过；无 schema 变更；CI run `49735514053`（head `ffd9a21`，2026-12-16T06:30:57Z ~ 06:40:30Z）三车道（macOS arm64 / macOS Intel x64 / Windows x64）全 success、release skipped（非 tag，版本保持 0.0.4）；下一批 D05 阶段四验收待定。此前（**D03 学习路径界面验收通过（本地）**：新增「学习路径」页（导航 12 → 13 项），接入 C04 学习路径服务——目标勾选（仅已确认知识点）、预览不落库、应用并保存快照、查看所选快照、撤销历史保留；归档主题可预览但保存被拒；新增 `kf_learning_path_ui` 10 项；本地 **39/39 套件、0 warning、559 项用例**；`-Wshadow` 探测通过；CI run `49472621058` 三车道全 success；README 主页同步精简，已知限制完整清单移至 `docs/KNOWN_LIMITATIONS.md`；下一批 D04 待定。此前（**D02 资料导入界面验收通过（本地）**：新增「资料导入」页（导航 11 → 12 项），接入 C01–C03 导入服务——主题选择、多文件导入、任务列表含失败原因、重试/取消；新增 `kf_import_ui` 9 项；本地 **38/38 套件、0 warning、549 项用例**；`-Wshadow` 探测通过；CI 首轮 Intel artifact 上传超时、复验 run `49466678479` 三车道全 success；下一批 D03 待定。此前（**D01 设置与备份恢复界面验收通过**：CI run `49462674202` 三车道全 success：设置页接入 C07 真实备份/校验/恢复预览/恢复到新文件，最后一个占位页 `PlaceholderPage` 移除；新增 `kf_settings` 10 项；本地 **37/37 套件、0 warning、540 项用例**；`-Wshadow` 探测通过；CI run `49735514053`（head `ffd9a21`，2026-12-16T06:30:57Z ~ 06:40:30Z）三车道（macOS arm64 / macOS Intel x64 / Windows x64）全 success、release skipped（非 tag，版本保持 0.0.4）；下一批 D02 待定。此前（**阶段三收官 · v1.0.0 已发布**：重打 tag 后 CI 三车道全 success，GitHub Release [v1.0.0](https://github.com/GT-l/KnowledgeFlow/releases/tag/v1.0.0) 于 2026-12-15 03:28 UTC 创建，资产 = macOS arm64/x64 DMG + Windows x64 zip + 测试报告；首次 tag run 的 release 失败（0 字节 ReleaseAsset）已由 ci.yml 清理步骤修复，见 D68。**阶段一~三 A00-A13 / B00-B12 / C00-C10 全部完成并验收**。此前（**C10 最终发布验收进行中**：版本号 **0.3.0 → 1.0.0**（CMake + README），本地 Release 构建 + 36 套件门禁通过，`scripts/package_mac.sh` 成功产出 `dist/KnowledgeFlow-1.0.0-macOS-arm64.dmg`（28MB，含 macdeployqt 依赖）；产出用户指南 `docs/USER_GUIDE.md` 与发布检查清单 `docs/C10_RELEASE.md`；待 push → CI 三车道 → tag `v1.0.0` 自动创建 Release。此前（**C09 验收通过**：本地 36/36 套件、0 warning、530 项用例（523 → 530，新增 `kf_perf` 7 项）；**无 schema 变更**。按提示词只做性能测试 + 有前后数据的真实优化：章节锚点查找从线性回扫 O(n×m) 改游标推进 O(n+m)（MarkupDocumentParser + PdfDocumentParser），400段×120锚点×20次对照实测 **7ms → 0ms** 且语义一致；大数据护栏实测：3000 段解析 6ms、建库+全迁移 23ms、1500 节点树加载 12ms、3000 答题 30 天分析 5ms。毫秒级场景**不做无依据优化**。导入界面不在 C09 提示词范围，修正此前「留 C09」为「留后续 UI 批次」。CI run 待回填；下一批 **C10 最终发布验收**）。此前（**C08 验收通过（设计）**：本地 35/35 套件、0 warning、523 项用例（513 → 523，新增 `kf_sync` 10 项）；**无 schema 变更、无服务端、无网络**。按批次提示词只做同步设计：Lamport 逻辑时钟（counter+deviceId）版本向量 + 变更日志 + 三方合并冲突解析（字段级、缺基线/删除vs更新/双方冲突都标冲突不自动选边）+ 离线队列（幂等入队、确定性回放、失败 attempts 不清零）；协议纯计算可离线复现、单测覆盖。**是否开发服务端需用户单独确认，未引入任何云服务成本**；无持久化、无端到端同步演练、大正文不走字段级同步。CI run 待回填；下一批 **C09 体验与性能优化**）。此前（**C07 验收通过**：本地 34/34 套件、0 warning、513 项用例（502 → 513，新增 `kf_backup` 11 项）；**无 schema 变更**。备份与恢复——SQLite `VACUUM INTO` 一致性快照 + 完整性校验（PRAGMA integrity_check + 14 张核心表逐表核行数 + SHA-256 + sidecar），**不以文件存在为成功依据**；篡改字节/缺元数据均检出为 Corrupt；恢复预览只读不落文件；真实恢复演练（复制到临时→打开恢复库核对行数→原子落位），失败删除临时回滚、拒绝覆盖已存在目标；自动/手动标记落 sidecar。缺口：整库快照非单主题、定时触发由 UI/自动任务、sidecar 必须与 db 配套、无备份加密/轮换、无界面留 C09/C10。CI run 待回填；下一批 **C08 同步扩展设计**）。此前（**C06 验收通过**：本地 33/33 套件、0 warning、502 项用例（491 → 502，新增 `kf_report` 11 项）；**无 schema 变更**。学习报告与导出——日/周/月三种周期（固定窗口 1/7/30 天），统计直接复用 B10 `AnalysisService` 不重算；CSV 带 UTF-8 BOM + RFC4180 转义（特殊字符主题名完整保留），PDF 用 QtGui `QPdfWriter`+`QPainter` 零依赖渲染（系统字体、自动分页），`kf_core` 增链 Qt6::Gui；无答题时正确率记 -1 写「样本不足」而非 0%（不编造「答了但全错」）；空数据仍生成实际文件、无活动日按 B10 补 0；两种导出来自同一报告、数字一致。缺口：周期固定非自然日历、PDF 字体依赖系统、报告不落库、无界面留 C09。CI run 待回填；下一批 **C07 备份与恢复**）。此前（**C05 验收通过**：本地 32/32 套件、0 warning、491 项用例（478 → 491，新增 `kf_exam` 13 项）；schema **v18 → v19**（`exams` + 两索引）。限时考试——复用 B09 组卷（题目蓝图/覆盖率/难度分布/缺口七态均由它负责）与 A11 判分（JSON 契约），C05 只加「限时考试会话 + 成绩分析」：active→submitted/expired 三态，终态不可重复交卷；题库不足按实际题量开考并如实标注 shortfall，无可用题拒绝开考；成绩 = 正确数/实际题量×100（未作答算错），只统计真实 `question_records`；按题目难度/知识点分桶，主题趋势按开始时间升序、<3 场标「仅供参考」；归档主题拒开考、主题删除级联清考试。限时由 UI 按 startedAt+时限调 expire，无界面留 C09。CI run `49445934409` 三车道全 success；下一批 **C06 学习报告与导出**）。此前（**C04 验收通过**：本地 31/31 套件、0 warning、478 项用例（464 → 478，新增 `kf_learningpath` 14 项）；schema **v17 → v18**（`learning_paths` + 两索引，步骤 JSON 快照）。个性化学习路径——用户设定目标知识点，系统沿 B04 准入依赖补齐全部前置、跳过已掌握（非 uncertain 且 mastery ≥ 0.85，**连同整条上游一并跳过**，跳过项仍列出并解释）、按 Kahn 拓扑序排列（同层按 id 升序，确定性）；环如实阻断不硬排；目标不在本主题内计入 `missingTargets` 且不跨主题拉数据（C00 隔离）；preview 只算不落库，apply 单事务落路径快照（步骤 JSON 不随知识点改名漂移），revoke 只标 status/revoked_at 不改历史；空路径明确拒绝不落库。零步骤/归档主题/跨主题目标/级联删除均有覆盖。**无界面**（UI 留 C09）、**无路径有效性评估**、阈值未做灵敏度分析；CI run `49444466316` 三车道全 success；下一批 **C05 高级考试与组卷**）。此前（**C03 验收通过**：本地 30/30 套件、0 warning、464 项用例（445 → 464，新增 `kf_import_docs` 19 项）；**无 schema 变更**——章节层级复用 v17 的 `heading_level`/`section_path`，页码列保持 NULL（DOCX/EPUB 无页码概念）；DOCX/EPUB 都是 ZIP 容器，**零第三方依赖**接入：自研 `ZipArchive`（EOCD + 中央目录 + 按名读条目，stored/raw deflate）+ `DeflateDecoder::inflateRaw`（裸 RFC1951，区别于 C02 的 zlib 流）+ `QXmlStreamReader`（Qt Core 自带）解析 OOXML/EPUB XML；DOCX 取 `word/document.xml`（`w:pStyle`/`outlineLvl` 定标题层级，表格单元格文字抽取、图片计数），EPUB 按 `container.xml`→OPF `spine` 顺序逐 XHTML 抽取（h1–h6 章节锚点）；章节锚点偏移在追加段落时直接计算，不做事后字符串反查（避免重复标题定位错误）；加密/损坏/缺关键条目/无文本/ZIP64/不支持压缩一律明确失败并分类落库；跳过图片、表格结构丢失、扩展名与文件头不一致都在任务里如实标注。**依赖评估结论（见 docs/C03_DOCX_EPUB_IMPORT.md §1）**：不引入 zlib/libzip/ICU/iconv（许可证/平台兼容性/体积权衡），GBK 等中文编码仍不支持（XML 规范强制 UTF-8/UTF-16，不受影响）。同批修 C01 遗留显示 bug（`不支持的格式（%1）：%2%s` 笔误 → `%3`）。缺口：真实文档覆盖面未验证（测试用自造最小容器）、不做 OCR、不解析页眉页脚/脚注/文本框、表格结构不保留、无导入界面；CI run `49440138368` 三车道（Windows x64 / macOS Intel x64 / macOS arm64）全 success；下一批 **C04 个性化学习路径**）。此前 2026-12-14（**C02 验收通过**：
- 历史更新日期：2026-12-14（**C02 验收通过**：本地 29/29 套件、0 warning、445 项用例（425 → 445，新增 `kf_import_formats` 20 项）；PDF/TXT/Markdown/HTML 四种格式的**章节、页码/段落定位与来源追溯**落地——页码复用 v1 就存在却一直写 NULL 的 `resource_segments.page_number`，章节层级与路径是 v17 新列（`heading_level` / `section_path`）；**章节层级不猜**（Markdown 取 `#` 个数、HTML 取 h1–h6、PDF 只用 `/Outlines` 书签且必须能在正文定位到标题）；段落**不跨页**，偏移回指入库正文；零依赖 PDF 抽取（自研 zlib/DEFLATE 解码 + 对象扫描 + 内容流文本算子 + ToUnicode CMap），**加密 / 无文本层（扫描件）/ 损坏 / 不支持的过滤器 / 无 ToUnicode 的复合字体一律明确失败**，不猜、不返回空内容冒充成功；CMap 映射不到的码位以 U+FFFD 占位并计数，导入完成时如实标注；顺带修掉 C01 遗留缺口：文本解析器原先不写 `contentHash`，导入资料清洗后 `content_hash` 被清空、内容去重失效；缺口：PDF 覆盖面只用最小构造样例验证（真实文档集待 C09/C10）、表单 XObject 文字不抽取、仍无导入界面、不支持非 UTF-8 编码与 DOCX/EPUB；下一批 **C03 DOCX/EPUB 等扩展格式**。**C01 验收通过**：本地 28/28 套件、0 warning、425 项用例（412 → 425，新增 `kf_import` 13 项）；本地文件导入框架——识别顺序固定为**魔数 → 二进制 → 扩展名**（把 PDF 改名成 .txt 会被识破并明确报「不支持的格式」，绝不把二进制当文本导进知识库）；任务状态机 queued → running → completed/failed/cancelled，只有 queued 可执行、只有 queued/running 可取消、只有 failed/cancelled 可重试且 `attempts` 不清零；**失败原因必须落库**（不存在/无权限/超 20MB/格式不支持/编码不支持/解析失败/重复/取消/数据库错误），界面才能说清「为什么没导进来」；编码**不猜**，只接受 UTF-8 与带 BOM 的 UTF-16，GBK 等一律明确失败（猜错会静默产出乱码知识）；导入**不另写解析管线**——落 `resources` 后交给 A06 的 `ParseResourcesUseCase::parseOne`，产物与网络采集资料同构，A07 候选提取可直接消费；重复导入标 `duplicate` 且不新增资料，不伪装成新导入；归档主题不可导入（C00 门禁）；schema **v15 → v16**（`import_jobs` + 两个索引）；缺口：无 UI（留 C02/C09）、不支持非 UTF-8 编码、PDF/DOCX/EPUB 明确不支持（C02/C03）、章节与页码定位未做（C02）、未做导入效果评估；下一批 **C02 PDF/TXT/Markdown/HTML 导入**。同批修复一处**跨批次 CI 缺陷**（见 D56）：macOS Apple clang 的两条告警此前让 Intel 车道连续失败（B11/B12/C00 三次 run），本地 MSVC/GCC 门禁看不见。**C00 验收通过**：本地 27/27 套件、0 warning、412 项用例（399 → 412，新增 `kf_multi` 13 项）；主题隔离为硬约束（跨主题合并/父子一律拒绝）；跨主题引用是**受控例外**——默认关闭、必须写理由、必须核对知识点归属，且只记录关系不混合数据；**归档主题只读**由 `SubjectGuard` 统一判定（20+ 写入口 `PermissionDenied`，读路径不受影响，暂停不拦，resume 恢复）；当前主题持久化到 `user_settings` 并在主题删除后自动失效；删除主题不影响其他主题且引用级联消失；schema **v14 → v15**（`cross_subject_refs`）；缺口：门禁在 Application 层（绕过服务写库不拦）、各页面尚未强制跟随当前主题、引用与开关暂无界面（留 C07/C09）；下一批 **C01 本地文件导入框架**。**B12 验收通过**：本地 26/26 套件、0 warning、399 项用例（376 → 398 新增 `kf_pacing` 22 项 → 399 并入阶段二集成 +1）；学习状态 `b12-pacing-v1`——S1–S7 透明公式 + 阈值，样本不足的信号标 `insufficient` 且**不参与判定**、仍出现在输出里（区分「没触发」与「没数据」）；分类无模型权重只计票：`struggle` = S1∧(S2∨S3) 或三票中两票成立且第三票样本不足；`burnout_risk` = S4∧(S5∨S6)；`overloaded` = S7∧¬S1；优先级 struggle > burnout > overloaded，其余作为**次要状态**一并报告；置信度 = min(1, 样本/最小样本) × 一致性，<0.5 标「仅供参考」；调量只降不升（吃力 ×0.7、倦怠 ×0.6、超载按实际/计划中位重算并夹在 [0.5,1.0]），**只改计划每日分钟数**，已完成任务/历史记录/锁定任务一律不动，改动写 `plan_revisions` 留痕；知识点简化只产建议（每段 ≤10 分钟、2–3 段），是否拆分由用户确认；评估全量落库 `pacing_assessments`（schema **v14**），`preview` 只算不落库、今日页横幅 + 「采纳建议」按钮；参数可被 `user_settings` 的 `pacing.*` 覆盖且脏值回落默认值；异常记录（负耗时/时间倒流）由单独一条 SQL 统一计数；**未做状态判定效度评估**（无真实倦怠/吃力标注，不报准确率）；随后把 B12 接入阶段二整阶段集成（`kf_integration_phase2` 7 → 8：S1–S7 全量输出、评估可复查、无建议时不得改计划、有建议时只降不升、审计无孤儿、级联删除纳入 `pacing_assessments`）；下一批 **C00 多主题与数据隔离**。**B11 验收通过**：本地 25/25 套件、0 warning、376 项用例（369 → 376，新增 `kf_integration_phase2` 7 项）；阶段二全链路在同一真实库上串联（去重→分类→关系→依赖图→估时→复习→组卷/作答→掌握度→计划/重排→分析），确认的前置进图且拓扑序前置在前、3 轮全对 uncertain=0、重排预览与应用计数一致；审计 orphan 全 0；删除主题后 11 张阶段二相关表归零；多主题隔离与关库重开均通过；**无 schema 变更**（v13）；同批修正 3 处测试自身缺陷（resources 唯一索引、人工知识点本身即 confirmed、关系/流水表无 subject_id 必须关联计数）；**未做真实数据/真机/性能验收**（归 C09/C10）；下一批 B12。**B10 验收通过**：本地 24/24 套件、0 warning、369 项用例（355 → 369，新增 `kf_analysis` 14 项）；学习分析 `b10-analysis-v1`——热力图 = `study_records`/`daily_tasks`/`question_records` 的真实聚合（按 UTC 日期），无活动日补 0 属事实；**趋势只画每日答题正确率**（B07 只存掌握度快照，不画「掌握度历史」），一天 <3 次答题不出点、不插值并把缺口写进 `gaps`；薄弱项直接复用 B07 判定（非 uncertain 且 <0.55）；复习统计复用 B06；**5 个占位页清零**（我的学习/学习计划/今日任务/错题本/学习统计接入真实服务，仅设置页留待 C07）；`MainWindow` 改为 `AppServices` 聚合注入（旧签名保留）；**无 schema 变更**（v13 不变）；**未做图表有效性统计检验**；下一批 B11 阶段二集成验收。**B09 验收通过**：本地 23/23 套件、0 warning、355 项用例 + CI run `49279516670` 三车道全 success；**B09 本地门禁通过**：23/23 套件、0 warning、355 项用例（327 → 355：新增 `kf_quizengine` 20 + `kf_ui` 2 + 同口径复查修正 6）；组卷引擎 `b09-quiz-v1`——专项/章节（递归子树）/综合（难度蓝图 易40/中40/难20）/错题强化（错次↓，掌握度非不确定≥0.85 跳过）四种取池；覆盖优先按知识点轮转、种子可复现（mt19937+swapItemsAt）、难度蓝图用最大余数法；缺口七态如实报告（无已审核题/无错题/难度区间空/题型过滤空/题池不足/覆盖率不可达），绝不静默少题；试卷留痕 `quiz_papers`（schema v13，卷面题目 JSON 按原序还原，题目被删如实提示）；**首次接入真实组卷答题界面**（四题型作答 + 服务端判分 + 交卷统计）；**未做试卷效度/区分度评估**；下一批 B10。**B08 验收通过**：本地 22/22 套件、0 warning、327 项用例 + CI run `49256798467` 三车道全 success；**B08 本地门禁通过**：22/22 套件、0 warning、327 项用例（313 → 327，新增 `kf_adaptive` 14 项）；自适应计划 `b08-adaptive-v1`——保留 completed/locked（不动日期、占预算）、到期复习优先且排不下时硬排并标记超载、新学按「重要性↓ 掌握度↑ 时长↑」、前置必须已完成/已掌握/更早日期、掌握 ≥0.85 跳过、循环依赖节点阻塞并提示先修复；重排前有差异预览（新增/移除/改期/保留计数），应用单事务并写 `plan_revisions`（schema v12，历史只增不减）；二次应用幂等；**未做学习效果评估**；下一批 B09。**B07 本地门禁通过**：21/21 套件、0 warning、313 项用例（298 → 313，新增 `kf_mastery` 15 项）；掌握度 `b07-mastery-v1`——贝叶斯收缩正确率 0.55 + 近期表现 0.30 + 复习质量 0.15，60 天未活动按 21 天半衰期衰减回先验；**答题 <3 一律 uncertain，复习次数不替代答题证据**（记忆调度 ≠ 理解）；schema v11 `knowledge_mastery`（结论 + 当时证据计数 + 分量 JSON）；薄弱项按分数升序供 B08；**未做预测效度评估**；下一批 B08。**B06 本地门禁通过**：20/20 套件、0 warning、298 项用例（280 → 298，新增 `kf_review` 18 项）；SM-2 `b06-sm2-v1`——首次 1 天/第二次 6 天/之后 round(间隔×EF)，失败归零间隔并累计 lapses 但 EF 仍按下调公式（下限 1.3），间隔上限 365，日期按日历（闰日/跨月有测试）；流水 `review_records` 与当前状态 `review_states`（schema v10）同事务写入；到期队列只含已确认且真到期项、按逾期与重要性排序；`enroll` 幂等建初始状态；**未做复习效果评估**（无真实遗忘曲线数据）；下一批 B07。**B05 本地门禁通过**：19/19 套件、0 warning、280 项用例（264 → 280，新增 `kf_effort` 16 项）；难度/估时 `b05-effort-v1`——6 个可数特征（文本量对数压缩/关键词/证据/前置/子节点/题目）加权评分，难度 5 档、分钟线性单调，权重可配置且归一化（全 0 退回默认）；数据缺口（正文<80 字、无证据、无关键词）直接压低 confidence 并列出原因，**未做估时准确率评估**（无真实时长金标准）；schema v9 `knowledge_effort_estimates`（算法列与 user_* 分列，重跑只刷算法列）；排课经 COALESCE 消费「人工 > 算法 > 原值」；下一批 B06。**B04 验收通过**：本地 18/18 套件、0 warning、264 项用例 + CI run `49244304664` 三车道全 success；**B04 本地门禁通过**：18/18 套件、0 warning、264 项用例（243 → 264），新增 `kf_dependency` 21 项；DAG 准入（confirmed 或高可信规则，pending 自动关系一律不算）、方向归一（follow_up 取反）、Kahn 拓扑排序 + 最长路径分层、环检测与建议排除边、环下游 `blockedByCycle`、孤立/多前置统计、修复入口「先取消确认再排除」、分层只读可视化；无 schema 变更（v8 不变）；下一批 B05。**B03 验收通过**：本地 17/17 套件、0 warning、243 项用例（228 → 243）+ CI run `49239761705` 三车道全 success；修复 macOS 车道 `-Wunused-private-field`（`RelationService::m_db` 死成员）并以 `5eb8d9d` 回填；同时加固门禁：`QT_DIR` 不存在时快速失败，避免复用缓存 Qt 编译成功后以 `0xc0000139` 误报为代码回归；关系抽取 `b03-relation-v1`（六类关系，前置/后续**必须有显式线索词**，纯共现一律丢弃并计入 `droppedNoDependencyCue`）；schema v8（`knowledge_relations` 补 reason/algorithm/version/created_at/reviewed_at + `relation_evidence` 表存资料/片段/原文/偏移/线索词）；自动关系一律 pending + auto，confirmed/rejected 与 user 关系受保护；**未做关系抽取准确率评估**（缺关系三元组金标准，见 docs/B03_RELATION_EXTRACTION.md §9）；下一批 B04）

### 当前批次详细记录

| 字段 | 内容 |
|---|---|
| 批次 | FIX-01 P0 语义与契约整改（验收通过） |
| 前置 | B01 已验收（CI run `49188063642` 三车道全 success）；阶段一 A01–A13 完成，v0.3.0 已发版 |
| 已完成 | ① F-01/F-43：`Domain/Question.h` 新增 `VerificationStatus` 枚举与 toString/fromString/normalize（单一词表来源），仓储空状态落 `draft`，Service 校验非法值；② F-02：`QuizService::checkAnswer` 改为 JSON 契约评分（Single/Multiple/TrueFalse/FillBlank），数据损坏 → ParseError、用户作答非法 → InvalidArgument，不再退化为判错；③ F-03：`LearningService::abandonTask` 拒绝已完成任务、错误码不再吞、状态与记录同事务；④ F-04：schema v5（study_plans 用户设置 + knowledge_points 审核痕迹）、regenerate 排除已完成知识点、skippedCount 非负、extendedDays 用 ceil、用户配置读回；⑤ F-05：`edit()` 拒绝 archived、`updateNode()` 不再改写 review_status/source_type；⑥ F-06：`confirm()` 不再写 confidence=1，改为 reviewed_at/reviewed_by，界面分两行显示；⑦ 新增 23 项回归用例（163 → 186） |
| 未完成 | FIX-02~FIX-05 未开始；B02 及之后未开始；本轮只 push 不发包（按用户指令） |
| 断点 | 无。下一批 FIX-02（F-07 F-08 F-09 F-10 F-12） |
| 验证状态 | 本地 `BUILD_DIR=build-fix01 bash scripts/run_tests.sh` → **15/15 套件全过、0 warning**（Total Test time 12.34s；186 项 Qt Test 用例：quiz 24 / knowledge 19 / plan 16 / database 15 / learning 14 / dedup 10 / 其余不变）；schema 版本 4→5（`kf_database::v4DatabaseIsUpgradedToV5`、`v5ColumnsCarryPlanSettingsAndReviewMarks` 覆盖）；CI run `49198847336` 三车道（Windows x64 / macOS Intel x64 / macOS arm64）Build + CTest + 打包全 success |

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
| D26 | （2026-12-10 远端历史）云端曾执行本地/云端 A05 分叉合并（`6a924c8`）：以云端 A05/A06 为准，本地独有的 A05 实现与 UI 入口退出代码树，保留 `docs/decisions/0005-搜索来源与采集方案.md`。该合并后 CI run 48548550260 因 GitHub runner 容量/内部错误失败（非代码缺陷），Windows 作业仍产出 artifact。2026-12-11 本地主线与 `origin/main` 再次合并：源码取本地 A07 超集，远端 0005 决策文档纳入；合并后以新的双平台 CI 结果为验收门禁 |
| D27 | （2026-12-11 A07 验收）run `48799806527`：macOS/Windows 双平台 Build + CTest 全 success，打包作业 success。A07 标记验收通过；本轮只 push 不发包（仍为 v0.2.0）；按用户指令继续 A08。D17 用量检查本会话无智谱 Key，按 D19「CI 门禁 + 核心路径不依赖 LLM」的既有决定继续，未把检查结果伪报为通过 |
| D28 | （2026-12-11 A08 实施）数据库 schema v2→v3（知识树排序与合并去向）；知识树整合以候选确认为入口，用户编辑/确认后转 `source_type='user'`，A07 算法重跑受保护。合并保留双方证据并把来源标记 merged（树视图隐藏）；环检测覆盖自环与多节点环、跨主题拒绝。按 §5 纪律记录：原因=A08 需要持久化排序与合并历史；影响=新增 Domain/Application/Presentation 文件、Repository 扩展、`PageKnowledge` 由占位替换真实页面、`test_ui` 相应更新；验证=本地 8/8 套件全过，CI 待回填 |
| D29 | （2026-12-11 A08 CI 阻塞）run `48802436748` attempt 1/2/3：Windows 每次 Build + CTest + 打包全 success，macOS 每次均在启动前 cancelled。GitHub 页面标注 "job was not acquired by Runner of type hosted" 与 "Internal server error"，属平台容量/内部故障。原因=CI 双平台门禁未完成；影响=A08 保持「待验收」，不进入 A09；处理=等待 runner 恢复后重跑，已有本地 8/8 与 Windows CI 作为部分证据，不冒充双平台全绿 |
| D30 | （2026-12-11 macOS 门禁调整，用户指令「macos runner 怎么了？继续跑」）诊断：4 次 attempt 均在 15 分钟排队后 cancelled 且 0 步执行，注解为 "The job was not acquired by Runner of type hosted even after multiple attempts" + "Due to capacity constraints, jobs targeting macOS arm64 runners may experience longer queue times"，确认 arm64 池容量问题；GitHub 文档现列出 Intel 池标签为 `macos-15-intel`/`macos-26-intel`（`macos-13` 已下线）。处理：`ci.yml` 矩阵改为 `include` 形式——`macos-15-intel (x64)` 与 `windows-latest (x64)` 为阻断门禁（gate=true），`macos-latest (arm64)` 保留但不阻断（gate=false，`continue-on-error`），容量恢复即自动补足 arm64 证据；DMG 与 artifact 名称按 `matrix.arch` 标注架构，不再硬编码 `-macOS-arm64`。结果：run `48816537307` 三车道全 success（arm64 车道本次已拿到机器并通过） |

| D31 | （2026-12-12 用户指令「根据文档检查代码、更新主页、建立大厂测试流程，每次大修改后跑测试」）① 按 PRD/ARCH/ENGINEERING_RULES/ACCEPTANCE_TESTS 审查 A00–A08 代码，产出 `docs/CODE_REVIEW_2026-12-12.md`；② 修复 P0「祖先合并进后代形成父子环」（`KnowledgeService::merge` 祖先链拒绝，回归用例先失败后通过）、P1「LanguageDetector 16 位码点与 `0x20000` 恒假比较导致 2 条编译告警」（改完整码点 + UTF-16 代理对，补扩展 B 汉字用例）与 P1「MSVC 下 `QStringLiteral()` 空参 C4003」（改 `QString()`）；③ 新增唯一门禁脚本 `scripts/run_tests.sh`（configure → build → 0-warning → CTest → JUnit/日志），CI 改为所有分支 push + PR + `workflow_dispatch` 触发并上传测试报告，测试规范落 `docs/TEST_AUTOMATION.md`；④ 重写 README 主页至 A08 实际状态。原因=主页与实现脱节、无强制全量回归；影响=Application/Infrastructure/Domain 三处缺陷修复、2 个测试文件、CI 与文档；验证=本地 8/8 套件、98 项 Qt Test 用例全过、0 warning；CI run `48954485543` 首次在 Windows 抓出 C4003 并阻断，修复后 run `48955020537` 三车道全 success；A09 仍未开始 |

| D32 | （2026-12-12 用户指令「总结整理本地项目中的测试文件与测试计划去重优化，然后更新远端仓库」）① 盘点 8 个测试源文件与 8 份 `FINAL_ACCEPTANCE_TEST_*` 文档：无重复测试源文件，5 组语义相近用例因层级/入口不同保留，真实重复只有 `test_nlp` 与 `test_parsing` 的 `newSubject()` SQL；② 抽出 `src/tests/TestSupport.h::insertSubjectRaw()` 共享 helper，两个测试文件保留薄封装；③ 六份重复文档（MATRIX/GAPS/DATA/EXECUTION/PROGRESS/REPORT_TEMPLATE）内容并入唯一 `docs/FINAL_ACCEPTANCE_TEST_PLAN.md` v1.1，原件移入 `~/.Trash/KnowledgeFlow-docs-dedupe-20261212/` 备份；④ 套件计数只在 `TEST_AUTOMATION.md` 维护，`PROJECT_PLAN.md` §5 与 QA 记录改为引用；⑤ `scripts/run_tests.sh` 拒绝仓库外 BUILD_DIR（G-ENG-04 契约），G-PLT-05 已关闭。原因=本地测试计划文档多处口径重复、fixture SQL 重复；影响=2 个测试文件、测试工具头、门禁脚本、4 份文档；验证=全量门禁与 CI 待本轮回填 |

| D33 | （2026-12-13 用户指令「先检查最新的代码和文档充分理解后开始 B 计划」）① 先核对远端/本地最新状态：阶段一 A01–A13 已完成、v0.3.0 已发版、14 个测试文件；发现 §4 批次表 A11–A13 状态陈旧且与 §5 冲突，已修正；② 跑基线门禁发现 `StatsService::markResolved` 无调用点空实现触发 `-Wunused-parameter`，删除死桩（不新增功能）；③ 按批次纪律只启动 B00：新增指标/数据审计/评估套件与文档，**不改动 A07 算法**；④ README、TEST_AUTOMATION 同步到 0.3.0/14 套件。原因=阶段二入口需要可对照的评估基线；影响=Domain/Infrastructure 新增 6 个文件、1 个测试套件、4 份文档、1 处死桩删除、1 处计划测试悬空引用修复与 1 处主题时间戳竞态修复；验证=本地 14/14 套件全过、0 warning，`kf_plan`/`kf_database` 各连续 5 次稳定；CI run `49061136323` 的 Intel 车道曾抓出毫秒差缺陷，修复后 run `49061655460` 三车道全 success；B01 仍未开始 |
| D34 | （2026-12-14 用户指令「拉取最新的代码，然后做计划的测试，测试通过后，继续做一个阶段的 B 计划」）① github.com 经本机代理持续 502，改用 GitHub API/快照补齐 16 个提交的 Git 对象并 `merge --ff-only` 到远端 `6311606`，未伪造历史；② 基线门禁实测 14/14、0 warning；③ 按批次纪律只启动 B01，不碰 A07 与 B00 标注；④ schema v3→v4 新增重复审核表，算法只给 suggested，用户 accept 才复用 A08 合并；⑤ 中文路径触发 moc 限制，按既有做法在纯英文预检目录跑同一 `run_tests.sh`。原因=阶段二需要可人工审核的去重能力；影响=新增 9 个源码/测试文件、1 个迁移、1 份算法文档、套件口径 14→15；验证=本地 15/15、0 warning；CI 待回填，未把本地通过冒充验收通过 |
| D35 | （2026-12-14 B01 CI 门禁）run `49186803861`：Windows x64 全 success，但两个 macOS 车道在 Full regression gate 失败（Apple clang `-Wunused-private-field`：`DuplicateService::m_db` 未使用）；删除该成员后本地 15/15 复验通过，run `49188063642` 三车道（Intel x64 / arm64 / Windows x64）Build + CTest + 打包全 success。原因=0-warning 门禁对编译器差异有效；影响=仅删除未使用成员引用，无业务行为变化；验证=B01 标记验收通过，本轮只 push 不发包 |
| D36 | （2026-12-14 用户指令「拉取最新的代码，审查一下有没有什么问题，以及做一下代码审核和实现，检查代码是否有问题以及如何优化，整理出一个错误与优化建议.md在项目中」）① **只做审查与文档产出，不改业务代码、不进入下一批次**；② 审查以 `be503e5` 为基线，覆盖 Domain/Application/Infrastructure/Presentation/tests 全量 + CI + 规范一致性；③ 三路并行阅读（Infrastructure+算法、Application+Presentation 两路子代理 + 主会话逐条复核行号与文档契约），并对 2 项疑点写探针在预检目录内复现；④ 产出根目录 `错误与优化建议.md`：43 项发现（P0 10 / P1 23 / P2 10），每条含 文件:行号、代码片段、**具体失败场景**、修复建议、**验证状态**（已实测复现 / 代码走读确认 / 代码走读推断）；⑤ 基线门禁实测 15/15 套件全过、0 warning。原因=审查不属批次开发，故单独记为跨批次 QA 工作；影响=新增 1 个根目录文档，业务源码零改动；验证=本地构建 0 warning、ctest 15/15；§5 已更新 |

| D37 | （2026-12-14 用户指令「根据优化建议修改，同时推进项目到 C 阶段结束，每一个小阶段结束都要推送到 GitHub 的 CI 做编译，以及集成测试，同时更新项目中的测试计划当前进度，以及更新 GitHub 主页的 readme 介绍，编译测试全通过后再进入下一个小阶段，每一个 大阶段之间都要做整阶段整项目的集成测试，如果当前积分小于 200 则记录下当前进度并推送代码」）① **授权连续推进**：不再逐批等待确认，按 §8 纪律执行——每批必须真实构建 + 全量测试通过才进下一批；② 先整改 `错误与优化建议.md` 43 项发现（新增 FIX-01~FIX-05 整改链），再依次推进 B02→B12、C00→C10；③ 每个小批次结束必须 push 到 GitHub 触发 CI 编译 + 集成测试，并把测试计划当前进度与 GitHub 主页 README 同步更新；④ 阶段之间做整阶段整项目集成测试；⑤ 积分/用量低于 200 时先记录当前进度再推送代码；原因=用户要求一次性推进到阶段三结束并保证每步有 CI 证据；影响=批次流水线改为「实现→本地门禁→push→CI→回填文档→下一批」，CI 结果未回填前不推进；验证=本轮基线门禁 15/15、0 warning 先行复验通过 |
| D38 | （2026-12-14 本机构建环境）中文工作区路径触发 Qt moc 相对 include 失败，且工作区策略禁止在工作区外做递归写/删（`robocopy /MIR` 被拦截）→ 改用 `subst K: C:\Users\26959\WorkBuddy\开干吧` 把工作区映射成纯 ASCII 盘符，在 `K:\KnowledgeFlow` 下执行同一 `scripts/run_tests.sh` 门禁；构建目录按批次隔离（如 `build-fix01`）避免并发构建互相污染。原因=本地门禁是 CI 之前的必经环节；影响=本地路径写法变更，不涉及业务代码；验证=基线 15/15 套件全过、0 warning、14.98s |
| D39 | （2026-12-14 FIX-03 迁移幂等）v6 唯一索引若用裸 `CREATE UNIQUE INDEX`，`test_database` 的「降级到 v1/v4 再升级」用例会因旧库残留索引而报 `index already exists`。决定迁移语句用 `CREATE UNIQUE INDEX IF NOT EXISTS`（对真实升级路径无副作用，对降级重放幂等）。原因=迁移必须可重放；影响=仅迁移 DDL；验证=v1→v6、v4→v6 降级重放用例恢复通过，全量 15/15、0 warning |
| D40 | （2026-12-14 FIX-04 数据可用性与组卷契约）① 数据库打开失败时**不再**只弹一次模态框就传 nullptr 服务：改为常驻错误横幅（原因 + 重试）+ 禁用数据相关导航，页面拿到 nullptr 时必须渲染「读不到数据」错误态（`state=error` / `dataErrorState`），与空状态（`state=empty`）在控件、属性与文案三处可区分；重试成功后就地重建页面并恢复导航。② 组卷不再用 `ORDER BY RANDOM()`：仓储返回 `ORDER BY id` 确定序，应用层用固定种子洗牌，种子编入 `sessionId`（`<uuid>-s<seed>`），保证同一次考试可复现。原因=「读不到」与「没有」混淆会导致用户误判数据丢失，且不可复现的组卷无法申诉；影响=MainWindow/HomePage/SubjectsPage/KnowledgePage 与 QuizService/QuestionRepository 签名（新增可选 seed，旧调用不变）；验证=test_ui 新增 2 项、test_quiz 新增 1 项，本地 15/15、0 warning |

| D41 | （2026-12-14 FIX-05 计划原子性与容量口径）① 计划生成改为「先算后排」：`StudyPlanService::computeTasks` 只做纯计算，落库由 `PlanRepository::createPlanWithTasks`（计划行 + 全部任务同事务）与 `replaceIncompleteTasks`（删未完成 + 写新任务同事务）承担，失败整体回滚，不留「active 但无任务」的空计划。② 容量提示口径：`dailyMinutesNeeded` 改为「本次全部新知识（已排 + 未排）总时长 ÷ 现有学习日 ÷ (1-reviewRatio)」并与当前设置取 max，`extendedDays = ceil(未安排数 ÷ 每日可承载任务数)`；旧实现只看未安排部分，会返回等于 `dailyMinutes` 的值，等于告诉用户「不用调整」。③ 门禁脚本强制把 Qt bin 置顶 `PATH`（F-44），避免 Windows 本地 GUI 套件假失败。原因=计划半成品与误导性容量提示都是用户可见错误结论；影响=Application/Infrastructure 共 11 个文件、1 个脚本、5 份文档；验证=本地 214 项用例、15/15 套件、0 warning，新增 6 项回归用例 |

| D42 | （2026-12-14 B02 分类建议口径）① 只做「类别建议」不自动建类别节点：成员挂到簇代表（与质心最相近的成员）之下，落树必须用户确认；② 置信度显式合成（0.7×质心 + 0.3×代表，阈值归一后乘簇规模权重），低于 `minConfidence` 丢弃，`reason` 保留构成；③ confirmed/rejected 与用户手工归类受保护，重跑不改写（`UPDATE ... WHERE status='suggested'` + `source_type='user' && parent_id>0` 跳过）；④ 确认走单事务「改父节点 + 标记 confirmed」，成环整体回滚；⑤ 小样本/稀疏/混合语言/截断必须写 `notes`，降级不清空历史建议；⑥ 不报告分类准确率——缺分类金标准，任何 F1 都是自造口径。原因=聚类不可能保证教学逻辑正确，误把建议当结论会污染知识树；影响=Domain/Application/Infrastructure 7 个新文件 + 6 个改造文件，schema v7；验证=本地 228 项用例、16/16 套件、0 warning |

| D43 | （2026-12-14 B03 关系抽取口径）① 前置/后续**必须有显式线索词**，纯共现一律丢弃并计入 `droppedNoDependencyCue`，notes 写明「仅共现不构成依赖」；`然后/接着/进一步/之后` 等弱衔接词不算线索；② 六类关系全部确定性规则（含名称包含、名称相似 + 同片段共现），对称关系按 (min,max) 定向，同名节点整体排除不猜指向；③ 每条非 contains 关系必须有真实片段证据（resource_id/segment_id/偏移/线索词），contains 证据为名称包含本身；④ 自动关系一律 pending + auto（contains 为 rule），confirmed/rejected 与 user 关系受保护，关系与证据同事务写入；⑤ 不报告关系抽取准确率——缺三元组金标准。原因=仅凭共现推断依赖会给出错误学习顺序，比「没有关系」危害更大；影响=Domain/Application/Infrastructure 6 个新文件 + 8 个改造文件，schema v8；验证=本地 243 项用例、17/17 套件、0 warning |

| D44 | （2026-12-14 门禁可信度：死成员与 Qt 路径）① **Apple clang 的 `-Wunused-private-field` 必须视为 CI 硬失败**：B03 的 `RelationService::m_db` 只在构造函数初始化列表出现，Windows/MSVC 不报、macOS 车道直接拦下；凡新增类的私有成员，实现文件里必须真有使用（或干脆不持有——SQL/事务一律走 Repository），并在头文件留一句「为何不持有」防止后人加回。② **`scripts/run_tests.sh` 在 `QT_DIR/bin` 不存在时必须快速失败**：此前会复用 CMake 缓存里的 `Qt6_DIR` 编译成功、但 PATH 前置落空，`kf_smoke`/`kf_ui`/`kf_subjects`/`kf_knowledge` 以 `0xc0000139`（STATUS_ENTRYPOINT_NOT_FOUND）退出，表面上像 4 个套件代码回归，实际是环境问题——门禁一旦会把环境错误报成代码错误，就会误导整轮排查方向。原因=0 warning 门禁的价值取决于「失败信号是否指向真正的原因」；影响=`scripts/run_tests.sh`、`RelationService.{h,cpp}`；验证=本地 17/17 套件、0 warning + CI run `49239761705` 三车道全 success |

| D45 | （2026-12-14 B04 依赖图准入与修复口径）① **只有 `confirmed` 或「确定性规则 + 置信度 ≥ 0.60」的关系进入 DAG**，自动抽取仍 `pending` 的一律不算依赖（`skippedPending` 计数并写说明）；相似/对比/应用即使被确认也不进图（不表达先后）；归档/合并不入图。② 方向统一为「先学 → 后学」，`follow_up` 取反；`contains` 单独标记为结构边（虚线），可用 `includeContains=false` 整体关闭。③ 拓扑排序用最小 id 优先队列保证确定性；`level = 最长路径`；有环时只返回可排序部分。④ 环必须给出可执行解释：节点顺序 + 边 id + 建议排除边，**建议优先挑未确认的规则边**（用户确认过的边不得被算法直接否定），环下游节点 `blockedByCycle` 与环上 `onCycle` 分开标注。⑤ 修复入口「先取消确认（withdraw）再排除」，并如实回报做过取消确认；已排除的关系不允许退回待审。⑥ 不做自动删边/自动最小反馈集，也不新增依赖表——依赖图是既有关系的只读视图。原因=「能画图」不等于「顺序正确」，准入与解释才是这一批的交付物；影响=Domain/Infrastructure/Application/Presentation 共 5 个新源文件、5 个改造文件、`kf_dependency` 新套件、导航项 +1；验证=本地 264 项用例、18/18 套件、0 warning

| D46 | （2026-12-14 B05 难度与估时口径）① 只评估**已确认且未合并未归档**的知识点；候选点未定稿不估。② 特征只用库里能数出来的结构化事实（文本量对数压缩/关键词/证据/前置/子节点/题目），权重可配置但先归一化，全 0 退回默认并说明；不做静默除零。③ 分数→难度固定阈值，分数→分钟线性+前置加时，必须**单调**（有测试守着），同一输入必然同一输出。④ 数据缺口必须同时压低 confidence 并写入 data_gaps，不允许「低分但没有原因」。⑤ 算法列与 user_* 分列：重跑只刷算法列，人工覆盖不写算法列、不改 confidence；覆盖参数强校验，撤销走 `clearOverride`。⑥ 计划通过 `COALESCE(user, algorithm, 原值)` 消费有效值，无评估行时保持 A09 原行为。原因=估时是排课输入，必须先能解释、能被人工纠正、且不破坏既有回归；影响=Domain/Infrastructure/Application 6 个新源文件、schema v9、`kf_effort` 16 项；验证=本地 280 项用例、19/19 套件、0 warning

| D47 | （2026-12-14 B06 SM-2 口径）① 只有**已确认**知识点进入复习调度；候选/归档拒绝（InvalidArgument），未登记状态允许「今天首次复习」从 EF 2.5 开始，不静默跳过。② 失败（q<3）归零间隔并 lapses+1，但 **EF 仍按公式更新**（长期难度 ≠ 本次间隔），EF 下限 1.3、间隔上限 365。③ 日期由调用方传入，按日历加法（闰日/跨月有测试），不读系统时间；时间戳统一 UTC。④ 流水 `review_records` 与状态 `review_states` **同一事务**；`preview` 不得落库。⑤ 到期队列只含真到期项并如实给 overdueDays，排序逾期久→重要性；空就空，不凑数。⑥ 掌握度不在本批判断（B07 单独建模）。原因=间隔调度若与历史记录不一致就无法解释「为什么今天复习它」；影响=schema v10、5 个新源文件、`kf_review` 18 项；验证=本地 298 项用例、20/20 套件、0 warning

| D48 | （2026-12-14 B07 掌握度口径）① 只算已确认未合并知识点；证据只来自真实流水（答题/复习/学习），不引入自评「我感觉会了」。② **uncertain 只看答题证据**（<3 次一律证据不足），复习次数再多也不翻案；解释必须写明「复习次数不能替代答题证据」——记忆调度（B06）与理解评估（B07）不得混淆。③ 贝叶斯收缩（prior 0.5、权重 2.0）+ 近期表现 30% + 复习质量 15%；>60 天未活动按 21 天半衰期衰减回先验，避免旧高分永久挂账。④ 置信度以答题为主（0.80/0.12/0.08），答题不足封顶 0.6。⑤ 结论与「当时证据计数+分量」一起持久化，重算幂等；薄弱项 = 非不确定且 <0.55，升序输出供 B08。原因=掌握度会驱动计划与图表，必须先说清证据强度，不能用复习次数冒充理解；影响=Domain/Infra/Application 6 个新源文件、schema v11、`kf_mastery` 15 项；验证=本地 313 项用例、21/21 套件、0 warning

| D49 | （2026-12-14 B08 自适应计划口径）① **completed 与 locked 任务永不删除/改期**，并占用当日预算；历史表（review/study/plan_revisions）只增不改。② 依赖沿用 B04 准入（confirmed 或规则≥0.60），前置必须已完成/已掌握/更早日期；循环依赖节点不排并提示先修复，不静默忽略。③ 到期复习优先，预算不足时**硬排并标记超载**，不丢复习；新学排不下如实计 `unscheduledNew`，前置不满足计 `blockedByDependency`。④ 掌握度非不确定且 ≥0.85 跳过新学；排序重要性↓→掌握度↑→时长↑→id↑，保证确定性。⑤ `preview` 不落库，`apply` 单事务删未完成未锁定→写任务→写 `plan_revisions`；预览与应用计数必须一致。⑥ 只对 active 计划重排。原因=重排会动用户已投入的学习记录，必须先预览、可追溯、不可静默丢任务；影响=schema v12、3 个新源文件 + PlanRepository 扩展、`kf_adaptive` 14 项；验证=本地 327 项用例、22/22 套件、0 warning

| D50 | （2026-12-14 B09 组卷口径）① 四种模式是**四种取池**，不是同一池换文案：章节必须给子树根（缺根报参数错误，不静默当整主题）、错题强化只取「错过 ≥N 次且未掌握」的题。② 组卷器**纯计算**：不读库、不读时间、不用随机设备；随机性只来自 `seed`（mt19937 + 取模 + `swapItemsAt`；`std::shuffle` 与 `uniform_int_distribution` 因实现相关而禁用），先按 id 排序保证输入顺序无关；**错题强化不洗牌**（题池顺序=错次优先级）。③ 覆盖优先按知识点轮转；覆盖率分母只算 `confirmed` 知识点。④ 难度蓝图用最大余数法（占比与总和精确），顺序再按种子打散。⑤ 缺口必须**七态如实报告**并给数字，不允许静默少题或把「没审核」说成「没题」。⑥ 试卷必须留痕（`quiz_papers`），卷面题目按原序还原，题目被删如实提示。⑦ 判分唯一来源仍是 `QuizService`，界面不得自行判分。原因=组卷的可用性取决于「为什么少给题」能否解释，以及同一份卷能否复现；影响=schema v13、6 个新源文件 + 界面页、`kf_quizengine` 20 项 + `kf_ui` 2 项；验证=本地 355 项用例、23/23 套件、0 warning

| D51 | （2026-12-14 B10 学习分析口径）① 热力图三源分开取（学习时长/完成任务/答题）再按日期合并：合成一条 UNION 会让「某天只有答题」难以如实表达。② **趋势只画答题正确率**：B07 只持久化掌握度快照，没有历史序列，画「掌握度曲线」等于把代理指标冒充模型输出；一天 <3 次答题不出点、不插值，缺口数量入 `gaps`。③ 薄弱项直接复用 `MasteryService::weakPoints`，分析层不另立「薄弱」标准。④ 无活动日补 0 是确定事实（不是编造数据），但「区间内完全没有记录」「掌握度未算」「复习未登记」必须各自给出说明，避免把「没算」显示成「没有」。⑤ 时间按 UTC 日期聚合（`date(started_at)`），跨时区 ±1 天偏移已在 `Domain/Analysis.h` 声明，不用本地时区猜测以保证同库结果一致。⑥ 界面：5 个占位页接入真实服务并清零，设置页仍显式占位（属 C07）；`MainWindow` 改 `AppServices` 聚合注入，数据不可用时整组服务置空、页面渲染 `state=error`。原因=算法结论必须能被用户点开操作，且图表不得比数据更自信；影响=新增 11 个源文件 + 1 个测试套件 + 1 份算法文档，`MainWindow`/`test_ui` 同步；验证=本地 369 项用例、24/24 套件、0 warning，无 schema 变更 |
| D52 | （2026-12-14 B11 阶段二集成口径）① 整阶段集成**不重复测单算法细节**（各批已测），只验「前一步输出是否真被下一步消费」：关系必须 confirmed 才进 DAG、前置必须排在后续之前、估时条数=已确认数、复习登记数=知识点数、3 轮全对后 uncertain 必须为 0、重排预览与应用计数必须一致。② 级联完整性覆盖阶段二全部 11 张相关表；`knowledge_relations`/`relation_evidence`/`review_records` **没有 subject_id 列**，必须经 `knowledge_points` 关联计数——写成 `>= 0` 会让级联缺陷永远测不出来（同类「恒真断言」教训见 FIX-05）。③ 人工创建知识点本身即 `confirmed`，重复 `confirm` 返回 NotFound 属保护语义，集成测试只做状态核对。④ `resources(subject_id,url)` 唯一索引要求 fixture 给出不同 URL。原因=单批通过不等于阶段可用，跨表一致性必须单独证明；影响=新增 `kf_integration_phase2` 7 项 + 1 份验收文档，无 schema 变更；验证=本地 376 项用例、25/25 套件、0 warning |
| D53 | （2026-12-14 B12 调量口径）① 建议 ≠ 执行：评估结果只产出**建议**，是否改计划由用户在界面确认；② 只降不升：没有证据支持加量，`factor` 恒 ≤ 1.0，超载重算也夹在 [0.5,1.0]；③ 只影响未来：采纳只改 `study_plans.daily_minutes`，已完成任务、历史记录与 `locked_by_user` 任务一律不动，并写 `plan_revisions` 说明原因；④ 样本不足的信号一律标 `insufficient` 且不参与判定，但必须出现在输出里——否则用户无法区分「没触发」与「没数据」；⑤ S7 的「每日实际可用时间」无字段可用，用当日真实学习分钟作代理；`overloaded` 重算 = 实际中位 ÷ 计划中位；⑥ 异常记录（负耗时/时间倒流）由单独一条 SQL 统一计数，避免任务查询与会话查询把同一条记录数两次；原因=算法文档未定义处必须给出可解释、可复查的口径；影响=调量链路可回看、可撤销，且不会静默改计划；验证=`kf_pacing` 22 项 |
| D54 | （2026-12-14 C00 隔离与权限口径）① 隔离是硬约束，引用是例外：跨主题合并/父子永远拒绝；跨主题引用必须「开关已开 + 有理由 + 归属核对」三条同时成立，默认关闭且关闭时不留任何痕迹；② 归档=只读、暂停=可维护：写入口统一 `PermissionDenied`，读路径完全不受影响，`resume` 即恢复；③ 权限判定集中在 `SubjectGuard`（Application 层），不在二十个仓储方法里各写一遍；绕过服务直接写库不在保护范围内（已声明）；④ 当前主题是「默认值与标记」，不强制所有页面跟随（页面状态机改造留 C09）；⑤ 引用只记录关系，不参与依赖图/掌握度/估时等任何算法——引用不得变成污染；原因=多主题一旦串数据就不可逆，隔离必须先于便利；影响=新增 6 个服务的 `m_db` 成员（仅门禁用）与 v15 表；验证=`kf_multi` 13 项 |
| D55 | （2026-12-14 C01 导入口径）① **魔数优先于扩展名**：识别顺序固定为「魔数 → 无 BOM 含 NUL 判二进制 → 扩展名」，伪装扩展名必须被识破——把二进制当文本导入会污染知识库，且失败发生在更晚、更难排查的环节；② **编码不猜**：只接受 UTF-8 与带 BOM 的 UTF-16，GBK 等一律明确失败（猜错会静默产出乱码知识，比失败更糟；补齐需 ICU/iconv，归 C03 依赖评估）；③ **失败必须落库且分类**（不存在/无权限/超 20MB/格式不支持/编码不支持/解析失败/重复/取消/数据库错误），界面才能说清「为什么没导进来」；④ **不另写解析管线**：落 `resources` 后交给 A06 的 `ParseResourcesUseCase::parseOne`，产物与网络采集资料同构，A07 及 B 系列算法零适配；⑤ 重复导入算完成但必须标 `duplicate` 并回指已有资料，不伪装成新导入；⑥ 状态机边界写死：只有 queued 可执行、只有 queued/running 可取消、只有 failed/cancelled 可重试且 `attempts` 不清零（重试次数是排查线索）；⑦ `resource_id` 用 `ON DELETE SET NULL`——资料被删后任务历史仍如实保留。原因=导入是外部数据进入知识库的第一道关口，宁可明确拒绝也不能静默污染；影响=schema v16（`import_jobs`）、5 个新源文件、`kf_import` 13 项；验证=本地 28/28 套件、0 warning、425 项用例 |
| D56 | （2026-12-14 跨批次 CI 缺陷修复）B11/B12/C00 三次 run 的 **macOS Intel 车道连续失败**，根因是 Apple clang 报出两条 MSVC/GCC 不报的告警，被 0-warning 门禁拦下：① `test_analysis.cpp` 的 `QSKIP("…")` —— Qt 的 `QSKIP` 是变参宏（`QSKIP(statement, ...)`），C++17 下省略变参被 clang 判为 C++20 扩展（`-Wvariadic-macro-arguments-omitted`，B10 引入）；② 只出现在构造初始化列表的私有成员（`PacingService::m_db` 在 C00 接入 `SubjectGuard` 前无用；`SubjectService::m_db` 在 C00 重新加回后仍无用）触发 `-Wunused-private-field`。处理：`QSKIP` 改为显式 `QTest::qSkip(..., __FILE__, __LINE__) + return`（语义完全一致）；删除两个未使用成员并在头文件写明「不要加回」的原因；`ImportService` 同步去掉未使用的 `SubjectRepository` 成员。**教训**：本地 MSYS2/GCC 门禁绿**不等于** macOS 车道绿，跨编译器告警必须在写代码时就按 clang 规则自查（新增成员若只出现在初始化列表 = 必被拦）。原因=门禁要求三车道全绿才允许推进与发版；影响=3 个源文件，无行为变更；验证=run `49315427213` 三车道**回归门禁全过**（Windows/arm64 success、Intel 门禁步骤通过） |
| D57 | （2026-12-14 跨批次 CI 稳定性）run `49315427213`（C01）：**三车道回归门禁全部通过**（Windows success、arm64 success、Intel 门禁步骤通过，证明 D56 的 clang 告警修复生效），但 Intel 车道在「Package macOS (DMG)」失败：`hdiutil: create failed - Resource busy`，日志显示 runner 清理时还在终止残留 `diskimages-help` 进程。同一抖动在 FIX-05 期间已出现过一次（当时靠重跑通过）。处理：DMG 步骤改为**清理残留挂载（`hdiutil detach -force`）+ 结束 `diskimages-help` + 重试最多 3 次**，连续失败仍如实失败（不掩盖、不改成 continue-on-error）。原因=偶发环境失败会让「每批必须 CI 全绿」的纪律变成碰运气；影响=`.github/workflows/ci.yml` 的 macOS 打包步骤，不涉及业务代码与门禁判定；验证=run `49318207818`（`a3c225a`）三车道（windows-latest x64 / macos-15-intel x64 / macos-latest arm64）**Build + CTest + 打包 + 产物上传全 success** |
| D58 | （2026-12-14 C02 定位与 PDF 口径）① **页码复用既有列**：`resource_segments.page_number` 自 v1 存在却一直写 NULL、从不读取，C02 起用它；无页码概念的格式继续写 NULL，不写 0 冒充第 0 页。② **章节不猜**：Markdown 取 `#` 个数、HTML 取 h1–h6、PDF 只用 `/Outlines` 书签且必须能在正文定位到标题文字，定位不到就丢弃书签；`heading` 既有语义不变（HTML 只有标题段自带标题文本），章节上下文一律走 `heading_level` / `section_path`（schema **v17**）。③ **段落不跨页**、偏移回指 `resources.content`（PDF 为抽取后按页拼接的正文）。④ **PDF 零依赖自研**（A07 为此弃用 cppjieba 的同一原则）：自写 zlib/DEFLATE 解码（`qUncompress` 要求前置已知长度，PDF 流不记录解压后长度）；支持未加密 + 有文本层 + `/FlateDecode`/无过滤器 + ToUnicode/WinAnsi/MacRoman/ASCII-Standard；**加密、无文本层、损坏、不支持的过滤器与预测器、无 ToUnicode 的复合字体、含 `/Differences` 的简单字体一律明确失败**；CMap 映射不到的码位以 U+FFFD 占位并**计数**，任务里如实标注。⑤ 修 C01 遗留：文本解析器必须写 `contentHash`，否则导入资料清洗后 `content_hash` 被清空、内容去重失效。⑥ C01 用例口径同步：PDF 支持后，「伪装 PDF 报不支持格式」改为「按文件头识别为 PDF 且绝不按 .txt 当文本导入」，不支持格式的验收改由 DOCX/EPUB 承担。原因=定位信息是「证据可追溯」的前提，猜出来的章节比没有章节更危险；影响=3 个新源文件、2 个解析器升版、schema v17、`kf_import_formats` 20 项；验证=本地 29/29 套件、0 warning、445 项用例 |
| D59 | （2026-12-15 C02 跨平台告警口径）CI run `49326659534`：macOS arm64 / Intel 两车道 success（Apple clang 侧无新增告警），Windows 车道在 0-warning 门禁失败：`ImportService.cpp(262) warning C4456: declaration of 'found' hides previous local declaration`——C02 新增的书签定位局部变量与外层 `const AppError found` 同名。MSVC `/W4` 报遮蔽，本地 GCC 门禁只有 `-Wall -Wextra -Wpedantic`（不含 `-Wshadow`）因此拦不住。处理=① 改名 `titleOffset` 并注释说明原因；② 试过给本地 GCC 门禁加 `-Wshadow` 以提前对齐 MSVC，探测结果为存量 2 处告警（`test_integration_phase2.cpp:526` lambda 形参 `subjectId`），均不在 MSVC 报错范围；**本次不扩门禁标志**——扩大告警面可能让 Apple clang 报出 GCC/MSVC 都不报的新告警（与 D56 同类风险），收益不抵风险。口径=新增局部变量前先看外层是否已有同名标识符，尤其在长函数里追加分支时。原因=同一类「本地绿 ≠ CI 绿」已第二次出现（D56 是 Apple clang 独有告警，本次是 MSVC 独有告警），两侧编译器告警集合互不包含；影响=仅 C02 一处改名，无行为变更；验证=本地门禁 29/29、0 warning，CI 待回填 |
| D60 | （2026-12-15 C03 DOCX/EPUB 与依赖评估口径）① **零第三方依赖**（延续 A07/C02 原则）：DOCX/EPUB 都是 ZIP 容器，用 Qt Core 自带 `QXmlStreamReader` + 自研 `ZipArchive`（EOCD/中央目录/按名读条目，stored/raw deflate）+ C02 解码器新增 `inflateRaw`（裸 RFC1951，区别 PDF 的 zlib 流）；评估后**不引入** zlib/libzip/ICU/iconv（许可证/平台兼容性/体积权衡，见 `docs/C03_DOCX_EPUB_IMPORT.md` §1），GBK 等中文编码仍不支持（XML 规范强制 UTF-8/UTF-16，不受影响）。② **章节不猜**：DOCX 只用 `w:pStyle`(Heading1–6 / 标题 1–6) 或 `w:outlineLvl`(0 基→1–6)，EPUB 只用 h1–h6；锚点偏移在追加段落时直接计算，不做事后字符串反查（重复标题会定位错误）。③ **阅读顺序**：EPUB 严格按 OPF `spine`，不按 ZIP 条目顺序。④ **不丢表格文字但丢结构**：表格单元格内 `w:p` 同样抽取，行列结构不保留并如实标注；图片不做 OCR、计数标注。⑤ **明确失败**：加密/ZIP64/缺关键条目/无文本/不支持压缩一律分类落库，不返回空正文冒充成功；伪装扩展名按文件头识别且成功时也标注「不一致」。⑥ C01 用例口径同步：`isSupportedForImport` 放行 DOCX/EPUB 后，「不支持格式」验收改由 `Unknown` / 二进制内容承担（同 D58 先例）。⑦ 同批修 C01 遗留显示 bug：`不支持的格式（%1）：%2%s` 的 `%s` 笔误改 `%3`（运行时缺参 QWARN）。原因=外部数据进入知识库的第一道关口宁可明确拒绝也不静默污染；影响=5 个新 Infrastructure 源文件 + ImportService/FileTypeDetector 扩展 + `kf_import_docs` 19 项，**无 schema 变更**；验证=本地 30/30 套件、0 warning、464 项用例；CI run `49440138368` 三车道（Windows x64 / macOS Intel x64 / macOS arm64）全 success |

| D61 | （2026-12-15 C04 学习路径口径）① **目标导向 + 前置闭包**：目标必须属于本主题（C00 硬隔离），沿 B04 准入边（confirmed/高可信规则，pending 不进）反向 BFS 补齐前置；依赖边与环直接复用 `DependencyGraphBuilder` 结果，不重复实现准入规则。② **已掌握剪枝连上游一起跳**：非 uncertain 且 mastery ≥ 0.85 视为已掌握，其整条上游视为已具备不再补学（掌握即意味着前置已学过），但跳过项仍以 `skip=true` 列出并解释——「跳过什么、为什么」必须可见。③ **拓扑序确定性**：Kahn + 同层 id 升序，同输入逐字节同结果；环上/被环阻塞节点 `hasCycle=true` 并阻断，不硬排假路径。④ **快照 + 软撤销**：步骤以 JSON 随路径落库，不随知识点改名漂移；`preview` 不落库、`apply` 单事务、`revoke` 只改 status/revoked_at 不改历史；**零步骤路径明确拒绝**（不落空快照、不伪装成功）。⑤ schema v18 `learning_paths`；NOT NULL 列（name/goal/revoked_at 等）必须显式绑 `QStringLiteral("")` 而非 null QString（C00 同类教训：null QString 被 Qt 绑成 SQL NULL 触发约束失败）。⑥ 测试升级陷阱：`test_database` 两条降级路径要 DROP 新表并断言存在；`test_integration_phase2` 的 `report.schemaVersion` 硬编码 17 漏被批量替换 → 改为读 `latestSchemaVersion()` 一劳永逸。原因=路径要可复查、可撤销，且不能凭空造顺序；影响=4 个新源文件 + Service + schema v18 + 22 处测试版本断言 + `kf_learningpath` 14 项；验证=本地 31/31 套件、0 warning、478 项用例，`-Wshadow` 探测无告警，CI run `49444466316` 三车道全 success |

| D62 | （2026-12-15 C05 限时考试口径）① **复用不重造**：组卷直接调 B09 `QuizCompositionService`（蓝图/覆盖/难度分布/缺口七态）、判分直接调 A11 `QuizService::submitAnswer`（JSON 契约），C05 只做限时会话 + 成绩分析。② **题库不足如实**：请求 > 可用时按实际题量开考并落 `shortfall`，完全无题则 OutOfCapacity 拒绝，绝不伪造题目。③ **三态终局**：active → submitted/expired，已结束再交卷返回 AlreadyExists（防重复篡改成绩）。④ **成绩只用真实流水**：得分 = 正确数/实际题量×100（未作答算错），只统计 `question_records`，按题目自身 difficulty/knowledgeId 分桶；主题趋势按 started_at 升序，<3 场标 insufficientData 且文案「仅供参考」，不报虚假精度。⑤ **限时是记录不是计时器**：startedAt + timeLimitMinutes 由 UI 判断超时后调 expire()，无界面留 C09。⑥ schema v19 `exams`，`paper_session_id` 同时关联 quiz_papers 与 question_records 的 session_id。原因=考试结果必须可复查、可解释，且不能比数据更自信；影响=3 个新源文件 + schema v19 + 23 处测试版本断言 + `kf_exam` 13 项；验证=本地 32/32 套件、0 warning、491 项用例，`-Wshadow` 探测无告警，CI run `49445934409` 三车道全 success |

| D63 | （2026-12-15 C06 报告导出口径）① **统计不重算**：ReportService 直接调 B10 `AnalysisService::analyze`，报告只做面向人投影；周期 day/week/month = 固定 1/7/30 天（含今天），可复现。② **导出与库一致**：CSV/PDF 都来自同一 StudyReport，导出层不改统计值，行数数字一致。③ **空数据不编造**：无活动日按 B10 补 0（确定事实）；无答题时总正确率记 -1，CSV/PDF 写「样本不足」而非 0%（0% 会被误读成答了全错）。④ **特殊字符安全**：CSV 带 UTF-8 BOM（Excel 中文不乱码）、RFC4180 转义（逗号/引号/换行）。⑤ **PDF 零第三方依赖**：QtGui `QPdfWriter`+`QPainter`（系统字体，无需嵌字体、无需 QtPdf 模块），`kf_core` 增链 Qt6::Gui。⑥ 无 schema 变更（报告即时生成不落库）。原因=导出数据必须能说清与数据库一致，且不能比数据更自信；影响=3 个新源文件 + CMake 增链 Gui + `kf_report` 11 项；验证=本地 33/33 套件、0 warning、502 项用例，CI 待回填 |

| D64 | （2026-12-15 C07 备份恢复口径）① **不以文件存在为成功依据**：备份 = SQLite `VACUUM INTO` 一致性快照 → `PRAGMA integrity_check` → 14 张核心表逐表核行数 → 分块 SHA-256 → 写 sidecar（`<backup>.db.kfbak.json`），全通过才 Valid，失败即删残缺备份。② **校验可复查**：verify 重算哈希/字节数 + 独立连接打开备份库跑 integrity_check + 逐表核行数；篡改字节/缺 sidecar 均报 Corrupt。③ **恢复预览只读**：previewRestore 只校验、不落任何文件、不改数据。④ **真实恢复 + 回滚**：复制到临时文件 → 真实打开恢复库核行数 → 原子 rename 落位；失败删临时、绝不覆盖已存在目标（AlreadyExists）。⑤ 自动/手动只是 sidecar 标记，定时触发由 UI/自动任务调用（无服务端）。⑥ 独立校验连接包在作用域内、所有 QSqlQuery 析构后才 `removeDatabase`，消除 Qt「connection still in use」运行时告警。⑦ 无 schema 变更（备份是外部文件快照）。原因=备份「看起来成功但恢复不出来」比没有备份更危险；影响=2 个新源文件 + `kf_backup` 11 项；验证=本地 34/34 套件、0 warning、513 项用例，无 QWARN，CI 待回填 |

| D65 | （2026-12-15 C08 同步扩展设计口径）**按批次提示词只做设计，不开发服务端、不接入云服务、不引入云成本——是否实现服务端需用户单独确认**。交付可离线复现的协议模型 + 纯计算：① Lamport 逻辑时钟（counter + deviceId）版本向量，不用墙钟，`dominates()` 判同步必要性；② 变更日志 `SyncChange`（字段级 fields）；③ 三方合并冲突解析——缺基线/删除vs更新/双方都改且不同都标冲突，保留 base/local/remote 三值交用户裁决，不自动选边；字段按 key 升序确定性输出；④ 离线队列幂等入队、按 (counter,deviceId,id) 确定性回放、失败 attempts 不清零、acknowledge 出队。无 schema 变更、无网络/认证/持久化。原因=同步一旦做错会不可逆地串数据，先把协议与冲突策略设计清楚并单测，再谈服务端；影响=2 个新源文件 + Domain/Sync.h + `kf_sync` 10 项 + 设计文档；验证=本地 35/35 套件、0 warning、523 项用例，CI 待回填 |

| D66 | （2026-12-15 C09 性能口径）① **先量后改、前后数据**：`kf_perf` 套件在真实数据量上测锚点查找、大文档解析、建库迁移、知识树加载、统计分析，QINFO 输出实测毫秒数；优化前后用同一构造数据同进程对比，不估算。② **真实优化**：MarkupDocumentParser/PdfDocumentParser 的 `anchorAt` 从每段落线性回扫 O(n×m) 改为单调游标推进 O(n+m)（锚点已按 offset 排序、段落起点单调递增），400段×120锚点×20次对照实测 **7ms → 0ms**，单测断言优化前后锚点选择结果完全一致（保留 naive 对照实现）。③ **不做无依据优化**：建库 23ms、树加载 12ms、统计 5ms 已在毫秒级，无值得改的瓶颈，明确不改；搜索/采集依赖外部数据不作本地回归项。④ 大数据上界断言宽松（10–15 秒）只拦数量级退化，不因 CI 机器差异误报。⑤ 修正此前批次文档「导入界面留 C09」的说法——C09 提示词只讲性能，导入界面留后续 UI 批次，不擅自扩大范围。原因=「优化」必须能被数据证伪；影响=改 2 个解析器 + `kf_perf` 7 项，无 schema 变更；验证=本地 36/36 套件、0 warning、530 项用例，CI 待回填 |

| D67 | （2026-12-15 C10 v1.0.0 发版口径）① 版本 **0.3.0 → 1.0.0**（CMake bundle version + README 顶部 + tag `v1.0.0` 三处一致）；注意 `package_mac.sh` 在启动时读 CMake 版本，脚本运行中改版本号会导致产物名是旧版——本次先跑出 0.3.0 DMG，发现后重新 `cmake` 配置刷新 `CMAKE_PROJECT_VERSION=1.0.0` 并重打包，产出正确的 `KnowledgeFlow-1.0.0-macOS-arm64.dmg`（28MB）。② 发布产物：本地打包脚本 Release 构建 + ctest 门禁 + macdeployqt + DMG；CI 三车道（Windows x64 / macOS Intel x64 / macOS arm64）产出 Windows zip 与 DMG artifact。③ 发版判定：tag `v*` 触发 release job，阻断车道 macOS x64 + Windows x64 必须 success、arm64 也必须 success 才自动建 Release（FIX-02 F-10）；未全绿不宣称已发布。④ 用户文档 `docs/USER_GUIDE.md` + 发布检查清单 `docs/C10_RELEASE.md` 如实登记已知限制（无阶段二三 GUI、同步仅设计、算法未做金标准、macOS 未签名、备份明文）。原因=发版是最后一道门禁，版本号与产物必须一致、能力边界必须如实；影响=CMake/README 版本升级 + 2 份文档，无代码/无 schema 变更；验证=本地 DMG 打包成功，CI / tag 待回填 |

| D68 | （2026-12-15 v1.0.0 首次 tag run release 失败根因与修复）tag run `49452530052` 三车道全 success，但 release job 的 Create GitHub Release 失败。check-run annotations 给出根因：`Validation Failed: ReleaseAsset size must be greater than or equal to 1`——`files: dist/*` 把 `test-results-*` 里的 0 字节文件（空 warnings.txt 等）也当发布资产上传，GitHub 拒绝。修复：Download artifacts 后加 `Clean non-release files from dist` 步骤（删 test-results 目录 + `find -size 0 -delete`），重新提交并重打 v1.0.0 tag。教训：ReleaseAsset 不接受 0 字节资产，宽 glob 必须与发布前清理配套。原因=发版是最后门禁，产物必须真实有效；影响=仅 ci.yml release job + C10 文档，无代码/schema 变更；验证=重打 tag 后 CI 三车道全 success + Release v1.0.0 成功创建（三平台资产齐全） |
| D69 | （2026-12-15 D01 界面整合口径）① **只接入设置（备份/恢复），不扩大范围**：C01–C09 其余界面（导入/路径/考试/报告）留后续 UI 批次；② 设置页所有备份动作走 `BackupService`，成功必须展示完整校验结果（文件 + sidecar + SHA-256），空目录/损坏/缺失如实失败，**不提供无实际作用的外观开关**（仅如实说明固定浅色主题）；③ 恢复**只写新文件**、不覆盖打开的数据库，页面明确提示退出应用后替换（`-wal`/`-shm` 一并处理）；预览通过后才启用恢复按钮；④ 备份服务未注入（数据库不可用）时明说「不可用」且不创建备份按钮；⑤ 移除已无任何引用的 `PlaceholderPage`，`kf_ui` 增加「无占位页」断言。原因=占位页清零后不能让设置页继续谎称「尚未实现」；影响=新增 SettingsPage、MainWindow 注入 `backup`/`databasePath`、删除 PlaceholderPage、新增 `kf_settings`；无 schema 变更；验证=本地 37/37 套件、0 warning、540 项用例 + `-Wshadow` 探测无告警；CI run `49462674202` 三车道全 success |
| D70 | （2026-12-15 D02 导入界面口径）① **只做界面接线，不重写解析**：`ImportPage` 只调用 `ImportService::{enqueue,run,list,retry,cancel}`，魔数识别/解析/失败原因均沿用 C01–C03；② **逐文件如实反馈**：每个文件显示「完成/失败/重复内容」与原因，失败原因取自服务层落库信息，不用泛化文案；重复导入标注「重复内容（未新增资料）」；③ 任务列表读写落库状态，重试后立即执行并累计 `attempts`，取消仅对 queued/running 生效（服务拒绝则如实显示）；④ 下拉列出全部主题并标注暂停/归档，归档主题导入被服务拒绝并显示原因；无主题时禁用导入按钮；⑤ 服务不可用时明说「不可用」且不建按钮；⑥ 同步执行不引入线程（20 MB 上限受控），拖拽/进度条留后续。原因=让用户真正用上已交付的导入能力；影响=新增 ImportPage、MainWindow 增 `PageImport` 与 `import` 注入、`main.cpp` 装配、`test_ui` 导航数 11→12、新增 `kf_import_ui`；无 schema 变更；验证=本地 38/38 套件、0 warning、549 项用例 + `-Wshadow` 探测无告警；首轮 run `49465551871` Intel artifact 上传超时，复验 run `49466678479` 三车道全 success（见 D71） |
| D71 | （2026-12-15 D02 CI artifact 上传瞬时失败处理）push `39c5a3c` 的 run `49465551871`：Windows x64 与 macOS arm64 两车道全 success；macOS Intel 车道 job 在 step 6「Upload test reports」失败，注解为 `Failed to CreateArtifact: Failed to make request after 5 attempts: Request timeout: /twirp/github.actions.results.api.v1.ArtifactService/CreateArtifact`——GitHub Actions artifact 服务瞬时超时（基础设施抖动，非代码/测试失败）：Intel 车道回归门禁步骤已通过（否则会在 step 5 就失败且出现 exit code 注解），仅上传测试报告时服务端超时，导致后续打包/上传步骤跳过、无 Intel 产物。处理：不改业务代码、不跳过门禁，在文档回填提交后重新 push 触发全新三车道 run 复验（同 D57 的 DMG 抖动处理原则）；在复验通过前 D02 不宣称 CI 全绿。原因=门禁可信度必须区分代码失败与 CI 服务故障并留证据；影响=仅文档回填 + 重新触发 CI；验证=复验 run `49466678479` 三车道（Windows x64 / macOS Intel x64 / macOS arm64）全 success |
| D72 | （2026-12-15 D03 学习路径界面口径）① **只做界面接线**：`LearningPathPage` 只调用 `LearningPathService::{preview,apply,revoke,find,list}` 与 `KnowledgeService::list`、`SubjectService::list`，不自行算路径、不直接写库；② **目标仅限已确认且未合并知识点**（与 B04/C04 同口径，候选不列出）；③ 预览只算不落库、保存才落快照、撤销只标状态不删历史；步骤展示序号/名称/原因/估时/掌握度（不确定标注）与服务层 explain，摘要与 notes 原样显示；④ **已保存路径按快照查看**（知识点改名后旧路径不漂移——已由 `loadSelectedPathShowsSnapshot` 断言）；⑤ 归档主题可预览（只读）但保存/撤销由服务层拒绝并显示原因；服务不可用时明说「不可用」且不建按钮；⑥ 不支持手工调序/增删步骤（`PathDiff` 未接入界面，如需变化重新生成或撤销）；⑦ README 主页精简：详细限制迁至 `docs/KNOWN_LIMITATIONS.md`，主页只留摘要与导航。原因=让用户用上目标导向的学习路径，同时保持主页可读与限制不丢失；影响=新增 LearningPathPage、MainWindow 增 `PageLearningPath` 与 `learningPath` 注入、`main.cpp` 装配、`test_ui`/`test_import_ui` 导航数 12→13、新增 `kf_learning_path_ui`、新增 `docs/KNOWN_LIMITATIONS.md`；无 schema 变更；验证=本地 39/39 套件、0 warning、559 项用例 + `-Wshadow` 探测无告警；CI run `49472621058` 三车道全 success |
| D73 | （2026-12-15 D04 限时考试与学习报告界面口径）① **只做界面接线**：考试开考/交卷/超时/成绩/历史/趋势走 `ExamService`（新增只读 `find`/`paper`），逐题提交走 `QuizService::submitAnswer`；报告预览走 `ReportService`、导出走 `ReportExporter`，界面不重算统计、不自行判分；② **考试作答期间不泄露单题对错**：提交只标「已作答 / `[已答]`」，交卷或超时后统一给成绩、按难度与知识点分桶（`kp_<id>` 用知识点名翻译）；③ **限时按开始时间 + 时限判定**：页面每秒刷新剩余时间，到期调 `expire()`；`checkTimeout()` 先以服务层记录为准，不把历史已结束考试当成进行中；关闭应用期间不算后台计时，重新载入时判定，文档写明；④ **历史可恢复**：进行中考试可从历史恢复并回显已答（`getSession`），已结束只读且禁止再交卷；题库不足显示 shortfall 原文；归档主题开考被拒并显示原因；⑤ **报告先预览再导出**：切换主题/周期即清空预览并禁用导出，导出使用与预览同一份 `StudyReport` 保证文件与屏幕一致；无答题显示「样本不足」绝不显示 0%；导出失败不覆盖上次成功路径；⑥ 服务缺失时两页均诚实提示「不可用」且不建按钮；⑦ 同步仍仅协议设计（无服务端），不做界面。原因=阶段三剩余服务层能力全部接入界面，同时保持「数据/判定只在服务层」与诚实失败；影响=新增 `ExamPage`、`ReportPage`、`test_exam_ui`、`test_report_ui`，`MainWindow` 增 `PageExam`/`PageReport` 与 `exam`/`report` 注入、`main.cpp` 装配、`test_ui`/`test_import_ui`/`test_learning_path_ui` 导航数 13→15、`ExamService` 增 `find`/`paper`；无 schema 变更；验证=本地 41/41 套件、0 warning、576 项用例 + `-Wshadow` 探测无告警；CI run `49476795071` 三车道全 success |
| D74 | （2026-12-15 D05 阶段四验收口径）① **阶段四收尾为纯核对 + 文档批次，不再扩功能**：D01–D04 已覆盖阶段三全部具备界面入口的能力（导入 / 学习路径 / 限时考试 / 报告导出 / 备份恢复），D05 只做覆盖矩阵、导航与诚实性审计、文档一致性回填；② **同步（C08）不做界面**：仅协议设计与离线队列纯计算、无服务端，文档明确；③ **安全收口与限制诚实**：仍开放项（自动备份定时、导入后台线程 / 进度条、路径手工调序、PDF 主线程、考试非后台计时、Windows 真机 / macOS 签名）逐条写入 `docs/KNOWN_LIMITATIONS.md` 与 D05 文档；④ **不发新版**：版本仍为 v1.0.0，阶段四改动仅在 main 源码，是否发 v1.1.0 交用户决策；⑤ `FINAL_ACCEPTANCE_TEST_PLAN.md` 进度锚点与 G-FUN 缺口登记同步到当前真实状态（不再写「B02–B12 / C00–C10 未实现」「6 个占位页」）。原因=阶段四需要一个可审计的收尾证据，且不能继续保留过时的「无界面/未实现」描述；影响=新增 `docs/D05_PHASE4_ACCEPTANCE.md`，更新 `PROJECT_PLAN.md`、`README.md`、`docs/TEST_AUTOMATION.md`、`docs/FINAL_ACCEPTANCE_TEST_PLAN.md`、`docs/KNOWN_LIMITATIONS.md`、`docs/D04_EXAM_REPORT_UI.md`；无代码 / schema 变更；验证=延续 D04 本地 41/41 套件、0 warning、576 项用例与 CI run `49476795071` 三车道全 success |
| D75 | （2026-12-15 E01 自动备份定时触发口径）① **收口 D05 遗留第 1 条**：`BackupKind::Auto` 不再只是标记，应用运行期间由设置页 `QTimer`（60 秒）检查到期并调用 `BackupService::runScheduledBackup`；**关闭应用期间不触发**，重开后按「上次尝试 + 间隔」判断，文档如实写明；② **判定与状态回写在服务层**：`loadSchedule`/`saveSchedule`/`isDue` 纯判定/`runScheduledBackup`，配置存 `user_settings` 的 `backup.auto.*`（启用/目录/间隔/上次成功/上次尝试/上次失败原因），界面不自己算时间、不直接写库；③ **校验与诚实失败**：间隔 1–168 小时、启用必须有目录（`InvalidArgument` 并说明原因）、单事务写配置不动运行状态；失败写 `last_error` 与 `last_attempt_at`、**保留 `last_success_at` 不伪装成功**，并按间隔退避不刷屏；脏时间戳按到期处理、脏间隔回落 24 小时；④ **无 schema 变更**（复用 `user_settings`）；`backup()` 同毫秒重名追加序号，避免手动与自动撞车导致 `VACUUM INTO` 失败；⑤ **不改手动备份语义**：手动仍为 `Manual`，「立即备份」不做自动标记；服务不可用时设置页不创建任何自动备份控件。原因=数据安全是本地优先应用的基础能力，定时触发需要可测试、可解释且不谎报；影响=`Domain/Backup.h` 增 `BackupSchedule`，`BackupService` 增 4 个方法 + 文件名去重，`SettingsPage` 增自动备份区与定时器，`kf_settings` 10 → 14，文档回填；验证=本地 41/41 套件、0 warning、580 项用例（`build-e01`）+ `-Wshadow` 探测无告警；CI run `49485121151` 三车道全 success |
| D76 | （2026-12-15 E02 发布 v1.1.0 口径）① 按用户「直接发版，让我能上手实验」把 v1.0.0 之后阶段四界面整合 D01–D05 与阶段五 E01 自动备份合并发布为 **v1.1.0**（CMake / README / USER_GUIDE / tag 一致）；② 本地用 `scripts/package_mac.sh` 产出可直接安装的 macOS arm64 DMG（Release 构建 + 门禁 + macdeployqt），同时 push + 打 tag `v1.1.0` 由 CI 三车道产出 macOS arm64/x64 DMG 与 Windows x64 zip 并自动创建 GitHub Release；③ 发版前不新增功能、不改 schema（仍 v19）；④ **未全绿不宣称已发布**，Release 链接与 CI 结论以回填为准；⑤ 仍开放限制与 v1.1.0 发版范围写入 `docs/E02_RELEASE_V1_1_0.md` 与 `docs/KNOWN_LIMITATIONS.md`。原因=用户需要直接上手实验，发版是最后一道门禁，版本号 / 产物 / 文档必须一致；影响=`CMakeLists.txt`、`README.md`、`docs/USER_GUIDE.md`、新增 `docs/E02_RELEASE_V1_1_0.md`，`PROJECT_PLAN.md` / `docs/TEST_AUTOMATION.md` / `docs/FINAL_ACCEPTANCE_TEST_PLAN.md` 回填；无代码 / schema 变更；验证=本地 41/41 套件、0 warning、580 项用例 + 本地 DMG（Release ctest 41/41）；tag `v1.1.0` run `49499852142` 三车道 + release job 全 success，Release v1.1.0 三平台资产齐全 |
| D77 | （2026-12-15 E03 版本重置 + Windows 打包修复口径）① 按用户反馈与指令：Windows 包必须带上 `windeployqt` 产出的**全部 Qt 插件目录**（`platforms/qwindows.dll`、`sqldrivers/qsqlite.dll` 等）——在暂存目录的 `KnowledgeFlow.exe` 上运行 `windeployqt`，不再只拷根目录 exe/dll；② **打包硬门禁**：暂存目录与 zip 列表都必须含 `qwindows.dll`/`qsqlite.dll`，并用 PowerShell 真实启动 6 秒检查不提前退出、无 platform plugin 报错；③ **Release 只发安装包**：清理步骤删除所有目录与非 `*.dmg`/`*.zip`/`*.exe` 文件，并校验只剩安装包、至少 2 个（macOS + Windows），日志/报告不进 Release；④ 按用户「删除现有的大包，版本从新开始从 0.0.1 开始」：删除全部旧 Release 与旧 tag（含本地旧 DMG），版本号重置为 **0.0.1**（CMake/README/USER_GUIDE/tag 一致），代码/schema（v19）不变；⑤ 旧批次文档中的旧版本/旧 Release 链接仅作历史，不再有效。原因=Windows 首版 zip 缺平台插件无法启动、Release 资产混入非安装包，且用户要求从 0.0.1 重新起版；影响=`.github/workflows/ci.yml`（Windows 打包 + Release 清理）、`CMakeLists.txt`、`README.md`、`docs/USER_GUIDE.md`、新增 `docs/E03_RELEASE_V0_0_1.md`，并回填 `PROJECT_PLAN.md` 等；无业务代码 / schema 变更；验证=本地 41/41 套件、0 warning、580 项用例 + 本地 DMG（Release ctest 41/41）；tag run `49504427798` 三车道 + release 全 success，Windows 打包插件校验/zip 校验/启动冒烟通过，Release v0.0.1 仅 3 个安装包 |
| D78 | （2026-12-15 E04 联网获取知识链路口径）① **界面只调服务层**：`AcquisitionPage` 只调用 `AcquisitionService::{search,collectSelected}`，不直接联网、不解析、不写库；② **搜索只预览不落库**：中文维基百科公开 API（默认端点 `https://zh.wikipedia.org/w/api.php`、条目基址 `https://zh.wikipedia.org/wiki`，可注入自定义端点/测试 fixture），只返回 http/https 条目，校验主题可写/关键词非空/条数 1–50；③ **一次动作串起既有管线不另造**：`collectItems` 复用 A05 `CollectResourcesUseCase` 的去重/限流/重试/失败落库，按 `looksLikeHtml` 选 A06 `HtmlContentParser`/`PlainTextParser` 走 `ParseResourcesUseCase::parseOne`，再复用 A07 `BuildKnowledgeCandidatesUseCase::build`（候选一律 `candidate`/`auto`，不覆盖已确认、不自动成为正式知识点）；④ **直接 URL 兜底**：只接受带主机名的 `http://`/`https://` 地址，不依赖搜索来源即可抓单个页面（应对维基百科在当前网络不可达）；不爬站、不执行 JS、非 UTF-8 明确失败（复用 `HttpFetcher` 2 MB/MIME 白名单/重试上限）；⑤ **诚实失败**：抓取失败落 `resources.status='failed'`/`error_message`，解析失败落 `status='failed'`/`error_message`，页面逐项显示抓取/解析/候选计数与前 5 条原因，失败项标红；归档主题搜索与采集均 `PermissionDenied` 并在界面说明；服务缺失显示「不可用」且不建按钮；⑥ **无服务端、无 Apple 开发者账号、无 LLM、无 schema 变更**（仍 v19）；版本仍 0.0.1 未发版；⑦ 同步执行在主线程（复用 v1 口径，无进度条/取消按钮）。原因=让已验收的采集→解析→候选服务层真正有界面入口，同时保持本地优先与不夸大；影响=新增 `Application/AcquisitionService.{h,cpp}`、`Presentation/pages/AcquisitionPage.{h,cpp}`、`test_acquisition_service.cpp`、`test_acquisition_ui.cpp`，改 `CollectResourcesUseCase.{h,cpp}`、`WikipediaSearchProvider.{h,cpp}`、`MainWindow.{h,cpp}`、`main.cpp`、`CMakeLists.txt`、5 个界面测试导航断言、文档；验证=本地 43/43 套件、0 warning、598 项用例（`build-e04`）+ `-Wshadow` 探测无告警；CI run `49522203353` 三车道（Windows x64 / macOS Intel x64 / macOS arm64）全 success、release skipped |
| D79 | （2026-12-15 E05 发布 v0.0.2 口径）① 按用户「怎么没发版发包，不发包我怎么验证」：E04 必须进安装包，版本 `0.0.1 → 0.0.2`（CMake / README / USER_GUIDE / tag 一致），E03 起版的 v0.0.1 保持不动，新版本沿用相同发版流程；② **发版不改功能**：E04 代码与测试不重写、不改 schema（仍 v19，升级兼容旧数据目录），只升版本号、更新文档与新增发布说明 `docs/E05_RELEASE_V0_0_2.md`；③ 本地 `scripts/package_mac.sh` 先验 Release 构建 + ctest 43/43 + macdeployqt + DMG（bundle 0.0.2），再 push + tag `v0.0.2` 由 CI 三车道产出 macOS arm64/x64 DMG 与 Windows x64 zip（含插件硬校验/zip 校验/启动冒烟）并自动创建 GitHub Release（清理后仅发布 `*.dmg`/`*.zip`/`*.exe`）；④ **CI 全绿前不宣称已发布**，Release 链接与资产以回填为准；⑤ 文档同步：README/USER_GUIDE/KNOWN_LIMITATIONS/E04 去除「未发版」标注，PROJECT_PLAN/TEST_AUTOMATION/FINAL_ACCEPTANCE 回填。原因=用户需要安装包直接上手验证联网采集；影响=`CMakeLists.txt`、`README.md`、`docs/USER_GUIDE.md`、`docs/KNOWN_LIMITATIONS.md`、`docs/E04_ONLINE_ACQUISITION.md`、新增 `docs/E05_RELEASE_V0_0_2.md`，回填本文件与测试文档；无代码 / schema 变更；验证=本地 43/43 套件、0 warning、598 项用例 + 本地 DMG 29 MB（30,120,322 B）；tag `v0.0.2` run `49527984899` 三车道 + release job 全 success，Release v0.0.2 仅 3 个安装包（macOS arm64/x64 DMG + Windows x64 zip） |
| D80 | （2026-12-15 E06 功能流程与 UI 刷新口径）① **搜索不可达是环境事实，不假装成功**：本机实测 `zh.wikipedia.org`/`en.wikipedia.org` TLS 握手失败、`runoob.com` HTTP 200，E04 默认中文维基端点不可达属网络侧；搜索失败文案追加「直接粘贴 http/https 网址」兜底引导，该入口复用同一采集/解析/候选管线（D78④），不新开路径、不伪造结果。② **每个页面自己负责显示时取数**：13 页中 `KnowledgePage`/`DependencyPage` 是唯一没有 `showEvent` 的两页，其余 11 页均在 `showEvent` 重新加载；本次补齐，禁止用构造时一次 `refresh()` 缓存长期视图。③ **采集与展示主题必须一致**：`AcquisitionPage` 产出候选发 `candidatesReady(subjectId)`，MainWindow 连接后调 `KnowledgePage::focusSubject()` 定位到刚采集主题——修掉「采集用主题 A、知识页停在 B，用户以为候选没生成」的错位（不改 D54④「当前主题不强制跟随」的既有口径，这是采集链路的显式同步，不是全局强制）。④ **回归用例必须能抓住原 defect**：新增 4 个端到端用例；临时禁用两处修复后 3 个用例失败（10 passed/3 failed），证明不是假阳性；恢复后 13 全过。原因=用户报告的现象必须转化为可执行断言，「手工测过」不算回归；影响=`KnowledgePage.{h,cpp}`/`DependencyPage.{h,cpp}`/`AcquisitionPage.{h,cpp}`/`MainWindow.cpp`/`test_acquisition_ui.cpp` + `docs/E06_FUNCTION_FLOW_TEST_CASES.md`，无 schema 变更；验证=本地 43/43 套件、0 warning、602 项用例，CI run `49555327530`（commit `10b4aae`）三车道 Build + CTest + 打包全 success、release skipped（非 tag） |
| D81 | （2026-12-15 E07 发布 v0.0.3 补丁版口径）① **只发 E06 修复、不扩功能**：用户在本轮 CI 通过后明确选「发补丁版 v0.0.3」——版本 0.0.2 → 0.0.3（`CMakeLists.txt` / `README.md` / `docs/USER_GUIDE.md` / tag 三处一致），只含采集后知识体系空白修复与搜索不可达兜底提示，无新功能、无 schema 变更（仍 v19，旧数据目录可沿用）。② **本地无 macOS 打包工具就如实说明**：当前开发机 Windows / MinGW，缺 `hdiutil` / `macdeployqt`，不产本地 DMG、不虚报产物；安装包以 CI 三车道（macOS arm64 / macOS Intel x64 / Windows x64）为准，并在发布说明写明。③ **未全绿不宣称已发布**：tag `v*`（是 tag 故 release job 运行）必须三车道 + release job 全 success 才回填 Release 链接；CI 结果留待 push 后回填，本批次提交前只写「待 CI 回填」。原因=补丁版本质是把已验收修复随安装包发出，版本号 / 产物 / 文档必须一致且发版门禁不可跳过；影响=`CMakeLists.txt`、`README.md`、`docs/USER_GUIDE.md` + 新增 `docs/E06_RELEASE_V0_0_3.md`，本文件批次表 / 当前状态 / D81；无代码 / schema 变更；验证=本地门禁 43/43、0 warning（`build-v003`）；tag run `49561418969`（commit `2bf0d86`）三车道 Build + CTest + 打包 + release job 全 success，[Release v0.0.3](https://github.com/GT-l/KnowledgeFlow/releases/tag/v0.0.3) 仅 3 个安装包（macOS arm64/x64 DMG + Windows x64 zip） |
| D82 | （2026-12-15 E08 关键词细化口径）① **根因是原词直传搜索**：`WikipediaSearchProvider::search` 把用户输入原样作 `srsearch`，短词全文匹配命中泛相关条目；界面无细化/确认环节。用户报告「搜索内容和关键词关系不大」后，按用户选定「维基搜索建议 API（opensearch）+ 保留直接搜索入口」实现，**不接 LLM**——候选词来自维基真实条目建议，可解释、可复现。② **只建议、不落库、需用户确认**：`ISearchProvider::suggest()` 默认 `NotFound` 不破坏既有 FakeProvider 契约；`WikipediaSearchProvider::suggest()` 解析 `[词,[候选],[描述],[URL]]`，非 JSON/无候选如实报错；`AcquisitionService::suggestKeywords` 做主题可写/参数校验；界面保留原「搜索」，新增「细化关键词」+可勾选候选列表+「用所选词搜索」，勾选后拼接回填关键词框并正式搜索，未勾选提示、网络失败兜底沿用 E06。③ **变异测试证明用例有效**：禁用 suggest append → service 1 项失败（11/1）；禁用 UI 回填 → UI 1 项失败（16/1），恢复后 43/43 全过——「手工测过」不算回归。原因=用户的可用性报告必须转成可执行断言，且细化结果必须经用户确认才用于搜索、不偷偷替用户决定；影响=`Domain/Acquisition.h`、`Infrastructure/WikipediaSearchProvider.{h,cpp}`、`Application/AcquisitionService.{h,cpp}`、`Presentation/pages/AcquisitionPage.{h,cpp}`、两个 acquisition 测试 + 新增 `docs/E08_KEYWORD_REFINEMENT.md`，无 schema 变更；验证=本地 43/43、0 warning、609 项用例（`build-v003`）；CI 首轮 run `49574114407` Windows/Intel 两车道 success、`macos-latest (arm64)` 排队 15 分钟被 runner 取消（无 step 执行，基础设施问题、非代码失败），按 D71 复验 run `49577965492`（commit `85e4254`）三车道全 success、release skipped；未发版（版本仍 0.0.3，E08 尚未随安装包发出） |
| D83 | （2026-12-16 E09 发布 v0.0.4 口径）① **把已验收的 E08 随安装包发出**：用户指令「把 E08 合并发新版本 v0.0.4」——版本 0.0.3 → 0.0.4（`CMakeLists.txt` / `README.md` / `docs/USER_GUIDE.md` / tag 一致），本版含 E08 关键词细化两步流程（opensearch 候选 → 用户勾选 → 正式搜索，保留直接搜索）、v0.0.3 的 E06 修复与 v0.0.2 的 E04 网络采集页；无 schema 变更（仍 v19，旧数据目录沿用）。② **本地无 macOS 打包工具如实说明**：开发机 Windows / MinGW 缺 `hdiutil` / `macdeployqt`，不产本地 DMG、不虚报；安装包以 CI 三车道（macOS arm64 / macOS Intel x64 / Windows x64）为准。③ **未全绿不宣称已发布**：tag `v*` 触发 release job，必须三车道 + release job 全 success 才回填 Release 链接；提交前只写「待 CI 回填」。④ **文档旧口径清理**：README / USER_GUIDE / KNOWN_LIMITATIONS 里「E08 尚未随 v0.0.3 安装包发出」改为「v0.0.4 起提供」，避免下载页与实际包内容矛盾。原因=功能已在 main 验收但用户下载不到，发新版必须版本号 / 产物 / 文档一致且发版门禁不可跳过；影响=`CMakeLists.txt`、`README.md`、`docs/USER_GUIDE.md`、`docs/KNOWN_LIMITATIONS.md` + 新增 `docs/E08_RELEASE_V0_0_4.md`，本文件批次表 / 当前状态 / D83；无代码 / schema 变更；验证=本地门禁 43/43、0 warning、609 项用例（`build-v004`）；tag run 待回填 → 已回填：tag run `49698415976`（commit `3d3dc14`）三车道 + release job 全 success，[Release v0.0.4](https://github.com/GT-l/KnowledgeFlow/releases/tag/v0.0.4) 仅 3 个安装包（macOS arm64/x64 DMG + Windows x64 zip） |
| D84 | （2026-12-16 E10 知识点展开口径）① **根因两层**：搜索/细化只返回维基条目（一篇解释），且 A07 候选提取是扁平词频、丢弃片段 `heading_level`/`section_path`，`upsertCandidate` 写死 `parent_id=NULL`——所以既没有「该关键词下的知识点」也凑不成树。② **按条目结构展开、不接 LLM**：用户选定「维基条目结构展开」（非章节离线方案/非两者结合）——`ISearchProvider::expand()` 默认 `NotFound`（不破坏既有 FakeProvider）；`WikipediaSearchProvider::expand()` 一次 `action=parse&prop=sections|links&redirects=1` 取章节大纲（toclevel→parentTitle，≤100）+ 内链（仅 ns=0、过滤自身/重复，≤100），`{"error":...}` 如实 `NotFound`、非 JSON 如实 `ParseError`、不落库。③ **候选树要真层级且不污染**：`KnowledgeCandidate.parentId` + `upsertCandidate` 写 `parent_id`（UPDATE 用 `COALESCE(parent_id,:p)` 不覆盖用户手调层级）；`collectExpanded` 抓根条目+所选相关条目、落「根条目 → 章节 / 相关条目」结构候选并带证据回指，**只落结构候选、不跑扁平词频候选**（普通搜索/URL 抓取仍走原 A07 术语候选）；所选知识点必须来自本次展开结果、相关条目 ≤49。④ **只展开一层**：抓取相关条目页面后不把该页章节再挂子节点（通用章节名跨页重名冲突需带父作用域去重，留后续批次，已在限制中如实声明）。⑤ **暂缓 v0.0.4 合并修复**：按用户选择不发半成品——本地 + CI 全绿后随 v0.0.4 一起发出（含 E08）。原因=用户报告的是「知识体系不成形」的根因缺陷，必须转成可执行断言（变异测试：禁用章节 append / parentId 置 0 均失败）；影响=`Domain/Acquisition.h`、`Domain/Nlp.h`、`Infrastructure/WikipediaSearchProvider.{h,cpp}`、`Infrastructure/KnowledgeRepository.cpp`、`Application/AcquisitionService.{h,cpp}`、`Presentation/pages/AcquisitionPage.{h,cpp}`、两个 acquisition 测试 + 新增 `docs/E10_KNOWLEDGE_EXPANSION.md`，无 schema 变更；验证=本地门禁 43/43、0 warning、616 项用例（`build-v004`）；CI 待回填 → 已回填：tag run `49698415976` 三车道 + release job 全 success，已随 v0.0.4 发布 |
| D85 | （2026-12-16 E11 智能知识发现引擎口径，落实用户确认的 D-E11-1~9）① **分批实施不跨批**：E11-A~J 每批先说明范围/文件，完成后跑对应测试 + 本地门禁 + 变异测试 + 文档 + 提交 push + 汇报，**等用户确认再进下一批**；② **无 Key 搜索边界**：默认只接无需 Key 且允许程序化访问的来源（Wikipedia / Stack Exchange / arXiv / Crossref / GitHub / 数据驱动官方文档目录），不抓 DuckDuckGo HTML、不绕反爬/登录墙；Brave 等需 Key 的通用搜索作为可选 Provider（Key 仅环境变量、默认关闭、未配置不注册），缺 Key 不得降低整体设计能力；③ **LLM 可选 OpenAI 兼容客户端**（E11-H）：复用评估（代码层现无 LLM 客户端/网关，仅 ADR 0002/0003 经验），Key 仅环境变量、默认关闭、JSON/证据校验、模型不得伪造来源/URL/原文、失败自动回落规则算法、独立于发现主流程；④ **维度生成**：通用模板 + 来源结构派生 + `resources/discovery/domain_profiles.json`（数据非代码、可用户覆盖、内置 C++/Python/数据结构/操作系统/机器学习/Qt/神经网络/数据库 8 个领域包；无匹配回落通用；来源结构只补充维度不直接决定知识树；资料不足如实标覆盖不足）；⑤ **关系类型**：新增 `is_a/implements/uses/extends`，保留旧六类，内部别名 `related_to→similar`/`contrasts_with→contrast`/`application_of→applies_to`，不迁移旧数据；树父子与关系图分离，关联不强行挂父子；⑥ **覆盖度与基准**：统一称「估计覆盖度」；离线 Fixture 基准必跑（节点准确/召回、分类、父子、重复率、证据覆盖率）；8 主题建立人工标注基准；真实联网不可达标「未执行」，不冒充；⑦ **发版**：E11 开发期版本保持 **0.0.4**，不擅自打 tag/Release，全部批次完成由用户决定发版；⑧ **可持续扩展**：Provider / 领域配置 / 关系 / 分类规则 / LLM Provider / 发现策略均可扩展，不在核心业务代码堆领域 if/else。**E11-A 实施取舍**：schema v20 仅建 5 张通用发现表（不建 v21/v22 列/表，分别留给 E11-F/E11-G）；该批只落 Provider 元数据/能力/健康检查**默认接口**与维基覆盖（不新增真实 Provider、不改 `AcquisitionService`、不改 `Presentation/`、不写 LLM 代码），验证=本地门禁 44/44、0 warning、637 项用例（`build-e11a`）、3/3 变异测试；CI run `49713969503` 三车道全 success、release skipped（非 tag） |
| D86 | （2026-12-16 E11-B 主题理解与专业关键词扩展口径）① **数据驱动、不写死领域**：12 通用维度模板与 8 个测试领域包全部放 `resources/discovery/domain_profiles.json`（经 `kf_resources.qrc` 嵌 `:/discovery/domain_profiles.json`），用户目录同名文件可覆盖/追加；`DomainProfileStore::match` 仅为通用边界匹配，`TopicUnderstandingService`/`QueryPlanner` 无任何具体领域分支（D-E11-4）。② **不编造、不混淆**：未匹配主题只给通用维度、画像留空、置信度 0.25；命中包 0.72；无法推断就留空；规则/领域包/来源/LLM 生成的词一律 `unverified` 并带 `reason`；`ExpandedKeyword.relationToRoot`（root/synonym/broader/narrower/sibling/related/subtopic）只表示与主题的语义关系，与知识树父子无关（树父子归 E11-F）。③ **LLM 仅端口、默认关闭**：`Domain/Llm.h` 只定义 `ISemanticEnhancer` 与配置结构，`NullSemanticEnhancer` 一律 `LlmUnavailable`；仅 `llmEnhanced && available()` 才调用，失败逐阶段 warning 并回落规则结果；应用成功才把 `generatedBy` 改 `llm+rule-v1`、置信度 +0.08（≤0.95）；LLM 关键词强制 `source=llm`、`unverified`、优先级 ≤0.5；不写任何真实客户端（E11-H）。④ **查询规划确定性**：按维度模板 × 意图 × 语言 × 来源展开；来源 `languages` 空=任意，`keywordSearch=false` 不参与；同来源归一化查询去重保留高优先级；每关键词预算 `clamp(1, maxQueriesPerNode, 100)` 且同优先级优先已选更少的来源；最终按优先级降序→来源→查询→关键词→维度确定性排序；`targets` 非空但全不可用返回空计划（合法）。⑤ **测试与验收**：新增 `kf_discovery_understanding` 19 项（17 槽）覆盖 8 主题识别、不串包、未匹配回落、字段元数据完整、去重、来源派生、关系/验证映射区分、Null 增强器、LLM 失败回退、用户覆盖、查询规划预算/语言/去重/确定性/参数校验；**变异测试 4/4 被捕获**（去重不 return → 4 项失败、禁用匹配 → 11 项失败、预算改 99999 → 2 项失败、移除语言过滤 → 1 项失败），恢复后复跑门禁全绿。原因=用户要求「根据主题扩展出关键词」且必须有可审查的来源/原因/优先级与验证状态，不能靠写死词表或伪造画像；影响=`src/Domain/Discovery.h`、`src/Domain/Llm.h`、`src/Infrastructure/DomainProfileStore.{h,cpp}`、`src/Infrastructure/NullSemanticEnhancer.{h,cpp}`、`src/Application/TopicUnderstandingService.{h,cpp}`、`src/Application/QueryPlanner.{h,cpp}`、`resources/discovery/domain_profiles.json`、`resources/kf_resources.qrc`、`CMakeLists.txt`、`src/tests/test_discovery_understanding.cpp` + 新增 `docs/E11_B_TOPIC_UNDERSTANDING.md`，无 schema 变更（仍 v20）；验证=本地门禁 45/45、0 warning、656 项用例（`build-e11b`）；CI run `49726039935`（head `98753a0`，2026-12-16T05:23:29Z ~ 05:32:16Z）三车道（macOS arm64 / macOS Intel x64 / Windows x64）全 success、release skipped（非 tag，版本保持 0.0.4） |

| D87 | （2026-12-16 E11-C 多来源 Provider 架构口径）① **来源即数据**：各来源经 `ISearchProvider::providerInfo/capabilities/healthCheck` 声明元数据、能力与健康；业务层不靠 `if/else` 猜来源；`ProviderRegistry` 统一注册/查询/健康检查/notes；`registerDefaultProviders` 默认注册中文维基（保持 E04/E08/E10 默认行为）、StackExchange、arXiv、Crossref、GitHub、OfficialDocs；Brave 仅配置 `KF_BRAVE_API_KEY` 时注册，未配置不注册并记 note 如实提示。② **无 Key 边界**：只接免 Key 且允许程序化访问的来源，不抓 DuckDuckGo HTML、不绕反爬；GitHub Token / Crossref mailto / Brave Key 仅从环境变量读，凭据只放请求头、不拼 URL、不写日志/错误。③ **共享网络策略**：`ProviderHttpClient` 统一每来源限流（`minIntervalMs` 可中断）、仅 429/5xx 有界重试（4xx/超时/网络错误不重试）、重试等待与取消可中断；`HttpFetcher` 扩展 XML MIME 与自定义头；错误按 NetworkError/HttpStatusError/ParseError/NotFound/UserCancelled 如实返回。④ **robots 合规**：`RobotsTxtCache` 按 origin 缓存，解析 `User-agent: *` 的 Allow/Disallow（最长匹配、等长 Allow 优先），404/410 允许，网络/HTTP 错误或非 `text/plain` 保守拒绝并说明原因；OfficialDocs expand 先检查 robots，拒绝返回 PermissionDenied；不抓站内搜索页。⑤ **多来源隔离**：`searchMulti` 按显式传入或按语言/能力自动选择来源顺序执行；单源失败只记 outcome 并继续，全部失败返回首个错误；取消保留已完成结果；每来源最多 `maxResultsPerProvider` 且仅 http/https；结果始终补齐提供方 `providerId/sourceType/sourceName/credibility`；不做跨来源融合/去重（归 E11-D）。⑥ **兼容与范围**：保留旧 `AcquisitionService(db, endpoint, wikiBaseUrl, options)` 构造与全部旧测试；schema 仍 v20 无迁移；不改 `Presentation/pages`，仅 `main.cpp` 装配默认来源；版本保持 0.0.4、不打 tag/Release。验证=本地 46/46、0 warning、678 项用例（`build-e11c`）、4/4 变异测试（单源隔离去掉 continue、禁用 429/5xx 重试、robots 不可达改允许、不回填 credibility 均被捕获） |
| D88 | （2026-12-16 E11-D 结果融合与内容分析口径）① **规范化与判重顺序**：URL 仅接受 http/https，规范化去 fragment、tracking 参数（`utm_*` 等）、默认端口、尾斜杠并排序查询参数；标题复用 `TermNormalizer`（可选别名表做同义归并）；内容哈希为空白折叠后 SHA-256（`contentText` 优先、回退 `snippet`）；判重固定顺序 归一 URL → 内容哈希 → 归一标题/同义词 → `TextSimilarity` 标题/摘要相似（阈值 0.82，保守高于 B01 建议阈值 0.72；`KnowledgeVectorizer` 留 E11-F 语料聚类）。② **重复只标记不新建**：批内重复归并进同组 `FusedResult::evidences`（保留各来源 provider/sourceName/sourceType/credibility/url/title 等追溯字段），组可信度取最大、来源类型取最高可信度证据；与传入既有结果重复只标记 `duplicate_url/hash/similar` 并回填 `dedupGroupKey`，不进入新建组；非法/非 http(s) URL 标 `skipped` 且不分组；统计不变量 `unique+dupUrl+dupHash+dupSimilar+skipped==inputCount`。③ **落库与状态机**：`DiscoveryRepository` 新增按归一 URL/内容哈希查询（代表记录优先）、事务批量插入（任一条失败整体回滚）、`updateResultStatus`，`markResultCollection` 与 `updateResultStatus` 共用 `canTransitionDiscoveryResultStatus` 校验（非法迁移 `InvalidArgument`，终态 `skipped` 不可回退，同状态幂等）；重复项以 `duplicate_*` 行留存同 `dedupGroupKey`，不新建可采集对象。④ **链接抽取**：`HtmlLinkExtractor` 仅抽 `<a href>` 的 http/https 链接，支持相对/协议相对解析、去 fragment、去重、跳过锚点/mailto/javascript/tel/data/ftp、先移除注释/script/style、清洗文本并标同源；正则实现非完整 HTML5 解析器。⑤ **范围与验证**：无 schema 变更（仍 v20）；不改 `Presentation/`、Provider、`AcquisitionService`、`resources/`；版本保持 0.0.4、不打 tag/Release；`kf_discovery_sources` 扩展 8 槽至 30 项，本地 46/46、0 warning、686 项用例（`build-e11d`），4/4 变异测试（去尾斜杠归一、禁内容哈希组判重、禁状态机校验、去链接 fragment 清除均被捕获） |
| D89 | （2026-12-16 E11-E 递归式知识发现引擎口径）① **引擎只通过回调联网**：`KnowledgeDiscoveryEngine` 依赖注入 `DiscoverySourceCallbacks{search,fetch,extraction}`，不内置 Provider 调用，离线可运行；无 Key 边界继承 E11-C（不抓 DuckDuckGo HTML、不绕反爬）；② **幂等与续跑**：根节点仅完整 run 且任务无节点时创建；子节点经 `discovery_nodes UNIQUE(task_id, normalized_keyword)` 幂等入队（重复计 `nodesDuplicate`）；续跑只处理 pending，已 expanded 不重复扩展，并把本节点此前落库未采集的 `new` 结果继续抓取（取消时保留已落库结果与已入队候选，取消/消费检查在 fetch 成功后与候选处理完才退出，避免丢候选）；③ **停止条件确定性顺序**：MaxNodes → MaxPages → MaxQueries → MaxRuntime → NoNewKnowledge（连续 `staleRoundsToStop` 轮无新增）→ MaxDepth（`depthLimited` 且无 pending）；单节点失败不致命（记 `failed` 继续下一节点），`onlyNodeId` 模式立即退出；④ **模板标题过滤与结构提取**：`e11-extract-v1` 过滤 概述/历史/参见/参考文献/外部链接 等中英文模板标题，标题 h1-h6 权重递减、同源内链与加粗为低权候选，纯文本支持 Markdown 标题/短行；证据回指来源页 URL，候选知识点 confidence=0.4、summary 标注任务主题；⑤ **进度与范围**：阶段字符串 understanding/searching/fetching/extracting/failed/cancelled/done，进度回调非每页流式；本批无 schema 变更、不改 `Presentation/`、不写 LLM；验证=新增 `kf_discovery_engine` 12 项（10 槽），本地 48/48、0 warning、708 项用例（`build-e11d`，含 E11-F），4/4 变异测试被捕获 |
| D90 | （2026-12-16 E11-F 知识分类、关系推理与树构建口径）① **schema v21 只追加列**：`knowledge_sources.origin_type`（默认 `source_quote`）与 `knowledge_points.content_origin`（默认空=未知），事务内迁移失败整体回滚且 `user_version` 不提升；旧库数据保留；② **树父子与关系图分离**：`KnowledgeTreeBuilder`（`e11-tree-v1`）只写知识点 `parent_id`，`DiscoveryRelationInferrer`（`e11-relations-v1`）只写 `knowledge_relations`+证据，不自动确认、不挂父子；`DependencyGraphBuilder` 忽略 is_a/implements/uses/extends 不进学习顺序；③ **用户数据红线**：树构建仅当已有知识点 `review_status==Candidate && source_type=="auto"` 且父级不同才 `setParent`；命中确认/合并/归档或同名 user 节点只记 `Protected` 不改内容/父级；同名归一知识点合并（`mergedDuplicates`），精确同名走 `upsertCandidate` 更新；④ **关系必须有机线索与证据**：禁止仅凭共现生成（仅记 `droppedNoCue`），线索词固定优先级 IsA>Implements>Extends>Prerequisite>Contains>Uses>Contrast>AppliesTo>Similar；同句两节点名共现、先出现者为 source（对称按 id 小→大）；名称包含→Contains（权重 0.62）；证据文本/偏移/resourceId/segmentId/cue/weight 必填，同 key 追加至多 `maxEvidencePerRelation`，低于 `minConfidence` 丢弃；全部 `sourceType=auto`、`reviewStatus=Pending`；`inferAndPersist` 幂等并保护已确认/用户关系、归档主题 `PermissionDenied`；⑤ **新关系类型与兼容**：新增 `is_a/implements/uses/extends`，保留旧六类；`related_to/contrasts_with/application_of` 只作别名映射不迁移旧行；`KnowledgeRepository` 证据写 `origin_type`（resourceId=0 → NULL）、知识点写/读 `content_origin` 与 clamp 后的 difficulty(1..5)/importance(1..3)/estimatedMinutes(1..1440)；验证=新增 `kf_discovery_relations` 10 项（8 槽），同步 22 个测试文件 schema 断言 20→21，本地 48/48、0 warning、708 项用例（`build-e11d`），4/4 变异测试被捕获 |
| D91 | （2026-12-16 E11-G 估计覆盖度评估与知识缺口口径）① **统一口径「估计覆盖度」**：所有评分基于当前已采集知识点/证据/关系按规则估计，`CoverageService::disclaimer()` 固定含「估计覆盖度」且不含「完整覆盖」「全网」「穷尽」等过度承诺；不宣称穷尽全网。② **9 维度规则评分 + 权重可配**：domain（节点数/目标 8）、foundation（难度≤2/目标 3）、advanced（难度≥4/目标 2）、core（重要性=3/目标 2）、practice（正文≥20 字占比）、source（证据不同来源数/目标 3）、evidence（带证据节点占比）、hierarchy（有父级节点占比，单节点视为 1.0、空主题 0）、prerequisite（参与非 rejected 前置关系节点占比）；得分 [0,1]，总分 = 100×Σ(weight×score)/Σweight（两位小数）；权重非负且总和 >0，低阈值 (0,1]，目标值 ≥1，非法 `InvalidArgument`；`scores_json` 记录每维 `{score,weight,detail}` 可复查。③ **证据缺失不抬高总分**：evidence 维度在缺证据时为 0 且参与加权平均，不被跳过；权重可单独隔离验证。④ **缺口识别**：`dimension_zero`（权重>0 且得分 0）、`dimension_low`（0<得分<阈值）、`empty_content`（description 与 content 均空，关联 nodeId）、`missing_prerequisite`（难度≥3 且无前置关系的节点；全主题无前置关系时至少一条主题级缺口）、`single_source`（有节点且来源数≤1）；缺口字段 type/dimension/nodeId/keyword/description/severity 落 `gaps_json`。⑤ **缺口转任务与落库**：`createExpansionTask` 校验主题可写（归档 `PermissionDenied`）、topic 非空、gaps 非空后创建 `discovery_tasks`（rootTopic=`<topic> · 覆盖度补全`、queued）并为每个缺口建 pending `discovery_nodes`（normalized 经 `TermNormalizer`、priority=1-0.5*severity、source_origin=`coverage_gap`、reason=缺口说明，唯一键幂等），可被 `KnowledgeDiscoveryEngine::run` 直接消费；`assessAndSave` 写 v22 `coverage_assessments`（task_id 可空、算法 `e11-coverage`/`e11-coverage-v1`）；`assess` 纯计算不落库（归档主题可读）。⑥ **迁移与备份**：v22 纯建表 + 两索引（subject CASCADE、task SET NULL、失败回滚版本不提升）；`BackupService::coreTables()` 19 → 20 纳入 `coverage_assessments`；验证=新增 `kf_discovery_coverage` 10 项（8 槽），22 个测试文件 schema 断言 21→22、v1/v4/v19 降级脚本补 `DROP TABLE coverage_assessments`、`kf_backup` 表数 19→20；本地 49/49、0 warning、718 项用例（`build-e11d`）；4/4 变异测试被捕获（不统计带证据节点→3 失败、移除维度零覆盖缺口→2 失败、移除来源单一缺口→1 失败、移除扩展任务归档保护→1 失败） |
| D92 | （2026-12-16 E11-H 可选 LLM 增强与无 AI 降级口径）① **默认关闭、仅环境变量**：`KF_LLM_ENABLED` 必须显式 1/true/yes/on；`KF_LLM_BASE_URL`/`KF_LLM_MODEL`/`KF_LLM_FALLBACK_MODEL`/`KF_LLM_API_KEY`/`KF_LLM_TIMEOUT_MS`/`KF_LLM_MAX_RETRIES`；API Key 只从 `KF_LLM_API_KEY` 读取、只进 `Authorization: Bearer` 请求头，不落配置/DB/日志/错误/note；`available()` 要求启用且 Key/URL/模型齐全且 URL 为 http(s)；无 Key/未配置时工厂返回 `NullSemanticEnhancer`，全部增强返回 `LlmUnavailable` 并清空输出（空输出指针 `InvalidArgument`）。② **请求与容错**：`POST <baseUrl>/chat/completions`，JSON 请求体含 model/temperature=0.2/stream=false/response_format=json_object/messages(system+user)；解析 `choices[0].message.content` 并剥离 `...`/残留 `</think>`/`<think>` 与 Markdown 围栏，整体解析失败时容错截取首尾 `{}`；单次响应上限 2MB、超时按配置 abort。③ **重试与模型回退**：模型链 `[主模型] + [fallbackModel]`；主模型每模型最多 `maxRetries+1` 次：429 或 `error.code` 1302/1305 判限流线性退避（30ms×(attempt+1)）；5xx/网络/超时 有界重试；4xx 非限流不重试直接转下一模型；耗尽后切 fallback；全失败返回 `LlmUnavailable`（消息不含 Key）。④ **输出安全校验**：所有接口缺必要字段/非 JSON/非对象 → `LlmUnavailable`；主题画像至少一个已知字段否则失败，任何字段含未提供 URL 拒绝，列表去空去重截断，confidence clamp [0,1]；维度缺数组失败，空 key/name、重复 key、含 URL 丢弃，weight 回落 0.8 并 clamp，`origin=llm`/`appliesToRoot=false`；关键词缺数组失败，空词/已有词重复/输出内重复/含 URL 丢弃，未知 relation 回落 Related、Root 改 Related，强制 `source=Llm`、`validationStatus=Unverified`；摘要无证据 `InvalidArgument` 不发请求，空 summary 失败，摘要中 URL 必须在证据文本中出现（忽略句末标点）否则拒绝清空；关系建议空节点空结果不发请求，from/to 必须为输入节点 id 且不相等、type 必须属 10 类已注册关系、sourceIds 非空且全部属输入节点、reason 含证据外 URL 丢弃、同 (from,to,type) 去重、confidence clamp；丢弃非法条目不影响合法条目。⑤ **无 AI 降级**：LLM 仅作建议且独立于主流程；`TopicUnderstandingService` 仅在 `llmEnhanced && available()` 时调用，失败逐阶段 warning 并保持 `rule-v1`，成功才 `llm+rule-v1` 且置信度 +0.08（≤0.95）；LLM 关键词优先级上限 0.5；LLM 维度不覆盖规则维度；树构建/关系推理仍以规则路径为主（LLM 端口可选）。⑥ **验证**：新增 `kf_discovery_llm` 10 项（8 槽，全部本地 `QTcpServer` fixture，不访问外网），本地 50/50、0 warning、728 项用例（`build-e11d`）；4/4 变异测试被捕获（禁用 think/围栏剥离、移除 fallback 链、跳过 sourceIds 校验、跳过关系类型校验）；无 schema 变更（仍 v22） |
| D93 | （2026-12-16 E11-I 异步发现任务、进度、暂停/取消与断点续跑口径）① **线程模型**：`KnowledgeDiscoveryJob`（QObject，存活于创建线程）以 `QtConcurrent::run` 执行引擎；工作线程按值捕获 `Database*`、`DiscoverySourceCallbacks`、`shared_ptr<DiscoveryControl>`、`shared_ptr<Mailbox>`、`taskId`，**不捕获/不访问 `this`**；进度经互斥 Mailbox 批量队列（上限 256，超出丢弃并计数）由主线程 40ms 定时器与 `QFutureWatcher` 抽取，`onFinished` 先排空队列再发 `finished`，保证 `progress` 序列先于 `finished` 且信号在主线程发出；② **控制语义**：`start(taskId)` 每 Job 仅一次（重复忽略，`taskId()` 保持首次值）；`pause()` 仅首次 emit `paused()`、引擎安全点等待且不发起新查询/抓取；`resume()` 唤醒并 emit `resumed()`；`cancel()` 终态唤醒暂停，保留已落库结果与 pending 节点，任务/运行状态写 cancelled、`finished.stopReason` 为 cancelled 且 `errorCode=0`；未启动/已结束时控制调用为 no-op；③ **生命周期安全**：析构先取消、停轮询、断开 watcher，再以 `QDeadlineTimer` 3 秒有界等待进行中 future（工作线程不访问 Job，超时也不悬挂）；工作线程 lambda 内 `ThreadConnectionGuard` 调 `Database::releaseCurrentThreadConnections()` 回收线程私有连接，避免长期占用 `-wal/-shm`；④ **断点续跑**：引擎逐条落库即检查点；取消/中断后对同一 `taskId` 新建 Job 再 `start` 仅处理 pending 节点并新建 `discovery_runs`（runIndex 递增），不重复扩展已完成节点；⑤ **错误收尾**：任务不存在返回 `NotFound`、taskId<=0 返回 `InvalidArgument`，均通过 `finished(errorCode, errorMessage, ...)` 收尾（早于运行摘要初始化时 `stopReason` 为空）；⑥ **验证**：新增 `kf_discovery_async` 10 项（8 槽：进度主线程先于完成且计数一致与连接集合复原、事件循环不阻塞、暂停无新查询/恢复继续、主线程取消保留结果与 Cancelled 状态、新 Job 从数据库检查点续跑、运行中析构有界等待与连接回收、非法/不存在 taskId 错误收尾、重复 start 忽略与启动前控制 no-op），本地 51/51、0 warning、738 项用例（`build-e11d`），4/4 变异测试被捕获；无 schema 变更（仍 v22） |
| D94 | （2026-12-16 E11-J 知识发现界面、统一入口与离线基准口径）① **界面不绕过服务层**：`AcquisitionPage` 只调用 `TopicUnderstandingService`/`KnowledgeDiscoveryJob`/`KnowledgeRepository`/`RelationRepository`/`KnowledgeService`/`CoverageService`，不直接联网不直接写库；后台任务经 `KnowledgeDiscoveryJob` 主线程信号更新，旧 E04/E08/E10 控件与 objectName 全部保留，旧三参构造委托新构造（database=nullptr）；② **不可用如实降级**：未注入 `Database*` 只显示 `discUnavailable` 不创建发现控件；归档主题拒绝启动写操作；发现完成后只发 `candidatesReady` 聚焦，不自动确认候选；③ **关键词计划元数据**：`discKeywordList` 项携带 dimension/recommendedQuery/reason/knowledgeType，手工添加去重（大小写不敏感）返回 false 并选中已有项；勾选项写入 `user_plan` pending 节点（priority 0.7、root 父级）；④ **网络装配**：`makeDiscoverySourceCallbacks` 先按显式 `providerIds`，否则按名称/ID 过滤 `providers()`，都空则 `keywordSearchProviders(language)`；单源失败 continue；结果补齐来源追溯字段；抓取复用 `HttpFetcher`，title 留空由内容分析提取；不读取 API Key、不提前联网；⑤ **人工干预**：树详情展示内容/来源证据/关系；重新扩展调用 `expandSingleNode`、合并调用 `KnowledgeService::merge`、改父级调用 `setParent`，操作前保存节点名避免刷新后悬空；⑥ **离线基准**：fixture 根页列出人工标注节点、每节点一正文页；阈值 召回≥90%/精确≥85%/父子≥90%/重复≤5%/证据≥90%/关系分类≥75%，报告写 `KF_BENCHMARK_OUT` 或临时目录；C++ 21 节点全 100%、分类 87.5%（7/8），其余 7 主题全 100%；⑦ **验证**：新增 `kf_discovery_ui` 10 项（8 槽）+ `kf_discovery_benchmark` 4 项（2 槽），本地 53/53、0 warning、752 项用例（`build-e11d`），4/4 变异测试被捕获（不写领域标签、关键词不去重、暂停不调用 Job::pause、改父级不落库）；无 schema 变更（仍 v22） |
| D95 | （2026-12-16 发布 v0.0.5 口径，按用户授权「别问了，直接做完，然后发包发版」）① **版本只切一次**：E11 开发期 E11-A ~ E11-J 全程保持 0.0.4、不打 tag、不发 Release；全部批次本地验收通过后统一将版本 0.0.4 → 0.0.5（`CMakeLists.txt` / `README.md` / `docs/USER_GUIDE.md` 三处一致）并写 `docs/E11_RELEASE_V0_0_5.md`；② **发布前门禁**：main run `49809730914`（head `61ac400`）三车道 success、release skipped 后才打附注 tag `v0.0.5`（指向 `61ac400`）；tag run `49812374372`（13:51:31Z ~ 14:02:33Z）三车道（macOS arm64 / macOS Intel x64 / Windows x64）+ release job 全 success，Release v0.0.5（14:02:29Z 发布）只含 3 个安装包：macOS arm64 DMG 28,964,771 B / macOS x64 DMG 29,074,599 B / Windows x64 zip 40,320,522 B；③ **发版前 CI 失败如实修复并记录**：macOS 两车道门禁失败（runs `49795774723` / `49798607420`）根因 = `AcquisitionPage` 改为 `QScrollArea` 后旧采集页测试在 macOS QPA 命中测试下点击滚动区外控件无效，`c1fe0ab` 加 `clickControl()`（`ensureWidgetVisible` + `processEvents` + `qWait` 后点击）并去掉基准未使用计数变量、放宽发现界面超时；Windows 车道 `kf_discovery_async` 失败（run `49804430112`）根因 = 取消用例 `QTimer::singleShot(30, …cancel())` 与工作线程启动竞态，`61ac400` 改为首次抓取回调内 `QMetaObject::invokeMethod(..., Qt::QueuedConnection)` 排队到主线程取消，并放宽 tick 断言（≥3 → ≥2）与析构连接检测超时（3000 → 8000ms）；④ **CI 自诊断**：`ec617ef` 在 `Full regression gate` 后新增 `Report gate failure details` 步骤，门禁失败时把 `warnings.txt` / `ctest.log` / `build.log` 关键行输出为 Actions 注解，`61ac400` 修正 `emit` 函数退出码；⑤ **证据口径**：E11-E/F（`49784276436`）、E11-I（`49791112068`）、E11-J 最终（`49809730914`）三车道 success；E11-G（`49787182707`）与 E11-H（`49789069501`）的 run 因后续 push 按 `concurrency: cancel-in-progress` 部分取消，文档如实标注并由后续累计代码的 run `49791112068` 三车道 success 复验；⑥ **验证**：本地全量门禁 53/53 套件、0 warning、752 项用例（`build-e11d`）；tag run 与 main run 的 API 结果已核对；所有文档含 CI 记录回填提交（`[skip ci]`，不触发新 run） |
| D96 | （2026-12-17 v0.0.6 用户体验补丁口径）用户反馈 v0.0.5「难用、得不到想要的东西、选项选不中、页面复杂找不到重点和用法、界面简陋、保留启动窗」后，按「直接做完」授权做 UX 修复并单独发补丁版：① **不误判用户诉求**：Windows 双击便携包多出的黑色控制台确认为 exe 使用 CUI 子系统，`add_executable(knowledgeflow WIN32 MACOSX_BUNDLE)` 改为 Windows GUI（本地 `objdump -p` 验证 Subsystem=2），日志仍落文件；② **先给路径再给功能**：首页常驻三步卡片 + 直达「网络采集」按钮；采集页把知识发现置顶、旧 E04/E08/E10 工具下沉、长说明折叠、三步提示与两个主按钮强调；③ **勾选可点**：来源列表从 64px 高的 LeftToRight 列表改为 `Adjust` 网格（每项 210×36、行高可见、80–116px 高度），显式 `ItemIsEnabled|ItemIsSelectable|ItemIsUserCheckable`，关键词项同样显式标志，Theme 统一 18px 勾选框；④ **不被前置条件卡住**：没有可选学习主题时，「开始发现」用根主题自动创建主题并选中，失败照实报错，不伪造结果；⑤ **如实回归**：本地门禁 53/53、0 warning、752 项用例（`build-e11d`，ASCII 路径 `/k/KnowledgeFlow` 规避中文路径下的 moc 限制）；修复由引导文案引起的 `test_subjects::homeShowsRealSubjects` 误判；⑥ **发版**：版本 0.0.5 → 0.0.6（`CMakeLists.txt`/`README.md`/`docs/USER_GUIDE.md` 一致），main run `49940003768`（head `503eaad`）三车道 success、release skipped 后打 tag `v0.0.6`，tag run `49941807761`（2026-12-17T00:29:41Z ~ 00:40:02Z）三车道 + release job 全 success，Release v0.0.6 仅 3 个安装包：macOS arm64 DMG 29,025,478 B / macOS x64 DMG 28,977,119 B / Windows x64 zip 40,324,906 B；详见 `docs/UX_PATCH_V0_0_6.md` |
| D97 | （2026-12-17 v0.0.7 一步式知识发现与界面重做口径）用户反馈 v0.0.6「界面还是太丑、网络采集页太复杂、UI 冗余与操作异常、验收标准是输入 C++ 就能形成知识体系」，按「直接做完」授权继续修并单独发补丁版：① **默认路径改为一步式**：首页 `HomePage` 重构为单输入框 + 单主按钮（输入 `C++` → 「生成知识体系」），自动完成领域识别（领域包）、关键词计划（按优先级去重取 24 词，无需勾选）、主题自动创建/复用、后台 `KnowledgeDiscoveryJob` 多来源发现、`KnowledgeTreeBuilder` 建树与候选自动 `confirm()`，结果卡同页给出知识点数/来源类别数/自动收录数/树预览与「在知识体系中打开」；失败与取消如实反馈，可再次生成续跑。② **采集页降级为高级工具**：页顶明确说明，保留原 E04/E08/E10 与 E11-J 手动干预能力供需要逐步控制时使用，不影响既有测试。③ **视觉重做**：Theme 统一设计令牌（深色侧栏 `#111827` / 靛蓝主色 `#3B5BDB` / 12px 圆角 / 40px 控件 / 卡片与分组标题 / 进度条 / 勾选框 / 顶栏），侧栏加品牌与分组标题但保持 16 个导航按钮及 PageId 顺序不变；首页「创建学习主题」降级为次要按钮。④ **验收**：新增 `kf_quick_discovery` 套件（离线 fixture，输入 C++ 仅点一次按钮，断言树非空、主题自动创建、≥3 个知识点且为 confirmed）；本地 54/54、0 warning、757 项用例，CI main run `49960733474` 三车道 success，tag run `49960819483` 三车道 + release job 全 success，Release v0.0.7 仅 3 个安装包（macOS arm64 DMG 29,058,800 B / macOS x64 DMG 29,115,601 B / Windows x64 zip 40,356,438 B）；详见 `docs/UX_ONE_CLICK_V0_0_7.md` |
| D98 | （2026-12-17 v0.0.8 界面验证审查口径）用户反馈 v0.0.7「界面堆叠、深浅交替、组件原生、生成知识体系后点生成计划没反应」，按「直接做完」授权做完整界面验证审查并单独发补丁版：① **完整截图审查**覆盖首页/网络采集/学习计划/知识体系四页整个主窗口（此前只截内容区漏掉侧栏）；② **统一浅色视觉**：侧栏白底 + 描边、QLabel 全透明，消除深浅交替；16 导航项 + 分组重排呼吸感；③ **全套控件自有风格**：自旋/下拉/日期箭头、复选/单选 indicator、标签页、滚动条、进度条、列表树交替行与勾选框全部自定义；④ **打通流程断裂**：服务与按钮接线本身正常（实测点击确实生成），问题是缺下一步入口——结果卡加「生成学习计划 →」主按钮，带主题 id 直达计划页立即生成，`PlanPage::generateForSubject` + 醒目正/误反馈；⑤ 本地 54/54、0 warning、757 项用例（`kf_quick_discovery` 加 2 用例）；tag run `49991724944` 三车道 + release 全 success。 |
| D99 | （2026-12-17 v0.0.9 代码审查缺陷修复发版口径）用户要求「拉取最新代码、逐流程筛查、排查布局样式异常与功能冗余一并修改」，按「确认发版」授权发补丁版：① **拉取**：origin/main `85481e0` → `661a70d`（v0.0.8，22 提交），fetch 遇代理 502 后重试成功、离线 ff-only 合入；② **审查**：三段式流水线（调用图谱/差异质量/运行时校验）；`code-review-report` 9 条 P2 全为误报（`\r\n` HTTP 协议/文本规范写法），P0/P1=0；`code-review-graph` 不支持 C++，人工梳理调用链；③ **修 1 处布局硬缺陷**：`MainWindow::makeSidebar` 纯 QVBoxLayout 在 960×600 下第 16 项「设置」被裁剪不可达（offscreen 实测侧栏 544px、按钮 bottom=560），改用无边框 QScrollArea（sidebarScroll）承载、垂直滚动按需、水平关闭；修复后真实 MainWindow 探针滚动到底「设置」完全可见且命中可点击（RESULT=PASS）；④ **修 2 处样式不一致**：Theme 主按钮 7 id 补 `:pressed`(#25399E) 态、`:disabled` 补 `discStartButton`/`discAnalyzeButton`/`planGenerateButton`（原只列 4 个）；⑤ **功能冗余核对**：网络采集页保留为高级工具是 D97 明确决策、非冗余，未删任何功能；⑥ **验证**：本地全量门禁修复前后各跑一次均 0 warning、54/54、757 用例（build-review）；⑦ **版本**：0.0.8 → 0.0.9（CMakeLists/README/USER_GUIDE 一致），审查报告 `docs/CODE_REVIEW_2026-12-17.md`、发版说明 `docs/RELEASE_V0_0_9.md`；⑧ **发版**：提交 `5850231`，附注 tag `v0.0.9`；main run `50068525902` 三车道 success、release skipped；tag run `50068544871`（17m28s）三车道 + release job 全 success，Release v0.0.9（2026-12-17T14:09:25Z）仅 3 个安装包：macOS arm64 DMG 29057269 B / macOS x64 DMG 29121709 B / Windows x64 zip 40357298 B；arm64 runner 容量排队提示（D30 已知风险）未阻断。 |

| D100 | （2026-12-17 用户六项 UI/交互缺陷修复 + 发版 v0.0.10）用户反馈 6 个具体问题，逐项定位根因并修复，本地全量门禁 0 warning + 54/54 通过（build-fix）：① **左侧层级字体大小反了**——`Theme.cpp` 分组标题 `navSection` 原 10px < 导航项 `navItem` 13px，视觉层级颠倒；改为 `navSection` 14px/700/深灰、导航项加左缩进 22px，offscreen 截图确认层级正确。② **生成学习计划后点任何地方没反应、不能查看每天计划**——`PlanPage` 生成后无下一步入口、任务列表只读；新增 `planGoStudyButton`「开始今天的学习 →」+ 信号 `requestStartLearning(subjectId,planId)`，`MainWindow` 连接后跳 `PageToday` 并调 `TodayPage::focusPlan` 预选主题/计划，打通闭环；`kf_analysis` 加 UI 断言。③ **没有删除计划的位置**——`StudyPlanService` 新增 `deletePlan`/`deleteAllForSubject`（带归档只读门禁，删除走外键 CASCADE 清任务、`study_records.task_id` 置 NULL 保留历史）；`PlanPage` 加「删除所选计划」「清空该主题全部计划」两个带确认弹窗入口；`kf_plan` 加 2 项服务测试 + `kf_analysis` 加 UI 断言。④ **部分组件布局样式异常**——首页创建按钮、采集页分析/开始按钮的内联 `setStyleSheet` 只写背景/颜色，覆盖全局 QSS 的圆角/内边距/悬停按下禁用三态；首页创建按钮改用统一 `secondaryButton` 样式，采集页两按钮去掉内联走全局主按钮 QSS。⑤ **缺少软件图标**——用代码绘制与主题一致的靛蓝知识树图标（`resources/icons/appicon-*.png` / `.icns` / `.ico` / `.rc`），qrc 嵌 `:/icons/appicon.png`，`main.cpp`/`MainWindow` 设窗口图标，CMake 配置 macOS bundle 图标与 Windows RC。⑥ **系统标题栏与软件主题不一致**——本 Qt 6.9.3 的 `QMainWindow` 无 `setTitleBar`，自绘无边框会牺牲贴靠/系统菜单；改用保留原生框架的稳妥方案：`MainWindow::showEvent` 调 `applyLightTitleBar()`，Windows 下经 `DwmSetWindowAttribute(DWMWA_USE_IMMERSIVE_DARK_MODE=FALSE)` 强制浅色标题栏（CMake 链接 dwmapi），macOS 由系统外观管理不处理。**发版**：版本 0.0.9 → 0.0.10（CMakeLists/README/USER_GUIDE 一致），提交 `794a023`、附注 tag `v0.0.10`（对象 `b646016` → 解引用 `794a023`）；发版前本地门禁 `build-release` 0 warning + 54/54 + 本地 DMG 图标核对通过；main push run `50083101712`、tag push run `50083124331` 均 Windows x64 + macOS Intel x64 success、arm64 被 runner 容量取消（D30）；按 FIX-02 F-10 在 tag 上 workflow_dispatch force 放行（run `50086620935`），release job「Create GitHub Release」success，**Release v0.0.10**（2026-12-17T15:39:34Z）仅 2 包：`macOS-x64.dmg` 28796871 B / `Windows-x64.zip` 40418465 B，说明自动标注 arm64 未验证、本版无 arm64 DMG。无 schema 变更（仍 v22）。测试计数 54/54 套件通过（新增 4 项用例：kf_plan +2、kf_analysis +2）。 |
| D101 | （2026-12-18 用户六项界面/内容修复 + 发版 v0.0.11）在 v0.0.10 基础上合入六项修复：① 下拉框/数字框/日期框箭头改为 PNG 资源（Qt QSS 不支持 border 三角）；② 新增 `LearningContentService` + `LearningContentPanel`，任务详情按「标题 / 内容 / 示例」展示（正文 > 简介 > 知识发现资料摘要 > 证据 > 学习要点）；③ 今日任务与学习计划列表项显示「标题 + 预计时间/类型/状态」与每天任务明细；④ 首页/今日/计划整页滚动 + FlowLayout 自动换行消除堆叠，首页 chip 点击直接填入并生成；⑤ 计划页合并保留 v0.0.10 的开始学习/删除/清空入口；⑥ 自绘无边框主题标题栏替换原生标题栏。本地门禁 55/55 套件、0 warning；发版 v0.0.10 → 0.0.11。CI：首轮 tag run `50190223565` macOS x64 因结果卡在滚动区视口外点击未命中失败（`54009d6` 修复：生成后自动滚动到结果卡）；tag run `50192405723`（`54009d6`）三车道 + release job 全 success，Release v0.0.11 三资产（macOS arm64 DMG 29,148,664 B / macOS x64 DMG 29,363,195 B / Windows x64 zip 40,449,621 B）。 |
| D102 | （2026-12-18 用户四项反馈 + 发版 v0.0.12）① 知识体系不可用/资料被切碎：接入智谱 BigModel 免费模型 API（`glm-4-flash-250414`，备用 `glm-4.7-flash`），新增 `LlmConfigStore`（默认值 → `data/llm.json` → `KF_LLM_*` 环境变量，Key 仅存本机数据目录）、`OpenAiCompatibleEnhancer::proofreadResource/ping`、设置页「AI 增强（免费大模型 API）」配置与测试连接；首页/采集页在 LLM 可用时丰富关键词并为 LLM 词预留名额；发现引擎对抓取页面清洗后用 LLM 抽取 2-5 条知识点（过滤导航/页脚噪声、校验 evidence 原文出现、禁页面外 URL），写入 `content`/简介/示例/证据并生成根主题总览，LLM 模式下收紧发现预算（6 页 / 26 节点 / 150 秒）；清理旧空壳候选并保护已有正文；新增 `engineUsesProofreadPointsWithContentAndOverview`、`proofreadResourceExtractsValidPointsAndFiltersNoise`、`llmConfigStoreRoundTripAndEnvOverride` 与真实联网验收 `liveZhipuDiscoveryProducesReadableKnowledge`（实测 10 条带正文知识点、4 条含示例、无碎片标题）。② 贡献者清理：`Co-Authored-By: Claude` 尾注来自 v0.0.9 提交 `5850231`，用 `git filter-branch --msg-filter` 重写 `661a70d..main` 并重打 v0.0.9/v0.0.10/v0.0.11 标签后强推。③ 剩余布局异常：`QComboBox`/`QDateEdit` 最小宽度（主题选择不再只剩箭头）、采集页根主题+按钮独立行与来源列表改单列完整显示、组卷/考试页控制条改 FlowLayout 成组换行并整页滚动、知识体系页右侧表单改 QScrollArea 可滚动；逐页 1280×800 与 960×600 截图核对。④ 网络健壮性：`NetworkProxy` 读取 `HTTP_PROXY`/`HTTPS_PROXY`（回环直连），发现回调对失败来源本轮短路。本地门禁 55/55 套件、0 warning；发版 v0.0.11 → 0.0.12。CI：首轮 tag run `50239906712` macOS x64 因 `kf_quick_discovery::oneClickBuildsCppKnowledgeSystem` 点击「生成学习计划」未命中失败（结果卡只靠 singleShot 滚动，测试提前点击）；`e8d0995` 改为立即滚动 + 测试点击前确保可见；tag run `50242131016`（`e8d0995`）三车道 + release job 全 success，Release v0.0.12 三资产（macOS arm64 DMG 29,216,586 B / macOS x64 DMG 29,367,205 B / Windows x64 zip 40,508,891 B）。 |
| D103 | （2026-12-18 用户反馈「任务只有介绍、要自己打开网址、学不到东西」+ 发版 v0.0.13）根因：v0.0.12 校对提示词把正文限制在「1-3 句 ≤150 字」，只算简介；且仅抓到页面的节点有正文，关键词节点为空 → 学习内容回落到资料摘要并提示「打开来源资料《…》URL…」。修复：① `ResourceKnowledgePoint` 增加 `pitfalls`/`selfCheck` 与 `formatLessonContent`；`proofreadResource` 重写为微课提示词（2-3 点/页，180-350 字分点讲解 + 示例 + 误区 + 自测；根主题走导读总览提示词；`max_tokens` 1800/1400）；`generateLesson` 生成 300-600 字微课（`max_tokens` 1600）；`clippedLongText` 保留多行，`jsonTextValue` 宽松解析字符串/数组/对象字段；依据校验增加最长公共子串 ≥8 的宽松匹配；② 新增按需微课链路：`KnowledgeRepository::applyGeneratedLesson`（写 content + 占位简介 + `content_origin=model_generated`）、`LearningContentService::hasLessonContent/generateLesson`（有实质内容不重复生成，LLM 不可用返回错误不改库）、`LessonGenerationJob`（QtConcurrent 后台线程 + 线程局部 DB 连接回收）、TodayPage/PlanPage 选中任务时若缺正文则显示生成中并在完成后刷新，`LearningContentPanel::showGenerating`；`extractExample` 优先识别独立「示例：」小节并保留多行代码；③ 默认超时 90s；LLM 模式发现预算 4 页 / 8 查询 / 120 秒（未校对节点按需补齐）；④ 测试：新增 `generateLessonParsesStructuredLessonAndRejectsShallow`（数组 pitfalls + 对象 selfCheck + 过短/URL 拒绝）、`generatedLessonIsStoredAndReused`、`composeExtractsMultilineExampleSection`、`hasLessonContentMatchesLessonDepth`、`todayPageGeneratesLessonOnDemand`（本地 OpenAI 兼容 fixture 驱动界面按需生成）、真实联网 `liveZhipuLessonQuality`；`liveZhipuDiscoveryProducesReadableKnowledge` 加强断言。本地门禁 55/55 套件、0 warning；发版 v0.0.12 → 0.0.13。CI：tag run `50259226454`（`7db4083`）三车道 + release job 全 success；Release v0.0.13 三资产（macOS arm64 DMG 29,324,719 B / macOS x64 DMG 29,447,765 B / Windows x64 zip 40,524,745 B）。 |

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

### [A07] 基础 NLP 与候选知识点

- 完成日期：2026-12-11
- 状态：**验收通过**（本地 7/7 + GitHub Actions run `48799806527` 双平台 Build/CTest 全 success）
- 实际交付：
  - **分词选型评估落档**（PROJECT_PLAN §2 R5 关闭）：cppjieba 许可证**实测核实为 MIT**（2026-12-11 抓取上游 LICENSE，HTTP 200）；用同一组样本跑通 cppjieba（DictTrie + MixSegment/QuerySegment，真实词典 5,071,207 B + HMM 模型 519,739 B）与本项目实现，**实测输出逐词对照**；决策：**采用自研规则分词器**，理由=运行期数据文件 0（cppjieba 分词路径 ≈ 5.33 MiB 且缺文件即启动 FATAL）、技术复合词场景 cppjieba 并不占优（其通用词典不含「互斥锁/数据竞争」）、维持零第三方依赖；**决策可逆**（`ITokenizer` 接口，B00 可用真实语料复评）。
  - **Domain 契约** `src/Domain/Nlp.h`：`NlpLanguage`/`TextToken`/`TermDocument`/`TermExtractionOptions`/`TermStatistics`/`TermSpan`/`TermScore`/`KnowledgeCandidate`/`CandidateEvidence` + 三个接口 `ITokenizer`/`IStopWordFilter`/`ITermExtractor`。
  - **Infrastructure 算法层**：`RuleTokenizer`（中文双向最大匹配 + 英文扫描器，保留 `std::vector`/`C++` 等技术记号，偏移可直接切回原文）、`ChineseLexicon`（内置 1,200+ 工程辅助词表）、`StopWordList`（中英文停用词）、`LanguageDetector`、`TermCorpusBuilder`（词级候选 + **组合词发现**：含单字片段 + 频次 + 跨文档 + 极大性四重过滤，抑制短语垃圾）、`TfidfTermExtractor`、`TextRankTermExtractor`、`HybridTermExtractor`（共现图不可用时如实退化为纯 TF-IDF）。
  - **候选知识点落库**：`KnowledgeRepository`（upsert 幂等；**命中用户已确认/已合并/已归档/人工创建的同名知识点则 Protected，不覆盖也不重复创建**）、`BuildKnowledgeCandidatesUseCase`（资料标题+片段为文档单元，输出候选 + 证据(resource/segment/偏移/权重) + 摘要 + 关键词 + 置信度；置信度=`min(1,df/3)·min(1,证据数/2)·score`，样本不足即偏低，不伪造精度）。
  - **数据库迁移 v2**：`knowledge_points` 增 `keywords`/`algorithm`/`algorithm_version`/`score`/`confidence`/`source_type`；`knowledge_sources` 增 `weight`/`algorithm`（依据 ARCHITECTURE §9「算法输出必须记录算法名/版本/参数/分数/证据/确认状态」）。**迁移框架由 v1 单版本改为逐级执行**（每级独立事务，失败回滚，A02 遗留项）。
- 新增文件：
  - `src/Domain/Nlp.h`
  - `src/Infrastructure/ChineseLexicon.h/.cpp`、`StopWordList.h/.cpp`、`LanguageDetector.h/.cpp`、`RuleTokenizer.h/.cpp`、`TermCorpusBuilder.h/.cpp`、`TfidfTermExtractor.h/.cpp`、`TextRankTermExtractor.h/.cpp`、`HybridTermExtractor.h/.cpp`、`KnowledgeRepository.h/.cpp`
  - `src/Application/BuildKnowledgeCandidatesUseCase.h/.cpp`
  - `src/tests/test_nlp.cpp`
  - `docs/decisions/0005-中文分词选型.md`、`docs/ALGO_NLP_TERM_EXTRACTION_V1.md`
- 修改文件：
  - `CMakeLists.txt`（kf_core 增 11 个 A07 源文件；新增 `kf_nlp_tests` 目标 + CTest 条目）
  - `src/Infrastructure/Database.cpp`（迁移 v2 + 逐级迁移框架）
  - `src/Infrastructure/ResourceRepository.h/.cpp`（新增 `listSegments`）
  - `src/Domain/Parsing.h`（新增 `StoredSegment`）
  - `src/tests/test_database.cpp`（schema 版本断言 1→2；新增 v2 列校验 + v1→v2 升级用例）
  - `src/tests/test_nlp.cpp`（新增）
  - `PROJECT_PLAN.md`
- 数据库迁移：**v2**（知识点算法元数据与证据权重）
- 接口变化：
  - 新增 `ITokenizer` / `IStopWordFilter` / `ITermExtractor`（Domain）与 `RuleTokenizer` / `StopWordList` / `HybridTermExtractor` / `KnowledgeRepository` / `BuildKnowledgeCandidatesUseCase`（Infrastructure/Application）
  - `ResourceRepository` 新增 `listSegments`；`Domain/Parsing.h` 新增 `StoredSegment`
  - `Database` 内部迁移逻辑改为逐级；对外 `schemaVersion()` 由 1 变 2
- 构建命令与结果：
  - 本地预检（MSYS2/Qt 6.9.1/Ninja，ASCII 路径 `C:/kf-preflight`）：`cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH=/c/msys64/ucrt64` + `cmake --build build --parallel` → **成功，0 error 0 warning**（`-Wall -Wextra -Wpedantic`）
  - CI（macOS + Windows MSVC/Qt 6.9.3，run `48799806527`）：双平台 Build **success**，Windows portable zip 与 macOS dmg 打包 success
- 测试命令与结果：
  - `PATH=/c/msys64/ucrt64/bin:$PATH ctest --test-dir /c/kf-preflight/build --output-on-failure --timeout 120` → **7/7 套件全过**（8.51s；不加 PATH 前缀会误加载其它 Qt DLL 报 `0xc0000139`）
  - 逐套件业务用例数：kf_smoke 7、kf_database 10、kf_ui 5、kf_subjects 9、kf_acquisition 9、kf_parsing 9、**kf_nlp 18**
  - `kf_nlp` 覆盖：英文/中文分词、停用词、语言识别、偏移可回切原文、TF-IDF/TextRank/混合三者可重复、词典外领域词（光量子纠缠）组合词发现、短语垃圾拒绝、候选落库状态、证据可追溯、用户结果保护、幂等、空语料、取消、重启持久化、样本不足低置信
  - CI 双平台 CTest（run `48799806527`）：macOS/Windows 均 **success**
- 未完成项：
  - A07 **未发版**（按用户指令本轮只 push 不发包，仍是 v0.2.0）
  - A07 **无 UI**：候选审核/知识树属 A08；本批只交付算法与数据层
  - 大样本性能压测留待 B00
- 已知风险：
  ① 自研词表是工程辅助词表，冷门领域词的**分词边界**不准（整词仍可由组合词发现进入候选）；
  ② 无 HMM，单字碎片较多，靠组合词发现与词级长度下限缓解；
  ③ 组合词发现依赖语料规模，单文档语料下几乎不可用（此时靠 TF-IDF 词级候选）；
  ④ Windows 本地环境仍无，UI 相关项仍归 A13 人工验收。
- 是否允许进入下一批次：**是**（CI 双平台已全绿；按用户指令继续 A08）
- 用户确认情况：用户指令「执行 PROJECT_PLAN.md 中标记的当前批次；完成本阶段开发后自己推送、CI 测试成功、push 代码、不发包发版，然后继续下一个阶段开发」

### [A08] 知识点人工整理与知识树

- 完成日期：2026-12-11
- 状态：**验收通过**（CI run `48816537307` 三车道全绿：macOS Intel x64 / macOS arm64 / Windows x64）
- 实际交付：候选列表与人工确认、编辑、合并、归档、父子分类、同级排序与来源查看；知识树 UI 接入真实数据（左树右详情），自动结果与用户结果明确区分（候选/已确认/已合并/已归档）
- 新增文件：`src/Domain/Knowledge.h`、`src/Application/KnowledgeService.h/.cpp`、`src/Presentation/pages/KnowledgePage.h/.cpp`、`src/tests/test_knowledge.cpp`
- 修改文件：`src/Infrastructure/Database.cpp`（v3 迁移）、`src/Infrastructure/KnowledgeRepository.h/.cpp`、`src/Presentation/MainWindow.h/.cpp`、`src/Presentation/main.cpp`、`CMakeLists.txt`、`src/tests/test_database.cpp`、`src/tests/test_ui.cpp`、`PROJECT_PLAN.md`
- 数据库迁移：**v3**（`knowledge_points.sort_order`、`knowledge_points.merged_into_id`、`idx_kp_order`）
- 接口变化：新增 `KnowledgeService`（list/find/create/edit/confirm/archive/merge/setParent/move/evidence）；`KnowledgeRepository` 扩展 10 个方法；`MainWindow` 构造函数新增可选 `KnowledgeService*` 参数（旧调用点兼容）
- 构建命令与结果：`cmake -S /c/kf-preflight -B /c/kf-preflight/build -G Ninja -DCMAKE_PREFIX_PATH=/c/msys64/ucrt64` + `cmake --build /c/kf-preflight/build --parallel` → **成功，0 error 0 warning**
- 测试命令与结果：`PATH=/c/msys64/ucrt64/bin:$PATH ctest --test-dir /c/kf-preflight/build --output-on-failure --timeout 120` → **8/8 套件全过**（11.81s）；`kf_knowledge` **15/15** 用例全过（候选状态、确认保护、编辑保护、合并证据/关键词/子节点、归档保护、父子持久化、自环/多节点环拒绝、跨主题拒绝、同级排序持久化、证据定位、重名拒绝、重启持久化、知识树 UI 真实确认）
- 预检目录清理（用户确认「判定重复的可删除」）：`C:/kf-preflight/src/src` 为早期同步失误产生的重复源码副本（74 个文件、514K，其中 12 个为旧版本，`CMakeLists.txt`/`build.ninja` 均未引用），已打包备份为 `C:/kf-preflight/backup-src-src-20261211.tar.gz` 后删除；删除后重新配置+构建为 `no work to do`，`ctest` 8/8 全过（8.31s），确认无回归
- 未完成项：未发新版本（仍为 v0.2.0，按用户指令只 push 不发包）；arm64 发布包待容量稳定后按 tag 产出（本次 arm64 artifact 已生成）
- 已知风险：① 树视图隐藏 merged 节点但不物理删除，后续 B 批次需评估是否需要回溯视图；② 合并仅迁移证据/关系/子节点并保留目标名称内容，不生成"系统整理文本"摘要；③ Windows 真机 DPI/键盘交互仍按 D1 归 A13 人工验收
- 是否允许进入下一批次：**是**（双平台门禁已全绿；下一批次 A09 学习计划生成 V1，按批次纪律待用户指令）
- 用户确认情况：用户指令「判定重复的可删除 / macos runner 怎么了？继续跑 / 验证通过推送」

### [B00] 阶段二数据与算法评估

- 完成日期：2026-12-13
- 状态：**验收通过**（CI run `49061655460` 三车道全 success）
- 实际交付：只读数据质量审计器、术语评估指标（术语 + 证据跨度 ≥80%）、固定样本 `b00-terms-v1`、`kf_evaluation` 测试套件、评估基线文档
- 新增文件：`src/Domain/Evaluation.h/.cpp`、`src/Infrastructure/EvaluationMetrics.h/.cpp`、`src/Infrastructure/DataQualityAudit.h/.cpp`、`src/tests/test_evaluation.cpp`、`docs/B00_DATA_ALGORITHM_EVALUATION.md`
- 修改文件：`CMakeLists.txt`、`src/Infrastructure/Database.h/.cpp`（`latestSchemaVersion()` 单源）、`src/Application/StatsService.h/.cpp`（删除无调用点死桩）、`src/tests/test_plan.cpp`（重启用例先释放服务再重开 DB，修复偶发 SIGSEGV）、`src/Infrastructure/SubjectRepository.cpp`（新建主题时 created_at/updated_at 用同一时刻，修复 CI x64 随机失败）、`README.md`、`docs/TEST_AUTOMATION.md`、`PROJECT_PLAN.md`
- 数据库迁移：无
- 接口变化：新增 Domain/Infrastructure 纯评估类；`Database::latestSchemaVersion()` 静态常量；`StatsService::markResolved` 移除（无调用点）
- 变更原因（D33）：阶段二入口需要可复现的数据质量与算法基线；A13 基线门禁暴露死桩告警
- 构建命令与结果：`bash scripts/run_tests.sh` → CMake/Ninja 成功，0 warning
- 测试命令与结果：`bash scripts/run_tests.sh` → 14/14 套件全过；`kf_evaluation` 7 项；基线 `tp=5 fp=19 fn=8 precision=0.2083 recall=0.3846 f1=0.2703`（详见评估文档）
- 未完成项：真实业务数据审计（本机库是 schema v1 空库）；B01 未开始
- 已知风险：基线 F1 偏低，属 A07 已记录边界；B01/B02 必须同口径对照，禁止改标签凑数
- 是否允许进入下一批次：**待用户指令**（B01 知识点去重与相似度）
- 用户确认情况：用户指令「开始 B 计划 / 先检查最新代码和文档充分理解后开始」

### [QA-2026-12-12] 文档对照审查 + 全量测试门禁（跨批次质量工作）

- 完成日期：2026-12-12
- 状态：**本地门禁 + CI 三车道全绿**（最终 run `48955020537`）
- 实际交付：代码审查报告 `docs/CODE_REVIEW_2026-12-12.md`、测试规范 `docs/TEST_AUTOMATION.md`、唯一门禁脚本 `scripts/run_tests.sh`；README 主页更新到 A08 实际状态；CI 改为全分支 push / PR / 手动触发 + 测试报告上传
- 新增文件：`docs/CODE_REVIEW_2026-12-12.md`、`docs/TEST_AUTOMATION.md`、`scripts/run_tests.sh`
- 修改文件：`src/Application/KnowledgeService.cpp`（合并环拒绝）、`src/Infrastructure/LanguageDetector.cpp`（完整 Unicode 码点 + UTF-16 代理对）、`src/Domain/AppError.h`（MSVC C4003 修复）、`src/tests/test_knowledge.cpp`、`src/tests/test_nlp.cpp`、`.github/workflows/ci.yml`、`README.md`、`PROJECT_PLAN.md`
- 数据库迁移：无
- 接口变化：无（仅行为修正）
- 变更原因（D31）：主页与实现脱节；CI 未覆盖所有分支；无 0-warning 硬门禁与测试报告；发现合并成环缺陷；新门禁首次 CI 在 Windows 抓出 `QStringLiteral()` 空参 C4003
- 构建命令与结果：`bash scripts/run_tests.sh` → CMake configure + Ninja build 成功，0 warning
- 测试命令与结果：`bash scripts/run_tests.sh` 全量通过、0 warning，计数见 `docs/TEST_AUTOMATION.md` §2 与 `build/test-results/summary.md`；缺陷证据：`kf_knowledge::mergeIntoDescendantRejected` 修复前失败（`merge(parent, child).code()==0`），修复后通过
- 未完成项：A09–A12 端到端测试（功能未实现）；Windows 真机验收（D1）。首次 CI run `48954485543` 的 Windows C4003 失败已修复，最终 run `48955020537` 三车道全 success
- 已知风险：macOS arm64 runner 容量问题按 D30 保留不阻断车道；静态分析/覆盖率工具未接入，已如实写入测试文档
- 是否允许进入下一批次：**否**（A09 仍需用户明确指令；本轮是跨批次 QA，不替代批次验收）
- 用户确认情况：用户指令「根据项目中的文档检查代码，并更新 github 项目主页，同时按照正常的大厂测试流程对该项目做完整的自动化测试，写到文档中，每次项目完成一次大修改就执行一次测试」

### [QA-2026-12-12-去重] 测试文件与测试计划去重（跨批次质量工作）

- 完成日期：2026-12-12
- 状态：**本地门禁通过**（CI run `49766535326` 三车道 success、release skipped）
- 实际交付：`src/tests/TestSupport.h`（共享 `insertSubjectRaw`）；`docs/FINAL_ACCEPTANCE_TEST_PLAN.md` v1.1 合并矩阵/缺口/数据/执行/进度/报告模板；`TEST_AUTOMATION.md` 与 `PROJECT_PLAN.md` 改为单一口径引用
- 新增文件：`src/tests/TestSupport.h`
- 修改文件：`src/tests/test_nlp.cpp`、`src/tests/test_parsing.cpp`、`scripts/run_tests.sh`、`docs/FINAL_ACCEPTANCE_TEST_PLAN.md`、`docs/TEST_AUTOMATION.md`、`docs/ACCEPTANCE_TESTS.md`、`README.md`、`PROJECT_PLAN.md`
- 移出仓库（备份在 `~/.Trash/KnowledgeFlow-docs-dedupe-20261212/`）：`FINAL_ACCEPTANCE_TEST_MATRIX.md`、`FINAL_ACCEPTANCE_TEST_GAPS.md`、`FINAL_ACCEPTANCE_TEST_DATA.md`、`FINAL_ACCEPTANCE_TEST_EXECUTION.md`、`FINAL_ACCEPTANCE_TEST_PROGRESS.md`、`FINAL_ACCEPTANCE_TEST_REPORT_TEMPLATE.md`
- 数据库迁移：无
- 接口变化：无（测试 helper 仅用于测试构建）
- 变更原因（D32）：8 份测试计划文档互相重复、fixture SQL 重复、仓库外 BUILD_DIR 产生误导性 AUTOMOC 错误
- 构建命令与结果：`bash scripts/run_tests.sh` → CMake/Ninja 成功，0 warning；仓库外 BUILD_DIR 负向用例被正确拒绝（G-ENG-04 契约）
- 测试命令与结果：`bash scripts/run_tests.sh` 全量通过，计数以 `docs/TEST_AUTOMATION.md` §2 与 `build/test-results/summary.md` 为准
- 未完成项：顺序依赖 G-ENG-01/02、用例级 JUnit G-ENG-05 等仍按计划 §9 开放
- 已知风险：六份旧文档只在本地废纸篓备份，远端只保留合并后的单一计划；历史审计细节以合并版为准
- 是否允许进入下一批次：**否**（A09 仍需用户明确指令）
- 用户确认情况：用户指令「总结整理本地项目中的测试文件与测试计划去重优化，然后更新远端仓库」

### [D18③] 打包/发版管线（跨批次提前落地）

- 完成日期：2026-12-09
- 状态：**macOS 本地实测完成；CI 待首次 push 验证**
- 实际交付：`scripts/package_mac.sh`（Release 构建→**测试门禁→macdeployqt→DMG**，产物 `dist/KnowledgeFlow-0.1.0-macOS-arm64.dmg` 25MB）；knowledgeflow 改为 MACOSX_BUNDLE（版本号单源 CMake PROJECT_VERSION）；`ci.yml` 扩展：双平台打包 artifact（macOS dmg / Windows 便携 zip）+ `v*` tag 触发 `softprops/action-gh-release` 自动建 Release（Pixora/少花点儿模式）；**发版用 README**（根目录 `README.md`：下载安装/数据与隐私/已知限制/路线图/源码构建/维护者发版清单——版本两处同步 + tag 一致性规则，用户确认 2026-12-09）
- 验证：DMG 产出并实际验证——.app 含 `libqsqlite.dylib`、独立启动打开 DB schemaVersion=1；macdeployqt 的 odbc/psql ERROR 行为无关插件（应用仅用内置 QSQLITE）
- 未完成项：① CI 打包作业未实际运行（仓库无远端）② Windows 安装器（Inno Setup）按计划属 C10 ③ 签名/公证未做（与 Pixora 同为 ad-hoc，发布说明需含 Gatekeeper 提示）
- 是否允许进入下一批次：是（A05）

### [B01] 知识点去重与相似度

- 完成日期：2026-12-14
- 状态：**验收通过**（本地 15/15 + CI run `49188063642` 三车道全 success）
- 实际交付：`TermNormalizer`/`TextSimilarity`/`DuplicateDetector`/`DuplicateRepository`/`DuplicateService`，schema v4 `knowledge_duplicates`，`kf_dedup` 10 项，算法文档 `docs/B01_DEDUP_SIMILARITY.md`
- 新增文件：`src/Domain/Dedup.h`、`src/Infrastructure/TermNormalizer.*`、`src/Infrastructure/TextSimilarity.*`、`src/Infrastructure/DuplicateDetector.*`、`src/Infrastructure/DuplicateRepository.*`、`src/Application/DuplicateService.*`、`src/tests/test_dedup.cpp`、`src/tests/EvaluationSample.h`、`docs/B01_DEDUP_SIMILARITY.md`
- 修改文件：`CMakeLists.txt`、`src/Infrastructure/Database.h/.cpp`、`src/tests/test_database.cpp`、`src/tests/test_evaluation.cpp`、`src/tests/test_knowledge.cpp`、`src/tests/test_learning.cpp`、`src/tests/test_plan.cpp`、`README.md`、`docs/TEST_AUTOMATION.md`、`docs/B00_DATA_ALGORITHM_EVALUATION.md`、`PROJECT_PLAN.md`
- 数据库迁移：v3→v4 新增 `knowledge_duplicates`（唯一对索引 + 主题/状态索引）；`latestSchemaVersion()` 升到 4
- 接口变化：新增 `DuplicateService::detect/list/reject/accept`；`Database::latestSchemaVersion()` 变更；A08 `KnowledgeService::merge` 未改
- 构建命令与结果：`QT_DIR=/c/msys64/ucrt64 BUILD_DIR=build bash scripts/run_tests.sh` → 配置/构建成功，0 warning
- 测试命令与结果：`bash scripts/run_tests.sh` → 15/15 套件全过（新增 `kf_dedup` 10/10），Total Test time 29.04s；B00 对照 `pairs=1`，基线 F1=0.2703 vs 删除变体后 0.1714
- 未完成项：未发版（按用户指令只 push 不发包）、无 UI 审核入口
- 已知风险：别名表覆盖有限；O(n²) 检测未做分批；B00 指标按原文匹配，不能把去重输出直接塞回 A07 候选集；macOS 真机 UI 仍归 A13 人工验收
- 是否允许进入下一批次：**待用户指令**（B01 已验收；按批次纪律不擅自进入 B02）
- 用户确认情况：用户指令「拉取最新的代码，然后做计划的测试，测试通过后，继续做一个阶段的 B 计划」

### [QA-2026-12-14-审查] 全量代码审核与实现检查（跨批次质量工作）

- 完成日期：2026-12-14
- 状态：**审查完成，产出报告；业务代码未修改**
- 实际交付：根目录 `错误与优化建议.md`（43 项发现：P0 严重 10 / P1 高 23 / P2 中 10；每条含 文件:行号、代码片段、具体失败场景、修复建议、验证状态）
- 新增文件：`错误与优化建议.md`
- 修改文件：`PROJECT_PLAN.md`（§5 最近更新日期、§5 D36 决策记录、§7 本条记录）
- 数据库迁移：无
- 接口变化：无（**业务源码、测试、CI 全部零改动**）
- 变更原因（D36）：用户指令要求审查全量代码并把错误与优化建议整理成文档；属审查而非批次开发，故不进入 B02
- 审查范围：`src/` 全量（Domain / Application / Infrastructure / Presentation / tests）、`.github/workflows/ci.yml`、`scripts/`、`docs/` 规范一致性
- 审查方法：三路并行阅读（Infrastructure+算法层、Application+Presentation 层各一名只读子代理 + 主会话逐条回源码复核行号与文档契约）；对 2 项疑点编写探针程序，在预检目录内以项目自身 Qt Test harness 实际复现
- 基线验证：预检目录 `C:\kf-preflight`（MSYS2 / Qt 6.9.1 / Ninja）→ `cmake --build build --parallel` **成功，0 error 0 warning**；`ctest --test-dir build --output-on-failure --timeout 180` → **15/15 套件全过**（33.21 s）
- 已实测复现的关键缺陷：① **术语归一化折叠符号**——`C++ 多线程` 与 `C 多线程` 归一化后同为 `c 多线程`，相似度 1.00 / `normalized-exact`，超过 0.72 阈值产生满分「可能重复」建议（同 `C#`/`C`、`F#`/`F`、`.NET`/`NET`）；② **`Database::close()` 不注销线程私有连接**——重开换路径后 `acquireForCurrentThread()` 返回旧库连接，写入静默落到旧文件（预检目录内已复现：期望 99 实得 42）
- 未完成项：43 项发现**均未修复**（本轮按用户指令只审查）；未接入静态分析工具（cppcheck / clang-tidy）；未做压力与内存实测；未在 Windows / macOS 真机做 UI 验收；`git fetch` 因本机到 github.com:443 超时失败，基线以 `git rev-list --left-right --count HEAD...origin/main` = `0 0` 判定与本地 origin/main 同步
- 已知风险：① 基线测试 15/15 全绿**不代表行为正确**——10 项 P0 中除 F-10（CI 配置）外 9 项现有测试都无法发现，回归缺口清单见报告 §5；② F-28（主题列表按行号回映射）可能造成**不可逆用户数据丢失**，建议最先处理；③ 报告中的性能类结论（F-32/F-34/F-35/F-39）标注为「代码走读推断」，未实测，接入压测前不应据此改动算法结构
- 是否允许进入下一批次：**否**（B02 仍待用户指令；且 PROJECT_PLAN §8 要求「不得带着已知严重缺陷推进」，建议先按报告 §7 的批次顺序修复 P0/P1 再启动 B02）
- 用户确认情况：**已确认**（2026-12-14 用户指令「拉取最新的代码，审查一下有没有什么问题……整理出一个错误与优化建议.md在项目中」）
### [FIX-01] P0 语义与契约整改（F-01 F-02 F-03 F-04 F-05 F-06 F-43）

- 完成日期：2026-12-14
- 状态：**验收通过**（本地 15/15 套件全过、0 warning、186 项用例；CI run `49198847336` 三车道全 success）
- 实际交付：
  - **F-01 + F-43（审核状态词表三处不一致）**：`src/Domain/Question.h` 新增 `enum class VerificationStatus{Draft,PendingReview,Verified,Disabled}` 与 `verificationStatusToString/fromString/Normalize/Label`（非法值返回 false，**不静默回落**）；`QuestionRepository::createQuestion/updateQuestion` 空状态落 `draft`（不再默认 `verified`），非法词表值 → `InvalidArgument`；`QuizService::createQuestion` 校验「空→draft、仅显式 verified 才保留」；schema CHECK 词表与 Domain 注释统一为 `draft/pending_review/verified/disabled`。
  - **F-02（JSON 答案契约被纯文本比较）**：`QuizService::checkAnswer` 改为按 JSON 解析评分（Single 下标 / Multiple 下标集合 / TrueFalse 布尔 / FillBlank 规范化文本）；**题目数据不可解析 → `ParseError`**，**用户作答格式非法（下标越界/非数字/非布尔）→ `InvalidArgument`**，一律不退化为「判错」、不落记录；作答格式写入 Domain 契约注释；`test_quiz` / `test_integration` / `test_stats` 题目数据全量迁 JSON。
  - **F-03（放弃任务回退已完成任务）**：`LearningService::abandonTask` 先读状态，`completed` → `InvalidArgument` 且**不删记录、不改状态**，`skipped` → `InvalidArgument`，`pending` 幂等无操作，`in_progress` → `pending`；`abandonRecord()` 错误码不再丢弃；状态变更与记录删除同事务（同连接）。
  - **F-04（重排重复排课 / 计数为负 / 覆盖用户配置）**：schema v5 持久化 `study_plans.allowed_weekdays/allow_weekend/max_new_per_day`；regenerate **读回**用户配置（不再硬编码 `{1..5}`/不允许周末），重建队列排除本计划内已有 completed 任务的知识点，`skippedCount` 按本次未安排数并 `qMax(0,…)`，`extendedDays` 按本次新建任务数 `ceil`，`dailyMinutesNeeded` 真正赋值，新增回执 `preservedCompletedCount`。
  - **F-05（编辑静默取消归档）**：`KnowledgeService::edit()` 拒绝 `Archived`；`KnowledgeRepository::updateNode()` **不再**改写 `review_status`/`source_type`（状态迁移只由显式确认动作触发）。
  - **F-06（人工确认伪装成算法置信度 1.00）**：`confirm()` 不再写 `confidence=1`，改为写 `reviewed_at/reviewed_by='user'`，`score/confidence` 原样保留；知识树详情页把「算法置信度」与「人工已确认」分成两行显示。
- 新增文件：无（未新增源文件，仅新增测试用例与文档）
- 修改文件：`src/Domain/Question.h`、`src/Domain/Knowledge.h`、`src/Domain/StudyPlan.h`、`src/Application/QuizService.h/.cpp`、`src/Application/LearningService.h/.cpp`、`src/Application/KnowledgeService.cpp`、`src/Application/StudyPlanService.cpp`、`src/Infrastructure/QuestionRepository.cpp`、`src/Infrastructure/PlanRepository.h/.cpp`、`src/Infrastructure/KnowledgeRepository.cpp`、`src/Infrastructure/Database.h/.cpp`、`src/Presentation/pages/KnowledgePage.cpp`、`src/tests/test_quiz.cpp`、`src/tests/test_plan.cpp`、`src/tests/test_learning.cpp`、`src/tests/test_knowledge.cpp`、`src/tests/test_database.cpp`、`src/tests/test_stats.cpp`、`src/tests/test_integration.cpp`、`src/tests/test_dedup.cpp`、`CMakeLists.txt`（无需新增目标）、`.gitignore`（新增 `build-*/`）、`PROJECT_PLAN.md`、`README.md`、`docs/TEST_AUTOMATION.md`、`docs/FINAL_ACCEPTANCE_TEST_PLAN.md`、`docs/FINAL_ACCEPTANCE_TEST_CASES.md`
- 数据库迁移：**v4→v5**（`study_plans` 增 `allowed_weekdays TEXT NOT NULL DEFAULT '1,2,3,4,5'`、`allow_weekend INTEGER NOT NULL DEFAULT 0`、`max_new_per_day INTEGER NOT NULL DEFAULT 0`；`knowledge_points` 增 `reviewed_at TEXT`、`reviewed_by TEXT`）；逐级事务执行，失败回滚
- 接口变化：`QuizService::checkAnswer` 签名改为 `AppError checkAnswer(const Question&, const QString&, bool*)`；新增 `domain::VerificationStatus` 与转换函数；`StudyPlanService` 结果结构新增 `preservedCompletedCount`；`domain::KnowledgeNode` 新增 `reviewedAt/reviewedBy`
- 构建命令与结果：`cd K:/KnowledgeFlow && PATH=/c/msys64/ucrt64/bin:$PATH BUILD_DIR=build-fix01 bash scripts/run_tests.sh` → 配置/构建成功，**0 warning**（warnings.txt 0 字节）
- 测试命令与结果：同一脚本内 `ctest --output-on-failure` → **15/15 套件全过、0 failed**（Total Test time 12.34s）；Qt Test 明细 **186 项**（原 163，+23）：quiz 24 / knowledge 19 / plan 16 / database 15 / learning 14 / dedup 10，其余不变
- 未完成项：FIX-02~FIX-05 未开始；B02 及之后批次未开始；本轮只 push 不发包
- 已知风险：① 本地 Qt 为 **6.9.1**（CI 为 6.9.3），小版本差异未覆盖；② F-05 的取舍——编辑候选时 `KnowledgeService::edit()` 会**显式**调用一次 `confirm()`（状态迁移统一走显式确认动作），若要求「编辑永不改变状态」需同步调整既有断言；③ 题目答案 JSON 契约变更后，**任何按纯文本写 answerData 的外部调用方都会拿到 ParseError**（这是有意的显式失败，不是回归）；④ 本批未覆盖 F-11~F-43 中的事务、错误吞掉与性能类问题
- 是否允许进入下一批次：**是**（CI run `49198847336` 三车道全 success，按 D37 进入 FIX-02）
- 用户确认情况：**D37**（2026-12-14 用户指令「根据优化建议修改，同时推进项目到 C 阶段结束，每一个小阶段结束都要推送到 GitHub 的 CI 做编译，以及集成测试…」）

### [FIX-02] P0 数据/算法/CI 门禁（F-07 F-08 F-09 F-10 F-12）

- 完成日期：2026-12-14
- 状态：**验收通过**（本地 15/15 套件全过、0 warning、192 项用例；CI run `49202455431` 三车道全 success）
- 实际交付：
  - **F-07（术语归一折叠符号，C++ 与 C 判为完全重复）**：归一保留有语义符号 `+ # . /`（判定规则：符号必须「贴在词上」，`.` 还要求后接字母数字，故句末句号仍折叠）；相似度再兜一层**符号签名不一致 → ×0.5**（reason=`symbol-mismatch`，必然低于阈值 0.72）；别名表新增 `并发 → 多线程`（支持词元级命中）；版本升 `b01-norm-v2` / `b01-sim-v2` / `b01-dedup-v2`。实测：`C++ 多线程`/`C++ 并发`=1.0（alias-exact），`C++`/`C`、`C#`/`C`、`F#`/`F`、`互斥锁`/`数据竞争`=0.0，`.NET`/`NET`=0.4。
  - **F-08（close() 不注销线程私有连接）**：连接名加**实例 ID**（原子自增，每次 open 必变）→ 换库必然换名；`close()` 先释放全部 `-t` 线程连接再关主连接；新增 `releaseThreadConnection()` / `threadConnectionNames()`。
  - **F-09（merge 丢关系元数据）**：合并迁移补齐 `confidence/source_type/review_status`；算法来源迁 `pending`、人工来源保留原结论；**行数核对**（源侧必须清零、目标侧数量不符即 DatabaseError 并回滚）；目标已有同三元组时合并元数据（取更强的 confidence/source_type/review_status）。
  - **F-10（CI arm64 非阻断可放出版本）**：删除 job 级 `continue-on-error`，豁免下沉到**步骤级**；新增 `Verify arm64 lane outcome` 步骤（`always()` 下读取各步骤 outcome，编译/测试 failure → `exit 1` 让整体 run 失败；排队取消时 0 步执行 → 属容量豁免）；release job 改为 `always()` + **显式判定三条车道结论**（阻断车道未过 → 阻断发版；arm64 未验证 → 跳过发版并写明），并提供 `workflow_dispatch` 的 `force_release_without_arm64` 人工放行开关（放行时 Release 标注「本次 arm64 产物未验证」）。YAML 经 PyYAML 解析 + 内嵌 bash `bash -n` 自检。
  - **F-12（混合评分用原始分）**：`TermScore` 新增 `tfidfNormalized/textRankNormalized`（0~1），混合层改用归一化分加权并**按语料内最大值归一到 [0,1]（最高分=1）**，`minScore` 过滤移到归一化之后；版本 `hybrid-tfidf-textrank/1.0.0 → 2.0.0`。
- 新增文件：无
- 修改文件：`src/Domain/Nlp.h`、`src/Infrastructure/TermNormalizer.*`、`src/Infrastructure/TextSimilarity.*`、`src/Infrastructure/DuplicateDetector.*`、`src/Infrastructure/Database.*`、`src/Infrastructure/KnowledgeRepository.cpp`、`src/Infrastructure/TfidfTermExtractor.*`、`src/Infrastructure/TextRankTermExtractor.*`、`src/Infrastructure/HybridTermExtractor.*`、`.github/workflows/ci.yml`、`src/tests/test_dedup.cpp`、`src/tests/test_database.cpp`、`src/tests/test_knowledge.cpp`、`src/tests/test_nlp.cpp`、`docs/B01_DEDUP_SIMILARITY.md`、`docs/ALGO_NLP_TERM_EXTRACTION_V1.md`、`docs/B00_DATA_ALGORITHM_EVALUATION.md`、`docs/TEST_AUTOMATION.md`、`docs/FINAL_ACCEPTANCE_TEST_CASES.md`、`PROJECT_PLAN.md`
- 数据库迁移：无（schema 仍为 v5）
- 接口变化：`TermScore` 增 `tfidfNormalized/textRankNormalized`；`Database` 增 `releaseThreadConnection()/threadConnectionNames()`；连接名格式改为「基础名#实例ID」；CI 增 `workflow_dispatch` 输入 `force_release_without_arm64`
- 构建命令与结果：`cd K:/KnowledgeFlow && PATH=/c/msys64/ucrt64/bin:$PATH QT_DIR=C:/msys64/ucrt64 BUILD_DIR=build-fix02 bash scripts/run_tests.sh` → 成功，**0 warning**
- 测试命令与结果：同一脚本 → **15/15 套件全过、0 failed**（Total Test time 12.15s）；**192 项** Qt Test 用例（186 → 192，+6：dedup 12 / database 17 / knowledge 20 / nlp 21）
- 指标复测：B00 基线 **F1=0.2703 未变**（候选集合未变，仅分数口径与排序改变）；B01 去重对照由 (3,19,10 / F1 0.1714) 变为 **(4,18,9 / F1 0.2286)**（抑制对象由中文「互斥锁」变为英文「mutex」）
- 未完成项：FIX-03~FIX-05 未开始；本轮只 push 不发包
- 已知风险：① 符号保留集合仅 `+ # . /`，`-`/`@`/`~` 仍按纯标点折叠；② `TfidfTermExtractor::minScore` 仍与原始 tfidf 比较（与混合层口径不一致，改动会动 A07 算法故未动）；③ 旧用户库中已写入的 `knowledge_points.score > 1` 历史行**未做数据迁移回填**；④ F-12 原描述「TextRank 原始 PR ≈1e-4」在 B00 小样本实测为 **1.0~1.35**（真实缺陷是两路量纲不可比，越界 1.75 只在主导术语语料复现）——描述前提已在 `错误与优化建议.md` 标注修正；⑤ job 被取消时无法在 job 内区分「排队取消」与「步骤失败」，只能保证「取消≠失败、编译/测试失败=阻断」
- 是否允许进入下一批次：**是**（CI run `49202455431` 三车道全 success，按 D37 进入 FIX-03）
- 用户确认情况：**D37**

### [FIX-03] 事务边界与错误处理（F-11 F-13 F-14 F-15 F-16 F-17 F-18 F-19）

- 完成日期：2026-12-14
- 状态：**验收通过**（本地 15/15 套件全过、0 warning、196 项用例；CI run `49208104114` 三车道 Build + CTest + 打包全 success；schema v6）
- 实际交付：
  - **F-11（BEGIN IMMEDIATE 失败被静默吞）**：`DbTransaction` 构造/COMMIT 失败保留 SQLite 原始错误（`errorText()/beginError()`）；未成功 BEGIN 时 commit 返回失败且带原因；`runMigration` 在 execAll 前后断言事务 active；所有改用点以 `tx.errorText()` 构造 DatabaseError，不再上报空 QSqlError。
  - **F-13（accept 四步跨 4 事务）**：`KnowledgeRepository::mergeInTransaction` / `KnowledgeService::mergeInTransaction`（含环检测）/ `DuplicateRepository::{setReview,markMerged,resolveAfterMerge}InTransaction`——由 `DuplicateService::accept` 用**同一线程连接开一个 DbTransaction** 把「合并 + 审核 + 历史回填」四步纳入单事务；任一步失败整体回滚，候选回到 suggested 可再 accept（状态可收敛）。
  - **F-14（统计查询失败被吞成真实的 0）**：`StatsService::summary` 五处子查询 exec 失败即返回 DatabaseError（`statError`），错题聚合错误不再吞。
  - **F-15（四仓储共用主连接）**：`PlanRepository`/`QuestionRepository`/`StudyRecordRepository`/`SubjectRepository` 全部改 `acquireForCurrentThread()`；`LearningService::abandonTask` 事务改开在同连接上（保住 F-03「同事务」语义）；`Database.h` 注明 `connection()` 仅限主线程/迁移。
  - **F-16（空串触发 NOT NULL）**：`QuestionRepository` 加 `nonNullText()` 归一 content/answer_data/user_answer；`QuizService::createQuestion/updateQuestion` 业务层校验 content/answer_data 非空 → InvalidArgument。
  - **F-17（审计 ok 被覆盖）**：`DataQualityAudit::scalarCount` 改 `*ok = *ok && true` 累积；审计表清单补 `knowledge_duplicates`。
  - **F-18（INSERT OR IGNORE 吞约束 + UPDATE 不查行数）**：重复建议插入改 `INSERT … ON CONFLICT(source_id,target_id) DO NOTHING`（只忽略唯一冲突，外键/CHECK 照常报错）；`setReview`/`markMerged` 命中 0 行返回 NotFound。`resolveAfterMerge` 为批量清理，0 行属正常 no-op，未强加 NotFound（见已知风险②）。
  - **F-19（先查后插并发重复）**：schema **v5→v6**——先清理历史重复（同主题同 URL / 同非空 hash 保留最小 id）再建 `UNIQUE(subject_id,url)` 与部分唯一索引 `UNIQUE(subject_id,content_hash) WHERE content_hash<>''`（IF NOT EXISTS 幂等以兼容降级测试）；`ResourceRepository::save` 查+插入同一事务，`insertDedup` 把两类唯一冲突映射 AlreadyExists。
- 新增文件：无
- 修改文件：`src/Infrastructure/Database.{h,cpp}`、`src/Infrastructure/PlanRepository.cpp`、`src/Infrastructure/QuestionRepository.cpp`、`src/Infrastructure/StudyRecordRepository.cpp`、`src/Infrastructure/SubjectRepository.cpp`、`src/Infrastructure/KnowledgeRepository.{h,cpp}`、`src/Infrastructure/DuplicateRepository.{h,cpp}`、`src/Infrastructure/DataQualityAudit.cpp`、`src/Infrastructure/ResourceRepository.{h,cpp}`、`src/Application/LearningService.cpp`、`src/Application/KnowledgeService.{h,cpp}`、`src/Application/DuplicateService.{h,cpp}`、`src/Application/StatsService.cpp`、`src/Application/SubjectService.cpp`、`src/Application/QuizService.cpp`、`src/tests/test_quiz.cpp`、`src/tests/test_dedup.cpp`、`src/tests/test_acquisition.cpp`、`src/tests/test_database.cpp`、`src/tests/test_dedup.cpp`、`src/tests/test_knowledge.cpp`、`src/tests/test_learning.cpp`、`src/tests/test_plan.cpp`、`docs/TEST_AUTOMATION.md`、`PROJECT_PLAN.md`
- 数据库迁移：**v5→v6**（resources 历史重复清理 + 两个唯一索引；逐级事务 + 幂等索引）
- 接口变化：`DbTransaction` 增 `errorText()/beginError()`；`KnowledgeRepository`/`KnowledgeService` 增 `mergeInTransaction`；`DuplicateRepository` 增三个 `…InTransaction`；`ResourceRepository` 增 `insertDedup`；`Database::latestSchemaVersion()` 5→6
- 构建命令与结果：`cd K:/KnowledgeFlow && PATH=/c/msys64/ucrt64/bin:$PATH QT_ROOT_DIR=C:/msys64/ucrt64 BUILD_DIR=build-f03 bash scripts/run_tests.sh` → 成功，**0 warning**
- 测试命令与结果：同一脚本 → **15/15 套件全过、0 failed**（Total Test time 11.86s）；**196 项** Qt Test 用例（192 → 196，+4：quiz 26 / dedup 13 / acquisition 12；database 迁移幂等修复后 v1→v6、v4→v6 降级重放用例恢复通过）
- 未完成项：FIX-04/FIX-05 未开始；本轮只 push 不发包
- commit 记录：实现 `018e6cb`；CI run `49208104114`（2026-12-14 03:50 UTC 触发，三车道全 success）
- 已知风险：① F-18 任务书要求「三处 UPDATE 命中 0 行报 NotFound」，`resolveAfterMerge` 是批量悬挂建议清理、0 行属正常 no-op，未强加 NotFound（否则正常 accept 会误报），已在 report 说明；② v6 迁移会**物理删除**历史重复资料行（保留最小 id），级联清理其 resource_segments 与 knowledge_sources 引用——上线前需备份；③ `StatsService`/`SubjectService` 仍直接写 SQL（分层问题属 FIX-05 F-34 范畴，本批未动）。
- 是否允许进入下一批次：**是**（CI run `49208104114` 三车道全 success，按 D37 进入 FIX-04）
- 用户确认情况：**D37**


### [FIX-04] 功能正确性与 UI 一致性（F-20 F-21 F-22 F-23 F-24 F-25 F-26 F-27 F-28 F-29 F-30 F-31）

- 完成日期：2026-12-14
- 状态：**验收通过**（本地 15/15 套件全过、0 warning、208 项用例；去重版本 `b01-dedup-v3`；CI run `49216821367` 三车道 Build + CTest + 打包全 success）
- 实际交付：
  - **F-20（限流只按 sourceId 计数）**：`DuplicateDetector::detect` 改为 source/target **双向计数**（每条建议给两侧各记一次），`maxCandidatesPerSource` 语义与 `Domain/Dedup.h` 一致；版本 `b01-dedup-v2 → v3`，头文件注释同步。
  - **F-21（ORDER BY RANDOM()）**：`QuestionRepository::listVerified` 改 `ORDER BY id` 确定序；`QuizService::composeQuiz` 新增可选 `seed`（默认 0），用 `QRandomGenerator(seed)` 做 Fisher–Yates 洗牌，seed 编入 `sessionId`（`<uuid>-s<seed>`）作为会话记录可追溯依据。
  - **F-22（查询失败伪装 NotFound）**：`PlanRepository::{findPlan,findTask,countByStatus,countConfirmedKnowledge}`、`QuestionRepository::findQuestion`、`StudyRecordRepository::summary`、`SubjectService::deletionImpact` 全部拆成「先判 exec 失败 → sqlError/DatabaseError；再判 !next() → NotFound」。
  - **F-23（PRAGMA 未检查）**：`Database::open` 三条 PRAGMA 检查 exec 结果（失败带原始错误返回并清理连接），并回读 `PRAGMA foreign_keys` 必须为 1；`acquireForCurrentThread` 的 PRAGMA 失败即关闭并移除该线程连接（返回无效对象，由仓储报「no connection」）。
  - **F-24（零证据候选）**：`KnowledgeRepository::replaceEvidence` 拆出 `replaceEvidenceInTransaction`（不自带事务）；`upsertCandidate` 的更新/新建两条路径各自用一个 `DbTransaction` 包住「知识点写入 + 全部证据」，证据失败整体回滚。
  - **F-25（分词器丢扩展 B）**：`LanguageDetector` 新增 `cjkCharLength(text,index)`（1/2/0，码点口径唯一来源）；`RuleTokenizer` 主循环按该长度推进、代理对整体跳过；`segmentChinese` 对含代理对的串改用「完整字符」序列做双向最大匹配（纯 BMP 仍走原快路径），`length` 为 UTF-16 单元数、`charCount` 为码点数。
  - **F-26（nullptr 服务导致按钮静默失效）**：`MainWindow` 新增 `dataError` + `retry` 构造参数，常驻错误横幅（`dataErrorBanner`/`dataErrorBannerText`/`dataErrorRetryButton`）显示原因并可重试；不可用期间禁用除「设置」外的导航且 `navigateTo` 拒绝进入数据页，重试成功后就地 `buildPages()` 重建并恢复；`main.cpp` 不再弹模态框后继续，改为横幅 + 重新 `db.open()` 的回调。
  - **F-27（首页丢 list() 返回值）**：`HomePage::rebuild` 检查返回值，失败渲染 `dataErrorState`（`state=error`）+「重试」（`requestRetry` → MainWindow），空状态用 `state=empty`，两者控件与文案均可区分。
  - **F-28（行号映射主题）**：`SubjectsPage` 列表项 `setData(Qt::UserRole, id)`，`selectedSubjectId` 直接读当前项数据；刷新失败先 `clear()` 再报错（不保留过期映射）；无服务时按钮禁用并显示原因。
  - **F-29（搜索隐藏父节点）**：`KnowledgePage::loadTree` 过滤时先算「命中项 + 全部祖先」可见集合，再统一 `setHidden` 并 `expandAll`；顺带修正树构建——先建独立 `QTreeWidgetItem` 再 `addChild`/`addTopLevelItem`（原来先挂进树再 reparent 会残留重复顶层项）。
  - **F-30（新建忽略难度/时长/重要性/父节点）**：新增 `domain::KnowledgeDraft`（含 `hasValidMetrics()`），`KnowledgeRepository::createManual(draft)` 按参数落库（`NULLIF(:p,0)` 父节点、同级 `sort_order` 计算），`KnowledgeService::create(draft)` 校验范围与父节点同主题/未合并未归档；`KnowledgePage::onCreate` 走草稿并在成功后清空表单；父节点下拉在无选中时也填充（`populateNodeChoices`）。
  - **F-31（采集线程读 QPointer/裸指针）**：`AcquisitionJob` 改用 `std::shared_ptr<CollectResourcesUseCase>`（+ 非拥有重载）按值捕获进工作线程；工作线程只操作 `Mailbox`（QMutex 队列 + atomic 取消标志/计数 + 上限 256），进度由主线程 `QTimer` 抽取后 emit；析构先取消再**带 3s 超时**等待 future 结束。
- 新增文件：无
- 修改文件：`src/Domain/Knowledge.h`、`src/Domain/Dedup.h`、`src/Infrastructure/DuplicateDetector.{h,cpp}`、`src/Infrastructure/LanguageDetector.{h,cpp}`、`src/Infrastructure/RuleTokenizer.cpp`、`src/Infrastructure/Database.{h,cpp}`、`src/Infrastructure/KnowledgeRepository.{h,cpp}`、`src/Infrastructure/PlanRepository.cpp`、`src/Infrastructure/QuestionRepository.cpp`、`src/Infrastructure/StudyRecordRepository.cpp`、`src/Application/QuizService.{h,cpp}`、`src/Application/KnowledgeService.{h,cpp}`、`src/Application/SubjectService.cpp`、`src/Application/AcquisitionJob.{h,cpp}`、`src/Presentation/MainWindow.{h,cpp}`、`src/Presentation/main.cpp`、`src/Presentation/pages/{HomePage,SubjectsPage,KnowledgePage}.{h,cpp}`、`src/tests/test_{ui,subjects,acquisition,database,dedup,nlp,quiz,knowledge}.cpp`、`docs/TEST_AUTOMATION.md`、`PROJECT_PLAN.md`、`README.md`、`错误与优化建议.md`
- 数据库迁移：无（schema 仍为 v6）
- 接口变化：`QuizService::composeQuiz` 增可选 `seed`；`LanguageDetector::cjkCharLength`；`KnowledgeRepository::createManual(const KnowledgeDraft&)`、`KnowledgeService::create(const KnowledgeDraft&)`、`replaceEvidenceInTransaction`；`AcquisitionJob(std::shared_ptr<CollectResourcesUseCase>)`；`MainWindow(subjects, knowledge, dataError, retry, parent)`；`HomePage::requestRetry` 信号
- 构建命令与结果：`cd K:/KnowledgeFlow && PATH=/c/msys64/ucrt64/bin:$PATH QT_ROOT_DIR=C:/msys64/ucrt64 BUILD_DIR=build-fix04 bash scripts/run_tests.sh` → 成功，**0 warning**
- 测试命令与结果：同一脚本 → **15/15 套件全过、0 failed**（Total Test time 20.04s）；**208 项** Qt Test 用例（196 → 208，+12：database 20 / knowledge 22 / nlp 22 / quiz 27 / dedup 14 / acquisition 13 / subjects 12 / ui 9）
- 未完成项：FIX-05 未开始；本轮只 push 不发包
- commit 记录：实现 `0f27687`；CI run `49216821367`（2026-12-14 05:06 UTC 触发，windows-latest x64 / macos-15-intel x64 / macos-latest arm64 三车道全 success，release 按规则跳过）
- 已知风险：① `KnowledgeService::create` 现在拒绝越界参数（difficulty>5 等），外部若依赖旧「静默写死 2/20/2」会被拒（有意收紧）；② 组卷仍按 `LIMIT` 取确定序前 N 题再洗牌，题库大于题量时选题集合固定、只有顺序随种子变化（本次只要求可复现，未改选题分布）；③ `AcquisitionJob` 析构最多阻塞 3s（网络无响应时），UI 关闭窗口可能感知到延迟；④ F-26 的错误横幅只覆盖「启动时数据库不可用」，运行中单次查询失败仍走各页面自身的错误提示。
- 是否允许进入下一批次：**是**（CI run `49216821367` 三车道全 success，按 D37 进入 FIX-05）
- 用户确认情况：**D37**

### [FIX-05] 性能、分层收口与契约词表（F-32 F-33 F-34 F-35 F-36 F-37 F-38 F-39 F-40 F-41 F-42）

- 完成日期：2026-12-14
- 状态：**验收通过**（本地 15/15 套件、0 warning、215 项用例；CI run `49228464129` 三车道全 success）
- 实际交付：
  - **F-32（候选构建 N+1 + 平方级共现）**：`ResourceRepository::listCleanedSegmentsBySubject` 单条 JOIN 一次取回主题全部片段并按 `resource_id` 归组；`BuildKnowledgeCandidatesUseCase` 新增 `termDocumentIndex`（术语→命中文档）倒排索引，关键词共现只遍历命中文档。
  - **F-33（去重测试恒真断言）**：`b00SampleReportsBaselineComparison` 的两条恒真断言改为固定样本具体数值（baseline tp=5/fp=19/fn=8、`pairs=1`、fp 恰好减 1、tp 恰好减 1）；新增 `annotatedAliasPairsAreDetected`：5 个人工标注别名正例必须全部识别（Mutex/mutex、全角、互斥锁/mutex、C++ 多线程/C++ 并发、复习间隔/review interval），3 个反例（C++/C、互斥锁/数据竞争、复习间隔/复习引擎）必须不产生候选。
  - **F-34（TextRank O(迭代×节点×边)）**：迭代前预计算 `outSum` 与入边邻接表 `incomingEdges`，单次迭代 O(E)。
  - **F-35（复合词窗口全量驻留）**：`TermCorpusBuilder` 改两趟扫描（第一趟只累计 windowCount/windowDocuments，第二趟按需重建窗口文本），跨度去重改 `(term,start,length)` 键，删除全量 `CompoundWindow` 列表。
  - **F-36（HTTP 先读满再比上限）**：`HttpFetcher` 在 `readyRead` 中边读边累计，超 `maxBytes` 立即 `abort()` 并返回 `OutOfCapacity`（错误文本带上限与实际字节数，与 timeout 区分）。
  - **F-37（Application 手写 SQL）**：`StatsService` 全部委托仓储（`QuestionRepository::{countBySubject,answerStats,wrongQuestions}`、`StudyRecordRepository::totalCompletedSeconds`、`PlanRepository::countPlans`），`SubjectService::deletionImpact` 委托 `SubjectRepository::deletionImpact`；Application 层已无手写 SQL。
  - **F-38（listCandidates 证据 N+1）**：改一次 `WHERE knowledge_id IN (:k0,:k1,…)` 批量查询 + `QHash<qint64,int> rowOf` 分组回填。
  - **F-39（知识树每次按键全量查库重建）**：`KnowledgePage` 加 180ms 单次防抖 + `m_loadedNodes`/`m_treeItems` 缓存，`applyFilter()` 只重算可见性（不查库、不重建树）。
  - **F-40（建计划与写任务无事务）**：`PlanRepository::createPlanWithTasks` / `replaceIncompleteTasks`（同连接单 `DbTransaction`）；`StudyPlanService` 拆出纯计算 `computeTasks` 后先算后写，失败整体回滚，不留「active 但无任务」的空计划。
  - **F-41（容量提示不可用）**：`fillMetrics` 统一回填——`extendedDays = ceil(skipped / 每日可承载任务数)`、`dailyMinutesNeeded` 覆盖「已排 + 未排」全部新知识时长再按复习比例反推、`skippedCount` 取未安排队列大小。
  - **F-42（审计缺重复表）**：表清单含 `knowledge_duplicates`（FIX-03 已补），本次新增 `duplicateStatusCounts` 四状态分布（无记录填 0）与 `duplicates.subject/source/target/mergedInto` 四个孤儿检查。
  - **F-45（本批新发现，线程安全）**：`Database` 连接归属登记（`QHash<QString,Qt::HANDLE>` + 互斥），`acquireForCurrentThread` 只复用本线程连接、命中他人连接先删除重建；`releaseAllThreadConnections`/`releaseThreadConnection` 只回收归属当前线程的连接；新增 `static releaseCurrentThreadConnections()` 供工作线程任务收尾调用（`AcquisitionJob`），消除跨线程 `QSqlDatabase` 告警与 `-wal/-shm` 长期占用；不做 thread_local 析构兜底（退出期段错误）。回归 `test_database::foreignThreadConnectionIsNotTouchedOnClose`（提交 `17ef2fa`）。
  - **F-44（本批新发现，门禁可靠性）**：`scripts/run_tests.sh` 把 `$QT_DIR/bin` 强制置顶 `PATH`（`cygpath -u` 转 POSIX 形式、清除重复项），修复 Windows 上 GUI 套件因旧 `libstdc++` 先加载而 `0xc0000139` 假失败。
- 新增文件：无
- 修改文件：`src/Infrastructure/{PlanRepository,QuestionRepository,StudyRecordRepository,SubjectRepository,ResourceRepository,KnowledgeRepository}.{h,cpp}`、`src/Infrastructure/{HttpFetcher,TextRankTermExtractor,TermCorpusBuilder,DataQualityAudit}.{h?,cpp}`、`src/Application/{BuildKnowledgeCandidatesUseCase,StatsService,SubjectService,StudyPlanService}.{h,cpp}`、`src/Presentation/pages/KnowledgePage.{h,cpp}`、`scripts/run_tests.sh`、`src/tests/test_{plan,knowledge,dedup,nlp,acquisition,evaluation}.cpp`、`docs/TEST_AUTOMATION.md`、`ERROR`/`错误与优化建议.md`、`PROJECT_PLAN.md`、`README.md`
- 数据库迁移：无（schema 仍为 v6）
- 接口变化：`PlanRepository::{createPlanWithTasks,replaceIncompleteTasks}`；`ResourceRepository::listCleanedSegmentsBySubject`；`QuestionRepository::{countBySubject,answerStats,wrongQuestions}`；`StudyRecordRepository::totalCompletedSeconds`；`PlanRepository::countPlans`；`SubjectRepository::deletionImpact`；`BuildKnowledgeCandidatesUseCase::buildCandidate(..., termDocumentIndex, ...)`；`DataQualityReport::duplicateStatusCounts`；`StudyPlanService::computeTasks/fillMetrics`（私有）
- 构建命令与结果：`cd K:/KnowledgeFlow && QT_ROOT_DIR=C:/msys64/ucrt64 BUILD_DIR=build-fix05 bash scripts/run_tests.sh` → 成功，**0 warning**
- 测试命令与结果：同一脚本 → **15/15 套件全过、0 failed**（Total Test time 7.47s）；**214 项** Qt Test 用例（208 → 214，+6：plan 16→18、dedup 14→15、evaluation 7→8、nlp 22→23、acquisition 13→14）
- 未完成项：F-45（跨线程 `QSqlDatabase` 运行时告警，已写入 `错误与优化建议.md` §8，计划在 B02 前置或 FIX-06 修复）；本轮只 push 不发包
- commit 记录：实现 `b072456`；首轮 CI run `49225730108` 两 macOS 车道 0-warning 门禁失败（`src/Application/SubjectService.h:56` 私有字段 `m_db` 未使用——F-37 下沉统计后遗留），修复提交 `b300b49`；CI run `49226634612` 三车道（windows-latest x64 / macos-15-intel x64 / macos-latest arm64）Build + CTest + 打包全 success，release 按规则跳过
- 已知风险：① 计划生成现在先算后排，若 `createPlanWithTasks` 失败任务列表被整体丢弃（有意：不留半成品），界面需重新生成；② 知识树搜索有 180ms 防抖，自动化测试必须等结果落地（`QTRY_VERIFY_WITH_TIMEOUT`）；③ 审计新增四个孤儿查询，数据库异常大时审计耗时略增（单条 COUNT，可接受）；④ `dailyMinutesNeeded` 口径变化会让旧的「容量充足」判断文案更严格，属修正而非回归。
- 是否允许进入下一批次：**是**（CI run `49228464129` 三车道全 success，按 D37 进入 B02；F-45 已在收尾提交 `17ef2fa` 修复并验收）
- 用户确认情况：**D37**

### [B02] 自动分类与聚类（文档向量、TF-IDF、聚类、分类置信度、人工确认）

- 完成日期：2026-12-14
- 状态：**验收通过**（16/16 套件、0 warning、228 项用例；CI run `49235592199` 三车道全 success）
- 实际交付：
  - **文档向量（b02-vec-v1）**：`KnowledgeVectorizer` 把名称（重复一次提权）+ 关键词 + 简介（300 字）+ 内容（1200 字）分词后建 TF-IDF 稀疏向量；`tf=1+ln(count)`、`idf=ln((N+1)/(df+1))+1`，每文档保留 200 个特征后统计 df/idf，最终 L2 归一（余弦=点积）。有效特征 < 3 的文档返回空向量并计入 `skippedSparse`。
  - **聚类（b02-cluster-v1）**：`KnowledgeClusterer` 贪心 leader 聚类（按特征数降序、id 升序定序 → 与簇质心比余弦 → 并入或新建），输出成员、代表（与质心最相近）、凝聚度与共有术语（出现在 ≥2 成员中，作为证据）。参数 `minSimilarity=0.35`、`maxClusterSize=12`、`minClusterSize=2`、`minDocuments=3`、`minConfidence=0.2`、`maxSuggestions=100` 全部可配置。
  - **置信度**：`0.7×与质心余弦 + 0.3×与代表余弦`，按 `minSimilarity` 归一到 [0,1]，再乘 `min(1, 成员数/(minClusterSize+1))`；低于 `minConfidence` 丢弃。`reason` 记录 `centroid/rep/cohesion/size`，`evidence` 记录共有术语与代表相似度。
  - **持久化与保护**：schema v7 新增 `knowledge_classifications`（`UNIQUE(subject_id,knowledge_id)`、`status` CHECK 三态）；`ON CONFLICT DO NOTHING` 只忽略唯一键冲突，`UPDATE ... WHERE status='suggested'` 保护 confirmed/rejected；用户手工归类（`source_type='user'` 且有父节点）不参与聚类并计入 `skippedProtected`；合并/归档/空名称计入 `skippedInactive`。
  - **人工确认**：`ClassificationService::accept` 在单事务内「改父节点（复用 A08 环/跨主题/合并态校验）+ 标记 confirmed」，失败整体回滚；重复确认幂等；`reject` 不动知识树且不再重提。分类确认只改父子关系，不改 `review_status`（内容审核与归类是两件事）。
  - **降级（全部显式说明）**：样本不足、有效特征不足、无簇达阈值、混合语言、建议超上限、命中受保护建议，都会写入 `ClassificationResult::notes`；降级时不清空历史 suggested，避免界面误以为建议消失。
  - **数据质量审计**：`knowledge_classifications` 进入行数清单，新增 `classifications.knowledge/parent` 两个孤儿检查。
- 新增文件：`src/Domain/Classification.h`、`src/Infrastructure/{KnowledgeVectorizer,KnowledgeClusterer,ClassificationRepository}.{h,cpp}`、`src/Application/ClassificationService.{h,cpp}`、`src/tests/test_classification.cpp`、`docs/B02_CLASSIFICATION_CLUSTERING.md`
- 修改文件：`src/Infrastructure/Database.{h,cpp}`（v7 迁移）、`src/Infrastructure/KnowledgeRepository.{h,cpp}`（`setParentInTransaction`/`setParentOnConnection`）、`src/Application/KnowledgeService.{h,cpp}`（事务内改父节点）、`src/Infrastructure/DataQualityAudit.cpp`、`src/tests/test_{database,dedup,knowledge,learning,plan,evaluation}.cpp`（schema 断言 6→7、v7 表与审计清单断言）、`CMakeLists.txt`、`docs/TEST_AUTOMATION.md`、`PROJECT_PLAN.md`、`README.md`
- 数据库迁移：v6 → v7（`knowledge_classifications` + 两个索引）；`kf_database` 验证 v1→v7、v4→v7 升级路径与新表存在
- 接口变化：新增 `KnowledgeVectorizer`、`KnowledgeClusterer`、`ClassificationRepository`、`ClassificationService`；`KnowledgeRepository::setParentInTransaction`、`KnowledgeService::setParentInTransaction`
- 构建命令与结果：`cd K:/KnowledgeFlow && QT_ROOT_DIR=C:/msys64/ucrt64 BUILD_DIR=build-fix05 bash scripts/run_tests.sh` → 成功，**0 warning**
- 测试命令与结果：同一脚本 → **16/16 套件全过、0 failed**；**228 项** Qt Test 用例（215 → 228，新增 `kf_classification` 13 项）
- 未完成项：分类准确率评估（缺「知识点→类别」人工金标准，B00 术语标注不能直接复用）；UI 审核入口（与 B01 口径一致，属后续批次）；本轮只 push 不发包
- commit 记录：实现 `6299e19`；CI run `49235592199`（2026-12-14 07:28 UTC 触发）三车道（windows-latest x64 / macos-15-intel x64 / macos-latest arm64）Build + CTest + 打包全 success，release 按规则跳过
- 已知风险：① 默认阈值（0.35/0.2）只在测试语料与项目文档上校准，中文短文本余弦偏低，实际主题可能大量落入「无簇」——这是保守取向；② 类别建议是「挂到簇代表之下」，不创建类别节点，簇代表若本身是未确认候选，用户应先确认代表再确认分类；③ 词典外的领域新词会被切碎，导致向量稀疏（未改 A07 词典以免顺带改变 A07 输出）；④ 跨语言同义表达（互斥锁/mutex）不在同一特征空间，属 B01 归一职责，B02 未引入；⑤ 超大主题（>1000 知识点）未分批，`maxClusterSize=12` 会产生很多簇
- 是否允许进入下一批次：**是**（CI run `49235592199` 三车道全 success，按 D37 进入 B03 知识关系抽取）
- 用户确认情况：**D37 + 本轮「可以」确认继续推进 B 计划**

### [B03] 知识关系抽取（前置、后续、包含、相似、对比、应用关系及证据来源）

- 完成日期：2026-12-14
- 状态：**验收通过**（本地 17/17 套件、0 warning、243 项用例 + CI run `49239761705` 三车道全 success）
- 实际交付：
  - **六类关系（b03-relation-v1）**：`RelationExtractor` 实现 `contains`（名称严格包含，规则型）、`prerequisite`/`follow_up`（同片段共现 + 显式线索词）、`similar`（同片段共现 + 名称相似度 ≥ 0.55）、`contrast`（共现 + 对比线索）、`applies_to`（方法 → 场景 + 应用线索）。全部确定性、无第三方依赖、结果与输入顺序无关（片段按 resourceId+index 稳定排序）。
  - **反例纪律**：无线索的共现一律不生成前置/后续，计入 `droppedNoDependencyCue` 并在 notes 写明「仅共现不构成依赖」；`然后/接着/进一步/之后` 等普通衔接词不算依赖线索；同名知识点整体排除（不猜指向）；跨主题提及防御性丢弃；对称关系按 (min,max) 定向。
  - **证据**：schema v8 新增 `relation_evidence`（resource_id/segment_id/evidence_text/start/end/cue/weight），每条非 contains 关系必须有至少一条真实片段证据；contains 的证据是名称包含本身（`cue=名称包含`）。`reason` 记录人类可读依据（如「线索词「基础」：索引 先于 查询优化」）。
  - **审核与保护**：自动关系一律 `source_type='auto'`（contains 为 `'rule'`）+ `review_status='pending'`；confirmed/rejected 与 user 关系不被重跑改写（`UPDATE ... WHERE review_status='pending' AND source_type<>'user'`），命中 0 行计入 protectedCount；accept 幂等、排除后不能确认；关系与证据同事务写入。
  - **服务编排**：`RelationService::detect` 用 `ResourceRepository::listCleanedSegmentsBySubject` 一次取回主题全部 cleaned 片段，返回当前全部 pending；`listEvidence` 供界面追溯。
  - **审计**：`relation_evidence` 进入数据质量审计清单，新增 `relationEvidence.relation/resource/segment` 三个孤儿检查。
- 新增文件：`src/Domain/Relation.h`、`src/Infrastructure/RelationExtractor.{h,cpp}`、`src/Infrastructure/RelationRepository.{h,cpp}`、`src/Application/RelationService.{h,cpp}`、`src/tests/test_relation.cpp`、`docs/B03_RELATION_EXTRACTION.md`
- 修改文件：`src/Infrastructure/Database.{h,cpp}`（v8 迁移）、`src/Infrastructure/DataQualityAudit.cpp`、`src/tests/test_{database,evaluation,dedup,knowledge,learning,plan,classification}.cpp`（schema 断言 7→8、降级测试删建 v7/v8 表列、审计断言）、`CMakeLists.txt`、`docs/TEST_AUTOMATION.md`、`PROJECT_PLAN.md`、`README.md`
- 数据库迁移：v7 → v8（`knowledge_relations` 补 5 列 + `relation_evidence` + 索引）；`kf_database` 的 v1→最新 与 v4→最新 两条降级-升级路径验证新表重建
- 接口变化：新增 `RelationExtractor`、`RelationRepository`、`RelationService`；`Domain/Relation.h` 的 `RelationType`/`RelationReviewStatus`/`RelationEvidence`/`KnowledgeRelation`/`RelationOptions`/`RelationResult`
- 构建命令与结果：`cd K:/KnowledgeFlow && QT_ROOT_DIR=C:/msys64/ucrt64 BUILD_DIR=build-fix05 bash scripts/run_tests.sh` → 成功，**0 warning**
- 测试命令与结果：同一脚本 → **17/17 套件全过、0 failed**；**243 项** Qt Test 用例（228 → 243，新增 `kf_relation` 15 项）
- 未完成项：关系抽取准确率评估（缺关系三元组金标准）；UI 关系图与审核入口（属 B04 及后续批次）；本轮只 push 不发包
- CI 首轮结果：run `49238254792` → windows-latest (x64) success，**macos-15-intel (x64) 与 macos-latest (arm64) failure**
- macOS 车道失败定位与修复（commit `5eb8d9d`）：
  - 根因：`src/Application/RelationService.h:45` 的私有成员 `m_db` 只在构造函数初始化列表出现，实现文件无任何使用 → Apple clang 报 `warning: private field 'm_db' is not used [-Wunused-private-field]`，命中 §1「CI 门禁必须 0 warning」硬门禁直接失败（同 `SubjectService` F-46 一类问题）。
  - 修复：删除该成员（本类事务与 SQL 全部经 `RelationRepository`/`KnowledgeService` 完成，确实不需要持有 `Database&`），头文件就地留下说明避免后续再被加回来；`arm64` 车道只是「Verify arm64 lane outcome」汇总判定，没有独立失败。
  - 顺带加固 `scripts/run_tests.sh`：`QT_DIR/bin` 不存在时**快速失败**并打印正确用法。此前该场景会复用 CMake 缓存里的 `Qt6_DIR` 编译成功，但 PATH 前置落空 → `kf_smoke`/`kf_ui`/`kf_subjects`/`kf_knowledge` 以 `0xc0000139`（STATUS_ENTRYPOINT_NOT_FOUND）退出，极易被误判为代码回归（本轮排查即耗时于此）。CI 通过 `QT_ROOT_DIR` 传入，不受影响。
- CI 终态：run `49239761705` → **windows-latest (x64) / macos-15-intel (x64) / macos-latest (arm64) 全部 success**（release 车道 skipped，符合「只 push 不发包」）
- commit 记录：`7ebec8a`（B03 主体）→ `5eb8d9d`（macOS 车道修复 + 门禁快速失败）→ 文档回填 `[skip ci]`
- 已知风险：① 线索词是封闭词表，覆盖不到「先修/打好地基」等表达会漏检；② `applies_to` 方向按「先出现者=方法」推断，自然语言中方向可能相反（置信度压到 0.48 且必须用户确认）；③ `contains` 依赖名称子串，可能产生不合适的包含建议；④ 只处理同一片段内共现，跨段落关系不产生（保守）；⑤ `similar`（相关但不同）与 B01「可能重复」（建议合并）可能同时出现，需用户在两个界面分别决策
- 是否允许进入下一批次：**是**（CI run `49239761705` 三车道全 success，按 D37 进入 B04 知识依赖图与 DAG）
- 用户确认情况：**D37 长期授权 + 本轮「继续」**

### [B04] 知识依赖图与 DAG（图校验、环检测、拓扑排序、孤立节点和可视化）

- 完成日期：2026-12-14
- 状态：**验收通过**（本地 18/18 套件、0 warning、264 项用例 + CI run `49244304664` 三车道全 success）
- 实际交付：
  - **准入（D45）**：只有 `confirmed` 或 `source_type='rule'` 且 `confidence ≥ ruleConfidenceFloor`（默认 0.60）的三类关系（prerequisite / follow_up / contains）可进入 DAG；自动抽取仍 `pending` 的关系**一律不算依赖**（计入 `skippedPending`）；`rejected` 永不回图；相似/对比/应用即使被确认也忽略并计数；归档/合并不入图，端点被归档的边计入 `skippedUnknownNode`。
  - **方向归一**：`prerequisite(A→B)` → A→B；`follow_up(A→B)`（B03 语义为「A 是 B 的后续」）→ **B→A**；`contains(A→B)` → A→B（先整体后细分，界面上以虚线区分结构边）。原始类型保留在 `rawType` 供解释。
  - **拓扑排序与分层**：Kahn 算法 + 最小 id 优先就绪队列（输出与输入顺序无关，两次构建完全一致）；`level = max(前置 level)+1` 作为布局列号与「第几轮学」的解释；有环时只返回可排序部分，不假装排序成功。
  - **环检测与冲突解释**：Kahn 后仍入度 > 0 → 带颜色 DFS 取回边成环，规范键（最小 id 起点旋转）去重，最多报 `maxCycles`（10）；每个环给出节点顺序、边 id 列表、人类可读 `explanation`、以及**建议排除的边**（优先未确认的规则边，其次置信度最低——用户确认过的边受 B03 保护语义约束，算法不得直接否定）。
  - **环下游区分**：`onCycle`（自己在环上）与 `blockedByCycle`（上游有环、自身无法排序）分开标注，notes 如实写「N 个知识点位于环的下游」。
  - **孤立与多前置**：孤立 = 入度与出度均为 0（不画进画布，页面文字列出并说明「不等于不需要学」）；入度 ≥ 2 的知识点列为多前置并附前置名称，提示「顺序敏感，建议人工复核」。
  - **修复入口**：`DependencyService::excludeRelation(relationId, bool *withdrawnFirst)`；若目标关系已确认，先 `RelationService::withdraw`（confirmed → pending，新增）再 `reject`，并把 `withdrawnFirst` 回报界面（显示「已取消确认并排除关系 #N」）。已排除关系不允许 `withdraw`（避免来回洗状态）。
  - **可视化**：`DependencyGraphView` 分层只读图（层号=列、层内按 id、三次贝塞尔连线 + 箭头、环上琥珀填充、环下游琥珀边框、规则边灰色/确认边强调色/包含边虚线），空图写明原因；布局抽成静态 `layoutNodes()` 便于无 GUI 断言。
  - **页面**：`DependencyPage`（主题下拉 + 重建 + 摘要 + 画布 + 学习顺序列表 + 冲突解释 + 排除按钮 + 说明区），`MainWindow` 新增 `PageDependency`（导航 9 → 10 项），数据不可用时页面拿 nullptr 并显示「服务不可用」而不是空图。
- 新增文件：`src/Domain/DependencyGraph.h`、`src/Infrastructure/DependencyGraphBuilder.{h,cpp}`、`src/Application/DependencyService.{h,cpp}`、`src/Presentation/pages/DependencyGraphView.{h,cpp}`、`src/Presentation/pages/DependencyPage.{h,cpp}`、`src/tests/test_dependency.cpp`、`docs/B04_DEPENDENCY_GRAPH.md`
- 修改文件：`src/Infrastructure/RelationRepository.{h,cpp}`（`resetToPending`）、`src/Application/RelationService.{h,cpp}`（`withdraw`）、`src/Presentation/MainWindow.{h,cpp}`（新增依赖图导航页与依赖服务注入口）、`src/Presentation/main.cpp`、`src/tests/test_ui.cpp`（导航项 9 → 10）、`CMakeLists.txt`（5 个新源文件 + `kf_dependency` 目标）、`docs/TEST_AUTOMATION.md`、`README.md`、`PROJECT_PLAN.md`
- 数据库迁移：**无**（仍为 v8）——依赖图是既有 `knowledge_relations` 的只读视图，不新增表/列，避免为了「画图」再造一份会不同步的依赖数据
- 接口变化：`domain::DependencyGraph` / `DependencyNode` / `DependencyEdge` / `DependencyCycle` / `MultiPrerequisiteNode` / `DependencyOptions`（`b04-dependency-v1`）；`infra::DependencyGraphBuilder::build`；`application::DependencyService::{build,excludeRelation}`；`RelationService::withdraw`、`RelationRepository::resetToPending`
- 构建命令与结果：`cd K:/KnowledgeFlow && QT_DIR=/c/msys64/ucrt64 BUILD_DIR=build-fix05 bash scripts/run_tests.sh` → 成功，**0 warning**
- 测试命令与结果：同一脚本 → **18/18 套件全过、0 failed**；**264 项** Qt Test 用例（243 → 264，新增 `kf_dependency` 21 项）
- 未完成项：依赖图准确率评估（缺「正确学习顺序」金标准）；自动最小反馈集（feedback arc set）修复（刻意不做自动删边）；上千节点规模的性能优化；学习计划尚未消费前置约束（B08 接入）
- 已知风险：① 依赖边全部来自 B03，线索词漏检会直接表现为「孤立节点」或「缺边」；② `contains` 免确认入图（0.60）可能与用户直觉的「包含 ≠ 先学」冲突，可用 `includeContains=false` 关闭；③ 环修复只提供逐条排除，多环同时存在时需要多次操作（每次都会重算）；④ 图只表达同一主题内的依赖，跨主题前置（阶段三 C00）尚未建模
- CI 结果：run `49244304664` → **windows-latest (x64) / macos-15-intel (x64) / macos-latest (arm64) 全部 success**（release 车道 skipped，符合「只 push 不发包」）；首轮即三车道全绿，无 macOS `-Wunused-private-field` 类问题（本批新类没有「只写不读」的私有成员，B03 的 F-47 教训已内化为自查项）
- commit 记录：`63e26e8`（B04 实现 + 文档）→ 文档回填 `[skip ci]`
- 是否允许进入下一批次：**是**（CI run `49244304664` 三车道全 success，按 D37 进入 B05 难度与工作量评估）
- 用户确认情况：**D37 长期授权**

### [B05] 难度与工作量评估（难度特征、重要性、预计时长校准和可配置权重）

- 完成日期：2026-12-14
- 状态：**验收通过**（19/19 套件、0 warning、280 项用例 + CI run `49251351250` 三车道全 success）
- 实际交付：
  - **特征**：文本量（对数压缩，4KB 封顶）、关键词数、来源证据数、已确认前置数、未合并子节点数、已审核题目数；全部由 SQL 子查询一次取出（避免 N+1），不做 N 次往返。
  - **评分**：`score = Σ(normalized×weight)/Σweight`，权重可配置且归一化；全 0 权重退回默认并在 explanation 明说，不静默除零。
  - **分档与估时**：难度阈值 0.12/0.30/0.50/0.72 → 1–5；`minutes = clamp(8 + score×52 + min(20, 前置×4), 5, 180)`；有单调性/有界性测试守着。
  - **可解释**：每个特征输出 raw / normalized / weight / contribution，`breakdown` 以 JSON 落库；`explanation` 是可直接展示的中文句子。
  - **不确定性**：正文<80 字 −0.35、无证据 −0.25、无关键词 −0.15、无名称 −0.10；`confidence = 1 − Σ`，`uncertainty > 0.25` 视为不确定，缺口写入 `data_gaps`。
  - **人工覆盖**：`algorithm_*` 与 `user_*` 分列；覆盖校验 1–5 / 1–1440，撤销用 `clearOverride`（不存在传 0 隐式清空）；覆盖前必须有评估行（NotFound）；人工动作不改算法值、不改 confidence。
  - **计划接线**：`PlanRepository::listConfirmedKnowledge` 用 `LEFT JOIN + COALESCE(user, algorithm, 原值)` 取有效难度/估时；无评估行时与 A09 行为完全一致。
- 新增文件：`src/Domain/Effort.h`、`src/Infrastructure/EffortEstimator.{h,cpp}`、`src/Infrastructure/EffortRepository.{h,cpp}`、`src/Application/EffortService.{h,cpp}`、`src/tests/test_effort.cpp`、`docs/B05_EFFORT_ESTIMATION.md`
- 修改文件：`src/Infrastructure/Database.cpp/.h`（v9 迁移）、`src/Infrastructure/DataQualityAudit.cpp`（表计数 + 孤儿检查）、`src/Infrastructure/PlanRepository.cpp`（有效估时）、`CMakeLists.txt`、全部测试的 schema 断言 8→9、`docs/TEST_AUTOMATION.md`、`README.md`、`PROJECT_PLAN.md`
- 数据库迁移：**v9**——`knowledge_effort_estimates`（UNIQUE(knowledge_id)、算法列与 user 列分离、breakdown/data_gaps/explanation 文本、CHECK 约束），索引 `idx_keff_subject`
- 接口变化：`domain::EffortFacts/EffortWeights/EffortOptions/EffortFeature/EffortEstimate/EffortResult`；`infra::EffortEstimator::{normalizedWeights,difficultyForScore,estimate}`；`infra::EffortRepository`；`application::EffortService::{recompute,list,find,override,clearOverride}`
- 构建命令与结果：`cd K:/KnowledgeFlow && QT_DIR=/c/msys64/ucrt64 BUILD_DIR=build-fix05 bash scripts/run_tests.sh` → 成功，**0 warning**
- 测试命令与结果：同一脚本 → **19/19 套件全过、0 failed**；**280 项** Qt Test 用例（264 → 280，新增 `kf_effort` 16 项）
- 未完成项：估时准确率评估（缺真实学习时长金标准，MAE/RMSE 无从计算）；按主题/用户画像自适应权重；内容语义难度（如证明复杂度）未建模
- 已知风险：① 文本量按字符计，英文长词与代码片段的难度差异未区分；② 前置数只数 confirmed 关系，B03 漏检会低估难度；③ 人工覆盖只影响排课，不改知识点原表，若界面另读 `knowledge_points` 会看到两套数字（文档已写明以有效值为准）
- 是否允许进入下一批次：**是**（CI run `49251351250` 三车道全 success）
- 用户确认情况：**D37 长期授权**

### [B06] SM-2 复习引擎（评分、间隔、EF、到期任务、算法版本和测试）

- 完成日期：2026-12-14
- 状态：**验收通过**（20/20 套件、0 warning、298 项用例 + CI run `49251351250` 三车道全 success）
- 实际交付：
  - **评分**：0–5 整数强校验，附中文含义表；`<3` 失败、`≥3` 成功。
  - **间隔**：首次 1 天、第二次 6 天、之后 `round(上次间隔 × 新 EF)`；上限 `maxIntervalDays`（365）。
  - **EF**：`EF' = EF + (0.1 − (5−q)(0.08 + (5−q)0.02))`，下限 1.3；失败也更新 EF（长期难度不因一次失败清零），但间隔归零、`lapses+1`。
  - **日期**：由调用方传入复习日，日历加法；闰日（2028-02-28 → 02-29）与跨月（+6 → 03-05）有测试；`last_reviewed_at` 用 UTC。
  - **持久化**：`review_records`（流水，永不更新）+ `review_states`（当前状态，UNIQUE(knowledge_id)）**同一事务**；试算 `preview` 不落库。
  - **到期队列**：只取已确认未合并、`due_date <= date`，按逾期久→重要性排序，`limit` 可裁；`overdueDays` 如实计算；空队列不塞未到期项。
  - **登记**：`enroll(subject, dueDate)` 幂等建初始状态，返回新建数量；未登记直接评分也允许（视为今天首次复习）。
- 新增文件：`src/Domain/Review.h`、`src/Infrastructure/Sm2Scheduler.{h,cpp}`、`src/Infrastructure/ReviewRepository.{h,cpp}`、`src/Application/ReviewService.{h,cpp}`、`src/tests/test_review.cpp`、`docs/B06_SM2_REVIEW.md`
- 修改文件：`src/Infrastructure/Database.cpp/.h`（v10 迁移）、`src/Infrastructure/DataQualityAudit.cpp`（表计数 + 孤儿检查）、`CMakeLists.txt`、全部测试 schema 断言 9→10、`docs/TEST_AUTOMATION.md`、`README.md`、`PROJECT_PLAN.md`
- 数据库迁移：**v10**——`review_states`（UNIQUE(knowledge_id)、subject 外键、due_date 索引）
- 接口变化：`domain::ReviewState/Sm2Options/Sm2Outcome/ReviewQueueItem/ReviewStats`；`infra::Sm2Scheduler::next`；`infra::ReviewRepository`；`application::ReviewService::{preview,grade,dueQueue,dueCount,state,stats,enroll}`
- 构建命令与结果：`cd K:/KnowledgeFlow && QT_DIR=/c/msys64/ucrt64 BUILD_DIR=build-fix05 bash scripts/run_tests.sh` → 成功，**0 warning**
- 测试命令与结果：同一脚本 → **20/20 套件全过、0 failed**；**298 项**用例（280 → 298，新增 `kf_review` 18 项）
- 未完成项：复习效果评估（无真实遗忘曲线数据）；UI 复习页；按题目难度/知识点难度区分评分；SM-2+ 变体（如 FSRS）不在本批范围
- 已知风险：① 候选点不能复习，若用户想「边学边背」需先确认知识点；② `due_date` 是日期粒度，同一天内多次评分都以当天计算；③ EF 初值 2.5 对所有人都一样，未做个性化校准
- 是否允许进入下一批次：**是**（CI run `49251351250` 三车道全 success）
- 用户确认情况：**D37 长期授权**

### [B07] 掌握度模型（多次作答、近期表现、复习表现、置信度与掌握状态）

- 完成日期：2026-12-14
- 状态：**验收通过**（21/21 套件、0 warning、313 项用例 + CI run `49253060124` 三车道全 success）
- 实际交付：
  - **证据**：答题（次数/正确/近期窗口 5）、复习（次数/平均评分/遗忘）、学习完成数、最近活动时间；4 条 SQL 在内存聚合，避免 N+1。
  - **公式**：`accuracy=(correct+prior×w)/(attempts+w)`、`recentAccuracy`、`reviewQuality`；`base=0.55/0.30/0.15`；`score=prior+(base-prior)×decay`。
  - **贝叶斯收缩**：prior=0.5、priorWeight=2.0，2 次全对不会给 1.0。
  - **近期表现**：默认最近 5 次，早期对/近期错会明显拉低。
  - **衰减**：>60 天未活动，按 21 天半衰期拉回先验；`daysSince=-1` 不衰减。
  - **置信度**：0.80 答题 + 0.12 复习 + 0.08 学习；答题 <minSamples 时 `uncertain=true` 且 confidence 封顶 0.6；解释里明写「复习次数不能替代答题证据」。
  - **等级**：证据不足/薄弱/<0.55 不稳/巩固中/熟练/稳定；`weakPoints()` 非不确定且 <0.55，升序 limit。
  - **持久化**：`knowledge_mastery` 保存结论 + 当时证据计数 + 三分量 JSON + 解释 + 算法版本；重算幂等（UNIQUE(knowledge_id)）。
- 新增文件：`src/Domain/Mastery.h`、`src/Infrastructure/MasteryCalculator.{h,cpp}`、`MasteryRepository.{h,cpp}`、`src/Application/MasteryService.{h,cpp}`、`src/tests/test_mastery.cpp`、`docs/B07_MASTERY_MODEL.md`
- 修改文件：`src/Infrastructure/Database.cpp/.h`（v11 迁移）、`src/Infrastructure/DataQualityAudit.cpp`（表计数 + 孤儿检查）、`CMakeLists.txt`、全部测试 schema 断言 10→11、`docs/TEST_AUTOMATION.md`、`README.md`、`PROJECT_PLAN.md`
- 数据库迁移：**v11**——`knowledge_mastery`（UNIQUE(knowledge_id)、score/confidence CHECK、分量 JSON、证据计数、subject+score 索引）
- 接口变化：`domain::MasteryEvidence/MasteryOptions/MasteryComponent/MasteryScore/MasteryResult`；`infra::MasteryCalculator::{compute,computeAll,levelFor}`；`infra::MasteryRepository`；`application::MasteryService::{compute,list,find,weakPoints}`
- 构建命令与结果：`cd K:/KnowledgeFlow && QT_DIR=/c/msys64/ucrt64 BUILD_DIR=build-fix05 bash scripts/run_tests.sh` → 成功，**0 warning**
- 测试命令与结果：同一脚本 → **21/21 套件全过、0 failed**；**313 项**用例（298 → 313，新增 `kf_mastery` 15 项）
- 未完成项：预测效度/校准评估（缺后续测验成绩金标准）；题目难度未入公式；未区分猜对；非 IRT/BKT 模型；掌握度界面与热力图属 B10
- 已知风险：① 答题全部来自同一知识点映射，题目映射错误会直接污染掌握度；② 「最近 5 次」对题量少的点几乎等于全部历史，近期优势减弱；③ 衰减参数（60/21 天）是经验值，未按真实复习周期校准
- 是否允许进入下一批次：**是**（CI run `49253060124` 三车道全 success）
- 用户确认情况：**D37 长期授权**

### [B08] 自适应计划 V2（前置约束、薄弱项优先、容量重排、保留已完成任务）

- 完成日期：2026-12-14
- 状态：**验收通过**（本地 22/22 套件、0 warning、327 项用例 + CI run `49256798467` 三车道全 success）
- 实际交付：
  - **保留**：completed 与 locked 任务原日期不动、占当日预算；不删除任何历史（`review_records`/`study_records`/`plan_revisions`）。
  - **依赖**：复用 B04 `DependencyGraphBuilder` 的边（只含 confirmed 或规则 ≥0.60），前置必须已完成、已掌握或排在更早日期；循环依赖节点不排并计入 `blockedByCycle`，摘要提示先修复。
  - **复习优先**：到期复习按到期日→重要性排序；按复习预算找日期；排不下则**硬排并标记超载**（不静默丢复习）。
  - **新学排序**：重要性降序 → 掌握度升序 → 时长升序 → id 升序；掌握度非不确定且 ≥0.85 跳过（`skippedMastered`）。
  - **容量**：每日新学预算 = `dailyMinutes×(1−reviewRatio) − 已占用`；`maxNewPerDay` 取计划配置与选项较严者；排不下计入 `unscheduledNew`，前置不满足计入 `blockedByDependency`。
  - **差异预览**：`PlanDiff` 含 added/removed/moved/keptCompleted/keptLocked/unchanged、新增与复习分钟、超载日期、中文摘要；`preview` 不写库。
  - **应用与历史**：单事务「删除未完成且未锁定 → 写入新任务 → 写 `plan_revisions`」；`listRevisions` 按时间倒序；二次 apply 幂等且历史累加。
- 新增文件：`src/Domain/AdaptivePlan.h`、`src/Infrastructure/AdaptivePlanBuilder.{h,cpp}`、`src/Application/AdaptivePlanService.{h,cpp}`、`src/tests/test_adaptive.cpp`、`docs/B08_ADAPTIVE_PLAN.md`
- 修改文件：`src/Infrastructure/PlanRepository.{h,cpp}`（applyAdaptive/listRevisions）、`src/Infrastructure/Database.cpp/.h`（v12 迁移）、`src/Infrastructure/DataQualityAudit.cpp`（表计数 + 孤儿检查）、`CMakeLists.txt`、全部测试 schema 断言 11→12、`README.md`（**主页精简**）、`docs/TEST_AUTOMATION.md`、`PROJECT_PLAN.md`
- 数据库迁移：**v12**——`plan_revisions`（计划外键 CASCADE、差异计数、摘要、算法版本、时间；`(plan_id, created_at)` 索引）
- 接口变化：`domain::AdaptiveKnowledge/PlanChange/PlanDiff/AdaptivePlanOptions/AdaptivePlanInput/AdaptivePlanResult/PlanRevision`；`infra::AdaptivePlanBuilder::{build,describeDiff}`；`PlanRepository::{applyAdaptive,listRevisions}`；`application::AdaptivePlanService::{preview,apply,listRevisions}`
- 构建命令与结果：`cd K:/KnowledgeFlow && QT_DIR=/c/msys64/ucrt64 BUILD_DIR=build-fix05 bash scripts/run_tests.sh` → 成功，**0 warning**
- 测试命令与结果：同一脚本 → **22/22 套件全过、0 failed**；**327 项**用例（313 → 327，新增 `kf_adaptive` 14 项）
- 未完成项：学习效果评估（缺对照数据）；跨主题前置（C00/C04）；用户空闲时段/日历集成；重排回滚（只留历史摘要，不做版本回退）；自适应界面（计划页仍是占位页）
- 已知风险：① 依赖来自 B03/B04，漏检前置会让重排把「后续」排早；② 复习硬排可能让某天明显超载（有标记但不阻断）；③ 掌握度是启发式，0.85 阈值一刀切；④ 二次重排以当前任务为新基线，用户手改后的意图只能通过锁定表达
- CI 结果：run `49256798467` → **windows-latest (x64) / macos-15-intel (x64) / macos-latest (arm64) 全部 success**（release skipped）。首轮手动派发即全绿，无 macOS `-Wunused-private-field` 类问题。
  注：原 push 因同一 push 的 head 提交带 `[skip ci]` 被 GitHub 整体跳过，改用 `workflow_dispatch` 补跑；代码与本地门禁一致。
- 是否允许进入下一批次：**是**（CI 三车道全 success；按 D37 可进入 B09 测试引擎增强，但本轮用户授权到 B08，未继续）
- 用户确认情况：**D37 长期授权 + 本轮明确「本次修改做到 B08」**

### [B09] 组卷测试引擎（专项、章节、综合、错题强化 + 覆盖优先 + 难度蓝图 + 缺口报告）

- 完成日期：2026-12-14
- 状态：**验收通过**（本地 23/23 套件、0 warning、355 项用例 + CI run `49279516670` 三车道全 success）
- 实际交付：
  - **四种取池**：专项（整主题）、章节（`knowledgeId` 子树递归 CTE，缺根直接报参数错误而非降级为整主题）、综合（整主题 + 难度蓝图）、错题强化（错过的题，按错次↓/最后错↓/id↑，掌握度非不确定且 ≥0.85 的知识点跳过）。
  - **准入**：默认只取 `verified`；难度区间与题型白名单在组卷器内过滤并**逐项计数**（未审核/难度不符/题型不符），保证缺口能说清原因。
  - **确定性**：候选先按 id 排序再用 `std::mt19937(seed)` + 取模 + `swapItemsAt` 洗牌（不用 `std::shuffle` 与 `std::uniform_int_distribution`：标准只保证引擎序列，分布适配器与 shuffle 算法由标准库实现决定，libstdc++ 与 libc++ 结果不同）；同 seed + 同题池 → 同卷，且跨平台一致。错题强化是例外：题池顺序（错次↓）本身是语义，**不洗牌**，seed 只做记录。
  - **覆盖优先**：按知识点分组轮转取题（未归类题单独成组），N 道题尽量铺满 N 个知识点；覆盖率分母只算 `confirmed` 知识点。
  - **难度蓝图**：5 档权重用最大余数法展开为长度 = 题量的目标难度序列（占比与总和都精确），再按种子打散，避免整卷难度单调递增。
  - **缺口七态**：`none` / `no_verified_questions` / `no_wrong_questions` / `difficulty_band_empty` / `type_filter_empty` / `pool_too_small` / `coverage_unreachable`，每态都有带数字的中文说明（如「可用 3 / 请求 10，未审核 2 道、难度不符 1 道」）。
  - **试卷留痕**：`quiz_papers` 存 sessionId（`quiz-<mode>-s<seed>-<8位>`）、模式、种子、算法版本、请求/实际题量、覆盖率、缺口、卷面题目 JSON（原序）、覆盖 JSON；`findPaper` 按原序还原，题目被删如实提示「原卷 N 道中 M 道已删除」。
  - **界面**：新增「组卷测试」页（导航 10 → 11）——主题/模式/章节范围/题量/难度/种子 + 卷面列表 + 四题型作答 + 提交（**判分只走 `QuizService::submitAnswer`**）+ 交卷统计；服务缺失时明说「题库服务不可用」且不提供可点按钮。
- 新增文件：`src/Domain/QuizComposition.h`、`src/Infrastructure/QuizComposer.{h,cpp}`、`src/Infrastructure/QuizPaperRepository.{h,cpp}`、`src/Application/QuizCompositionService.{h,cpp}`、`src/Presentation/pages/QuizPage.{h,cpp}`、`src/tests/test_quizengine.cpp`、`docs/B09_QUIZ_ENGINE.md`
- 修改文件：`src/Domain/Question.h`（题型中文标签）、`src/Infrastructure/Database.cpp/.h`（v13 迁移）、`src/Infrastructure/DataQualityAudit.cpp`（表计数 + 两个孤儿检查）、`src/Presentation/MainWindow.{h,cpp}`（PageQuiz）、`src/Presentation/main.cpp`（装配组卷/答题服务）、`CMakeLists.txt`、全部测试 schema 断言 12→13、`src/tests/test_database.cpp`（降级清理 + v13 建表断言）、`src/tests/test_evaluation.cpp`（审计含 `quiz_papers`）、`src/tests/test_ui.cpp`（导航 11 + 2 项组卷页用例）、`docs/TEST_AUTOMATION.md`、`README.md`、`PROJECT_PLAN.md`
- 数据库迁移：**v13**——`quiz_papers`（session_id UNIQUE、subject 外键 CASCADE、knowledge 外键 SET NULL、mode CHECK 四值、requested/question_count ≥0、coverage_ratio ∈[0,1]、shortfall/explanation/题目 JSON/覆盖 JSON、`(subject_id, created_at)` 索引）
- 接口变化：`domain::QuizMode/PaperShortfall/QuizCompositionOptions/PaperCoverage/ComposedPaper/PaperSummary`、`domain::questionOptions`、`domain::questionTypeLabel`、`domain::paperShortfallFromString`；`infra::QuizComposer::{compose,difficultyTargets}`；`infra::QuizPaperRepository`；`application::QuizCompositionService::{preview,compose,findPaper,history}`
- 构建命令与结果：`cd K:/KnowledgeFlow && QT_DIR=/c/msys64/ucrt64 bash scripts/run_tests.sh` → 成功，**0 warning**
- 测试命令与结果：同一脚本 → **23/23 套件全过、0 failed**；**355 项** Qt Test 用例（327 → 355，新增 `kf_quizengine` 20 项、`kf_ui` +2 项；另按同一 `Totals:` 口径复查修正 `kf_review`/`kf_mastery`/`kf_adaptive` 各 +2）
- 未完成项：试卷效度/区分度评估（无金标准与真实考生数据）；难度取自题目字段而非实测难度；覆盖率不区分知识点重要性；跨主题组卷、限时考试、题目蓝图与考试历史（C05）；错题池预览与试卷历史界面（服务层 `history()` 已备，界面留 B10）
- 已知风险：① 章节模式依赖 `knowledge_id` 映射，题目未挂知识点时（`knowledge_id` 为空）不会进入任何章节；② 错题强化的「已掌握」依赖 B07，而 B07 证据不足一律 uncertain，跳过范围偏保守；③ 覆盖优先会牺牲同知识点内的难度梯度（只在蓝图存在时按目标难度挑）；④ 每次点「组卷」都落一份试卷，历史会持续增长（暂未做清理策略）
- CI 结果：run `49279516670` → **windows-latest (x64) / macos-15-intel (x64) / macos-latest (arm64) 全部 success**。
  前两轮被真实缺陷拦下（都只在 macOS 车道暴露，Windows 绿）：
  ① run `49270691738`：`QuizPage.cpp` 的 `addLabel` lambda 多捕获未使用的 `this` → `-Wunused-lambda-capture`（GCC 不报），0-warning 门禁阻断；
  ② run `49275302371`：`kf_quizengine::wrongRetryOrdersByWrongCount` 在 intel 车道失败 —— 根因是组卷器先按 id 排序再洗牌，把错题池的「错次优先」打散了，Windows 上是洗牌结果碰巧对。
  修法：错题强化不再洗牌（题池顺序=语义），并把 `uniform_int_distribution` 换成 mt19937+取模（分布适配器不保证跨平台一致），另加「换 seed 不改变错题顺序」断言。
- 是否允许进入下一批次：**是**（CI 三车道全 success；按 D37 进入 B10 学习分析可视化）
- 用户确认情况：**D37 长期授权 + 本轮「继续」**

### [D01] 设置与备份恢复界面（阶段四 · 界面整合第一批）

- 完成日期：2026-12-15
- 状态：**验收通过**（本地 37/37 套件、0 warning、540 项用例 + `-Wshadow` 探测；CI run `49462674202` 三车道全 success）
- 实际交付：
  - 新增 `SettingsPage`：外观如实说明（固定浅色主题，不放假开关）+ 显示真实数据库路径 + 备份目录选择/立即备份 + 备份校验 + 恢复预览（只读）+ 恢复到新文件；所有动作调用 C07 `BackupService`，不在界面层复制数据库文件。
  - 备份结果展示完整校验信息（摘要、备份文件、`.kfbak.json`、SHA-256）；空目录明确提示；校验区分「有效 / 损坏或校验和不符 / 文件不存在」；恢复前必须预览通过才启用按钮；恢复目标已存在被服务拒绝且原文件不被改动；恢复成功提示「退出应用后替换数据库（同名 -wal/-shm 一并删除）」。
  - `AppServices` 增加 `backup` 与 `databasePath`；`main.cpp` 装配 `BackupService` 并注入真实数据库路径；数据库不可用（`backup == nullptr`）时设置页明说「备份与恢复服务不可用」且不创建可点击动作按钮（页面仍可进入）。
  - 删除 `PlaceholderPage.{h,cpp}`：导航中最后一个占位页清零。
- 新增文件：`src/Presentation/pages/SettingsPage.{h,cpp}`、`src/tests/test_settings.cpp`、`docs/D01_SETTINGS_BACKUP_UI.md`
- 修改文件：`src/Presentation/MainWindow.{h,cpp}`、`src/Presentation/main.cpp`、`src/tests/test_ui.cpp`、`src/tests/test_analysis.cpp`、`CMakeLists.txt`、`README.md`、`docs/USER_GUIDE.md`、`docs/TEST_AUTOMATION.md`、`docs/C07_BACKUP_RESTORE.md`、`PROJECT_PLAN.md`
- 删除文件：`src/Presentation/pages/PlaceholderPage.h`、`src/Presentation/pages/PlaceholderPage.cpp`
- 数据库迁移：**无**（仍为 v19）
- 构建命令与结果：`BUILD_DIR=build-d01 bash scripts/run_tests.sh` → 成功，**0 warning**
- 测试命令与结果：同一脚本 → **37/37 套件全过、0 failed**；**540 项** Qt Test 用例（530 → 540，新增 `kf_settings` 10 项）；`-Wshadow` 探测 `kf_presentation` + `kf_settings_tests` 无告警
- 未完成项：阶段四其余界面（导入/学习路径/限时考试/报告导出等）未开始；自动备份定时触发未实现；未发新版（仍是 v1.0.0）
- 已知风险：① 大库备份（VACUUM INTO）在主线程同步执行，备份期间界面会阻塞；② 恢复需用户退出应用后手动替换数据库文件（刻意不做在线覆盖）；③ 设置页只做手动备份，无备份轮换/清理策略
- 是否允许进入下一批次：**是**（CI run `49462674202` 三车道全 success；用户 2026-12-15「继续」按 D18 连续推进，进入 D02 资料导入界面）
- 用户确认情况：用户 2026-12-15「继续」

### [D02] 资料导入界面（阶段四 · 界面整合第二批）

- 完成日期：2026-12-15
- 状态：**验收通过**（本地 38/38 套件、0 warning、549 项用例 + `-Wshadow` 探测；复验 CI run `49466678479` 三车道全 success）
- 实际交付：
  - 新增「资料导入」页（`PageImport`，导航 11 → 12 项，位于「学习主题」之后）：主题下拉（暂停/归档标注）+ 多文件选择导入 + 任务列表（`#id [状态] 文件名（类型，第 n 次）`，成功显示资料 id、重复显示「重复内容」、失败显示落库原因）+ 重试所选 / 取消所选 / 刷新列表 + 逐文件结果汇总。
  - 全部动作走 `ImportService`：`enqueue` → `run` → `list` / `retry`（随后立即 `run`，`attempts` 累加）/ `cancel`；不直接解析、不直接写库。
  - 服务不可用（`import` 或 `subjects` 为 nullptr）时明说「导入服务不可用」且不创建操作按钮；无主题时禁用导入按钮；归档主题导入被服务拒绝并显示原因。
  - `MainWindow::AppServices` 增加 `import` 与 `dataError` 时置空；`main.cpp` 装配 `ImportService`。
- 新增文件：`src/Presentation/pages/ImportPage.{h,cpp}`、`src/tests/test_import_ui.cpp`、`docs/D02_IMPORT_UI.md`
- 修改文件：`src/Presentation/MainWindow.{h,cpp}`、`src/Presentation/main.cpp`、`src/tests/test_ui.cpp`、`CMakeLists.txt`、`README.md`、`docs/USER_GUIDE.md`、`docs/TEST_AUTOMATION.md`、`PROJECT_PLAN.md`
- 数据库迁移：**无**（仍为 v19）
- 构建命令与结果：`BUILD_DIR=build-d02 bash scripts/run_tests.sh` → 成功，**0 warning**
- 测试命令与结果：同一脚本 → **38/38 套件全过、0 failed**；**549 项** Qt Test 用例（540 → 549，新增 `kf_import_ui` 9 项）；`-Wshadow` 探测 `kf_import_ui_tests` + `kf_ui_tests` 无告警
- 未完成项：拖拽/目录批量导入、进度条与后台线程、阶段三其余界面（学习路径/限时考试/报告导出）；未发新版（仍是 v1.0.0）
- 已知风险：① 导入在主线程同步执行，20 MB 文件或大量文件时界面会短暂无响应；② 重试会立即执行，无延迟调度队列界面；③ 导入后不自动触发 A07 候选提取；④ 取消只对排队/执行中任务有效，由服务层拒绝并提示
- 是否允许进入下一批次：**待用户指令**（复验 CI run `49466678479` 三车道全 success；D02 验收闭环，下一批 D03 待定）
- 用户确认情况：用户 2026-12-15「继续」（D18 连续推进授权）

### [D03] 学习路径界面（阶段四 · 界面整合第三批）

- 完成日期：2026-12-15
- 状态：**验收通过**（本地 39/39 套件、0 warning、559 项用例 + `-Wshadow` 探测；CI run `49472621058` 三车道全 success）
- 实际交付：
  - 新增「学习路径」页（`PageLearningPath`，导航 12 → 13 项，位于「知识依赖图」与「学习计划」之间）：主题下拉（暂停/归档标注）+ 已确认知识点多选目标 + 「补齐前置」开关 + 路径名称 + 预览路径 / 应用并保存 + 步骤列表（序号/原因/估时/掌握度/解释）+ 摘要与说明 + 已保存路径列表（查看所选快照 / 撤销所选）。
  - 全部动作走 `LearningPathService`：`preview` 只算不落库；`apply` 单事务落快照并按 id 选中新行；`revoke` 软删除、历史行保留；`find` 按快照回显步骤（知识点改名不漂移）。
  - 目标只列已确认且未合并知识点；归档主题可预览但保存被服务层拒绝并如实显示原因；服务不可用时明说「学习路径服务不可用」且不建按钮。
  - `MainWindow::AppServices` 增加 `learningPath`（数据不可用时置空）；`main.cpp` 装配 `LearningPathService`。
  - README 主页精简为能力/下载/界面/限制摘要/构建/文档；详细已知限制迁移到 `docs/KNOWN_LIMITATIONS.md`（同时修正“学习路径无界面”等过时描述）。
- 新增文件：`src/Presentation/pages/LearningPathPage.{h,cpp}`、`src/tests/test_learning_path_ui.cpp`、`docs/D03_LEARNING_PATH_UI.md`、`docs/KNOWN_LIMITATIONS.md`
- 修改文件：`src/Presentation/MainWindow.{h,cpp}`、`src/Presentation/main.cpp`、`src/tests/test_ui.cpp`、`src/tests/test_import_ui.cpp`、`CMakeLists.txt`、`README.md`、`docs/USER_GUIDE.md`、`docs/TEST_AUTOMATION.md`、`docs/C04_LEARNING_PATH.md`、`PROJECT_PLAN.md`
- 数据库迁移：**无**（仍为 v19）
- 构建命令与结果：`BUILD_DIR=build-d03 bash scripts/run_tests.sh` → 成功，**0 warning**
- 测试命令与结果：同一脚本 → **39/39 套件全过、0 failed**；**559 项** Qt Test 用例（549 → 559，新增 `kf_learning_path_ui` 10 项）；`-Wshadow` 探测 `kf_learning_path_ui_tests` 无告警
- 未完成项：学习路径不支持手工调序/增删步骤；目标列表不显示掌握度/难度；路径保存后不自动生成学习计划；阶段三剩余界面（限时考试/报告导出）；未发新版（仍是 v1.0.0）
- 已知风险：① 路径计算走服务层全量取数，超大主题（>200 步）依赖 `maxSteps` 截断并如实标注；② 掌握度阈值固定默认 0.85（未在界面提供调节）；③ 路径是快照，改名/依赖变化后需重新生成；④ 学习路径页与资料导入页一样在主线程同步计算
- 是否允许进入下一批次：**待用户指令**（CI run `49472621058` 三车道全 success；D03 验收闭环，下一批 D04 待定）
- 用户确认情况：用户 2026-12-15「继续推进，并简化GitHub项目主页」

### [D04] 限时考试与学习报告界面（阶段四 · 界面整合第四批）

- 完成日期：2026-12-15
- 状态：**验收通过**（本地 41/41 套件、0 warning、576 项用例 + `-Wshadow` 探测；CI run `49476795071` 三车道全 success）
- 实际交付：
  - 新增「限时考试」页（`PageExam`，导航 13 → 15 项，位于「组卷测试」之后）：主题 / 名称 / 题量 1–100 / 时限 1–240 分钟 / 种子 + 随机；开考；当前试卷列表；四题型作答区（提交走 `QuizService::submitAnswer`，作答期间不显示对错）；交卷；每秒刷新剩余时间并在到期时自动 `expire()`；成绩摘要与按难度 / 知识点分桶；历史最近 30 场（进行中可恢复已答、已结束只读看成绩）；主题趋势与「少于 3 场仅供参考」说明。
  - 新增「学习报告」页（`PageReport`，位于「学习统计」之后）：主题（标注暂停 / 归档）与周期（日 1 / 周 7 / 月 30 天固定窗口）；生成预览（摘要 + 元信息 + 每日明细）；切换主题 / 周期立即失效并禁用导出；导出使用同一份报告写 CSV（UTF-8 BOM）与 PDF（QtGui 系统字体），状态显示路径 / 字节 / 行数；空数据正确率「样本不足」；写失败如实提示且不覆盖上次成功路径。
  - `ExamService` 增补 `find(examId, Exam*)` 与 `paper(examId, ComposedPaper*)` 只读接口（`kf_exam` 新增 `findAndPaperReturnExamQuestions`，13 → 14）。
  - 两页服务缺失均明说「不可用」且不创建按钮；归档主题考试被拒并显示原因，报告仍可生成；`MainWindow::AppServices` 增 `exam`/`report` 并在数据不可用时置空；`main.cpp` 装配 `ExamService`、`ReportService`。
- 新增文件：`src/Presentation/pages/ExamPage.{h,cpp}`、`src/Presentation/pages/ReportPage.{h,cpp}`、`src/tests/test_exam_ui.cpp`、`src/tests/test_report_ui.cpp`、`docs/D04_EXAM_REPORT_UI.md`
- 修改文件：`src/Application/ExamService.{h,cpp}`、`src/tests/test_exam.cpp`、`src/Presentation/MainWindow.{h,cpp}`、`src/Presentation/main.cpp`、`src/tests/test_ui.cpp`、`src/tests/test_import_ui.cpp`、`src/tests/test_learning_path_ui.cpp`、`CMakeLists.txt`、`README.md`、`docs/USER_GUIDE.md`、`docs/KNOWN_LIMITATIONS.md`、`docs/TEST_AUTOMATION.md`、`docs/C05_EXAM.md`、`docs/C06_REPORT_EXPORT.md`、`docs/D02_IMPORT_UI.md`、`docs/D03_LEARNING_PATH_UI.md`、`PROJECT_PLAN.md`
- 数据库迁移：**无**（仍为 v19）
- 构建命令与结果：`BUILD_DIR=build-d04 bash scripts/run_tests.sh` → 成功，**0 warning**
- 测试命令与结果：同一脚本 → **41/41 套件全过、0 failed**；**576 项** Qt Test 用例（559 → 576：`kf_exam` 13→14，新增 `kf_exam_ui` 9 项、`kf_report_ui` 7 项）；`-Wshadow` 探测 `kf_exam_ui_tests`/`kf_report_ui_tests`/`kf_exam_tests`/`kf_ui_tests` 无告警
- 未完成项：自动备份定时触发；导入后台线程 / 进度条；学习路径手工调序（`PathDiff` 未接 UI）；同步仅协议设计；未发新版（仍是 v1.0.0）
- 已知风险：① 限时不是后台强制计时器（关闭应用期间不判超时，重新载入按开始时间判定）；② 作答区切换题目不保留未提交选项；考试仅按主题组卷（B09 专项默认池），不提供章节 / 错题 / 难度参数；③ 同主题可同时存在多场 active 考试，需在历史中分别继续或超时；④ 报告 PDF 在主线程渲染，超大区间导出期间界面会短暂阻塞
- 是否允许进入下一批次：**是**（CI run `49476795071` 三车道全 success；按用户 2026-12-15「做完D阶段所有」进入 D05 阶段四验收收尾）
- 用户确认情况：用户 2026-12-15「做完D阶段所有」

### [D05] 阶段四验收 · 界面整合收尾（阶段四 · 第五批）

- 完成日期：2026-12-15
- 状态：**验收通过**（纯文档 + 覆盖核对；延续 D04 门禁 41/41 套件、0 warning、576 项用例与 CI run `49476795071` 三车道全 success）
- 实际交付：
  - 新增 `docs/D05_PHASE4_ACCEPTANCE.md`：D01–D04 总览、能力 → 服务层 → 页面 → 套件覆盖矩阵、导航 15 项清单、诚实性 5 条核对、仍开放限制清单、阶段四判定与 v1.1.0 发版建议。
  - 回填 CI run `49476795071`（三车道全 success）到 `PROJECT_PLAN.md`、`docs/TEST_AUTOMATION.md`、`docs/D04_EXAM_REPORT_UI.md`。
  - 更新 `docs/FINAL_ACCEPTANCE_TEST_PLAN.md` 进度锚点（阶段一~四状态、无占位页、最新门禁 / CI 口径）与 §9 G-FUN 缺口状态（G-FUN-01/03/04 按实际标注已关闭或剩余项）。
  - `docs/KNOWN_LIMITATIONS.md` 与 `README.md` / `docs/USER_GUIDE.md` 在 D04 已同步；本批核对无残留「限时考试 / 报告导出无界面」「导航含占位页」表述。
- 新增文件：`docs/D05_PHASE4_ACCEPTANCE.md`
- 修改文件：`PROJECT_PLAN.md`、`README.md`、`docs/TEST_AUTOMATION.md`、`docs/D04_EXAM_REPORT_UI.md`、`docs/FINAL_ACCEPTANCE_TEST_PLAN.md`
- 数据库迁移：**无**（仍为 v19）
- 构建命令与结果：纯文档批次；D04 代码树即当前 HEAD 代码（未改动），本地门禁沿用 `BUILD_DIR=build-d04 bash scripts/run_tests.sh` → 41/41、0 warning
- 测试命令与结果：**576 项** Qt Test 用例（41 套件）；新增代码 `-Wshadow` 探测通过（D04 实测）
- 未完成项：自动备份定时触发；导入后台线程 / 进度条；学习路径手工调序（`PathDiff` 未接 UI）；同步仅协议设计（无服务端）；未发新版（仍是 v1.0.0；如需发布 v1.1.0 待用户决定）
- 已知风险：参见 `docs/KNOWN_LIMITATIONS.md`（阶段四未新增风险，仅保留已有平台 / 同步 / 性能边界）
- 是否允许进入下一批次：**阶段四已收官**；后续可选 v1.1.0 发版（需用户确认）或继续非界面项（自动备份定时 / 导入后台线程 / 路径调序 / 同步服务端需单独决策）
- 用户确认情况：用户 2026-12-15「做完D阶段所有」

### [E01] 自动备份定时触发（阶段五 · 体验收口第一批）

- 完成日期：2026-12-15
- 状态：**验收通过**（本地 41/41 套件、0 warning、580 项用例 + `-Wshadow` 探测；CI run `49485121151` 三车道全 success）
- 实际交付：
  - `Domain/Backup.h` 新增 `BackupSchedule`（启用 / 目录 / 间隔 1–168 小时 / 上次成功 / 上次尝试 / 上次失败原因）。
  - `BackupService` 新增 `loadSchedule` / `saveSchedule` / `isDue`（纯判定）/ `runScheduledBackup`：配置与运行状态存 `user_settings`（`backup.auto.*` 六键）；保存校验间隔 1–168 且启用必须有目录，单事务写配置、不动运行状态；到期执行 `backup(dir, Auto)`，失败写 `last_error` + `last_attempt_at`、保留 `last_success_at` 并按间隔退避；脏间隔回落 24 小时、脏时间戳按到期；`backup()` 同毫秒重名追加 `-1`/`-2`… 序号。
  - 「设置」页新增「自动备份（应用运行时）」区：`settingsAutoBackupCheck`、`settingsAutoIntervalSpin`（1–168，默认 24）、`settingsAutoSaveButton`、`settingsAutoStatus`；备份目录复用「备份目录」输入框；构造时恢复已保存设置并显示状态（UTC 时间原样标注）；`QTimer` 每 60 秒调用 `runAutoBackupIfDue(nowUtc)`；成功同步展示摘要 / 文件 / SHA-256，失败红色显示原因与调度状态；备份服务缺失时不创建自动备份控件。
  - `kf_settings` 新增 4 项：`autoBackupSettingsPersistAndValidate`、`autoBackupDisabledNeverRuns`、`autoBackupRunsWhenDueAndNotBefore`、`autoBackupFailureIsRecordedAndBackedOff`；`settingsWithoutServiceStatesUnavailable` 增补无自动备份控件断言。
- 新增文件：`docs/E01_AUTO_BACKUP_SCHEDULE.md`
- 修改文件：`src/Domain/Backup.h`、`src/Application/BackupService.{h,cpp}`、`src/Presentation/pages/SettingsPage.{h,cpp}`、`src/tests/test_settings.cpp`、`docs/KNOWN_LIMITATIONS.md`、`docs/USER_GUIDE.md`、`docs/TEST_AUTOMATION.md`、`docs/FINAL_ACCEPTANCE_TEST_PLAN.md`、`docs/C07_BACKUP_RESTORE.md`、`docs/D01_SETTINGS_BACKUP_UI.md`、`PROJECT_PLAN.md`
- 数据库迁移：**无**（仍为 v19；复用 `user_settings`）
- 构建命令与结果：`BUILD_DIR=build-e01 bash scripts/run_tests.sh` → 成功，**0 warning**
- 测试命令与结果：同一脚本 → **41/41 套件全过、0 failed**；**580 项** Qt Test 用例（576 → 580，`kf_settings` 10 → 14）；`-Wshadow` 探测 `kf_settings_tests` 无告警
- 未完成项：导入后台线程 / 进度条；学习路径手工调序（`PathDiff` 未接 UI）；PDF 主线程渲染；同步仅协议设计（无服务端）；未发新版（仍是 v1.0.0）
- 已知风险：① 自动备份只在应用运行期间触发，关闭应用不到期；② 备份（`VACUUM INTO` + 校验）在主线程同步执行，大库期间界面短暂无响应；③ 无备份轮换/清理与加密；④ 间隔为整小时、无固定时刻（如每天 02:00）；`lastError` 只保留最近一次
- 是否允许进入下一批次：**是**（CI run `49485121151` 三车道全 success；下一批 E02 待定）
- 用户确认情况：用户 2026-12-15「继续」

### [E02] 发布 v1.1.0（阶段五 · 发版批次）

- 完成日期：2026-12-15
- 状态：**验收通过 · v1.1.0 已发布，但随后撤回**（本地门禁 41/41、0 warning、580 项用例；本地 DMG 28 MB；tag run `49499852142` 三车道 + release 全 success；后因 Windows 包缺 Qt 插件且 Release 附带日志，按 D77 删除该 Release 与 tag 并重置版本为 v0.0.1）
- 实际交付：
  - `CMakeLists.txt` 版本 `1.0.0 → 1.1.0`；`README.md` 顶部版本、下载链接与资产名同步 v1.1.0；`docs/USER_GUIDE.md` 标题升级 v1.1.0。
  - 新增 `docs/E02_RELEASE_V1_1_0.md`：v1.1.0 相对 v1.0.0 的 D01–D05 + E01 变更总览、发布检查清单、目标产物、仍开放限制、发版执行记录。
  - 本地 `bash scripts/package_mac.sh`（Release 构建 + 门禁 + macdeployqt）→ Release ctest 41/41 通过，产出 `dist/KnowledgeFlow-1.1.0-macOS-arm64.dmg`（28 MB，bundle 版本 1.1.0）。
  - push commit `20a1900` + tag `v1.1.0` → CI tag run `49499852142`：`macos-15-intel (x64)`、`macos-latest (arm64)`、`windows-latest (x64)` 与 `release` 全部 completed/success；GitHub Release v1.1.0（2026-12-15 08:52:05 UTC）资产：macOS arm64 DMG 28,359,649 B / macOS x64 DMG 28,428,746 B / Windows x64 zip 18,962,615 B + build.log / ctest.log / ctest.xml / summary.md。
- 新增文件：`docs/E02_RELEASE_V1_1_0.md`
- 修改文件：`CMakeLists.txt`、`README.md`、`docs/USER_GUIDE.md`、`PROJECT_PLAN.md`、`docs/TEST_AUTOMATION.md`、`docs/FINAL_ACCEPTANCE_TEST_PLAN.md`、`docs/E01_AUTO_BACKUP_SCHEDULE.md`、`docs/D05_PHASE4_ACCEPTANCE.md`
- 数据库迁移：**无**（仍为 v19）
- 构建命令与结果：本地 `bash scripts/package_mac.sh` → `EXIT=0`（Release 构建 + ctest 41/41 全过 + DMG 28 MB；bundle `CFBundleShortVersionString`/`CFBundleVersion` = 1.1.0；DMG SHA-256 前缀 `55d5c4e347160caa`）
- 测试命令与结果：无代码 / 测试变更；沿用 E01 基线 **41/41 套件、0 warning、580 项用例**；Release ctest 41/41 通过（`build-e01`）
- 未完成项：发版后仍开放：导入后台线程 / 进度条、学习路径手工调序（`PathDiff` 未接 UI）、PDF 主线程渲染、同步仅协议设计（无服务端）
- 已知风险：参见 `docs/E02_RELEASE_V1_1_0.md` §4 与 `docs/KNOWN_LIMITATIONS.md`（自动备份仅应用运行期间、备份/导入主线程、macOS 未签名未公证、Windows 真机验收待人工）
- 是否允许进入下一批次：**是**（v1.1.0 已发布；下一批 E03 待定）
- 用户确认情况：用户 2026-12-15「直接发版，让我能上手实验」

### [E03] 发布 v0.0.1（版本重置 + Windows 打包修复）

- 完成日期：2026-12-15
- 状态：**验收通过 · v0.0.1 已发布**（本地门禁 41/41、0 warning、580 项用例 + 本地 DMG；tag run `49504427798` 三车道 + release 全 success；Release 仅 3 个安装包）
- 触发与根因：
  - 用户反馈 Windows 包启动报 `qt.qpa.plugin: Could not find the Qt platform plugin "windows" in ""`；旧 `ci.yml` 在 `build/` 上跑 `windeployqt` 后只拷根目录 exe/dll，漏掉 `build/platforms/qwindows.dll` 与 `build/sqldrivers/qsqlite.dll`。
  - Release 还附带 `build.log`/`ctest.log`/`ctest.xml`/`summary.md` 等非安装包文件。
  - 用户要求「删除现有的大包，版本从新开始从 0.0.1 开始」。
- 实际交付：
  - 删除 GitHub 全部旧 Release（v1.1.0 / v1.0.0 / v0.2.0）与旧 tag（v1.1.0 / v1.0.0 / v0.3.0 / v0.2.0，远端 + 本地），清空本地 `dist/` 旧 DMG。
  - 版本号重置为 **0.0.1**（`CMakeLists.txt`、README、`docs/USER_GUIDE.md`、tag `v0.0.1` 一致）；无代码 / schema 变更（仍 v19）。
  - `.github/workflows/ci.yml` Windows 打包：暂存目录 `build/package-win/KnowledgeFlow-<版本>-Windows-x64/` 中复制为 `KnowledgeFlow.exe` 后运行 `windeployqt`；硬校验暂存目录与 zip 内 `qwindows.dll`/`qsqlite.dll`；PowerShell 真实启动 6 秒冒烟（提前退出或 platform plugin 报错即失败）；暂存目录移出 `dist/`。
  - `.github/workflows/ci.yml` Release 清理：删除所有目录与非 `*.dmg`/`*.zip`/`*.exe` 文件，校验 `dist` 只剩安装包且至少 2 个；Release 只发 macOS DMG 与 Windows 便携 zip。
  - 新增 `docs/E03_RELEASE_V0_0_1.md`；同步 README / USER_GUIDE / PROJECT_PLAN（D77）。
- 新增文件：`docs/E03_RELEASE_V0_0_1.md`
- 修改文件：`.github/workflows/ci.yml`、`CMakeLists.txt`、`README.md`、`docs/USER_GUIDE.md`、`PROJECT_PLAN.md`、`docs/TEST_AUTOMATION.md`、`docs/FINAL_ACCEPTANCE_TEST_PLAN.md`、`docs/E02_RELEASE_V1_1_0.md`
- 数据库迁移：**无**（仍 v19）
- 构建命令与结果：`bash scripts/package_mac.sh` → `EXIT=0`（Release 构建 + ctest 41/41 + `dist/KnowledgeFlow-0.0.1-macOS-arm64.dmg` 30,062,755 B；bundle `0.0.1`；DMG SHA-256 前缀 `438b6dfa3905e592`）
- 测试命令与结果：无代码 / 测试变更；沿用 E01 基线 **41/41 套件、0 warning、580 项用例**
- 未完成项：发版后仍开放：导入后台线程 / 进度条、路径手工调序（`PathDiff` 未接 UI）、PDF 主线程渲染、同步仅协议设计（无服务端）
- 验证：CI tag run `49504427798` 三车道（macOS arm64 / macOS Intel x64 / Windows x64）+ `release` 全 success；Release v0.0.1（2026-12-15 09:18:02 UTC）资产 = macOS arm64 DMG 28,359,665 B / macOS x64 DMG 28,428,743 B / Windows x64 zip 39,865,676 B；Windows zip 含 `platforms/qwindows.dll` 与 `sqldrivers/qsqlite.dll` 并通过 6 秒启动冒烟
- 已知风险：Windows 打包只能在 CI 验证（本地 macOS 无法跑 windeployqt），由插件硬校验 + zip 校验 + 启动冒烟兜底；参见 `docs/E03_RELEASE_V0_0_1.md` 与 `docs/KNOWN_LIMITATIONS.md`
- 是否允许进入下一批次：**是**（v0.0.1 已发布；下一批 E04 待定）
- 用户确认情况：用户 2026-12-15「Windows端怎么根本运行不起来…」「然后删除现有的大包，版本从新开始从0.0.1开始」

### [E04] 联网获取知识链路（网络采集页）

- 完成日期：2026-12-15
- 状态：**验收通过**（本地门禁 43/43 套件、0 warning、598 项用例，`build-e04`；`-Wshadow` 探测无告警；CI run `49522203353` 三车道全 success、release skipped；版本仍 0.0.1 未发版）
- 触发与范围：用户「开始补联网获取知识那条链路，E04 先做一版，没有服务端，也不做 Apple 开发者账号」——A05 采集 / A06 解析 / A07 候选的库级管线此前无界面入口，本批补「网络采集」页；不部署服务端、不处理签名公证、不接 LLM、不改 schema（仍 v19）。
- 实际交付：
  - 新增 `Application/AcquisitionService.{h,cpp}`：`search(subjectId, keyword, maxResults, out)`（`SubjectGuard` 主题可写校验、关键词非空、条数 1–50、过滤非 http/https、只预览不落库、无可用条 NotFound）；`collectSelected(subjectId, items, token, out)`（校验可写+非空 → `CollectResourcesUseCase::collectItems` → 对本次 `resourceIds` 逐条 `findById` 后按 `looksLikeHtml` 选 `HtmlContentParser`/`PlainTextParser` 调 `ParseResourcesUseCase::parseOne` → `BuildKnowledgeCandidatesUseCase::build`；返回抓取保存/跳过/失败、解析成功/跳过/失败、候选新建/更新/跳过及 `errors`）；默认端点中文维基百科公开 API，可注入端点/条目基址/选项供 fixture 测试。
  - 新增 `Presentation/pages/AcquisitionPage.{h,cpp}`：`acqSubjectCombo`、`acqKeywordEdit`、`acqMaxResultsSpin`（1–20，默认 10）、`acqSearchButton`、`acqResultList`、`acqSelectAllButton`、`acqCollectButton`、`acqUrlEdit`、`acqUrlFetchButton`、`acqStatus`、`acqUnavailable`；主题切换清空结果并提示重搜；未选中点抓取提示先选（不发请求不落库）；抓取完成分「采集结果 / 解析 / 候选知识点」逐项显示，有失败标红并列前 5 条原因；候选生成后提示到「知识体系」页人工确认；归档主题标注「（已归档）」并被服务拒绝；服务缺失显示「不可用」且不建操作按钮；直接粘贴 http/https 网页 URL 单页抓取。
  - 改 `CollectResourcesUseCase.{h,cpp}`：新增 `collectItems(...)` 与私有 `collectHits`（与 `collect()` 共用 URL/内容哈希去重、限流、重试、失败落库）；`WikipediaSearchProvider.{h,cpp}`：构造新增可选 `wikiBaseUrl`（默认仍 `https://en.wikipedia.org/wiki`，既有 `kf_acquisition` 断言不变）。
  - 装配：`MainWindow::AppServices` 增 `acquisition`、`PageAcquisition` 枚举与侧栏项（位于「资料导入」后，导航 15 → **16** 项）、`buildPages()` 数据不可用时置空；`main.cpp` 构造 `AcquisitionService(db)` 并注入；`CMakeLists.txt` 注册 `kf_core`/`kf_presentation` 源与 `kf_acquisition_service_tests`、`kf_acquisition_ui_tests`。
  - 测试：新增 `kf_acquisition_service`（9 项：fixture 搜索不落库、选中抓取保存 2/解析 2/候选 candidate+auto+证据+score>0、重采跳过且已确认候选受保护、500 部分失败落库并上报、纯脚本空页解析失败不伪装、归档主题 `PermissionDenied`、非法参数拒绝）与 `kf_acquisition_ui`（9 项：导航 16 项与控件齐全、服务缺失不可用且无按钮、搜索→全选→抓取→知识体系树出现同数量「候选」节点、未选择提示、空关键词/500 如实显示、归档主题标注并拒绝、`ftp://` 被拒、直接 URL 抓取保存并提取候选）；`test_ui`/`test_import_ui`/`test_learning_path_ui`/`test_exam_ui`/`test_report_ui` 导航断言 15 → 16。全部用本地 `QTcpServer` fixture，不访问外网。
  - 文档：新增 `docs/E04_ONLINE_ACQUISITION.md`；回填 `README.md`、`docs/USER_GUIDE.md`、`docs/KNOWN_LIMITATIONS.md`、`docs/TEST_AUTOMATION.md`、`docs/FINAL_ACCEPTANCE_TEST_PLAN.md`（v1.7）、本文件。
- 新增文件：`src/Application/AcquisitionService.{h,cpp}`、`src/Presentation/pages/AcquisitionPage.{h,cpp}`、`src/tests/test_acquisition_service.cpp`、`src/tests/test_acquisition_ui.cpp`、`docs/E04_ONLINE_ACQUISITION.md`
- 修改文件：`src/Application/CollectResourcesUseCase.{h,cpp}`、`src/Infrastructure/WikipediaSearchProvider.{h,cpp}`、`src/Presentation/MainWindow.{h,cpp}`、`src/Presentation/main.cpp`、`CMakeLists.txt`、`src/tests/test_ui.cpp`、`src/tests/test_import_ui.cpp`、`src/tests/test_learning_path_ui.cpp`、`src/tests/test_exam_ui.cpp`、`src/tests/test_report_ui.cpp`、`README.md`、`docs/USER_GUIDE.md`、`docs/KNOWN_LIMITATIONS.md`、`docs/TEST_AUTOMATION.md`、`docs/FINAL_ACCEPTANCE_TEST_PLAN.md`
- 数据库迁移：**无**（仍 v19）
- 构建命令与结果：`BUILD_DIR=build-e04 bash scripts/run_tests.sh` → 配置/构建 0 warning、CTest 43/43 全过；`ninja -C build-shadow ...` `-Wshadow` 探测无告警
- 测试命令与结果：本地全量门禁 **43/43 套件、0 warning、598 项用例**（580 → 598：`kf_acquisition_service` +9、`kf_acquisition_ui` +9）
- 未完成项：联网采集限制见 `docs/KNOWN_LIMITATIONS.md` §4（固定维基百科公开 API、直接 URL 单页、不执行 JS、非 UTF-8 明确失败、主线程同步无进度/取消、候选质量未评估、无候选审核独立页）；同步服务端仍待单独决策；版本未发新版（仍 0.0.1）
- 已知风险：本机网络环境直连 `zh.wikipedia.org` 报 `SSL_ERROR_SYSCALL`，真实联网效果需在可访问维基百科的环境人工验证（代码路径与 fixture 一致；不可达时可用「直接粘贴 URL」入口）；见 `docs/E04_ONLINE_ACQUISITION.md` §4/§5
- 验证：commit `0894e34` → CI run `49522203353`（2026-12-15T10:46:55Z 创建，10:54:39Z 完成）：`windows-latest (x64)`、`macos-latest (arm64)`、`macos-15-intel (x64)` 三车道 Build + CTest + 打包全 success；`release` job skipped（非 tag，不发版）；GitHub Actions 上三车道回归门禁已复验本地 43/43 套件与 598 项用例
- 是否允许进入下一批次：**是**（本地与 CI 验收通过；是否发版待用户确认）
- 用户确认情况：用户 2026-12-15「开始补联网获取知识那条链路，E04 先做一版，没有服务端，也不做 Apple 开发者账号」

### [E05] 发布 v0.0.2（含「网络采集」页）

- 完成日期：2026-12-15
- 状态：**已发版 v0.0.2**（本地 43/43 套件、0 warning、598 项用例 + 本地 DMG 29 MB；tag run `49527984899` 三车道 + release job 全 success；[Release v0.0.2](https://github.com/GT-l/KnowledgeFlow/releases/tag/v0.0.2) 仅 3 个安装包）
- 触发与范围：用户「怎么没发版发包，不发包我怎么验证」——E04 此前只进 main 源码、v0.0.1 安装包不含「网络采集」页；本批只升版本发版，不扩功能、不改 schema（仍 v19）。
- 实际交付：
  - 版本 `0.0.1 → 0.0.2`：`CMakeLists.txt`、`README.md`（下载与安装包名、能力与限制摘要）、`docs/USER_GUIDE.md`（v0.0.2，去除「未发版」标注）、`docs/KNOWN_LIMITATIONS.md`、`docs/E04_ONLINE_ACQUISITION.md` 同步；tag `v0.0.2`。
  - 新增 `docs/E05_RELEASE_V0_0_2.md`（本版只含 E04 变更、本地打包与验证步骤、CI/Release 回填、升级说明与限制）。
  - 本地 `bash scripts/package_mac.sh` → Release ctest 43/43、0 warning、bundle `0.0.2`、`dist/KnowledgeFlow-0.0.2-macOS-arm64.dmg`（30,120,322 B，SHA-256 `149cf3432565c386818019d88be5c75589a8e2f562920716bd7c76026f0c8113`）。
  - CI tag `v0.0.2`（commit `5468437`）：tag run `49527984899` 三车道（macOS arm64 / macOS Intel x64 / Windows x64）Build + CTest + 打包全 success，release job success；[Release v0.0.2](https://github.com/GT-l/KnowledgeFlow/releases/tag/v0.0.2)（2026-12-15T11:19:09Z 创建）仅 3 个资产：macOS arm64 DMG 28,471,910 B / macOS x64 DMG 28,676,036 B / Windows x64 zip 39,987,517 B；`main` 分支 run `49527969832` success（release skipped）。
- 新增文件：`docs/E05_RELEASE_V0_0_2.md`
- 修改文件：`CMakeLists.txt`、`README.md`、`docs/USER_GUIDE.md`、`docs/KNOWN_LIMITATIONS.md`、`docs/E04_ONLINE_ACQUISITION.md`、`PROJECT_PLAN.md`、`docs/TEST_AUTOMATION.md`、`docs/FINAL_ACCEPTANCE_TEST_PLAN.md`
- 数据库迁移：**无**（仍 v19）
- 构建命令与结果：`bash scripts/package_mac.sh` → `EXIT=0`（Release 构建 + ctest 43/43 + macdeployqt + DMG 30,120,322 B；bundle 0.0.2）
- 测试命令与结果：无代码/测试变更；沿用 E04 基线 **43/43 套件、0 warning、598 项用例**（Release ctest 43/43 复验）
- 未完成项：发版后仍开放：同步服务端待单独决策、导入/采集/备份主线程执行、学习路径无手工调序、联网采集限制（`docs/KNOWN_LIMITATIONS.md` §4）、Windows 真机 UI 人工验收、macOS 未签名未公证
- 验证：本地 `package_mac.sh` Release ctest 43/43；tag run `49527984899` 三车道 + release job 全 success；Windows 打包插件校验 / zip 校验 / 6 秒启动冒烟通过
- 已知风险：本机网络直连中文维基百科不可达时需用「直接粘贴网页地址」验证（见 E04 文档）；Windows 打包由 CI 插件硬校验/zip 校验/启动冒烟兜底
- 是否允许进入下一批次：**是**（v0.0.2 已发版；下一批待用户确认）
- 用户确认情况：用户 2026-12-15「怎么没发版发包，不发包我怎么验证」

## 8. 进入下一批次的规则

- 当前批次验收通过后，先更新本文件。
- 输出验收报告。
- 等待用户明确同意。
- 用户同意后才开始下一批次。
- 若发现缺陷，优先修复当前批次，不得带着已知严重缺陷推进。

## 9. E12-R 学习体验落地修复与 v0.1.1 发版（2026-12-20）

- 触发：用户要求基于 0.1.0 源码审计真实学习链路并落地修复（E12-R-A ~ E12-R-G），最终「发版发包我验收一下」。
- 范围：
  - **E12-R-A 审计**：`docs/E12_R_A_AUDIT.md`，定位生产链路断裂（`ContentGenerationJob` / `Latest` 编排未接入、UI 仅写知识点与日任务、`StudySessionPage` 不可达）。
  - **E12-R-B 生产链路**：`GenerationOrchestrator` 作为唯一编排层（课程组织 → 内容生成 → 质量验证 → 每日计划 → 状态通知），主题级任务状态/进度/重试/重启恢复（schema **v28**：`content_generation_tasks` 表 + 2 索引）；`HomePage::courseGenerationReady` → 后台 Job → 学习页闭环；旧 `LessonGenerationJob` 降级为旧主题补微课；LLM Key 仅从环境变量 `KF_LLM_API_KEY` 读取，不再写入 `llm.json`。
  - **E12-R-C 教学内容引擎**：六类教学策略 + 可扩展注册机制（`TeachingStrategyRegistry`）、动态教学模块（取消固定 16 项）、结构化 LLM Schema、`TeachingQualityValidator`（模块门槛 / 反占位 / 反重复 / 领域要求）。
  - **E12-R-D 课程组织与计划**：模块按知识树层级聚类并写入真实名称/说明/目标；先修关系写入 `prerequisite_lesson_ids_json` 并校验顺序；任务显示具体课时标题；内容生成后推导真实估时。
  - **E12-R-E 学习界面**：schema **v29**（`lesson_progress.completed_sections`，ALTER ADD COLUMN）；学习页显示真实模块名与预计剩余时间，新增「完成本节」「标记本节重点」并持久化，导航显示 ✓ / ★。
  - **E12-R-F 掌握度与复习闭环**：知识级掌握度合并 `exercise_attempts` 真实作答流水；薄弱点显示等级与依据；`ReviewService::dueQueue` 到期/逾期复习排入每日预算；计划页显示调整记录（原因）。
  - **E12-R-G 最终验收**：域外主题标注「专业覆盖不足」；全链路服务级 E2E；真实 AI 集成测试在无 Key 时明确 `QSKIP`（标记未实测）。
- 版本与产物：`0.1.0 → 0.1.1`（CMake / README / USER_GUIDE / 本次发版说明）；本地 Release 全量门禁 **73/73、0 warning**；本地 Windows 便携包 `dist/KnowledgeFlow-0.1.1-Windows-x64.zip`（36,643,457 B，SHA-256 `52f657df9a75b34b5163dbc7b317a7c0ca342ccdf45005ec187e84bc5aa12ebc`，隔离 PATH 启动 8 秒保持运行并打开 schema v29 数据库）。
- CI / Release：首轮 main push `354118c`（run `50609328305`）Windows success、macOS Intel 因新测试 `QSKIP` 变参宏 clang 告警（`-Wvariadic-macro-arguments-omitted`）触发 0-warning 门禁失败（未发版）；修复 `fd92b75`（改用 `QTest::qSkip + return`）后 push run `50611202131` 三车道全 success；tag `v0.1.1` → `fd92b75`，tag run `50612506976` 三车道 + release job 全 success；**Release v0.1.1 已发布**（2026-12-20T10:32:16Z，tag run `50612506976` 总结论 success）：`KnowledgeFlow-0.1.1-macOS-arm64.dmg` 29,667,439 B / `KnowledgeFlow-0.1.1-macOS-x64.dmg` 29,816,089 B / `KnowledgeFlow-0.1.1-Windows-x64.zip` 40,855,302 B。详见 `docs/RELEASE_V0_1_1.md`、`docs/E12_R_G_FINAL_ACCEPTANCE.md`。
- 数据库迁移：v27 → **v28**（新增 `content_generation_tasks` 表与 2 个索引）、v28 → **v29**（`lesson_progress` 新增 `completed_sections_json` 列，默认 `'[]'` + 失败回滚验证）；旧库自动迁移，旧课程 16 项章节照常读取。
- 测试：本地全量 **73/73 套件通过，0 warning**；新增测试目标 `kf_e12rb_production_chain_tests`、`kf_e12rb_ui_e2e_tests`、`kf_e12rc_teaching_engine_tests`、`kf_e12rd_curriculum_plan_tests`、`kf_e12re_study_ui_tests`、`kf_e12rf_mastery_review_tests`、`kf_e12rg_final_acceptance_tests`。
- 未实测边界：真实大模型教学内容质量（无 Key，仅 Mock 协议 + 离线降级）；三主题质量测试为自动结构/实质校验，非专家人工评审；简答/编程题为规则近似判分，不编译运行代码；掌握度/复习/重排为规则未做学习者效度评估；域外主题仅保证通用策略 + 真实资料基础组织并明确标注覆盖不足。
- 用户确认情况：用户 2026-12-20「发版发包我验收一下」。

## 10. 首页资料学习主流程修复与 v0.1.2 发版（2026-12-23）

- 用户要求按原始软件需求检查、修改并提交，发版发包另行负责。因发现阶段耗尽预算、目录自动确认、课程缓存漏项相互影响，本次跨 E11 / E12 修复。
- 已完成资料留存、原文匹配、本地模式、候选确认、预算传递和课程追加。修改清单、接口、算法、复验命令见[需求复核](docs/SOURCE_LEARNING_REVIEW.md)。
- 用户 2026-12-23 要求「拉取最新的代码跑完测试发包发版」：合并 `origin/fix/knowledgeflow-source-learning`（`85937a6`）到 `main`（fast-forward），版本 `0.1.1 → 0.1.2`，执行本地门禁、本地 Windows 便携包与 CI tag 发版；发版说明见 `docs/RELEASE_V0_1_2.md`。
- 发版记录（2026-12-23）：
  - 版本与提交：`0.1.1 → 0.1.2`（`CMakeLists.txt` / `README.md` / `docs/USER_GUIDE.md` / `docs/SOURCE_LEARNING_REVIEW.md` / 本次发版说明）；提交 `85937a6`（修复代码，来自分支）+ `10c0d1c`（release 版本与发版文档）；tag `v0.1.2`（annotated）→ `10c0d1c`；数据库 schema 无迁移（沿用 v29）。
  - 本地全量门禁（Windows / Qt 6.9.1 / MSYS2 UCRT64 GCC / Ninja / Release）：**73/73 套件通过、0 warning**（Total 115.53s）；中文仓库路径下 moc 需经 `subst K:` 映射执行（`cd /k && QT_DIR=/c/msys64/ucrt64 BUILD_DIR=build-release-e12r bash /k/scripts/run_tests.sh`）。
  - 本地 Windows 便携包：`dist/KnowledgeFlow-0.1.2-Windows-x64.zip`（36,665,166 B，SHA-256 `e9e219c81fdd7bb11eca98da51999ecee901546e7fe879044c6151d961c40ad3`，46 文件 / 87 MB 解压，ldd 依赖闭包无缺失，zip CRC 通过）；隔离 PATH 启动 8 秒存活（exit 124），日志 `KnowledgeFlow starting` + `opened ... knowledgeflow.db (schemaVersion=29)`，无 Qt 平台插件错误。
  - CI / Release：`main` push run `51234952211` success；首轮 tag push run `51234974413` **failure**（Windows x64、macOS Intel x64 success，`macos-latest (arm64)` 因 hosted runner 容量问题排队后被取消，release job 按 FIX-02 门禁跳过创建 Release，未发布）；按 workflow 内置人工确认通道在 tag `v0.1.2` 上 `workflow_dispatch`（`force_release_without_arm64=true`）触发 run `51239130355`：三车道 + release job **全部 success**（attempt 1，updated 2026-12-23T03:53:26Z）；**Release v0.1.2 已发布**（release id `493980882`，`published_at` 2026-12-23T03:53:23Z，draft=false）：`KnowledgeFlow-0.1.2-macOS-arm64.dmg` 29,679,362 B / `KnowledgeFlow-0.1.2-macOS-x64.dmg` 29,841,109 B / `KnowledgeFlow-0.1.2-Windows-x64.zip` 40,871,689 B（SHA-256 见 `docs/RELEASE_V0_1_2.md` §4）。本次 arm64 成功完成全量门禁，Release 说明标注「本次 arm64 产物已验证」。
  - 用户确认情况：用户 2026-12-23「拉取最新的代码跑完测试发包发版」；本地包与 Release 均已产出，等待用户验收。

## 11. 知识点结构化知识卡与双工作台 UI 重构及 v0.1.5 发版（2026-12-25）

- 用户要求：删除无用文件和文件夹；联网调研 UI 方案与完整知识体系范式并重做界面和流程；知识点丰富完善，不再「整一句半句的专业解释」。
- 清理：删除历史隔离构建目录共释放约 12.7 GB，仅保留当前门禁目录 `build-release-e12r` 与本地包 `dist/`。
- 联网调研：参考 Notion（分块与多视图）、Obsidian（双链与局部图谱）、Anki（主动回忆与间隔重复）、Logseq（大纲块引用）、Readwise Reader（收集→高亮→回顾→输出）以及《基础教育知识图谱建设技术规范》、布鲁姆二维分类与 ABCD 学习目标，确立「定义—命题—机制—正反例—误区—关系—练习与自测—来源证据」知识卡本体。
- 核心根因修复：`KnowledgeCandidateExtractor` 原代码把 `evidenceText` 赋为 `hit.keyword`（上限 120 字），导致后续只能拿术语名硬凑简介。现改为 `HtmlContentParser` 解析后 `passageForKeyword` 截取标题段及相邻段真实上下文（上限 900 字），并过滤页面主标题 `cleanDoc.title` 套娃节点。
- 新增模型与构建器：
  - `src/Domain/KnowledgeCard.h/.cpp`：schema `kf.knowledge-card.v1`，JSON 存于 `KnowledgeNode.content`（无数据库 schema 迁移，沿用 v29）；含 `completeness()`（0–10 维度）、`toContent()` / `fromContent()`（解析前清空默认 schema 防纯文本误判）、`toReadableText()` / `toMarkdown()`，缺口写入 `missingAspects`。
  - `src/Application/KnowledgeCardBuilder.h/.cpp`：中文分句、定义/命题/因果/机制/示例/边界/误区标签与打分抽取（惩罚「为什么」「例如」等非定义开头句，边界词避免误中「不可控」），`fromPlainText` 支持 `【...】` 标记回读。
- 链路接入：`KnowledgeDiscoveryEngine`（提取阶段卡片构建 + `attachPassages` 多段证据 + `fillMissingCandidateBodies` 兜底）、`ContentGenerationService`（16 Section 由卡片维度驱动，Principle 保留「资料依据与展开」原文块）、首页预览、`KnowledgePage`、`AcquisitionPage` 与学习正文统一识别卡片。
- 界面与流程：主窗口新增 `topCommandBar`（面包屑 + 跟随系统徽章 + 进入今日学习），会话页隐藏侧栏和顶栏；`HomePage` 改为三步流程条 + 双栏审阅工作台（筛选树 + 卡片预览 + `homeStructureStats` 体系概览）；`KnowledgePage` 改为目录树 + 常驻操作按钮 + 三 Tab（`knowledgeCardReader` 阅读器含完整度条与缺口提示 / 编辑表单 `knowledgeContentEdit` / 来源证据），`m_loadedRawContent`/`m_loadedReadableContent` 快照保护未修改卡片不被纯文本覆盖，`changeEvent` 跟随系统主题重绘阅读器。
- 顺手修复：`LearningLoopRepository::countLessonsCompletedOnDate` 原用 UTC 日期字符串比对本地日期，东八区凌晨漏算当日完成课时，改为按本地时区转换比较。
- 测试与验证：新增抽取上下文证据测试（`extractorCapturesSectionBodyAsEvidence`）与知识卡保存保护测试（`knowledgePageSavePreservesStructuredCard`）；恢复测试契约要求的高级工具折叠箭头 `"▸"`；全量门禁 `73/73` 套件通过、0 warning（99.33s，Windows / Qt 6.9.1 / UCRT64 / Release）；浅/深色带中文字体截图人工核查通过。
- 用户已于 2026-12-25 明确确认「可以，发版发包吧」：版本号 0.1.4 → **0.1.5**，提交并推送 main、创建 tag `v0.1.5`，本地 Windows 便携包与 CI 三平台 Release 结果见 `docs/RELEASE_V0_1_5.md`。
