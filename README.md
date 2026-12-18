# KnowledgeFlow

**不依赖生成式 AI 的本地知识学习软件。** 输入学习主题，用传统 NLP、规则引擎与可解释算法整理知识体系，生成学习路径、学习计划与测试，并按表现安排复习。全部判定可追溯、可离线复现；生成式模型仅作**默认关闭**的可选增强。

**v0.0.13** · C++17 / Qt 6 Widgets / CMake / SQLite · macOS（arm64 / x64）+ Windows x64

## 主要能力

- **本地资料导入**：TXT / Markdown / HTML / PDF / DOCX / EPUB；章节与页码定位、来源追溯、失败原因落库。
- **网络采集**：输入简单关键词 → 点「细化关键词」取回更详细的候选词（维基百科 opensearch 建议，无 LLM）→ 勾选确认后用所选词正式搜索（也可点「搜索」直接用原词）；只预览不落库。**点「展开知识点」按维基条目结构（章节大纲 + 相关条目）列出该关键词下的知识点，勾选后抓取生成「根条目 → 章节 / 相关条目」候选知识点树**（不接 LLM，只读公开结构；展开只一层）。或直接粘贴 http/https 网页地址 → 抓取清洗 → 解析 → 提取候选知识点。**搜索/展开来源不可达时（如 `network error 2` / `fetch timeout`）用页面下方「直接粘贴网址」即可，同一链路照常生成候选**；抓取后切到「知识体系」会自动定位到刚采集的主题并显示候选；候选仍需人工确认，抓取/解析/候选主线程同步执行。
- **知识体系**：候选提取 → 人工确认 → 知识树；去重、自动分类、关系抽取、依赖图与环检测。
- **智能知识发现（E11，v0.0.5 起提供）**：在「网络采集」页输入根主题 → 规则/领域包识别领域并生成带元数据的关键词计划 → 后台递归检索多来源（维基百科 + StackExchange / arXiv / Crossref / GitHub / 官方文档目录；Brave 仅环境变量启用）→ 融合去重 → 抓取与候选提取 → 知识树预览与人工干预（改父级/合并/重新扩展）→ **估计覆盖度**与缺口；支持暂停/继续/取消与断点续跑；LLM 增强可选、默认关闭，无 Key 也可用；**v0.0.12 起可在「设置 → AI 增强」填入智谱 BigModel 免费模型 API Key（默认 `glm-4-flash-250414`）**，启用后首页/采集页会用大模型丰富关键词、把抓取到的网页资料逐页校对成**微课级知识点**（分点讲解「是什么 / 为什么重要 / 核心原理或步骤」+ 示例 + 常见误区 + 自测题与参考答案）并为主题生成导读总览；**v0.0.13 起打开今日任务 / 学习计划任务时，没有正文的知识点会自动在后台生成完整微课并写回本机**，不用再自己去打开网页；未配置时仍走规则算法；最终候选仍需到「知识体系」页人工确认。
- **学习路径与计划**：目标导向补齐前置、跳过已掌握、拓扑序快照；自适应排课与学习状态调量。
- **测试与复习**：组卷测试、限时考试（开考 / 交卷 / 超时 / 成绩分桶 / 历史）、错题本、SM-2 复习、掌握度与学习统计。
- **报告与数据**：日/周/月学习报告预览与 CSV / PDF 导出、整库备份校验与恢复（手动 + 应用运行期间自动备份）、多主题严格隔离。
- **本地优先**：数据全部存本机（macOS `~/Library/Application Support/KnowledgeFlow/`，Windows `%APPDATA%\KnowledgeFlow\`），无账号、无遥测、无上传；默认不调用任何大模型。

## 下载与运行

到 [Releases · v0.0.13](https://github.com/GT-l/KnowledgeFlow/releases/tag/v0.0.13) 下载（**v0.0.5 新增 E11 智能知识发现与知识体系构建引擎；v0.0.6 修启动控制台与基础交互；v0.0.7 改为一步式知识发现：首页输入主题即自动生成知识体系；v0.0.8 重做界面审查：统一浅色视觉消除深浅交替、全套控件自有风格，并打通「生成知识体系 → 生成学习计划」一步直达；v0.0.9 修复小窗口下侧栏底部导航被裁剪不可达，并统一主按钮按下/禁用态视觉；v0.0.10 修复左侧层级字号颠倒、打通「生成计划 → 开始今天的学习」、补删除/清空计划入口、修部分组件样式异常、新增应用图标并统一 Windows 浅色标题栏；v0.0.11 修复全部下拉框箭头、今日任务/学习计划按「标题 + 预计时间」列出任务并以「标题 / 内容 / 示例」展示学习内容、首页组件堆叠与试试 chip 一键生成、改用应用内自绘主题标题栏；v0.0.12 接入智谱 BigModel 免费大模型 API（默认 glm-4-flash-250414）：设置页新增「AI 增强」配置并测试连接，首页/采集页用大模型丰富关键词、逐页校对抓取资料并整理成带「标题 / 简介 / 正文 / 示例 / 依据」的知识点，不再把网页导航/页脚切碎当知识点；同时修复下拉框/日期框、采集来源列表、组卷/考试页控制条、知识体系详情表单等剩余布局异常；v0.0.13 把大模型校对升级为微课级内容（分点讲解 + 示例 + 常见误区 + 自测），并为没有正文的知识点在打开任务时按需生成完整微课并写回，不必再自己打开网页**：主题理解与关键词计划、多来源检索、结果融合、递归发现、分类/关系推理与树构建、估计覆盖度与缺口、可选 LLM 增强（默认关闭）、知识发现界面与离线基准；schema 自动迁移 v19 → v22；沿用 16 个导航页；仅提供 macOS DMG 与 Windows 便携 zip。版本号自 2026-12-15 起从 v0.0.1 起版，v0.0.4 含 E08 关键词细化 + E10 知识点展开，v0.0.3 含 E06 修复，v0.0.2 起含「网络采集」页）：

- **macOS**：打开对应架构的 `KnowledgeFlow-0.0.13-macOS-{arm64,x64}.dmg`（本版 arm64 与 x64 均已提供）→ 拖入「应用程序」→ 从启动台运行（不要直接从 DMG 运行）。未签名 / 未公证，首次打开请**右键 → 打开**。
- **Windows x64**：解压 `KnowledgeFlow-0.0.13-Windows-x64.zip` 到可写目录，解压后进入文件夹运行 `KnowledgeFlow.exe`（便携版，免安装；请保留同目录的 Qt 插件目录 `platforms/`、`sqldrivers/` 等，勿单独拷贝 exe）。

## 可用界面

知识发现 · 学习主题 · 资料导入 · 网络采集（高级） · 我的学习 · 知识体系 · 知识依赖图 · 学习路径 · 学习计划 · 今日任务 · 组卷测试 · 限时考试 · 错题本 · 学习统计 · 学习报告 · 设置（备份 / 校验 / 恢复预览 / 恢复到新文件）。

> 同步仅有协议设计（无服务端）。

## 已知限制

完整清单见 [`docs/KNOWN_LIMITATIONS.md`](docs/KNOWN_LIMITATIONS.md)。摘要：

- 算法输出一律先标为**候选**，人工确认后生效；阶段二算法未做金标准评估，不报准确率。
- 路径、报告、统计都有固定口径（快照 / 固定窗口 / UTC 日期），文档逐项写明；限时考试不是后台强制计时。
- 备份为整库明文快照，自动备份仅在应用运行期间触发；导入、采集与备份在主线程执行；同步无服务端。
- 网络采集只访问中文维基百科公开 API 或用户粘贴的单个 http/https 页面：不爬站、不执行 JS、只接受 UTF-8、无进度条/取消按钮、候选质量未评估。 维基百科 API 在部分网络环境不可达（本机实测 TLS 握手失败）；此时关键词搜索/展开会如实报错，请改用「直接粘贴网址」抓取任意可访问的 http/https 页面。知识点展开只展开一层（根条目 → 章节 / 相关条目），章节是维基条目大纲级而非完整课程大纲。
- 知识发现（E11）：界面位于「网络采集」页内；真实发现质量受来源可用性/限流/robots/页面结构影响，离线基准不代表真实网页质量；LLM 默认关闭，可在「设置 → AI 增强」启用智谱免费模型（免费模型单次校对约 10-30 秒，一次生成约 1-4 分钟，LLM 模式下发现预算已自动收紧为最多 6 页 / 26 节点 / 150 秒）；估计覆盖度仅为规则估算。
- Windows 包未做真机验收；macOS 包未签名未公证。

## 从源码构建

依赖 CMake ≥ 3.21、Ninja、Qt 6.9.x。

```bash
bash scripts/build.sh          # 开发构建（自动跑测试）
bash scripts/run_tests.sh      # 完整门禁：配置 → 构建 → 0 warning → CTest → 报告
bash scripts/package_mac.sh    # 发版打包（Release → 门禁 → DMG）
```

Qt 不在默认位置时：`QT_DIR=/path/to/Qt/6.9.3/macos bash scripts/build.sh`。
Windows：`cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH=<Qt/msvc>` 后 `cmake --build build --parallel`。

门禁硬规则：0 编译告警、全量套件通过；CI 在 Windows x64 / macOS Intel / macOS arm64 三车道复验，不过不打包、不发版。

## 文档

| 文档 | 内容 |
|---|---|
| [`docs/USER_GUIDE.md`](docs/USER_GUIDE.md) | 使用说明与常见问题 |
| [`docs/KNOWN_LIMITATIONS.md`](docs/KNOWN_LIMITATIONS.md) | 已知限制完整清单 |
| [`docs/TEST_AUTOMATION.md`](docs/TEST_AUTOMATION.md) | 测试分层、套件与执行记录（55 套件） |
| [`docs/E04_ONLINE_ACQUISITION.md`](docs/E04_ONLINE_ACQUISITION.md) | E04 联网获取知识链路（网络采集页）与限制 |
| [`docs/E06_FUNCTION_FLOW_TEST_CASES.md`](docs/E06_FUNCTION_FLOW_TEST_CASES.md) | E06 功能流程测试用例与实测报告（搜索→采集→解析→候选→知识体系，含失败与重复采集） |
| [`docs/E08_KEYWORD_REFINEMENT.md`](docs/E08_KEYWORD_REFINEMENT.md) | E08 关键词细化流程（输入简单词→opensearch 候选→用户确认→正式搜索）与限制 |
| [`docs/E10_KNOWLEDGE_EXPANSION.md`](docs/E10_KNOWLEDGE_EXPANSION.md) | E10 知识点展开（维基条目章节大纲 + 内链相关条目→候选知识点树）与限制 |
| [`docs/E08_RELEASE_V0_0_4.md`](docs/E08_RELEASE_V0_0_4.md) | v0.0.4 发布说明（含 E08 关键词细化 + E10 知识点展开 + 下载验证） |
| [`docs/E11_J_INTEGRATION.md`](docs/E11_J_INTEGRATION.md) | E11-J 知识发现界面、统一入口与离线基准验收记录 |
| [`docs/E11_KNOWLEDGE_DISCOVERY.md`](docs/E11_KNOWLEDGE_DISCOVERY.md) | E11 智能知识发现引擎（架构 / 迁移 / 使用 / 限制） |
| [`docs/E11_BENCHMARK_RESULTS.md`](docs/E11_BENCHMARK_RESULTS.md) | E11 离线基准实测结果（8 主题指标与阈值判定） |
| [`docs/E11_RELEASE_V0_0_5.md`](docs/E11_RELEASE_V0_0_5.md) | v0.0.5 发布说明（E11 全部批次 + 下载验证） |
| [`docs/UX_PATCH_V0_0_6.md`](docs/UX_PATCH_V0_0_6.md) | v0.0.6 用户体验补丁说明（启动窗 / 快速上手 / 勾选交互 / 视觉样式） |
| [`docs/UX_ONE_CLICK_V0_0_7.md`](docs/UX_ONE_CLICK_V0_0_7.md) | v0.0.7 一步式知识发现与界面重做说明（输入主题 → 自动生成知识体系） |
| [`docs/UX_REVIEW_V0_0_8.md`](docs/UX_REVIEW_V0_0_8.md) | v0.0.8 界面验证审查与修复说明（统一视觉 / 控件风格 / 知识体系直达学习计划） |
| [`docs/RELEASE_V0_0_11.md`](docs/RELEASE_V0_0_11.md) | v0.0.11 发布说明（下拉箭头 / 学习内容与任务细节 / 首页布局 / 自绘标题栏） |
| [`docs/RELEASE_V0_0_12.md`](docs/RELEASE_V0_0_12.md) | v0.0.12 发布说明（免费大模型关键词丰富与资料校对 / 剩余布局修复 / 贡献者清理） |
| [`docs/RELEASE_V0_0_13.md`](docs/RELEASE_V0_0_13.md) | v0.0.13 发布说明（微课级学习内容：分点讲解 / 示例 / 常见误区 / 自测 + 按需生成） |
| [`PROJECT_PLAN.md`](PROJECT_PLAN.md) | 批次计划、验收记录与决策 |
| [`README_FIRST.md`](README_FIRST.md) | 给 AI 开发者的仓库说明 |

## 发版流程

1. 同步改版本号：`CMakeLists.txt` 的 `project(... VERSION ...)` 与本 README 顶部。
2. 更新「主要能力」与已知限制——只写真实交付。
3. `git tag vX.Y.Z && git push origin main --tags`；CI 三车道 + 打包 + 创建 Release 资产。
4. 回写 CI run / Release 链接到 `PROJECT_PLAN.md`。
