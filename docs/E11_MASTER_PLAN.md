# E11 智能知识发现与知识体系构建引擎 · 审计与实施方案（待确认）

> 日期：2026-12-16
> 代码基线：`b11c10c`（v0.0.4，已发布；tag `v0.0.4` → `3d3dc14`）
> 状态：**D-E11-1 ~ D-E11-9 已由用户确认（2026-12-16）**，作为 E11 正式实施约束；E11-A 验收见 `docs/E11_A_DISCOVERY_FOUNDATION.md`（本地 + CI 通过），**E11-B 已验收通过（本地；45 套件 / 656 用例、0 warning、4/4 变异测试、无 schema 变更仍 v20、版本保持 0.0.4；详见 `docs/E11_B_TOPIC_UNDERSTANDING.md`，CI run `49726039935`（head `98753a0`，2026-12-16T05:23:29Z ~ 05:32:16Z）三车道（macOS arm64 / macOS Intel x64 / Windows x64）全 success、release skipped（非 tag，版本保持 0.0.4））**，**E11-C 已验收通过（本地 + CI；46 套件 / 678 用例、0 warning、4/4 变异测试、无 schema 变更仍 v20、版本保持 0.0.4；详见 `docs/E11_C_PROVIDER_ARCHITECTURE.md`，CI run `49735514053`（head `ffd9a21`，2026-12-16T06:30:57Z ~ 06:40:30Z）三车道（macOS arm64 / macOS Intel x64 / Windows x64）全 success、release skipped（非 tag，版本保持 0.0.4））**，**E11-D 已验收通过（本地；46 套件 / 686 用例、0 warning、4/4 变异测试、无 schema 变更仍 v20、版本保持 0.0.4；详见 `docs/E11_D_FUSION_AND_CONTENT.md`，CI run `49766535326`（head `8220796`，2026-12-16T09:41:12Z ~ 09:50:30Z）三车道 success、release skipped）**，**E11-E 已验收通过（本地；47 套件 / 698 用例、0 warning、4/4 变异测试、无 schema 变更、版本保持 0.0.4；详见 `docs/E11_E_RECURSIVE_DISCOVERY.md`，CI run `49784276436`（head `61c9662`）三车道 success、release skipped）**，**E11-F 已验收通过（本地；48 套件 / 708 用例、0 warning、4/4 变异测试、schema v21、版本保持 0.0.4；详见 `docs/E11_F_CLASSIFICATION_RELATIONS.md`，CI run `49784276436`（head `61c9662`）三车道 success、release skipped）**，**E11-G 已验收通过（本地；49 套件 / 718 用例、0 warning、4/4 变异测试、schema v22、版本保持 0.0.4；详见 `docs/E11_G_COVERAGE_GAPS.md`，CI run `49787182707`（head `6e91e64`）Windows/arm64 success、macOS Intel 被后续 push 按 concurrency 取消（同代码由 run `49791112068` 三车道 success 复验））**，**E11-H 已验收通过（本地；50 套件 / 728 用例、0 warning、4/4 变异测试、无 schema 变更仍 v22、版本保持 0.0.4；详见 `docs/E11_H_LLM_ENHANCEMENT.md`，CI run `49789069501`（head `df56e7e`）Windows success、两 macOS 与 release 被后续 push 按 concurrency 取消（同代码由 run `49791112068` 三车道 success 复验））**，**E11-I 已验收通过（本地；51 套件 / 738 用例、0 warning、4/4 变异测试、无 schema 变更仍 v22、版本保持 0.0.4；详见 `docs/E11_I_ASYNC_JOB.md`，CI run `49791112068`（head `5c5941a`）三车道 success、release skipped）**，**E11-J 已验收通过（本地；53 套件 / 752 用例、0 warning、4/4 变异测试、无 schema 变更仍 v22、版本保持 0.0.4；详见 `docs/E11_J_INTEGRATION.md`，CI 最终 run `49809730914`（head `61ac400`）三车道 success、release skipped）**；E11-A ~ E11-J 全部批次完成并已发布 **v0.0.5**（tag `v0.0.5` → `61ac400`，tag run `49812374372` 三车道 + release job 全 success，Release 3 个安装包；详见 `docs/E11_RELEASE_V0_0_5.md`）。
> 输入：用户 E11 需求（智能知识发现与知识体系构建引擎，E11-A ~ E11-J）。

---

## 0. 用户确认结论（2026-12-16，D-E11-1 ~ D-E11-9）

| 决策 | 用户确认结论（正式约束） |
|---|---|
| D-E11-1 开发方式 | 接受。严格按 E11-A ~ E11-J 分批：每批先明确内容与涉及文件 → 实施 → 运行对应测试 → 输出测试结果与变更总结 → **等待用户确认再进下一批**；不得未经确认跨批；不得为新功能破坏现有功能 |
| D-E11-2 无 Key 搜索边界 | 接受，且保持搜索架构可扩展。默认仅用免 Key 且允许程序化访问的来源：Wikipedia、Stack Exchange、arXiv、Crossref、GitHub、数据驱动官方技术文档目录；**不抓 DuckDuckGo HTML**、不绕反爬/登录墙/访问限制、遵守各来源配额与条款；来源不得写死在业务逻辑，单源失败不影响其他源；通用网页搜索保留可选 Key Provider 接口（Brave 等走环境变量、默认关闭）；**用户目前不提供通用搜索 Key**，无 Key 时系统正常使用其他免费来源，不因此降低设计能力 |
| D-E11-3 LLM 方案 | 选择**实现可选 OpenAI 兼容客户端**（不仅是端口 + Null）：先检查现有 LLM 配置避免重复实现（审计结论：`src/` 无可复用 LLM 代码，仅 ADR 0002/0003 经验与 `ErrorCode::LlmUnavailable`）；支持 Chat Completions、Base URL/模型/请求参数；**API Key 只能从环境变量读取**；默认关闭；模型输出做 JSON 结构校验 + 来源/证据校验；模型不得伪造 URL/原文/搜索结果；不可用/超时/无效自动回落规则；LLM 独立于发现主流程，无 Key 模式可独立完成搜索、采集、关键词扩展、分类、关系识别与知识树构建 |
| D-E11-4 维度生成 | 接受「通用维度模板 + 来源结构派生 + 数据驱动领域配置」。要求：建立 `resources/discovery/domain_profiles.json`；领域配置是数据不是写死 C++；用户可增改/覆盖；内置 C++、Python、数据结构、操作系统、机器学习、Qt、神经网络、数据库 8 个主题领域包（专业分类方向、搜索关键词模板、知识类型、扩展规则）；与核心搜索算法解耦；未匹配领域退回通用维度模板；来源结构可补充维度但不能直接决定最终知识树；领域资料不足须明确标记覆盖不足，不伪造完整度 |
| D-E11-5 关系类型 | 接受并保证旧数据兼容：新增 `is_a` / `implements` / `uses` / `extends`；保留 `similar` / `contrast` / `applies_to`；程序内别名映射 `related_to→similar`、`contrasts_with→contrast`、`application_of→applies_to`；不迁移旧数据，新旧关系均可读、查询/展示统一；数据库迁移可回滚；严格区分树父子关系与其他关联，不得把所有关联转成父子节点 |
| D-E11-6 覆盖度与基准 | 接受。统一称「估计覆盖度」，不宣称覆盖整个互联网知识；离线 Fixture 基准必执行，统计节点准确率、召回率、分类准确率、父子关系准确率、重复率、证据覆盖率；8 个测试主题建立人工标注基准数据与预期知识体系并输出实际统计；真实联网测试本机不可达时标「未执行」，不得用 Fixture 结果冒充；区分搜索成功率、资料采集成功率与知识发现质量 |
| D-E11-7 发版与版本 | 接受。E11 开发期间保持 **0.0.4**，不提前改版本号；E11 全部批次完成并通过最终验收后由用户决定是否发版；**不得擅自打 tag、创建正式 Release 或修改正式版本号** |
| D-E11-8 可持续扩展 | 搜索 Provider、领域配置、知识关系、知识分类规则、LLM Provider、知识发现策略均须可扩展；不同领域可用不同搜索策略；不得在核心业务代码中为某领域堆 if/else |
| D-E11-9 执行起点 | 从 E11-A 开始：先完整审查现有源码、E04/E08/E10、数据库结构、LLM 接入方案与工程规范，输出当前架构、复用清单、增改文件、迁移方案、Provider 接口方案、E11-A 实施计划与验收标准；**完成方案后等待确认，不得跳过审计直接大规模修改** |

> E11-A 阶段审计与实施计划详见 **`docs/E11_A_AUDIT_PLAN.md`**（当前状态：待用户确认实施计划）。

---

## 1. 审计范围

实际阅读并核对的现有资产：

| 类别 | 文件 |
|---|---|
| 工程规范 | `docs/ENGINEERING_RULES.md`、`docs/ARCHITECTURE.md`、`PROJECT_PLAN.md` §1 约束与批次表、`docs/KNOWN_LIMITATIONS.md` |
| 采集/搜索 | `src/Domain/Acquisition.h`、`src/Infrastructure/WikipediaSearchProvider.{h,cpp}`、`HttpFetcher.{h,cpp}`、`AcquisitionQueue.{h,cpp}`、`src/Application/CollectResourcesUseCase.{h,cpp}`、`AcquisitionJob.{h,cpp}`、`AcquisitionService.{h,cpp}` |
| 解析 | `src/Domain/Parsing.h`、`HtmlContentParser.{h,cpp}`、`PlainTextParser`、`MarkupDocumentParser`、`PdfDocumentParser`、`ParseResourcesUseCase` |
| NLP/候选 | `src/Domain/Nlp.h`、`RuleTokenizer`、`TermCorpusBuilder`、`TfidfTermExtractor`、`TextRankTermExtractor`、`HybridTermExtractor`、`BuildKnowledgeCandidatesUseCase.{h,cpp}` |
| 知识与算法 | `src/Domain/Knowledge.h`、`Domain/Relation.h`、`Domain/Classification.h`、`Domain/Dedup.h`、`KnowledgeRepository.{h,cpp}`、`KnowledgeService.{h,cpp}`、`RelationExtractor`、`RelationService`、`RelationRepository`、`ClassificationService`、`DuplicateDetector`、`TextSimilarity`、`DependencyGraphBuilder`、`DependencyService` |
| 存储 | `src/Infrastructure/Database.{h,cpp}`（schema v19，43 套件/616 用例基线）、`ResourceRepository.{h,cpp}`、`BackupService.cpp`（14 张核心表清单） |
| 界面 | `src/Presentation/MainWindow.h`、`main.cpp`、`pages/AcquisitionPage.{h,cpp}`、`pages/KnowledgePage.h`、`pages/DependencyPage.h` |
| 既有批次 | `docs/E04_ONLINE_ACQUISITION.md`、`docs/E08_KEYWORD_REFINEMENT.md`、`docs/E10_KNOWLEDGE_EXPANSION.md`、`docs/E08_RELEASE_V0_0_4.md` |
| LLM | `docs/decisions/0002-OFM免费模型网关接入评估.md`、`docs/decisions/0003-免费LLM增强方案.md`、`src/Infrastructure/Config.h` —— **全仓 `src/` 无任何 LLM 客户端/网关/配置代码** |
| 测试/门禁 | `CMakeLists.txt`（43 个 `add_test`）、`scripts/run_tests.sh`、`src/tests/test_acquisition*.cpp`（本地 `QTcpServer` fixture 模式） |

---

## 2. 现状盘点（v0.0.4 实际具备的能力）

| 能力 | 现状 | 关键事实/限制 |
|---|---|---|
| 搜索来源 | 仅 `WikipediaSearchProvider` 一个实现，`AcquisitionService` 直接持有 `infra::WikipediaSearchProvider m_provider` 成员 | 来源写死在服务里；无 Provider 注册表、无能力声明/健康检查、无多来源调度；**用户约束第 6 条已不满足** |
| 搜索接口 | `ISearchProvider::{search, suggest, expand}`（后两者默认 `NotFound`） | 仅能做「维基条目搜索 / opensearch 细化 / parse 章节与内链展开」；无 `fetch/extractMetadata/extractStructure/health/supports` 抽象 |
| 搜索策略 | E08 用户手动两段式（细化→勾选→搜索）；E10 用户手动（展开→勾选→抓取） | 无主题语义理解、无多维度关键词生成、无多 query 意图规划、无优先级/去重/预算 |
| 抓取 | `HttpFetcher`（同步 `QNetworkAccessManager` + 局部 `QEventLoop`；15s 超时、2MB 上限、MIME 白名单 `text/html`/`xhtml`/`text/plain`/`json`、仅 UTF-8、重定向限制、429/5xx 重试、取消轮询）；`AcquisitionQueue` 串行 + `minIntervalMs=800` | **无 XML/Atom MIME**（arXiv 需扩展）；无 `robots.txt` 检查；无 per-host 限流（只有批内固定间隔）；无并发 |
| 采集/落库 | `CollectResourcesUseCase::collectItems`：URL 精确去重 + 内容 SHA-256 去重、失败落 `resources.status='failed'` + `error_message` | 去重只有 URL 精确相等与内容哈希；无标题归一化、无语义相似去重、无多来源证据合并；`resources` 无来源类型/可信度/采集状态列 |
| 正文解析 | A06：HTML 抽标题层级/段落/列表/代码块，`DocumentSegment` 带 `heading/headingLevel/sectionPath/pageNo/startOffset/endOffset` | 已有结构信息，但 E10 只从维基 `parse` API 取章节，**未利用任意网页解析出的标题层级**；无链接抽取器；无正文外内容（导航/参见/参考文献）过滤 |
| NLP 与候选 | A07 扁平词频/TextRank 术语候选 + 证据回指（resource/segment/offset/algorithm/version/score/confidence） | 扁平术语，不含领域/分类/难度/关系；E10 的 `expansion-outline` 只覆盖维基章节/链接一层 |
| 知识点存储 | `knowledge_points`（含 `parent_id`、`keywords`、`algorithm`、`algorithm_version`、`score`、`confidence`、`source_type`、`sort_order`、`merged_into_id`、`reviewed_at/by`）；`knowledge_sources`（evidence_text/start/end/relation_type）；`upsertCandidate` 幂等、保护 confirmed/merged/archived、UPDATE 用 `COALESCE(parent_id,:p)` 不覆盖手调层级 | 无内容来源区分（原文引用/系统归纳/模型生成/未验证推断）；无领域/分类/难度/重要性/时长的自动推断；`upsertCandidate` INSERT 固定 difficulty=2、minutes=20、importance=2 |
| 重复/分类/关系/依赖 | B01 `DuplicateDetector`+`TextSimilarity`（Dice/Jaccard、别名、符号降权）、B02 `ClassificationService`（聚类建议，accept/reject）、B03 `RelationExtractor`（6 类关系、线索词、证据、人工审核）、B04 `DependencyGraphBuilder`（只认 confirmed/高可信规则） | 全部为库级/服务级；**界面只接了 `DependencyService`（依赖图页）**，去重/分类/关系审核无界面入口；E11 发现链路目前未调用这些算法；关系类型缺少 `is_a`/`implements`/`uses`/`extends` |
| 递归发现 | E10 `collectExpanded`：根条目 → 章节/相关条目，**只一层**；无任务队列、无深度/优先级/预算、无停止条件、无断点恢复；相关条目被直接挂成根的子节点（树与关系混淆） | 无递归引擎；无发现任务/查询/来源/覆盖评估记录表；无增量扩展与重新扩展 |
| 异步/进度 | `AcquisitionJob`（QtConcurrent + shared_ptr Mailbox + 80ms 主线程轮询，析构有界等待）已存在但**网络采集页未使用**；`AcquisitionPage` 全部主线程同步执行 | 无进度条、暂停/继续/取消按钮；E11 需要任务级后台执行与断点恢复 |
| 界面 | 「网络采集」页（导航 16 项）：主题/关键词/条数、搜索、细化、展开、勾选列表、URL 抓取、状态文本 | 无领域/深度/规模/来源配置，无关键词扩展计划编辑，无进度/队列统计，无知识树实时预览，无单节点重新扩展/合并/移动 |
| LLM | **无任何实现**；`PROJECT_PLAN.md` §1 已按 D12 选项 A 允许「默认不依赖、显式启用可选增强、失败回落」；`Config.h` 注释要求 API Key 不进明文配置；ADR 0002 OFM 已卸载作废、ADR 0003 智谱方案「待用户确认」（实测要点：模型回退链、`</think>` 剥离、JSON 容错、429/1302/1305 区分） | 无 `ILlmClient`/`ISemanticEnhancer`、无 OpenAI 兼容客户端、无 Key 安全读取方式；「复用现有模型网关」在代码层**无可复用对象** |
| 数据库 | schema v19；`Database::latestSchemaVersion()==19`；迁移 `PRAGMA user_version` 事务内执行；WAL、外键、`acquireForCurrentThread()` 线程私有连接、`releaseCurrentThreadConnections()` 收尾 | E11 需要 v20+ 新表/列；备份核心表清单（`BackupService::coreTables()` 14 张）需评估是否纳入新表 |

---

## 3. 差距分析（目标能力 vs 现状）

| # | 目标能力 | 现状 | 主要差距 | 批次 |
|---|---|---|---|---|
| 1 | 主题语义理解（领域/方向/知识类型/同义/英文/缩写/上下位/相邻/基础进阶实践/易混淆，不依赖搜索引擎补全） | 无；E08 仅 opensearch 条目名建议 | 需新增 `TopicProfile` 生成器：规则+来源元数据（维基分类/摘要/跨语言名）+ 数据驱动领域包，可选 LLM；无法推断的字段必须留空并标置信度，不编造 | E11-B |
| 2 | 多维度专业关键词生成（动态维度、不写死 C++ 规则、去重、关系分类、来源/原因/优先级/验证状态） | 无；E10 只用条目章节 | 需通用维度模板（定义/组成/类型/原理/流程/工具/标准/进阶/实践/误区/对比/历史）+ 来源结构派生 + 数据驱动领域包 + 可选 LLM；关键词带完整元数据；同义/上下位/并列/相关与父子严格区分 | E11-B |
| 3 | 多来源搜索引擎（Provider 架构、独立实现/测试、单源失败不影响整体、条款合规） | 仅维基，写死在 `AcquisitionService` | 需 `ProviderInfo/Capabilities/health`、注册表、多源调度与预算、失败隔离；新增 StackExchange / arXiv / Crossref / GitHub / OfficialDocs /（可选 Key 的通用网页搜索）；来源条款逐项评估并如实标注「无 Key 可得/不可得」 | E11-C |
| 4 | 多意图查询生成（中英、按来源适配、排序去重防无效搜索） | 单关键词单次 `srsearch` | 需 `QueryPlanner`：按维度×意图×来源×语言生成 `QuerySpec`，优先级、去重、每节点查询预算、结果回写 `discovery_queries` | E11-B/C |
| 5 | 结果融合（URL/标题归一/内容哈希/语义相似/同义词归并/多来源证据合并；来源元数据完整） | 仅 URL 精确 + 内容哈希；`TextSimilarity` 仅用于 B01 知识点去重 | 需 `SearchFusion`：规范化 URL/标题、去 tracking 参数、相似度（复用 `TextSimilarity`/`KnowledgeVectorizer`）、合并多来源证据；`discovery_results` 记录 provider/来源类型/可信度/语言/发布时间/内容哈希/采集状态/重复组 | E11-D |
| 6 | 递归知识点发现（BFS+优先级、多层、可停止、断点恢复、新知识点入队、实时进度） | E10 仅一层；无队列 | 需 `discovery_tasks/nodes/queries/results/runs` + `KnowledgeDiscoveryEngine`：根→多层 BFS，优先级队列，深度/节点/页/查询/时间/边际收益停止条件，检查点持久化与恢复；候选提取来自多页正文标题层级/内链/跨页共现术语（不再直把目录当树） | E11-E |
| 7 | 知识分类与树构建（领域/分类/难度/时长/重要性/父子层级，目录仅为参考） | `parent_id` + E10 单层树；难度/时长/重要性固定默认值 | 需 `KnowledgeTreeBuilder`：跨来源名称/语义归并、去噪（概述/参考文献/参见/外部链接等模板标题过滤）、树父节点只来自目录/包含关系/分类；难度/重要性/时长规则估计并记录依据；不覆盖用户调整 | E11-F |
| 8 | 关系分类（is_a/contains/prerequisite/related_to/implements/uses/extends/contrasts_with/application_of；树与关系图分离） | B03 有 6 类（prerequisite/follow_up/contains/similar/contrast/applies_to），无界面；E10 把相关条目挂成子节点 | 扩展 `RelationType`（新增 is_a/implements/uses/extends；`related_to/contrasts_with/application_of` 作为现有 `similar/contrast/applies_to` 的别名不迁移旧行）；相关链接/侧栏只写关系不挂父子；所有自动关系 `pending` + 证据 | E11-F |
| 9 | 前置依赖识别 | B03 线索词规则，仅对已存在节点与已清洗片段工作 | 发现管线中把前置关系单独推理入口（显式线索/官方大纲顺序），**禁止仅凭共现**；为候选节点写待确认关系 | E11-F |
| 10 | 重复知识点合并 | B01 检测 + `KnowledgeRepository::merge`，无发现链路集成 | 发现时按归一名称/别名/相似度查重：重复候选合并证据、不重复建节点；与用户已确认节点同名时只关联不覆盖；可选生成 `knowledge_duplicates` 建议交人工 | E11-F |
| 11 | 知识来源追溯与内容来源区分 | `knowledge_sources` 证据 + `algorithm/version`；`summary` 为系统整理 | 新增内容来源标记（`source_quote`/`system_summary`/`model_generated`/`unverified`），LLM 产出无证据锚点即丢弃；`knowledge_sources.origin_type`（v21） | E11-F/H |
| 12 | 完整度评估与缺口发现 | 无 | 需 `CoverageService` 多维度加权评分（领域/基础/进阶/核心/实践/来源/证据完整度/父子完整度/前置完整度）+ 明细；缺口：零覆盖维度/有名称无内容节点/缺前置，自动生成扩展任务；**UI/文档明确为「估计覆盖度」，不宣称全网穷尽** | E11-G |
| 13 | 知识树增量扩展（重复运行幂等、不覆盖用户确认与手调层级、断点续跑） | 无任务/运行记录；E10 重跑只更新 | 任务/运行记录 + 每次运行复用节点唯一键 + 幂等 upsert；resume 只处理 pending 节点；不覆盖 `source_type='user'` 或 `review_status!='candidate'` | E11-E/I |
| 14 | 用户干预与纠错 | 知识体系页支持确认/编辑/合并/归档/改父/排序；采集页只有 E08/E10 勾选 | 需：关键词计划编辑（增删改/勾选/查看原因）；暂停/继续/取消；预览树查看内容/来源/证据/父子/前置；节点合并/移层级/重新扩展 | E11-J |
| 15 | 异步/非阻塞/进度/错误可追踪 | `AcquisitionJob` 模式存在但页面未用；同步执行 | 新 `KnowledgeDiscoveryJob`（QtConcurrent + Mailbox + 主线程轮询）支持 pause/resume/cancel；工作线程独立 DB 连接并在收尾回收；进度事件与运行日志落库 | E11-I |
| 16 | LLM 增强与无 AI 降级 | 无代码 | 新增可选 `ISemanticEnhancer` 端口 + `NullSemanticEnhancer` + `OpenAiCompatibleEnhancer`（Key 只读环境变量，不落盘不入库；JSON 校验、`</think>` 剥离、限流/超时回退规则；模型输出带来源 id 校验，禁止伪造 URL/证据）；默认关闭 | E11-H |
| 17 | 数据库整合 | v19；现有表可复用 | 新增 v20（发现任务/节点/查询/结果/运行日志）、v21（内容来源列）、v22（覆盖评估）；复用 `resources/resource_segments/knowledge_points/knowledge_sources/knowledge_relations/knowledge_classifications/knowledge_duplicates` | E11-A/F/G |
| 18 | 界面升级 | 现有采集页控件零散、同步、无配置/进度/树预览 | 在原「网络采集」页分 5 区升级（可滚动/分组），保留 E04/E08/E10 既有控件与 objectName，旧测试继续通过；新增配置、关键词计划、进度、树预览；最终候选进「知识体系」审核 | E11-J |
| 19 | 测试与验收 | 43 套件/616 用例；本地 fixture 模式成熟 | 新增约 7-8 个套件；覆盖 12.1–12.5 全部场景 + C++ 基准指标报告（离线 fixture 基准必跑；真实联网基准受本机网络限制如实标注） | 全批 |

---

## 4. 关键设计决策与诚实边界（需用户确认）

### D-E11-1 无 Key 条件下的搜索来源能力边界

- **可实现（官方公开 API、无需 Key、条款允许）**：
  - Wikipedia / Wikimedia API（已有；可扩 zh/en 双端点；分类/摘要/章节/内链）；
  - Stack Exchange API v2.3（`/search/advanced`，无 Key 有 IP 配额，支持 backoff 字段；可选 Key 环境变量提高配额）；
  - arXiv API（Atom XML，无 Key，需节流并扩展 `HttpFetcher` XML MIME）；
  - Crossref REST API（无 Key，礼貌池建议 mailto）；
  - GitHub Search API（无 Key 10 req/min 搜索仓库；可选 Token；`/search/code` 需认证）；
  - 官方文档站点（cppreference / MDN / Qt / CMake / GCC / Clang / Microsoft Learn 等）：**大多数没有公开搜索 API**。v1 以「维基/社区/学术/代码托管搜索发现链接 + 数据驱动官方文档目录页/内链抓取」实现 `OfficialDocsSearchProvider`，不抓站内搜索结果页；Microsoft Learn 等确有公开搜索端点的在条款核实后再接，不臆造。
- **无法在不使用 Key/付费/抓取受限页面的前提下实现**：无限制的通用网页搜索。DuckDuckGo Instant Answer API 仅返回即时摘要，不是网页索引；DuckDuckGo HTML 端点为网页抓取，按「不得绕过/违反条款」不实现。
- **方案**：通用网页搜索定义可选 Provider 接口（如 Brave Search API，Key 只从环境变量 `KF_BRAVE_API_KEY` 读取，未配置即不注册并在界面/状态中如实提示「未配置通用网页搜索」），**不强制引入付费服务**。若用户能提供合法 API Key 或指定服务，再按其条款接入。
- 所有来源必须标注 `source_type`（encyclopedia/community/official_docs/academic/general_web/code_host）与可信度（可配置权重，默认值仅为经验值并写入文档，不冒充客观真值）。

### D-E11-2 无 LLM 的「主题理解与专业维度生成」

- 审计结论：**仓库没有任何现成 LLM 代码/网关可复用**，只有两份历史 ADR（OFM 已卸载作废；智谱方案待确认，含可用性实测与容错经验）。
- 无 AI 模式采用三层：
  1. **通用知识结构维度模板**（领域无关）：定义与基础、组成与结构、分类与类型、原理与机制、操作与流程、工具与环境、标准与规范、进阶专题、实践与应用、常见问题与误区、对比与辨析、历史与发展等；每维度含中英文查询模板与权重；
  2. **来源结构派生**：维基条目章节/分类/内链、站点目录、StackExchange 标签、文档 TOC 等运行时发现的专业子主题；
  3. **可选数据驱动领域包**（`resources/discovery/domain_profiles.json`，通过 Qt 资源嵌入，可被用户数据目录同名文件覆盖/扩展）：**只放数据，不写死 C++ 规则**；用于领域识别与示例维度词表。是否内置 8 个测试主题的领域包待确认（见开放决策）。
- **诚实边界**：纯规则模式无法可靠推断任意主题的「主领域=计算机科学 / 专业方向=程序设计语言」这类语义标签，只能给出基于词表/来源分类的假设并标置信度；规则生成的维度偏通用，专业细分（如「内存管理/模板/并发」）主要来自来源结构与领域包，不能保证对任意领域都达到 C++ 示例的粒度。LLM 模式可增强，但必须可关闭、失败回退、输出经校验。

### D-E11-3 LLM 增强（E11-H）的定位

- 新增端口 `domain::ISemanticEnhancer`（纯接口，Domain 不依赖 Qt/网络）+ `NullSemanticEnhancer`（默认，`available()==false`）+ `OpenAiCompatibleEnhancer`（Infrastructure，`POST {base}/chat/completions`，OpenAI 兼容 JSON；遵循 ADR 0003 经验：模型回退链、`</think>` 剥离、容错 JSON 解析、429 分类退避、结构化输出校验）。
- 配置：仅从环境变量读取（`KF_LLM_BASE_URL` / `KF_LLM_MODEL` / `KF_LLM_API_KEY`，可选 `KF_LLM_MODEL_FALLBACK`），**API Key 不写入仓库、不写 INI/注册表/`user_settings` 明文**；界面只显示「AI 增强：未配置（可选，通过环境变量启用）」。
- 硬约束（写入代码校验）：模型输出只做结构化建议（主题画像/维度/摘要/关系建议）；**不得生成或替换来源 URL、证据原文、搜索结果**；引用来源必须来自本次输入的资料 id/片段 id，无法校验的整条丢弃；模型生成内容标 `model_generated`，摘要标 `system_summary`，原文证据标 `source_quote`，无证据推断标 `unverified`；任何 LLM 失败/超时/限流自动回落规则结果，不影响任务完成。
- 需确认：本批是否实现真实 OpenAI 兼容客户端（仅 fixture 测试，不假设有可用线上服务），或只留端口+Null 实现、真实客户端后置。

### D-E11-4 树 vs 关系图（落实用户 §6.2）

- 父子树仅表达主要知识分类：目录/章节层级、明确「包含」关系、领域包层次、官方大纲结构；
- 相关链接、参见条目、侧栏链接、共现概念**不默认挂成父子**：写入 `knowledge_relations`（`similar`/`related_to`、`contrast`、`applies_to` 等，`pending` 待确认）；
- 每个知识点最多一个主父节点（`knowledge_points.parent_id`），同时可有多条关系边；
- 每个节点仅保留一个「代表节点」归并多条来源证据；重复候选不新建节点，只在证据/来源表追加并记录重复计数；
- 保护用户：`source_type='user'` 或 `review_status!='candidate'` 的节点/用户手调父层级不被自动流程覆盖；同名冲突只关联不覆盖。

### D-E11-5 覆盖度评估口径

- 覆盖率是基于「维度计划 + 节点证据 + 来源分布」的**估计值**，可用权重配置并输出每项明细；没有领域标准大纲/专家标注时不得宣称「已覆盖全网全部知识」；UI 与文档固定使用「估计覆盖度」措辞；
- C++ 基准树（人工标注）用于离线质量报告的指标计算（召回/准确/分类/父子/重复率/证据覆盖率），是回归基准而非完整标准大纲。

### D-E11-6 数据库迁移

- v20（E11-A）：`discovery_tasks`、`discovery_nodes`、`discovery_queries`、`discovery_results`、`discovery_runs`；
- v21（E11-F）：`knowledge_sources.origin_type`、`knowledge_points.content_origin`（默认空=历史数据未知）；
- v22（E11-G）：`coverage_assessments`（含 weights/scores/gaps JSON 及算法版本）；
- 迁移沿用现有 `PRAGMA user_version` + 事务式框架；测试覆盖：旧库（v19 真实数据）升级不丢数据、外键级联、失败回滚不改版本、备份/恢复（评估是否把新表纳入 `BackupService::coreTables()` 并在测试中同步）。
- 无删除/重命名既有列，保持对 v0.0.4 数据目录向后兼容。

### D-E11-7 网络与合规

- 仅访问公开 API/公开页面；不绕过登录、验证码、付费墙、反爬；不抓取 `robots.txt` 禁止路径；
- 新增轻量 `RobotsTxtCache`（按 host 缓存、识别 `User-agent: *` 的 `Disallow`，仅在通用网页/官方文档抓取时生效；robots 不可达时按保守策略处理并记录）；
- 每来源独立限流（StackExchange backoff、arXiv 节流、GitHub 配额、Crossref 礼貌池）、超时、有限重试与取消；失败原因逐条记录，不影响其他来源。

### D-E11-8 异步与数据库线程安全

- 沿用项目已有线程模型（`AcquisitionJob` 模式）：`KnowledgeDiscoveryJob` 在 `QtConcurrent` 工作线程执行同步发现引擎；工作线程只通过 `Database::acquireForCurrentThread()` 使用自己的 SQLite 连接，结束用 `Database::releaseCurrentThreadConnections()` 回收；主线程 UI 只通过信号槽（Mailbox + 定时轮询）接收进度与完成事件；
- 暂停 = 引擎在安全点阻塞等待（支持取消唤醒）；取消 = `CancellationToken` 检查点 + 已落库结果保留；恢复 = 从 `discovery_tasks/nodes` 中未完成状态继续，新建一次 `discovery_runs` 记录。

---

## 5. 目标架构与数据流

```
Presentation  AcquisitionPage（5 区升级：主题配置 / 关键词计划 / 采集与发现进度 / 知识树预览 / 手动干预）
                └─ 只调用 Application，不直接联网/不直接写库
Application   KnowledgeDiscoveryJob（后台任务：pause/resume/cancel/进度）
                └─ KnowledgeDiscoveryEngine（递归 BFS + 预算/停止条件 + 检查点）
                     ├─ TopicUnderstandingService ──> ISemanticEnhancer（可选；默认 Null）
                     ├─ QueryPlanner（维度×意图×语言×来源）
                     ├─ ProviderRegistry（多 Provider；单源隔离）
                     ├─ SearchFusion（URL/标题/哈希/相似度/同义词/多源证据）
                     ├─ 采集/解析复用 CollectResourcesUseCase::collectItems + ParseResourcesUseCase
                     ├─ KnowledgeCandidateExtractor（标题层级/内链/跨页术语/去噪）
                     ├─ KnowledgeTreeBuilder + DiscoveryRelationInferrer（树 vs 关系图）
                     ├─ CoverageService（覆盖度与缺口）
                     └─ DiscoveryRepository（任务/节点/查询/结果/运行/覆盖）
Infrastructure  SQLite Repos、HttpFetcher、RobotsTxtCache、HtmlLinkExtractor、
                WikipediaSearchProvider（保留）、StackExchange/Arxiv/Crossref/GitHub/OfficialDocs/Brave(可选) Provider、
                OpenAiCompatibleEnhancer（可选）、TextSimilarity/KnowledgeVectorizer/DuplicateDetector/RelationExtractor
Domain          Discovery.h（任务/节点/查询/来源/进度/画像/关键词/Coverage 值对象）、Acquisition.h（Provider 元数据/能力）、
                Relation.h（关系类型扩展）、Llm.h（ISemanticEnhancer 端口）
```

数据流：
`根主题 → 主题画像 → 维度/关键词计划 → 查询计划 → 多源搜索 → 结果融合去重 → 抓取落库(resources) → 清洗解析(resource_segments) → 候选知识点提取 → 查重/归类/关系推理 → 候选知识点(knowledge_points, candidate/auto) + 证据(knowledge_sources) + 关系(knowledge_relations, pending) → 入队待扩展(discovery_nodes) → 下一层 … → 覆盖评估/缺口 → 候选树进「知识体系」页人工确认`。

---

## 6. 接口与数据结构设计

### 6.1 Domain 新文件 `src/Domain/Discovery.h`

```cpp
enum class DiscoveryTaskStatus { Queued, Running, Paused, Completed, Failed, Cancelled };
enum class DiscoveryNodeStatus { Pending, Expanding, Expanded, Skipped, Failed };
enum class DiscoveryStopReason { Completed, MaxDepth, MaxNodes, MaxPages, MaxQueries,
                                 MaxRuntime, NoNewKnowledge, Cancelled, Failed };
enum class KeywordRelationKind { Synonym, Hypernym, Hyponym, Sibling, Related };
enum class SourceType { Encyclopedia, Community, OfficialDocs, Academic, GeneralWeb,
                        CodeHost, Other };
enum class ContentOrigin { SourceQuote, SystemSummary, ModelGenerated, Unverified };
enum class DiscoveryResultStatus { New, DuplicateUrl, DuplicateHash, DuplicateSimilar,
                                   Fetched, ParseFailed, FetchFailed, Skipped };

struct TopicProfile {
    QString topic;
    QString primaryDomain, direction, specificField;
    QStringList knowledgeTypes, relatedFields;
    QStringList synonyms, englishNames, abbreviations;
    QStringList broader, narrower, adjacent, basics, advanced, practical, confusable;
    QString generatedBy;          // "rule-v1" / "llm+rule-v1"
    QString algorithmVersion;
    double confidence = 0.0;
};

struct ExpandedKeyword {
    QString keyword, normalizedKey, dimension, knowledgeType;
    QString source;               // "template" / "source-structure" / "domain-pack" / "user" / "llm"
    QString relationToRoot;       // synonym / broader / narrower / sibling / related / subtopic
    QString recommendedQuery;
    double priority = 0.0;
    QString reason;               // 发现原因（可解释）
    QString validationStatus;     // unverified / verified / failed
};

struct DiscoveryDimension {
    QString key, name, description;
    QStringList queryTemplates;   // 支持 {topic} {topic_en} {dimension} 占位符
    double weight = 1.0;
    QString origin;               // generic / domain-pack / source-derived / llm
};

struct DiscoveryConfig {
    qint64 subjectId = 0;
    QString rootTopic, language;
    int maxDepth = 3;              // 1..5
    int maxNodes = 80;
    int maxPages = 60;
    int maxQueriesPerNode = 8;
    int maxResultsPerQuery = 10;
    int maxRuntimeSeconds = 300;
    double minPriority = 0.0;      // 低于该优先级的节点不扩展
    int staleRoundsToStop = 2;     // 连续 N 轮新增不足即智能停止
    int minNewNodesPerRound = 1;
    QStringList providers;         // 空 = 所有可用 Provider
    bool useLlmEnhancement = false;
    double providerWeightsJson...; // 用结构字段/JSON 保存
};

struct DiscoveryProgress {         // 工作线程 → 主线程快照（纯值）
    qint64 taskId = 0; qint64 subjectId = 0;
    int stage = 0;                // 见 DiscoveryStage
    int currentDepth = 0;
    int currentDepthNodes = 0, totalDepthNodes = 0;
    int discovered = 0, pending = 0, expanded = 0, duplicates = 0;
    int pagesFetched = 0, pagesFailed = 0, queriesExecuted = 0;
    QString currentProvider, currentKeyword, currentUrl, message;
    QString estimatedRemaining;   // 依据已完成节点平均耗时/剩余节点数估算，附带样本数
};

struct DiscoveredSource {          // 搜索结果/融合后的来源记录（对应 discovery_results）
    qint64 id = 0, taskId = 0, nodeId = 0;
    QString provider, sourceName;
    SourceType sourceType = SourceType::Other;
    double credibility = 0.0;
    QString title, normalizedTitle, url, normalizedUrl, snippet, language, publishedAt;
    QString contentHash, dedupGroupKey, collectionStatus, errorMessage;
    qint64 resourceId = 0;
};

struct KeywordCandidate / DiscoveryNodeRecord / CoverageScore ...（见 Repository 映射）
```

### 6.2 `Domain/Acquisition.h` 扩展（不破坏既有实现/测试）

```cpp
struct ProviderInfo {
    QString id;            // 稳定标识
    QString displayName;
    QString sourceType;    // encyclopedia / community / official_docs / academic / general_web / code_host
    double credibility = 0.5;
    QString baseUrl, termsUrl;
};
struct ProviderCapabilities {
    bool keywordSearch = false;
    bool suggest = false;
    bool outline = false;
    bool fullText = true;
    bool requiresKey = false;
    bool chinese = false, english = false;
};
// ISearchProvider 追加带默认实现的虚函数（老 FakeProvider 不受影响）：
virtual ProviderInfo providerInfo() const { return { name(), name(), QStringLiteral("other"), 0.5, {}, {} }; }
virtual ProviderCapabilities capabilities() const { return {}; }
virtual AppError healthCheck(CancellationToken, QString *detail) const { *detail = "ok"; return AppError::ok(); }
```

### 6.3 `Domain/Llm.h`（E11-H，端口）

```cpp
struct LlmConfig { bool enabled=false; QString baseUrl, model, fallbackModel; int timeoutMs=20000; int maxRetries=2; };
class ISemanticEnhancer {
public:
    virtual ~ISemanticEnhancer() = default;
    virtual bool available() const = 0;
    virtual QString name() const = 0;
    virtual AppError enhanceTopic(const QString &topic, const QStringList &sourceCategories,
                                  TopicProfile *out) const = 0;
    virtual AppError suggestDimensions(const TopicProfile &profile,
                                       QList<DiscoveryDimension> *out) const = 0;
    virtual AppError summarize(const QString &name, const QStringList &evidenceTexts,
                               QString *summary) const = 0;
    virtual AppError suggestRelations(const QList<...常驻节点摘要...> &nodes,
                                      QList<...带 sourceIds 的关系建议...> *out) const = 0;
};
```

### 6.4 Application 新类（均不依赖 QWidget；同步实现，由 Job 放工作线程）

| 类 | 职责 | 关键方法 |
|---|---|---|
| `ProviderRegistry` | 持有注册的 `ISearchProvider`（按 id/能力查询、默认集合、健康检查） | `add`, `find`, `available`, `all`, `health` |
| `TopicUnderstandingService` | 主题画像 + 多维度关键词扩展 + 去重/关系分类/来源标注；规则+领域包+可选 LLM | `analyze(subjectId, topic, token, outProfile, outKeywords)` |
| `QueryPlanner` | 生成多意图多语言查询计划（provider×query×dimension×intent），排序去重，受预算约束 | `plan(profile, keywords, providers, config, outPlan)` |
| `SearchFusion` | 结果规范化、URL/标题/哈希/相似度去重、同义词归并、多来源证据合并 | `fuse(taskId, nodeId, rawResults, existingKeys, outFused)` |
| `KnowledgeDiscoveryEngine` | 递归 BFS、预算/停止条件、候选提取、查重、树/关系写入、检查点、进度回调、暂停/取消 | `run(taskId, control, progressCb, outSummary)`、`resume(...)`、`expandSingleNode(...)` |
| `KnowledgeCandidateExtractor` | 从已解析片段/标题层级/内链/跨页术语提取候选（模板标题过滤、相关性门槛、证据生成） | `extract(nodeDocSet, existingNodes, options, out)` |
| `KnowledgeTreeBuilder` | 归并同名/同义候选、确定主父节点、分类/难度/时长/重要性估计（带依据）、保护用户数据 | `build(subjectId, taskId, outStats)` |
| `DiscoveryRelationInferrer` | 关系推理（is_a/contains/prerequisite/related/contrast/implements/uses/extends/applies_to），只产出 pending+证据 | `infer(taskId, nodes, docs, outRelations)` |
| `CoverageService` | 覆盖度多维评分 + 明细 + 缺口发现 + 自动生成扩展任务 | `evaluate(subjectId, taskId, weights, outAssessment, outGaps)` |
| `KnowledgeDiscoveryJob` (QObject) | 后台执行、进度信号、暂停/继续/取消、析构有界等待 | `start(taskId)`, `pause()`, `resume()`, `cancel()` |

### 6.5 Infrastructure 新增

| 文件 | 说明 |
|---|---|
| `DiscoveryRepository.{h,cpp}` | 任务/节点/查询/结果/运行/覆盖全部 SQL（参数绑定、事务、线程私有连接） |
| `StackExchangeSearchProvider.{h,cpp}` | Stack Exchange API v2.3 搜索，解析 JSON items，backoff 处理；可选 Key（环境变量） |
| `ArxivSearchProvider.{h,cpp}` | arXiv Atom API，`QXmlStreamReader` 解析；节流 |
| `CrossrefSearchProvider.{h,cpp}` | Crossref `/works` JSON；礼貌池 mailto 可选 |
| `GitHubSearchProvider.{h,cpp}` | GitHub 仓库搜索（可选 Token 环境变量）；记录配额/限流 |
| `OfficialDocsSearchProvider.{h,cpp}` | 基于数据驱动官方文档目录/种子页解析 TOC 与内链（不抓站内搜索页） |
| `BraveSearchProvider.{h,cpp}`（可选） | 通用网页搜索，仅在 `KF_BRAVE_API_KEY` 存在时注册；未配置如实显示不可用 |
| `RobotsTxtCache.{h,cpp}` | robots.txt 拉取/缓存/Disallow 匹配（仅 http/https，GET） |
| `HtmlLinkExtractor.{h,cpp}` | 从 HTML 抽 http/https 链接（去重、去 fragment、相对地址解析） |
| `DomainProfileStore.{h,cpp}` | 读取内置 Qt 资源领域包 + 用户数据目录覆盖 JSON（数据驱动，不写死 C++ 规则） |
| `NullSemanticEnhancer.{h,cpp}` / `OpenAiCompatibleEnhancer.{h,cpp}` | E11-H 可选 LLM 端口实现 |

### 6.6 对既有类的修改点

- `ISearchProvider`：追加默认实现的 `providerInfo/capabilities/healthCheck`；`WikipediaSearchProvider` 覆盖返回真实元数据/能力；`search()` 保持契约。
- `HttpFetcher`：`HttpFetchOptions` MIME 白名单增加 XML/Atom（`application/atom+xml`、`application/xml`、`text/xml`）供 arXiv/Crossref 等，保留默认拒绝二进制/未知类型；可选增加 `Accept` 头与自定义请求头/安全 POST 能力（LLM 客户端独立实现 POST 以免影响现有抓取）；失败语义不变。
- `AcquisitionService`：解除写死 `WikipediaSearchProvider` 成员——改为持有 `infra::ProviderRegistry`/Provider 集合（保留现有构造签名兼容，内部默认注册中文维基）；`search/suggestKeywords/expandKnowledgePoints` 从默认 provider 取实现；新增多源 `searchMulti(...)` 供发现引擎/界面使用；旧测试/旧界面行为不变。
- `KnowledgeRepository`：`upsertCandidate` 支持内容来源与默认值扩展（v21 列，保护 confirmed/merged/archived 与用户父层级不变）；新增发现专用辅助方法（按归一名称查重、保护态查询、证据追加、批量 upsert 事务）。
- `KnowledgeCandidate`（`Domain/Nlp.h`）：追加默认字段 `contentOrigin`、`difficulty`、`importance`、`estimatedMinutes`（默认值保持旧行为 2/20/2）。
- `Domain/Relation.h` / `RelationExtractor`：扩展枚举 `IsA/Implements/Uses/Extends`，字符串解析兼容别名；`relationTypeToString` 保持旧值稳定；新增关系推理器复用证据/审核语义。
- `ParseResourcesUseCase`：无需改契约；发现引擎按 `looksLikeHtml` 复用之。
- `KnowledgeDiscoveryJob` 复用 `Database::acquireForCurrentThread`/`releaseCurrentThreadConnections` 规则。
- `MainWindow`/`main.cpp`：`AppServices` 增 `KnowledgeDiscoveryService/Job`（或 discovery service 指针）；注册 Provider 集合；`AcquisitionPage` 构造注入扩展参数（旧签名保留默认参数以兼容现有 UI 测试）。
- `BackupService::coreTables()`：评估把 `discovery_tasks/nodes/queries/results/runs/coverage_assessments` 纳入校验（随 v20-v22 实施时同步测试）。
- `CMakeLists.txt`：新增源文件、Qt 资源（领域包 JSON）、新测试可执行目标。

---

## 7. 数据库迁移设计

### v20（E11-A）

```sql
CREATE TABLE IF NOT EXISTS discovery_tasks (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
  root_topic TEXT NOT NULL,
  language TEXT NOT NULL DEFAULT '',
  profile_json TEXT NOT NULL DEFAULT '{}',     -- TopicProfile + ExpandedKeyword 计划快照（恢复用）
  config_json TEXT NOT NULL DEFAULT '{}',      -- DiscoveryConfig 快照（可复现）
  status TEXT NOT NULL DEFAULT 'queued'
    CHECK (status IN ('queued','running','paused','completed','failed','cancelled')),
  stage TEXT NOT NULL DEFAULT 'understanding',
  stop_reason TEXT NOT NULL DEFAULT '',
  total_nodes INTEGER NOT NULL DEFAULT 0,
  expanded_nodes INTEGER NOT NULL DEFAULT 0,
  discovered_nodes INTEGER NOT NULL DEFAULT 0,
  duplicate_nodes INTEGER NOT NULL DEFAULT 0,
  pages_fetched INTEGER NOT NULL DEFAULT 0,
  pages_failed INTEGER NOT NULL DEFAULT 0,
  error_message TEXT NOT NULL DEFAULT '',
  started_at TEXT, finished_at TEXT,
  created_at TEXT NOT NULL, updated_at TEXT NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_dtask_subject ON discovery_tasks(subject_id, created_at);
CREATE INDEX IF NOT EXISTS idx_dtask_status  ON discovery_tasks(status);

CREATE TABLE IF NOT EXISTS discovery_nodes (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  task_id INTEGER NOT NULL REFERENCES discovery_tasks(id) ON DELETE CASCADE,
  subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
  parent_node_id INTEGER REFERENCES discovery_nodes(id) ON DELETE CASCADE,
  parent_knowledge_id INTEGER REFERENCES knowledge_points(id) ON DELETE SET NULL,
  knowledge_id INTEGER REFERENCES knowledge_points(id) ON DELETE SET NULL,
  keyword TEXT NOT NULL,
  normalized_keyword TEXT NOT NULL,
  depth INTEGER NOT NULL DEFAULT 0 CHECK (depth >= 0),
  priority REAL NOT NULL DEFAULT 0,
  status TEXT NOT NULL DEFAULT 'pending'
    CHECK (status IN ('pending','expanding','expanded','skipped','failed')),
  expand_count INTEGER NOT NULL DEFAULT 0,
  retry_count INTEGER NOT NULL DEFAULT 0,
  source_origin TEXT NOT NULL DEFAULT '',
  reason TEXT NOT NULL DEFAULT '',
  last_error TEXT NOT NULL DEFAULT '',
  created_at TEXT NOT NULL, updated_at TEXT NOT NULL,
  UNIQUE(task_id, normalized_keyword)
);
CREATE INDEX IF NOT EXISTS idx_dnode_task_status ON discovery_nodes(task_id, status, depth, priority);
CREATE INDEX IF NOT EXISTS idx_dnode_knowledge   ON discovery_nodes(knowledge_id);

CREATE TABLE IF NOT EXISTS discovery_queries (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  task_id INTEGER NOT NULL REFERENCES discovery_tasks(id) ON DELETE CASCADE,
  node_id INTEGER REFERENCES discovery_nodes(id) ON DELETE SET NULL,
  provider TEXT NOT NULL,
  query_text TEXT NOT NULL,
  language TEXT NOT NULL DEFAULT '',
  dimension TEXT NOT NULL DEFAULT '',
  intent TEXT NOT NULL DEFAULT '',
  priority REAL NOT NULL DEFAULT 0,
  status TEXT NOT NULL DEFAULT 'pending'
    CHECK (status IN ('pending','done','failed','skipped')),
  result_count INTEGER NOT NULL DEFAULT 0,
  fetched_count INTEGER NOT NULL DEFAULT 0,
  error_message TEXT NOT NULL DEFAULT '',
  executed_at TEXT, created_at TEXT NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_dquery_task_node ON discovery_queries(task_id, node_id);
CREATE INDEX IF NOT EXISTS idx_dquery_provider  ON discovery_queries(provider, status);

CREATE TABLE IF NOT EXISTS discovery_results (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  task_id INTEGER NOT NULL REFERENCES discovery_tasks(id) ON DELETE CASCADE,
  node_id INTEGER REFERENCES discovery_nodes(id) ON DELETE SET NULL,
  query_id INTEGER REFERENCES discovery_queries(id) ON DELETE SET NULL,
  provider TEXT NOT NULL,
  source_name TEXT NOT NULL DEFAULT '',
  source_type TEXT NOT NULL DEFAULT 'other',
  credibility REAL NOT NULL DEFAULT 0,
  title TEXT NOT NULL DEFAULT '',
  normalized_title TEXT NOT NULL DEFAULT '',
  url TEXT NOT NULL,
  normalized_url TEXT NOT NULL,
  snippet TEXT NOT NULL DEFAULT '',
  language TEXT NOT NULL DEFAULT '',
  published_at TEXT,
  content_hash TEXT NOT NULL DEFAULT '',
  collection_status TEXT NOT NULL DEFAULT 'new',
  error_message TEXT NOT NULL DEFAULT '',
  dedup_group_key TEXT NOT NULL DEFAULT '',
  resource_id INTEGER REFERENCES resources(id) ON DELETE SET NULL,
  fetched_at TEXT, created_at TEXT NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_dres_task_url   ON discovery_results(task_id, normalized_url);
CREATE INDEX IF NOT EXISTS idx_dres_task_hash  ON discovery_results(task_id, content_hash);
CREATE INDEX IF NOT EXISTS idx_dres_resource   ON discovery_results(resource_id);

CREATE TABLE IF NOT EXISTS discovery_runs (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  task_id INTEGER NOT NULL REFERENCES discovery_tasks(id) ON DELETE CASCADE,
  run_index INTEGER NOT NULL,
  status TEXT NOT NULL DEFAULT 'running'
    CHECK (status IN ('running','paused','completed','failed','cancelled')),
  stop_reason TEXT NOT NULL DEFAULT '',
  nodes_added INTEGER NOT NULL DEFAULT 0,
  nodes_duplicate INTEGER NOT NULL DEFAULT 0,
  pages_fetched INTEGER NOT NULL DEFAULT 0,
  pages_failed INTEGER NOT NULL DEFAULT 0,
  queries_executed INTEGER NOT NULL DEFAULT 0,
  error_message TEXT NOT NULL DEFAULT '',
  started_at TEXT NOT NULL, finished_at TEXT
);
CREATE INDEX IF NOT EXISTS idx_drun_task ON discovery_runs(task_id, run_index);
```

### v21（E11-F）

```sql
ALTER TABLE knowledge_sources ADD COLUMN origin_type TEXT NOT NULL DEFAULT 'source_quote';
ALTER TABLE knowledge_points ADD COLUMN content_origin TEXT NOT NULL DEFAULT '';
```
（默认值语义：历史数据为 `source_quote`/空=未知；代码枚举写入 `source_quote`/`system_summary`/`model_generated`/`unverified`；不修改旧数据。）

### v22（E11-G）

```sql
CREATE TABLE IF NOT EXISTS coverage_assessments (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
  task_id INTEGER REFERENCES discovery_tasks(id) ON DELETE SET NULL,
  topic TEXT NOT NULL,
  overall_score REAL NOT NULL DEFAULT 0,
  weights_json TEXT NOT NULL DEFAULT '{}',
  scores_json TEXT NOT NULL DEFAULT '{}',
  gaps_json TEXT NOT NULL DEFAULT '[]',
  algorithm TEXT NOT NULL DEFAULT '',
  algorithm_version TEXT NOT NULL DEFAULT '',
  created_at TEXT NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_cov_subject ON coverage_assessments(subject_id, created_at);
CREATE INDEX IF NOT EXISTS idx_cov_task    ON coverage_assessments(task_id);
```

迁移验证计划（每个迁移批次都做）：
- 用现有迁移框架从 v19 造真实数据（主题/资源/片段/知识点/候选/证据/关系/计划/考试等）→ 打开新版本自动升到 v20/v21/v22 → 断言旧数据完整、新表/列可用、`user_version` 正确、外键级联生效；
- 迁移语句失败 → 事务回滚、版本停在旧值、错误如实返回（沿用现有失败注入测试模式）；
- 备份 → 校验 → 恢复往返（若新表纳入 `coreTables()` 则同步断言逐表行数）；
- `test_database` 既有 v1→v19 升级链测试更新为 v1→v最新，全部旧断言保持。

---

## 8. 分批实施计划（E11-A ~ E11-J）

> 每批遵循：读现有代码 → 明确文件/接口/数据流 → 实施 → 单测/变异测试 → 本地门禁 43+/43+、0 warning → 文档 → 提交 push → 汇报 → **等用户确认再进下一批**。版本在 E11 开发期间保持 0.0.4（除非用户另指开发版）。

| 批次 | 目标与交付 | 新增/修改文件（主要） | 新增测试/验收 |
|---|---|---|---|
| **E11-A** 现有链路审计 + 接口设计 + 迁移 v20 | 本方案定稿；`Domain/Discovery.h` 值对象与枚举；`DiscoveryRepository`（任务/节点/查询/结果/运行 CRUD、唯一约束、级联、事务）；`Database` v20 迁移 + `latestSchemaVersion=20`；决策/架构文档 `docs/E11_A_DISCOVERY_FOUNDATION.md` | `src/Domain/Discovery.h`、`src/Domain/Acquisition.h`（仅数据/默认接口扩展）、`src/Infrastructure/DiscoveryRepository.{h,cpp}`、`Database.{h,cpp}`、`CMakeLists.txt`、`test_database.cpp`、新增 `test_discovery_repo.cpp` | 新套件 `kf_discovery_repo`：v19→v20 保留数据、表/索引/CHECK/外键、任务/节点/结果 CRUD、`UNIQUE(task_id, normalized_keyword)`、级联删除、事务失败回滚、备份恢复往返；旧测试全绿 |
| **E11-B** 主题理解 + 专业关键词扩展 + 查询规划 | `TopicProfile` 规则引擎（通用维度模板 12 项 + 来源分类启发式 + 领域包读取 + 同义/上下位/并列/相关区分）；`ExpandedKeyword` 去重/优先级/原因/验证状态；`QueryPlanner`（维度×意图×语言×来源模板、去重、预算）；数据驱动 `resources/discovery/domain_profiles.json`（Qt 资源嵌入 + 用户目录覆盖）；`ISemanticEnhancer` 端口 + `NullSemanticEnhancer`（本批先端口，E11-H 再填真实实现） | `Application/TopicUnderstandingService.{h,cpp}`、`Application/QueryPlanner.{h,cpp}`、`Infrastructure/DomainProfileStore.{h,cpp}`、`Domain/Llm.h`、`Infrastructure/NullSemanticEnhancer.{h,cpp}`、`resources/discovery/domain_profiles.json`、`CMakeLists.txt` | 新套件 `kf_discovery_understanding`：8 主题（C++/Python/数据结构/操作系统/机器学习/Qt/神经网络/数据库）领域识别、关键词中英文、多维度、无跨主题错误复用、去重、关系不误当父子、来源/原因/优先级字段完整、未验证标 `unverified` |
| **E11-C** 多来源 Provider 架构 | `ISearchProvider` 元数据/能力/健康检查默认实现；`WikipediaSearchProvider` 覆盖元数据；新增 StackExchange / arXiv / Crossref / GitHub / OfficialDocs /（可选 Brave）；`ProviderRegistry`；`AcquisitionService` 解除硬编码（保留旧构造/旧测试）；`HttpFetcher` XML MIME 扩展；`RobotsTxtCache`；每来源限流/超时/重试/取消/单源隔离；`main.cpp` 注册默认来源 | `Domain/Acquisition.h`、`WikipediaSearchProvider.{h,cpp}`、`StackExchangeSearchProvider.{h,cpp}`、`ArxivSearchProvider.{h,cpp}`、`CrossrefSearchProvider.{h,cpp}`、`GitHubSearchProvider.{h,cpp}`、`OfficialDocsSearchProvider.{h,cpp}`、`BraveSearchProvider.{h,cpp}`、`Application/ProviderRegistry.{h,cpp}`、`Application/AcquisitionService.{h,cpp}`、`Infrastructure/HttpFetcher.{h,cpp}`、`Infrastructure/RobotsTxtCache.{h,cpp}`、`main.cpp`、`CMakeLists.txt` | 新套件 `kf_discovery_sources`：各 Provider 本地 fixture 成功/错误/超时/429 重试/取消/配额/返回解析；单源 500/超时不影响其他源；来源元数据/可信度/条款字段；注册表能力查询与健康检查；不访问真实外网 |
| **E11-D** 结果融合与内容分析 | `SearchFusion`：URL 规范化（fragment/tracking 参数/默认端口/尾斜杠）、标题归一化、内容哈希、相似度（`TextSimilarity`/`KnowledgeVectorizer` 复用）、同义词归并、多来源证据合并与 `dedup_group_key`；`HtmlLinkExtractor`；结果采集状态机（new/duplicate_*/fetched/fetch_failed/parse_failed/skipped）与 `discovery_results` 落库；来源可信度/来源类型记录 | `Application/SearchFusion.{h,cpp}`、`Infrastructure/HtmlLinkExtractor.{h,cpp}`、`Infrastructure/DiscoveryRepository.{h,cpp}`（结果方法）、`Domain/Discovery.h` | `kf_discovery_sources` 扩展：URL 变体/标题变体/内容哈希/相似文本/同义合并去重；多来源同页证据合并；来源追溯字段完整；重复项 marked 而非新建；融合前后计数断言 |
| **E11-E** 递归式知识发现引擎 | `KnowledgeDiscoveryEngine`：根节点入队 → BFS + 优先级（深度/关键词优先级/覆盖缺口权重）→ 查询 → 多源搜索 → 融合 → 选取/抓取（复用 `collectItems`/`ParseResourcesUseCase`，按预算）→ 候选提取（标题层级/章节路径/内链/跨页术语；过滤 概述/历史/参见/参考文献/外部链接/导航等模板标题；相关性门槛；证据回指）→ 查重/写候选树/入队 → 检查点；深度/节点/页/查询/时间/连续无新增停止条件；`DiscoveryControl` 暂停/继续/取消；`DiscoveryProgress` 进度回调；重跑幂等与用户数据保护 | `Application/KnowledgeDiscoveryEngine.{h,cpp}`、`Application/KnowledgeCandidateExtractor.{h,cpp}`、`Domain/Discovery.h`（Control/预算）、`Application/DiscoveryControl.h`、`Infrastructure/DiscoveryRepository.{h,cpp}` | 新套件 `kf_discovery_engine`：fixture 四层 C++→内存管理→智能指针→shared_ptr→引用计数逐层断言；正确父子；不重复创建；用户已确认/手调父层不被覆盖；最大深度/最大节点停止；重复运行幂等；任务中断/恢复（断点续跑只处理 pending）；取消保留已得结果；连续无新增智能停止；进度单调/层级正确 |
| **E11-F** 知识分类、关系推理与树构建 | `KnowledgeTreeBuilder`：候选归并（归一名称/别名/相似度）、主父节点确定（只有目录/包含/分类关系入树）、难度/重要性/时长规则估计并记录算法依据、`upsertCandidate` 扩展（v21 来源列/默认字段安全写入）、保护用户数据；`DiscoveryRelationInferrer`：is_a/contains/prerequisite/related_to/contrasts_with/implements/uses/extends/application_of；关系仅 `pending` + 证据（来自片段/目录/链接）；前置必须有显式线索，禁止共现推断；`RelationType` 扩展与别名；`knowledge_sources.origin_type` | `Domain/Relation.h`、`Domain/Nlp.h`、`Infrastructure/RelationExtractor.{h,cpp}`、`Infrastructure/KnowledgeRepository.{h,cpp}`、`Application/DiscoveryRelationInferrer.{h,cpp}`、`Application/KnowledgeTreeBuilder.{h,cpp}`、`Database.{h,cpp}`（v21） | 新套件 `kf_discovery_relations`：树父子 vs 关系图分离（相关链接不挂父子）；is_a/contains/prerequisite/related/contrast/implements/uses/extends/applies_to 生成与拒绝错误关系；前置仅线索词；重复知识点合并而非新建；用户已确认节点/手调层级保护；证据必填；关系审核状态 pending |
| **E11-G** 完整度评估与知识缺口发现 | `Domain/Coverage.h`；`CoverageService`：多维度评分（领域/基础/进阶/核心/实践/来源/证据完整度/父子完整度/前置完整度）可配权重 + 明细；缺口：零覆盖/低覆盖维度、只有名称无内容节点、缺少前置、来源单一；缺口自动生成待扩展任务（`discovery_nodes` 新节点或返回计划）；评估结果落库（v22）；界面/状态文案固定「估计覆盖度」不宣称穷尽 | `Domain/Coverage.h`、`Application/CoverageService.{h,cpp}`、`Infrastructure/CoverageRepository.{h,cpp}`、`Database.{h,cpp}`（v22）、`Domain/Discovery.h` | 新套件 `kf_discovery_coverage`：评分明细与权重可配置；证据缺失时总分不被抬高；空分类/缺前置识别为缺口；缺口转扩展任务；无维度覆盖/低覆盖场景；声明文案不含「完整覆盖全网」类断言 |
| **E11-H** 可选 LLM 增强与无 AI 降级 | `OpenAiCompatibleEnhancer`（OpenAI 兼容 `/chat/completions`，JSON 输出、`</think>` 剥离、容错 JSON 解析、模型回退链、429/1302/1305 分类退避、超时、schema 校验、来源 id/证据锚点校验、禁止伪造 URL/证据）；配置只读环境变量且默认关闭；接入主题画像增强/维度建议/摘要/关系建议（结果仍须规则校验+证据）；任何异常自动回落规则路径 | `Infrastructure/OpenAiCompatibleEnhancer.{h,cpp}`、`Infrastructure/NullSemanticEnhancer.{h,cpp}`、`Domain/Llm.h`、`Application/TopicUnderstandingService.cpp`、`Application/KnowledgeTreeBuilder.cpp`、`Application/DiscoveryRelationInferrer.cpp`、`main.cpp`、`Config`（只读环境变量辅助） | 新套件 `kf_discovery_llm`：本地 OpenAI 兼容 fixture 成功/畸形 JSON/超时/429/模型回退/`</think>`；幻觉 URL 或未知来源 id 被拒；无 Key 时 `NullSemanticEnhancer` 全流程正常走规则；启用日志/状态不泄露 Key |
| **E11-I** 异步任务、进度、暂停、取消与断点恢复 | `KnowledgeDiscoveryJob`（QObject，QtConcurrent 工作线程，shared_ptr 捕获，Mailbox + 主线程轮询，析构有界等待；`pause/resume/cancel`）；引擎安全点检查暂停/取消；检查点持久化；恢复创建新 `discovery_runs`；工作线程数据库连接回收；进度事件与错误落库（运行日志/错误可追踪） | `Application/KnowledgeDiscoveryJob.{h,cpp}`、`Application/KnowledgeDiscoveryEngine.{h,cpp}`、`Application/DiscoveryControl.h`、`Infrastructure/DiscoveryRepository.cpp` | 新套件 `kf_discovery_async`：UI 线程不被阻塞（事件循环计时/信号顺序）、进度先于完成信号且主线程发出、暂停后无新查询/恢复继续、取消后结果保留且状态 cancelled、应用重启后从 DB 恢复 pending 节点继续、线程私有连接收尾无残留（-wal/-shm 可回收） |
| **E11-J** 界面整合与完整验收 | `AcquisitionPage` 五区升级（QScrollArea/分组）：主题配置（根主题、领域自动识别显示、深度/规模/来源勾选、启动/暂停/继续/取消）；关键词计划（分类展示、勾选、手动增删改、查看原因、查看推荐查询）；采集与发现进度（当前来源/关键词/结果/已采/失败/去重/状态、当前层级/已发现/待扩展/已完成/当前节点/新增/重复/预计剩余）；知识树预览（增量刷新、展开折叠、节点内容/来源/证据/父子/前置、手动改层级/合并/重新扩展）；最终候选进「知识体系」页审核；保留 E04/E08/E10 既有控件与 objectName；`MainWindow`/`main.cpp` 装配 discovery 服务与 Provider；门禁全量 + CI 回填；产出 `docs/E11_KNOWLEDGE_DISCOVERY.md`（架构/迁移/使用/限制）、`docs/E11_BENCHMARK_RESULTS.md`（C++ 基准指标 + 8 主题结果）、更新 README/USER_GUIDE/KNOWN_LIMITATIONS/PROJECT_PLAN/TEST_AUTOMATION/FINAL_ACCEPTANCE | `Presentation/pages/AcquisitionPage.{h,cpp}`、`Presentation/MainWindow.{h,cpp}`、`Presentation/main.cpp`、`CMakeLists.txt`、`docs/*`、测试文件 | 新套件 `kf_discovery_ui`：来源/深度/规模配置、启动→进度更新→暂停/继续/取消、关键词计划增删改、树预览增量更新与详情/证据/前置、重新扩展/合并/改层级、最终候选在「知识体系」页为「候选」不自动确认；旧 `kf_acquisition_ui`/`kf_ui` 维持通过；`kf_discovery_benchmark` 基准报告；全量门禁 0 warning |

预估最终规模：套件 43 → 约 51-52（`kf_discovery_repo` / `understanding` / `sources` / `engine` / `relations` / `coverage` / `llm` / `async` / `ui` / `benchmark`，部分可合并），用例 616 → 约 780-850（视各批实际断言数，按实测回填，不预估冒充）。

---

## 9. 测试计划（对应需求第十二章）

### 9.1 测试隔离与门禁

- 所有网络测试用本地 `QTcpServer` fixture（沿用 `test_acquisition*.cpp` 的 `FixtureServer` 模式，按 path/action 路由），**CI 不访问真实互联网**；
- 每批本地门禁：`QT_DIR=/c/msys64/ucrt64 BUILD_DIR=build-e11x bash scripts/run_tests.sh` → 全套件通过、0 warning（MSVC/GCC/Apple clang 三车道 CI 复验）；
- 每批关键修复做**变异测试**：禁用核心逻辑必须让新增断言失败，恢复后全过；
- C++ 基准真实联网验证单独记录为「本机网络实测」或「未执行（网络不可达）」，不混入 CI 通过与离线基准结论。

### 9.2 必测场景对照

| 需求场景 | 测试套件 | 断言要点 |
|---|---|---|
| 12.1 主题理解（C++/Python/数据结构/操作系统/机器学习/Qt/神经网络/数据库） | `kf_discovery_understanding` | 领域识别、关键词扩展、中英文查询、多维度分类、主题间无错误分类复用；每个关键词有来源/原因/优先级/关系/验证状态；同义/上下位/并列/相关不误当父子；去重 |
| 12.2 多来源搜索（Wikipedia/StackExchange/官方文档/综合搜索/学术） | `kf_discovery_sources` | 多 Provider 调度/并行或有序；单源失败不影响其余；URL/标题/哈希/语义去重；错误状态与原因；超时；重试；取消；来源追溯；无 Key Provider 如实不可用 |
| 12.3 递归知识发现（C++→内存管理→智能指针→shared_ptr→引用计数） | `kf_discovery_engine` | 一级~四级均被发现；父子正确；同知识点不重复创建；用户修改节点不被覆盖；最大深度/数量停止；中断恢复；新增实时进度回调/UI 树预览；取消保留结果 |
| 12.4 知识关系 | `kf_discovery_relations` | 父子/前置/并列/相关/对比/重复合并/错误关系拒绝；相关链接不挂树；前置仅显式线索；证据必填；pending 审核态 |
| 12.5 C++ 真实领域质量基准 | `kf_discovery_benchmark` | 人工标注基准树覆盖 ≥21 项（基础语法/数据类型/函数/面向对象/继承多态/指针引用/内存管理/RAII/智能指针/模板/STL/迭代器/算法/Lambda/移动语义/并发/原子操作/内存模型/编译链接/标准版本/性能优化）；输出节点召回率、准确率、分类准确率、父子关系准确率、重复节点率、证据覆盖率具体数值与阈值判定；同时输出其他 7 主题的基本指标 |
| 性能/线程安全 | `kf_discovery_async`、`kf_perf` | 后台执行不阻塞 UI；暂停/继续/取消；DB 线程归属；无残留连接；大树增量刷新 |
| UI 整合 | `kf_discovery_ui` | 五区控件/流程/预览/手动干预/候选进入知识体系审核；既有 E04/E08/E10 回归 |

### 9.3 C++ 基准验收口径（不夸大）

- 基准树文件：`src/tests/fixtures/e11_cpp_benchmark.json`（人工标注，含 21+ 主知识点、允许别名、父子关系、期望分类）；
- **离线 fixture 基准**（CI 必跑）：fixture 文档集合由测试构造（含章节/内链/多来源页面，模拟官方文档与社区），验证算法管线能从资料中发现基准节点并输出上述 6 项指标，设定可执行的最低阈值（在 E11-J 按实测基线确定并写入文档，不预设虚高值）；
- **真实网络基准**（可选/手工）：提供脚本或界面入口对真实来源跑一遍并记录指标；若本机网络无法访问维基/其他来源，报告写「未执行/受网络限制」并保留失败原因，**不得用离线 fixture 结果冒充实网结果**；
- 质量结论仅对基准树与所配置来源负责，不声称「已覆盖全网知识」。

---

## 10. 文件修改计划汇总

**新增（预计）**
- Domain：`Discovery.h`、`Coverage.h`、`Llm.h`
- Application：`ProviderRegistry.{h,cpp}`、`TopicUnderstandingService.{h,cpp}`、`QueryPlanner.{h,cpp}`、`SearchFusion.{h,cpp}`、`KnowledgeDiscoveryEngine.{h,cpp}`、`KnowledgeDiscoveryJob.{h,cpp}`、`KnowledgeCandidateExtractor.{h,cpp}`、`KnowledgeTreeBuilder.{h,cpp}`、`DiscoveryRelationInferrer.{h,cpp}`、`CoverageService.{h,cpp}`、`DiscoveryControl.h`
- Infrastructure：`DiscoveryRepository.{h,cpp}`、`CoverageRepository.{h,cpp}`、`StackExchangeSearchProvider.{h,cpp}`、`ArxivSearchProvider.{h,cpp}`、`CrossrefSearchProvider.{h,cpp}`、`GitHubSearchProvider.{h,cpp}`、`OfficialDocsSearchProvider.{h,cpp}`、`BraveSearchProvider.{h,cpp}`、`RobotsTxtCache.{h,cpp}`、`HtmlLinkExtractor.{h,cpp}`、`DomainProfileStore.{h,cpp}`、`NullSemanticEnhancer.{h,cpp}`、`OpenAiCompatibleEnhancer.{h,cpp}`
- 资源：`resources/discovery/domain_profiles.json`（数据驱动，Qt 资源）
- 测试：`test_discovery_repo.cpp`、`test_discovery_understanding.cpp`、`test_discovery_sources.cpp`、`test_discovery_engine.cpp`、`test_discovery_relations.cpp`、`test_discovery_coverage.cpp`、`test_discovery_llm.cpp`、`test_discovery_async.cpp`、`test_discovery_ui.cpp`、`test_discovery_benchmark.cpp`、fixture 基准 JSON
- 文档：`docs/E11_KNOWLEDGE_DISCOVERY.md`、`docs/E11_BENCHMARK_RESULTS.md`（以及各批验收记录并入 PROJECT_PLAN）

**修改（预计）**
- `src/Domain/Acquisition.h`、`src/Domain/Relation.h`、`src/Domain/Nlp.h`
- `src/Infrastructure/Database.{h,cpp}`（v20/v21/v22）、`HttpFetcher.{h,cpp}`、`WikipediaSearchProvider.{h,cpp}`、`KnowledgeRepository.{h,cpp}`、`RelationExtractor.{h,cpp}`、`ResourceRepository`（如需来源字段，优先用 discovery_results，不改旧列）
- `src/Application/AcquisitionService.{h,cpp}`、`BuildKnowledgeCandidatesUseCase`（仅如复用需要）、`BackupService.cpp`（核心表清单评估）
- `src/Presentation/pages/AcquisitionPage.{h,cpp}`、`MainWindow.{h,cpp}`、`main.cpp`
- `CMakeLists.txt`、`scripts/`（如需真实网络基准脚本）
- 文档：`README.md`、`docs/USER_GUIDE.md`、`docs/KNOWN_LIMITATIONS.md`、`docs/TEST_AUTOMATION.md`、`docs/FINAL_ACCEPTANCE_TEST_PLAN.md`、`PROJECT_PLAN.md`

---

## 11. 风险与开放决策（需用户确认）

| # | 决策点 | 建议/默认方案 | 影响 |
|---|---|---|---|
| D-E11-1 | 是否按本方案进入 E11-A，并保持「每批验收后等确认再下一批」 | 是；E11-A 先做接口/迁移 v20/仓储，不碰采集页与算法 | 决定后续批次节奏 |
| D-E11-2 | 无 Key 的通用网页搜索与官方文档来源边界 | 接入免 Key 官方 API（Wikipedia/StackExchange/arXiv/Crossref/GitHub）+ 数据驱动 OfficialDocs 目录页；通用网页搜索留可选 Key Provider（Brave，环境变量），无 Key 时如实显示不可用；**不实现 DuckDuckGo HTML 抓取** | 决定 E11-C Provider 清单；若你能提供合法搜索 API Key 可接入真实通用网页搜索 |
| D-E11-3 | 是否实现真实 LLM 客户端（E11-H） | 实现可选 OpenAI 兼容客户端，Key 仅环境变量、默认关闭、JSON 校验+证据锚点+失败回退；无线上 Key 时只做本地 fixture 测试 | 决定 E11-H 是「真实客户端+降级」还是「仅端口+Null」 |
| D-E11-4 | 领域维度数据驱动方式 | 通用维度模板 + 来源结构派生 + `resources/discovery/domain_profiles.json` 领域包（数据非代码，可覆盖扩展）；是否内置 8 个测试主题（含 C++ 示例维度）的领域包数据 | 决定 E11-B 关键词扩展质量与「不写死规则」的边界；纯通用模板下细分维度依赖来源结构 |
| D-E11-5 | 官方文档站点接入方式 | 只抓目录/种子页/API 返回链接，不抓站内搜索结果页；robots.txt 遵守（新增缓存）；Jina/第三方代理/镜像不使用 | 决定 OfficialDocs Provider 能力范围 |
| D-E11-6 | 关系类型扩展与旧数据兼容 | 新增 is_a/implements/uses/extends；`related_to/contrasts_with/application_of` 作为现有 `similar/contrast/applies_to` 的别名映射（不迁移旧行）；相关链接只写关系不挂父子 | 决定 E11-F 关系语义与旧测试兼容 |
| D-E11-7 | 候选合并/覆盖用户数据的红线 | 永远不自动确认；`source_type='user'` 或 `review_status!='candidate'` 不覆盖内容/父层级；同名冲突只关联/追加证据或标重复；用户手调层级优先 | 确认后写入 E11-E/F 断言与变异测试 |
| D-E11-8 | C++ 基准与覆盖度结论口径 | 离线 fixture 基准跑 6 项指标并设实测基线；真实联网基准在能联网的环境单独跑，本机不可达时标「未执行」；覆盖度固定称「估计覆盖度」 | 决定验收报告诚实口径 |
| D-E11-9 | 发版 | E11 全批完成后是否另开发版（如 v0.0.5 / v0.1.0）由你另行决定；开发期间版本保持 0.0.4 | 避免未经确认发版 |

---

## 12. 最终交付映射（对应需求第十五章 19 项）

1 多来源搜索架构 → E11-C；2 关键词扩展引擎 → E11-B；3 多维度查询生成 → E11-B；4 结果融合器 → E11-D；5 递归发现引擎 → E11-E；6 分类与关系识别 → E11-F；7 自动知识树生成 → E11-F；8 完整度评估 → E11-G；9 知识缺口发现 → E11-G；10 来源证据追溯 → E11-D/F（`origin_type` + 证据回指）；11 异步任务调度 → E11-I；12 断点恢复 → E11-E/I；13 完整 UI → E11-J；14 单元测试 → 全批；15 C++ 基准验收报告 → E11-J（`docs/E11_BENCHMARK_RESULTS.md`）；16 架构文档 → E11-A/J；17 数据库迁移文档 → E11-A/F/G + 本文档 §7；18 用户使用说明 → E11-J；19 已知限制清单 → E11-J 更新 `docs/KNOWN_LIMITATIONS.md`。

**用户已确认 D-E11-1 ~ D-E11-9（2026-12-16）。E11-A 已验收（本地 + CI，`docs/E11_A_DISCOVERY_FOUNDATION.md`）；E11-B 已验收通过（本地 + CI，`docs/E11_B_TOPIC_UNDERSTANDING.md`）；E11-C 已验收通过（本地 + CI；46 套件 / 678 用例、0 warning、4/4 变异测试、无 schema 变更仍 v20、版本保持 0.0.4；`docs/E11_C_PROVIDER_ARCHITECTURE.md`，CI run `49735514053`（head `ffd9a21`，2026-12-16T06:30:57Z ~ 06:40:30Z）三车道（macOS arm64 / macOS Intel x64 / Windows x64）全 success、release skipped（非 tag，版本保持 0.0.4））；E11-D 已验收通过（本地；46 套件 / 686 用例、0 warning、4/4 变异测试、无 schema 变更仍 v20、版本保持 0.0.4；`docs/E11_D_FUSION_AND_CONTENT.md`，CI run `49766535326`（head `8220796`，2026-12-16T09:41:12Z ~ 09:50:30Z）三车道 success、release skipped）；E11-E ~ E11-J 已全部验收通过（本地；E11-E 47 套件/698 用例、E11-F 48/708、E11-G 49/718、E11-H 50/728、E11-I 51/738、E11-J 53/752；0 warning、每批 4/4 变异测试；schema v21/v22 已随 E11-F/G 落地；版本保持 0.0.4；CI 记录已回填：E11-E/F run `49784276436`、E11-I run `49791112068`、E11-J 最终 run `49809730914` 三车道 success，E11-G run `49787182707` 与 E11-H run `49789069501` 因后续 push 被 concurrency 部分取消、同代码由 run `49791112068` 三车道 success 复验）。E11-A ~ E11-J 全部批次完成并已发布 **v0.0.5**（tag `v0.0.5` → `61ac400`，tag run `49812374372` 三车道 + release job 全 success，Release v0.0.5 产出 3 个安装包：macOS arm64 DMG 28,964,771 B / macOS x64 DMG 29,074,599 B / Windows x64 zip 40,320,522 B）。**
