# E11-A 审计与实施计划（现有架构复核 + 接口 / 迁移 / 验收方案）

> 日期：2026-12-16
> 代码基线：`b11c10c`（v0.0.4，tag `v0.0.4` → `3d3dc14`；43 套件 / 616 用例，schema v19）
> 依据：用户 2026-12-16 确认的 **D-E11-1 ~ D-E11-9**（作为 E11 正式约束，见 `docs/E11_MASTER_PLAN.md`「用户确认结论」）
> 状态：**用户已确认，E11-A 已实施完成并通过本地验收**（见 `docs/E11_A_DISCOVERY_FOUNDATION.md`；44/44 套件、0 warning、637 项用例、schema v20、3/3 变异测试；版本保持 0.0.4、未打 tag/未发 Release）。审计阶段本文件只新增/更新方案文档，未改源码；实施按本文件 S1–S8 执行。
> 范围：E11-A（现有链路审计 + 接口设计 + 发现基础设施 `Domain/Discovery.h` + `DiscoveryRepository` + 数据库 v20 迁移），**不含**主题理解、新 Provider 实现、递归引擎、关系推理、覆盖度、LLM、异步 Job、界面升级（分别属 E11-B ~ E11-J）。

---

## 1. 当前实际代码架构（v0.0.4 复核结论）

### 1.1 分层与依赖方向

沿用现有四层（`docs/ARCHITECTURE.md`），E11 不新增层、不破坏现有边界：

```
Presentation (Qt Widgets, src/Presentation)
  MainWindow + AppServices（main.cpp 装配 19 个服务）+ 16 个页面
  └─ 只调用 Application，不直接联网、不直接写 SQL
Application (同步用例/服务 + 1 个后台 Job, src/Application)
  ├─ AcquisitionService / CollectResourcesUseCase / ParseResourcesUseCase / BuildKnowledgeCandidatesUseCase
  ├─ KnowledgeService / DuplicateService / ClassificationService / RelationService / DependencyService
  ├─ AcquisitionJob（QtConcurrent + Mailbox，目前仅采集用例在用）
  └─ 其余学习闭环服务（计划/学习/题库/复习/掌握度/自适应/分析/导入/路径/考试/报告/备份…）
Infrastructure (Qt SQL / Qt Network / 解析 / 算法实现, src/Infrastructure)
  ├─ Database（迁移框架、线程私有连接、事务）、各 Repository
  ├─ HttpFetcher、AcquisitionQueue、WikipediaSearchProvider（唯一 Provider）
  ├─ HtmlContentParser / PlainTextParser / MarkupDocumentParser / PdfDocumentParser
  ├─ RuleTokenizer / StopWordList / TfidfTermExtractor / TextRankTermExtractor / HybridTermExtractor
  ├─ DuplicateDetector / TextSimilarity / KnowledgeVectorizer / KnowledgeClusterer
  ├─ RelationExtractor / DependencyGraphBuilder / EffortEstimator / …
  └─ Config / Logger / Backup 辅助
Domain (纯值对象/接口, src/Domain, 不依赖 QWidget)
  Acquisition.h / Parsing.h / Nlp.h / Knowledge.h / Relation.h / Classification.h / Dedup.h …
  AppError.h（含 ErrorCode::LlmUnavailable 预留）/ CancellationToken.h / AppPaths.h
```

### 1.2 搜索与采集链路（E04 → E08 → E10 后的真实形态）

| 环节 | 现状 | 关键位置 |
|---|---|---|
| 搜索 Provider | **仅 1 个**：`WikipediaSearchProvider`（`name()=="Wikipedia"`；`search` 调 `action=query&list=search`；`suggest` 调 `action=opensearch`；`expand` 调 `action=parse&prop=sections\|links&redirects=1`） | `src/Infrastructure/WikipediaSearchProvider.{h,cpp}` |
| Provider 接口 | `domain::ISearchProvider` 仅有 `name()` + 纯虚 `search()` + 默认 `NotFound` 的 `suggest()` / `expand()`；**无**元数据、能力声明、健康检查、注册表 | `src/Domain/Acquisition.h` |
| 服务持有方式 | `AcquisitionService` 成员直接是 `infra::WikipediaSearchProvider m_provider`（按构造参数 endpoint / wikiBaseUrl 解析默认值为 `zh.wikipedia.org`）——**来源写死在服务里**，不满足用户约束「不能将搜索引擎写死在业务逻辑中」 | `src/Application/AcquisitionService.{h,cpp}` |
| 抓取 | `HttpFetcher`：同步 `QNetworkAccessManager` + 局部 `QEventLoop`；默认 15s 超时 / 2MB 上限 / MIME 白名单 `text/html`、`application/xhtml+xml`、`text/plain`、`application/json`；无 XML/Atom MIME；429/5xx 重试；`CancellationToken` 轮询取消 | `src/Infrastructure/HttpFetcher.{h,cpp}` |
| 批量采集 | `AcquisitionQueue` 串行 + `minIntervalMs=800`；`CollectResourcesUseCase::collectItems` 做 URL/内容哈希去重、失败落库 `resources.status='failed'` + `error_message` | `src/Infrastructure/AcquisitionQueue.*`、`src/Application/CollectResourcesUseCase.*` |
| 解析 | HTML 走 `HtmlContentParser`（标题层级 / 段落 / 列表 / 代码块，`DocumentSegment` 带 `heading/headingLevel/sectionPath/startOffset/endOffset`）；纯文本走 `PlainTextParser`；由 `ParseResourcesUseCase` 按 `looksLikeHtml` 选择 | `src/Infrastructure/HtmlContentParser.*`、`src/Application/ParseResourcesUseCase.*` |
| 候选知识点 | A07 `BuildKnowledgeCandidatesUseCase` 扁平术语候选（TF-IDF/TextRank/混合，带证据回指）；E10 `AcquisitionService::collectExpanded` 直接落「根条目 → 章节 / 相关条目」父子候选树（`algorithm='expansion-outline'`），不跑扁平候选 | `src/Application/AcquisitionService.cpp`、`src/Application/BuildKnowledgeCandidatesUseCase.*` |
| 界面 | 「网络采集」页（导航 16 项之一）：主题/关键词/条数，搜索、细化关键词、展开知识点、可勾选列表、抓取、直接粘贴 URL；objectName 如 `acqExpandButton`/`acqExpansionList`/`acqCollectExpandedButton`；**全部主线程同步执行，无进度/暂停/取消**；`AcquisitionJob` 未被页面使用 | `src/Presentation/pages/AcquisitionPage.{h,cpp}`、`src/Application/AcquisitionJob.*` |

### 1.3 存储与迁移架构

- schema 版本 **v19**（`Database::latestSchemaVersion() == 19`），共 30+ 张表；与知识发现直接相关且可复用的表：
  - `subjects`（主题，含 `status` active/paused/archived）；
  - `resources`（资料：`url/content_hash/language/status/error_message…`）、`resource_segments`（解析片段：`heading/heading_level/section_path/start_offset/end_offset`）；
  - `knowledge_points`（知识点：`parent_id/name/description/content/difficulty/estimated_minutes/importance/review_status/source_type/knowledge_type/merged_into_id…`）；
  - `knowledge_sources`（证据：`knowledge_id/resource_id/segment_id/evidence_text/evidence_start/evidence_end/relation_type`）；
  - `knowledge_relations`（关系：`relation_type` 为 TEXT、无 CHECK 枚举；`source_type` auto/rule/user；`review_status` pending/confirmed/rejected；三元组唯一索引）、`relation_evidence`；
  - `knowledge_classifications`、`knowledge_duplicates`、`review_states`、`knowledge_mastery`、`learning_paths` 等。
- 迁移框架：`PRAGMA user_version` 单调递增；`applyMigrations()` 逐级 `if (current < N) runMigration(...)`；`runMigration` 在 `DbTransaction`（`BEGIN IMMEDIATE`）内执行 DDL 并写 `user_version`，失败回滚并返回 `DatabaseError`；库版本高于程序版本直接拒绝打开。
- 线程归属：`Database::connection()` 仅主线程/迁移；业务仓储统一用 `m_db.acquireForCurrentThread()`；工作线程收尾调用 `Database::releaseCurrentThreadConnections()`。
- 备份：`BackupService::coreTables()` 当前 14 张「用户数据」表（`subjects`、`resources`、`resource_segments`、`knowledge_points`、`knowledge_sources`、`study_plans`、`daily_tasks`、`questions`、`question_records`、`study_records`、`review_records`、`import_jobs`、`learning_paths`、`exams`）；备份/校验/预览/恢复均按该清单记录并核对逐表行数。
- 关系类型现状（`Domain/Relation.h`）：`prerequisite / follow_up / contains / similar / contrast / applies_to` 六类；`relationTypeFromString` 未识别字符串会回落 `Prerequisite`（**E11-F 扩展时必须保持旧值解析不回归，并显式处理别名**）。

### 1.4 可复用算法模块（当前存在但未进入采集/发现链路）

| 模块 | 能力 | 现状接入 |
|---|---|---|
| `TextSimilarity` / `DuplicateDetector`（B01） | 术语归一、Dice/Jaccard、别名与符号处理、重复候选检测与合并历史 | 仅知识点去重库层/服务层；采集链路未用；无界面 |
| `ClassificationService` + `KnowledgeClusterer`（B02） | 文档向量、聚类、分类建议（人工确认/排除） | 库/服务层；无界面；发现链路未用 |
| `RelationExtractor` + `RelationService`（B03） | 6 类关系线索抽取、证据、pending/confirmed/rejected、确认/排除保护 | 库/服务层；无界面；仅「依赖图」页消费 `DependencyService` |
| `DependencyGraphBuilder` / `DependencyService`（B04） | 只认 confirmed/高可信规则的依赖准入、环检测、拓扑分层 | 已接「依赖图」页 |
| `TermCorpusBuilder` / `TfidfTermExtractor` / `TextRankTermExtractor` / `HybridTermExtractor`（A07） | 术语抽取与证据 | 已接 `BuildKnowledgeCandidatesUseCase` |
| `KnowledgeRepository` 保护语义 | `upsertCandidate` 幂等；保护 confirmed/merged/archived；`parent_id` 用 `COALESCE` 不覆盖手调层级；`merge`/`setParent`/`confirm`/`archive` | 已接知识体系页 |

### 1.5 线程模型与异步现状

- `AcquisitionJob`：工作线程通过 `std::shared_ptr<CollectResourcesUseCase>` 按值捕获运行；工作线程只与 `Mailbox`（`QMutex` + `QVector` 进度队列 + 原子取消标志）交互，不触碰 `QObject`；主线程 `QTimer` 轮询抽取后 `emit`，析构先取消再有界等待。
- 当前界面（含 `AcquisitionPage`）仍**同步主线程**调用采集服务；E11-I 将按 `AcquisitionJob` 模式新建 `KnowledgeDiscoveryJob`，E11-A 只提供可被工作线程安全使用的仓储（统一 `acquireForCurrentThread()`），并以测试锁定该契约。

### 1.6 LLM 接入现状（审计关键结论）

- **全仓 `src/` 没有任何 LLM 客户端、模型网关、LLM 配置读写或 Key 管理代码**。可检索到的只有：
  - `src/Domain/AppError.h` 的 `ErrorCode::LlmUnavailable`（用户可见文案为空 = 静默回落）与 `test_smoke.cpp` 对其的验证；
  - `src/Infrastructure/Config.h` 注释约定：「A05 起的 API Key 须另行走安全存储，不进明文配置」；
  - 两份历史 ADR：`docs/decisions/0002-OFM免费模型网关接入评估.md`（OFM 方案已实测否决/卸载作废）、`docs/decisions/0003-免费LLM增强方案.md`（状态「待用户确认」，含模型回退链、`</think>` 剥离、JSON 容错、429/1302/1305 分类退避等实测经验，以及「LLM 输出必须带原文锚点 / 失败降级 / 默认关闭」三条铁律）。
- 因此「复用现有 LLM 配置架构」在代码层**没有可复用对象**：E11-H 将新建独立可选端口 `Domain/Llm.h`（`ISemanticEnhancer`）+ `NullSemanticEnhancer`（默认）+ `OpenAiCompatibleEnhancer`（Infrastructure，OpenAI 兼容 `/chat/completions`，Key 仅从环境变量读取、默认关闭、输出 JSON 校验 + 来源/证据校验、任何异常回落规则路径），不重复实现不存在的旧网关，也不把 Key 写入配置/INI/数据库。E11-A 不写任何 LLM 代码。

### 1.7 测试与门禁基线

- 43 个 CTest 套件、616 项用例（Qt Test `Totals:` 口径），最近本地门禁 `build-v004`：43/43、0 warning、616 用例。
- 唯一门禁入口 `scripts/run_tests.sh`（CMake configure → build → 0 warning 硬门禁 → CTest → 报告落盘）；本地命令：`QT_DIR=/c/msys64/ucrt64 BUILD_DIR=build-e11a bash scripts/run_tests.sh`。
- 网络测试模式成熟：`test_acquisition*.cpp` 使用本地 `QTcpServer` fixture（按 path/action 路由），CI 不访问真实外网。
- 迁移测试模式：`test_database.cpp` 新建库 → 手工降级到 v1/v4 形态 → 重开自动升级并断言旧数据与新表/索引；另有「库版本高于程序 → 拒绝打开」。
- 有 22 个测试文件共 25 处硬编码 `schemaVersion() == 19`（见 §4.5），v20 落地时必须同步更新。
- 本机为 Windows/MinGW，`zh.wikipedia.org`/`en.wikipedia.org` TLS 不可达（E06 已验证为环境事实）；E11 所有离线测试不依赖真实外网。版本号在 E11 开发期间保持 **0.0.4**（D-E11-7）。

### 1.8 已确认决策对 E11-A 的硬约束

| 决策 | 对 E11-A 的约束 |
|---|---|
| D-E11-1 | 只做 E11-A（审计 + 接口设计 + 基础设施 + v20），不跨批；完成后等用户确认再进 E11-B |
| D-E11-2 | 不新增真实 Provider（E11-C 才做）；E11-A 只把 Provider 元数据/能力/健康检查的**默认接口**与维基元数据落好，为多源架构留扩展点；不写死来源 |
| D-E11-3 | 不写 LLM 代码；仅审计记录现状（无可复用代码）供 E11-H 引用 |
| D-E11-4 | 领域包 `resources/discovery/domain_profiles.json` 属 E11-B，E11-A 不创建（但 v20 的 `discovery_tasks.config_json/profile_json` 预留快照字段） |
| D-E11-5 | 关系类型扩展属 E11-F；E11-A 不改 `Relation.h` 与旧关系数据，旧六类保持原样 |
| D-E11-6 | 覆盖度与基准属 E11-G/E11-J；E11-A 的测试只验证基础设施契约，不输出领域质量结论 |
| D-E11-7 | 版本保持 0.0.4；不打 tag/Release；schema v20 与应用版本号解耦 |
| D-E11-8 | 数据/接口可扩展：v20 表结构为通用任务模型（主题/节点/查询/结果/运行），不写死任何领域字段；Provider 元数据以数据值表达，不引领域 if/else |

---

## 2. 现有功能复用清单

| 现有资产 | 当前职责 | E11 复用方式 | 批次 | 是否改动 |
|---|---|---|---|---|
| `HttpFetcher` + `HttpFetchOptions` | 同步 HTTP 抓取、MIME 白名单、超时、429/5xx 重试、取消、大小上限 | 所有新 Provider 与页面抓取复用；E11-C 仅扩展 XML/Atom MIME 与可选请求头（保留默认拒绝二进制/未知类型） | E11-C/E | 仅扩展（E11-C） |
| `AcquisitionQueue` / `CollectResourcesUseCase::collectItems` | 串行采集、限流、URL/内容哈希去重、失败落库 | 发现引擎抓取阶段直接复用，不另写一套网络/落库 | E11-E | 复用不改 |
| `ParseResourcesUseCase` + `HtmlContentParser` / `PlainTextParser` | 正文清洗、`DocumentSegment`（标题层级/章节路径/偏移）与去重 | 发现引擎解析已抓取资料直接复用；E11-D/E 新增 `HtmlLinkExtractor` 从 HTML 抽链接，不改解析器契约 | E11-D/E | 复用不改 |
| `BuildKnowledgeCandidatesUseCase`（A07） | 扁平术语候选 + 证据回指 | 作为无章节结构页面的兜底候选来源；E11-E/F 新增结构候选提取器并复用其证据/保护语义（`upsertCandidate` 幂等 + 保护用户确认/手调层级） | E11-E/F | 复用（必要时小扩展） |
| `KnowledgeRepository` | 候选幂等落库、保护 confirmed/merged/archived、`COALESCE(parent_id)` 不覆盖手调层级、merge/setParent/confirm/archive | 发现引擎写候选树与证据直接复用；E11-F 仅追加内容来源/默认字段（v21 列），保护语义不变 | E11-E/F | 小扩展（E11-F） |
| `knowledge_sources` / `knowledge_relations` / `relation_evidence` | 证据与关系存储、审核状态、唯一三元组 | 发现链路写证据与 pending 关系；不新增平行表替代它们 | E11-D/F | 复用（E11-F 加 `origin_type` 列） |
| `DuplicateDetector` / `TextSimilarity` / `KnowledgeVectorizer`（B01/B02） | 归一、相似度、向量、重复候选/合并历史 | `SearchFusion` 做 URL/标题/哈希/相似/同义去重；`KnowledgeTreeBuilder` 做候选归并与重复合并 | E11-D/F | 复用不改（必要时加发现侧辅助函数） |
| `RelationExtractor` / `RelationService` / `RelationRepository`（B03） | 6 类关系线索抽取、证据、pending/确认/排除保护 | E11-F 在其基础上扩展关系类型 `is_a/implements/uses/extends` 与别名映射、新增发现侧关系推理器；仅写 pending + 证据 | E11-F | 小扩展（枚举/解析兼容） |
| `DependencyGraphBuilder` / `DependencyService`（B04） | 只认 confirmed/高可信规则的依赖图 | 继续作为「依赖图」页与学习路径消费方；发现阶段前置关系只写 pending | E11-F | 复用不改 |
| `KnowledgeService` / `KnowledgePage`（A08） | 知识点人工确认/编辑/合并/归档/改父/排序与树展示 | 最终候选仍进「知识体系」页人工审核，不自动确认 | E11-J | 复用，仅按需增预览联动 |
| `AcquisitionJob` 线程模型 | `std::shared_ptr` 捕获用例 + Mailbox + 主线程 `QTimer` 轮询 + 有界析构 | `KnowledgeDiscoveryJob`（E11-I）直接沿用该模式（暂停/继续/取消/进度） | E11-I | 模板复用 |
| `Database` 迁移框架 + `DbTransaction` + `acquireForCurrentThread()` / `releaseCurrentThreadConnections()` | 版本化迁移、事务回滚、线程私有连接 | v20/v21/v22 迁移与 `DiscoveryRepository`（E11-A 起）、后台发现任务（E11-I）复用 | 全批 | 扩展（v20 E11-A / v21 E11-F / v22 E11-G） |
| `BackupService::coreTables()` + 备份/校验/预览/恢复 | 用户数据备份与逐表行数核对 | E11-A 把 5 张发现表纳入核心表（确保断点/任务/证据链可随备份恢复） | E11-A | 修改（+5 表） |
| `SubjectGuard` | 归档主题只读校验 | 发现任务创建/运行前复用 | E11-E/I | 复用 |
| `Logger` | 滚动日志 | 发现任务错误与后台任务日志复用 | E11-I | 复用 |
| `AcquisitionService` / `AcquisitionPage`（E04/E08/E10） | 现有搜索/细化/展开/抓取流程与界面 | 保持现有行为与 objectName 不变；E11-C 解除服务内写死的 Provider（保留旧构造签名）；E11-J 在原页面上做五区升级并保留旧控件 | E11-C/J | 仅 E11-C/J 改动 |
| ADR 0002/0003 | LLM 方案历史与容错经验 | 仅作为 E11-H 设计参考（无代码可复用）；遵守「默认关闭、失败回落、证据锚点、Key 不进明文」 | E11-H | 不改 |

**明确不复用/不采用的路径**：不抓 DuckDuckGo HTML、不绕验证码/登录墙/robots、不将网页目录直接当知识树、不把相关链接挂成父子节点、不让 LLM 直写数据库或伪造来源/URL/证据、不为无 Key 场景伪造全网搜索能力。

---

## 3. 需要新增和修改的文件（E11-A）

### 3.1 新增

| 文件 | 内容 |
|---|---|
| `docs/E11_A_AUDIT_PLAN.md` | 本文件（审计 + 方案 + 实施计划 + 验收标准） |
| `docs/E11_MASTER_PLAN.md` | 总方案（已新增；本次回填「用户确认结论」D-E11-1~9 与 E11-A 计划入口） |
| `docs/E11_A_DISCOVERY_FOUNDATION.md` | （实施完成后产出）E11-A 验收记录：schema v20 DDL、Repository 契约、Provider 接口扩展、测试与变异结果、门禁数字 |
| `src/Domain/Discovery.h` | 发现任务领域模型：枚举（任务/节点/查询/结果/运行状态、停止原因、来源类型）+ 记录结构（Task/Node/Query/Result/Run、TaskCounters）+ 字符串/中文标签映射（纯头文件、无 Qt UI/网络/SQL） |
| `src/Infrastructure/DiscoveryRepository.h` / `.cpp` | 5 张发现表的参数化 SQL 仓储：任务 CRUD/状态/计数、节点幂等入队/待扩展排序/状态与重试、查询日志、结果日志、运行记录；全部使用 `acquireForCurrentThread()`；错误统一 `AppError` |
| `src/tests/test_discovery_repo.cpp` | 新套件 `kf_discovery_repo`：v20 schema/约束/外键/级联、v19→v20 升级保留数据、迁移失败回滚、任务/节点/查询/结果/运行全链路、幂等、排序、事务回滚、工作线程连接 |

### 3.2 修改

| 文件 | 修改点 | 影响面 |
|---|---|---|
| `src/Domain/Acquisition.h` | 新增 `ProviderInfo`、`ProviderCapabilities`；`ISearchProvider` 追加**带默认实现**的 `providerInfo()` / `capabilities()` / `healthCheck()`（不动 `search/suggest/expand` 契约） | 纯增量，现有 FakeProvider/调用方无需修改 |
| `src/Infrastructure/WikipediaSearchProvider.h` / `.cpp` | 覆盖 `providerInfo()`（id `wikipedia`、displayName「维基百科」、sourceType `encyclopedia`、baseUrl、termsUrl、credibility 0.7 经验值）与 `capabilities()`（keywordSearch/suggest/outline/fullText=true、requiresKey=false、languages 按 endpoint 主机推断 zh/en）；**不新增网络调用、不改 search/suggest/expand 行为** | 现有 `kf_acquisition*` 行为不变 |
| `src/Infrastructure/Database.h` | `latestSchemaVersion()` 19 → **20** | 见 §4.5 测试同步 |
| `src/Infrastructure/Database.cpp` | 新增 `kMigrationV20[]`（5 表 + 索引）；`applyMigrations()` 增加 `current < 20` 分支 | 旧库自动升级，纯增表 |
| `src/Application/BackupService.cpp` | `coreTables()` 追加 `discovery_tasks`、`discovery_nodes`、`discovery_queries`、`discovery_results`、`discovery_runs`（14 → 19 张） | 备份 sidecar/预览行数从 14 表变 19 表；无既有断言依赖 14 |
| `CMakeLists.txt` | `kf_core` 源列表加入 `Discovery.h`、`DiscoveryRepository.h/.cpp`；新增 `kf_discovery_repo_tests` 目标与 `add_test(NAME kf_discovery_repo ...)` | 套件 43 → **44** |
| `src/tests/test_database.cpp` | 新库版本断言 19 → 20；v1→v5、v4→v5 两个升级测试末尾的版本断言改 20，并补充断言 v20 五张表存在 | 用例数不变 |
| `src/tests/test_acquisition_service.cpp` | 新增 1 项用例：断言默认 FakeProvider 的 `providerInfo/capabilities/healthCheck` 默认值 + `WikipediaSearchProvider` 元数据/能力（不联网） | +1 用例 |
| `src/tests/test_backup.cpp` | 新增 1 项用例：备份/校验/恢复包含发现任务与节点行数并可回读 | +1 用例 |
| 22 个测试文件的 25 处 `schemaVersion() == 19` | 19 → 20（服务/算法套件的初始化断言；`test_database.cpp` 另含升级断言） | 见 §4.5 清单；不改任何业务断言 |
| `docs/TEST_AUTOMATION.md`、`docs/FINAL_ACCEPTANCE_TEST_PLAN.md`、`PROJECT_PLAN.md` | 实施完成后回填 E11-A 行、测试计数、门禁与 CI 结果、决策 D85（E11 确认口径） | 文档 |

### 3.3 后续批次涉及文件（预告，不在 E11-A 改动）

- E11-B：`Domain/Discovery.h`（画像/关键词/维度/配置值对象）、`Application/TopicUnderstandingService.*`、`Application/QueryPlanner.*`、`Infrastructure/DomainProfileStore.*`、`Domain/Llm.h`、`Infrastructure/NullSemanticEnhancer.*`、`resources/discovery/domain_profiles.json`（8 个测试主题领域包）、`Domain/Acquisition.h`（`SearchRequest` 可选扩展）、测试 `test_discovery_understanding.cpp`。
- E11-C：`Domain/Acquisition.h`（注册表所需辅助类型，如需要）、`Application/ProviderRegistry.*`、`Application/AcquisitionService.*`（解除写死 Provider，保留旧构造签名）、`WikipediaSearchProvider.*`（healthCheck 等）、新增 `StackExchangeSearchProvider` / `ArxivSearchProvider` / `CrossrefSearchProvider` / `GitHubSearchProvider` / `OfficialDocsSearchProvider` / `BraveSearchProvider`（可选 Key）、`HttpFetcher`（XML/Atom MIME）、`RobotsTxtCache.*`、`main.cpp`、测试 `test_discovery_sources.cpp`。
- E11-D：`Application/SearchFusion.*`、`Infrastructure/HtmlLinkExtractor.*`、`Infrastructure/DiscoveryRepository.*`（结果融合字段方法）、测试并入 `test_discovery_sources.cpp`。
- E11-E：`Application/KnowledgeDiscoveryEngine.*`、`KnowledgeCandidateExtractor.*`、`DiscoveryControl.h`、`DiscoveryRepository.*` 扩展、测试 `test_discovery_engine.cpp`。
- E11-F：`Domain/Relation.h`（新增 `is_a/implements/uses/extends` + 别名）、`Domain/Nlp.h`（`contentOrigin` 等）、`Infrastructure/RelationExtractor.*`、`KnowledgeRepository.*`、`Application/DiscoveryRelationInferrer.*`、`KnowledgeTreeBuilder.*`、`Database` v21、测试 `test_discovery_relations.cpp`。
- E11-G：`Domain/Coverage.h`、`Application/CoverageService.*`、`Infrastructure/CoverageRepository.*`、`Database` v22、测试 `test_discovery_coverage.cpp`。
- E11-H：`Infrastructure/OpenAiCompatibleEnhancer.*`、`NullSemanticEnhancer.*`、`Domain/Llm.h`、相关服务接入、测试 `test_discovery_llm.cpp`。
- E11-I：`Application/KnowledgeDiscoveryJob.*`、引擎暂停/恢复接入、测试 `test_discovery_async.cpp`。
- E11-J：`AcquisitionPage.{h,cpp}` 五区升级、`MainWindow`/`main.cpp` 装配、`test_discovery_ui.cpp`、`test_discovery_benchmark.cpp` 与基准 JSON、文档全套更新（`docs/E11_KNOWLEDGE_DISCOVERY.md`、`docs/E11_BENCHMARK_RESULTS.md`、README/USER_GUIDE/KNOWN_LIMITATIONS 等）。

### 3.4 E11-A 明确不改的文件

- 所有 `Presentation/` 文件（页面、`MainWindow`、`main.cpp`）——界面与导航保持 16 页不变；
- `AcquisitionService.cpp`（搜索/细化/展开/抓取行为不变）、`WikipediaSearchProvider::search/suggest/expand`；
- 现有表结构、已有数据、`Relation.h`、`Nlp.h`、`KnowledgeRepository`；
- `CMakeLists.txt` 的 `project(... VERSION 0.0.4 ...)`、`README.md` 下载版本、`docs/USER_GUIDE.md` 版本；
- 不创建 tag、不改 GitHub Release。

---

## 4. 数据库迁移方案

### 4.1 版本策略

- **应用版本**（`project VERSION` / README / USER_GUIDE）在 E11 开发期保持 **0.0.4**，不随 schema 变化。
- **Schema 版本**：v19 → **v20**（E11-A 发现任务基础设施）→ v21（E11-F 内容来源列）→ v22（E11-G 覆盖评估）。
- 每个 schema 版本独立事务、独立迁移数组；旧库逐级升级；遇到高于程序支持的库版本继续拒绝打开（现有行为不变）。

### 4.2 v20 DDL（E11-A 落地内容）

```sql
CREATE TABLE IF NOT EXISTS discovery_tasks (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
  root_topic TEXT NOT NULL,
  language TEXT NOT NULL DEFAULT '',
  profile_json TEXT NOT NULL DEFAULT '{}',
  config_json TEXT NOT NULL DEFAULT '{}',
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

设计口径：
- 纯 `CREATE TABLE IF NOT EXISTS` / `CREATE INDEX IF NOT EXISTS`；不 `ALTER`/不 `DROP` 任何既有表列，v0.0.4 数据目录直接沿用；
- 外键全部显式 `ON DELETE`：主题删除级联清任务；任务删除级联清节点/查询/结果/运行；节点自引用父删级联子树；知识/资料引用用 `SET NULL` 不误删证据链。
- 节点唯一键 `UNIQUE(task_id, normalized_keyword)` 是「重复运行/多来源不重复建节点」的数据库级保证；`normalized_keyword` 归一化由上层（E11-B/E）提供，仓储只按原样比较。
- 「相关链接不入树、只作关系」由 E11-F 的业务逻辑与 `knowledge_relations` 保证；本批表结构不预置父子强制约束（`parent_node_id` 可空）。

### 4.3 迁移实现点

- `Database.h`：`static constexpr int latestSchemaVersion() { return 20; }`。
- `Database.cpp`：`const char *const kMigrationV20[] = {...}`，`applyMigrations()` 在 `current < 19` 分支之后追加：
  ```cpp
  if (current < 20) {
      const AppError err = runMigration(db, 20, kMigrationV20,
                                        sizeof(kMigrationV20) / sizeof(kMigrationV20[0]));
      if (!err.isOk()) return err;
      current = 20;
  }
  ```
- 沿用 `runMigration` 的事务 + `PRAGMA user_version = 20` 语义：任一条 DDL 失败整体回滚，版本停 19。

### 4.4 兼容与回滚验证

- **升级**：v19 真实数据（主题/资料/片段/知识点/候选/证据/关系等）打开新版本自动升 v20，旧数据逐表不变，新表可用。
- **失败回滚**：构造「v19 库中已存在同名但结构冲突的 `discovery_tasks` 表」→ 迁移执行到 `CREATE INDEX ... ON discovery_tasks(subject_id, created_at)` 失败 → `open()` 返回 `DatabaseError`（含 `migration v20 failed`）→ 库仍是 v19（`PRAGMA user_version=19`），且同批前面已执行的 `discovery_nodes` 等表因事务回滚不存在。
- **回退（应用降级）**：不提供自动降级；旧版应用打开 v20 库会按现有规则拒绝（「database schema v20 is newer than app v19」），备份文件可恢复回旧库；文档如实写明。
- **新库版本拒绝**：`user_version = 99` 仍然拒绝打开（现有测试保持）。
- **备份/恢复**：`BackupService::coreTables()` 增加 5 张发现表（14 → 19）；备份 sidecar 与预览记录各表行数；恢复往返保留发现任务/节点/查询/结果/运行。旧备份（v19 元数据 14 张表）恢复/校验逻辑仍可工作（按 sidecar 中记录的表名循环，不依赖固定数量）。

### 4.5 对现有测试的影响

22 个测试文件、25 处硬编码 `19`（初始化断言或升级断言），全部改为 20（`kf_database` 中升级链断言同时补 v20 表存在）：

`test_adaptive.cpp`、`test_classification.cpp`、`test_database.cpp`（3 处）、`test_dedup.cpp`、`test_dependency.cpp`、`test_effort.cpp`、`test_exam.cpp`、`test_import.cpp`、`test_import_docs.cpp`、`test_import_formats.cpp`、`test_integration_phase2.cpp`（2 处）、`test_knowledge.cpp`、`test_learning.cpp`、`test_learningpath.cpp`、`test_mastery.cpp`、`test_multi.cpp`、`test_pacing.cpp`、`test_plan.cpp`、`test_quizengine.cpp`、`test_relation.cpp`、`test_report.cpp`、`test_review.cpp`

另有：
- `test_perf.cpp` 中「建库 + v19 迁移上界」注释/口径更新为 v20（时序阈值若因 5 张新表出现波动，按实测数据说明，不擅自放宽）；
- `test_backup.cpp` 已使用 `Database::latestSchemaVersion()` 断言，不因版本号硬编码失败；新增 1 项发现表备份往返断言；
- `test_evaluation.cpp` / `test_integration_phase2.cpp` 使用 `latestSchemaVersion()` 的断言自动匹配 20。

### 4.6 v20 测试矩阵（E11-A）

| 场景 | 断言 | 所在套件 |
|---|---|---|
| 新库建表 | `schemaVersion()==20`；5 表、全部索引存在 | `kf_database` / `kf_discovery_repo` |
| 旧库升级 | 降级为 v19 形态（删除 5 表 + `user_version=19`）+ 已有主题/资料/知识点/证据/关系数据 → 重开升 v20，旧行数/内容不变，新表可写 | `kf_discovery_repo` |
| 迁移链 | v1→v20、v4→v20 完成且 v20 表存在 | `kf_database` |
| 失败回滚 | 冲突 `discovery_tasks` 对象 → 打开报 `migration v20 failed`；版本仍 19；同批后续表未残留 | `kf_discovery_repo` |
| 更高版本拒绝 | `user_version=99` 拒绝打开 | `kf_database`（既有） |
| 约束 | 非法 status/depth 被 CHECK 拒绝；无效 task/subject 外键被拒 | `kf_discovery_repo` |
| 级联 | 删 task → 节点/查询/结果/运行归零；删 subject → 任务及子表归零 | `kf_discovery_repo` |
| 事务 | `DbTransaction` 内创建 task + node 后丢弃 → 两表零行 | `kf_discovery_repo` |
| 备份往返 | 含发现任务/节点的库备份 → 校验 tableRows 含 19 表 → 恢复库可查回任务/节点 | `kf_backup` |

### 4.7 v21 / v22 预告（后续批次落地，E11-A 不建）

- **v21（E11-F）**：`ALTER TABLE knowledge_sources ADD COLUMN origin_type TEXT NOT NULL DEFAULT 'source_quote'`；`ALTER TABLE knowledge_points ADD COLUMN content_origin TEXT NOT NULL DEFAULT ''`（空=历史未知；代码值 `source_quote/system_summary/model_generated/unverified`）；关系新类型仅扩展枚举与字符串解析，不迁移旧行、不改旧值。
- **v22（E11-G）**：`coverage_assessments`（`subject_id/task_id/topic/overall_score/weights_json/scores_json/gaps_json/algorithm/algorithm_version/created_at` + 索引）。

---

## 5. Provider 接口方案

### 5.1 设计原则（对齐 D-E11-2 / D-E11-8）

1. Provider 是 Infrastructure 实现、Domain 接口；`AcquisitionService` / 发现引擎只依赖抽象与注入的 Provider 集合，**业务代码中不出现具体来源名分支**。
2. 每个 Provider 独立实现、独立测试、独立限流/超时/重试/取消；单源失败只记录该源错误，不影响其他源与任务整体。
3. 只接公开允许程序化访问的接口/页面；不抓 DuckDuckGo HTML，不绕登录墙/验证码/反爬；Key 只从环境变量读取、默认关闭、绝不写入仓库/INI/数据库；未配置可选 Key Provider 时不注册并在界面/日志如实说明「未配置通用网页搜索」。
4. 来源元数据（来源类型、可信度权重）是「可配置的经验默认值」，文档如实标注，不冒充客观真值。

### 5.2 E11-A 落地的接口扩展（不破坏现有实现）

`src/Domain/Acquisition.h`：

```cpp
/// E11：搜索来源元数据（派生自 D-E11-2；各 Provider 以数据值声明，不在业务层写死）。
struct ProviderInfo
{
    QString id;            ///< 稳定标识，如 "wikipedia" / "stackexchange"
    QString displayName;   ///< 界面展示名
    QString sourceType;    ///< encyclopedia / community / official_docs / academic / general_web / code_host / other
    QString baseUrl;       ///< 来源基址（文档/展示用）
    QString termsUrl;      ///< 使用条款/API 说明地址
    double credibility = 0.5; ///< 经验可信度权重（仅用于排序/估计，不是客观真值）
};

/// E11：来源能力声明（供查询规划与注册表筛选；不靠 if/else 猜来源能力）。
struct ProviderCapabilities
{
    bool keywordSearch = false; ///< 支持关键词搜索
    bool suggest = false;       ///< 支持关键词细化建议
    bool outline = false;       ///< 支持条目/目录结构展开
    bool fullText = false;      ///< 可抓取页面全文（走统一抓取→解析链路）
    bool requiresKey = false;   ///< 需要 API Key（Key 仅环境变量）
    QStringList languages;      ///< 支持的语言代码，如 {"zh"} / {"en"} / {"zh","en"}
};

class ISearchProvider {
public:
    // 现有 name()/search()/suggest()/expand() 契约保持不变
    /// E11-A：以下三个虚函数均带默认实现，旧 Provider/Fake 无需修改即可编译与运行。
    virtual ProviderInfo providerInfo() const
    {
        return ProviderInfo{name(), name(), QStringLiteral("other"), QString(), QString(), 0.5};
    }
    virtual ProviderCapabilities capabilities() const { return ProviderCapabilities(); }
    /// 默认未实现健康检查：返回 NotFound，避免被误判为「健康」。具体来源在 E11-C 覆盖。
    virtual AppError healthCheck(CancellationToken, QString *detail) const
    {
        if (detail) detail->clear();
        return AppError(ErrorCode::NotFound,
                        QStringLiteral("此搜索来源未提供健康检查"));
    }
};
```

`WikipediaSearchProvider` 在 E11-A 覆盖：
- `providerInfo()`：`id="wikipedia"`、`displayName="维基百科"`、`sourceType="encyclopedia"`、`baseUrl=m_wikiBaseUrl`、`termsUrl="https://foundation.wikimedia.org/wiki/Policy:Terms_of_Use"`、`credibility=0.7`；
- `capabilities()`：`keywordSearch=true`、`suggest=true`、`outline=true`、`fullText=true`、`requiresKey=false`、`languages` 由 endpoint 主机推断（含 `zh.` → `{"zh"}`；含 `en.` → `{"en"}`；其他如本地 fixture → 空列表 = 未声明）；
- `healthCheck()` 保持默认（E11-C 再按实际端点实现健康检查，避免 E11-A 引入未测试的网络调用）。

说明：`suggest/expand` 对应的能力仅在 `capabilities()` 声明，不改变现有 `search/suggest/expand` 方法签名与行为；E11-A 新增的 1 项服务测试只检查元数据/能力/默认健康检查，不联网。

### 5.3 Provider 清单与接入评估（E11-C 实施）

| Provider id | 来源类型 | 接入方式 | API Key | 语言 | 能力声明 | 说明 / 限制 |
|---|---|---|---|---|---|---|
| `wikipedia`（已有，扩为 zh/en 双实例） | encyclopedia | MediaWiki API：`action=query&list=search`、`opensearch`、`parse&prop=sections\|links` | 无 | zh / en | keywordSearch/suggest/outline/fullText | 现有 `WikipediaSearchProvider` 保留；E11-C 支持按端点注册 zh/en；本机网络不可达时如实报错 |
| `stackexchange` | community | Stack Exchange API v2.3 `/search/advanced` | 无（可选 `KF_STACKEXCHANGE_KEY` 提高配额） | en | keywordSearch/fullText | 处理 `backoff`、quota_remaining；不抓网页版 |
| `arxiv` | academic | arXiv Atom API `/api/query` | 无 | en | keywordSearch/fullText | 需 `HttpFetcher` 支持 XML/Atom MIME；节流 |
| `crossref` | academic | Crossref REST `/works` | 无（礼貌池 `KF_CROSSREF_MAILTO` 可选） | en | keywordSearch/fullText | 记录来源元数据 |
| `github` | code_host | GitHub Search API `/search/repositories` | 无（可选 `KF_GITHUB_TOKEN`；`/search/code` 需认证不接） | en | keywordSearch/fullText | 匿名 10 req/min，记录限流状态 |
| `official-docs` | official_docs | 数据驱动官方文档目录/种子页（cppreference/MDN/Qt/CMake/GCC/Clang/Microsoft Learn 等）+ 页面内链/目录提取；**不抓站内搜索结果页** | 无 | zh/en | outline/fullText（关键词匹配走目录数据） | 目录配置为数据文件（E11-B 领域包 / E11-C 文档源配置），不写死 C++ 分支；robots.txt 遵守 |
| `brave`（可选，默认关闭） | general_web | Brave Search API `/res/v1/web/search` | **必需**`KF_BRAVE_API_KEY`（仅环境变量） | zh/en | keywordSearch | 未配置 Key 时**不注册**，界面/日志如实提示「未配置通用网页搜索」；不强制付费 |

**无 Key 边界（如实）**：无限制的通用网页搜索在不用 Key/付费/不抓受限页面的前提下无法实现；DuckDuckGo Instant Answer 仅即时摘要、不是网页索引，DuckDuckGo HTML 属网页抓取，均不实现。无 Key 时系统以 Wikipedia / StackExchange / arXiv / Crossref / GitHub / OfficialDocs 正常工作。

### 5.4 E11-C 注册表与多源调度（接口预告）

- `Application/ProviderRegistry`：
  - `add(std::shared_ptr<ISearchProvider>)`、`find(id)`、`all()`、`available()`（跳过 `requiresKey` 且未配置环境变量的 Provider，并在 `unavailableReasons()` 中给出原因）；
  - `byCapability(...)` 按 `ProviderCapabilities` 过滤；
  - `health(ids, token, outReport)` 返回每源 `{id, ok, detail}`，默认 `healthCheck` 的 `NotFound` 报为「未提供健康检查」，不视为健康；
  - `searchMulti(request, providerIds, token, outPerProvider)`：逐源独立调用、独立捕获错误与取消，输出每个源的 `{providerId, items, error}`；单源失败不影响其余源（E11-C 测试锁定）。
- `AcquisitionService`：构造签名保留 `(db, endpoint, wikiBaseUrl, options)` 兼容旧测试；内部改为持有 Provider 集合（默认注册 `WikipediaSearchProvider(zh)`）；新增多源搜索入口供发现引擎/界面使用；`search/suggestKeywords/expandKnowledgePoints` 仍取默认/指定 Provider 的既有实现，行为不变。
- 页面级能力归属：`fetch` 复用 `HttpFetcher` + `CollectResourcesUseCase`；`extractMetadata` 由各 Provider 在搜索结果映射层 + `ResourceRecord` 字段承载；`extractLinks` / `extractStructure` 为 Infrastructure 页面解析器（E11-D 新增 `HtmlLinkExtractor`，E11-D/E 复用现有 `HtmlContentParser` 的标题层级/章节路径），**不作为 Provider 接口方法**，避免每个来源重复实现同一页面解析。
- 每来源限流/超时/重试/取消：E11-C 在各 Provider 内按来源条款配置（如 StackExchange `backoff`、arXiv 节流、GitHub 配额）；`RobotsTxtCache` 仅对网页抓取路径生效（机器可读 API 不受影响）。

### 5.5 扩展性与测试

- 新增来源 = 新增一个 `ISearchProvider` 实现 + 在 `main.cpp` 注册（+ 可选数据配置），不改发现引擎与界面逻辑；
- LLM Provider 与搜索 Provider 完全独立（E11-H 的 `ISemanticEnhancer` 端口），互不依赖；
- E11-A 测试：默认接口值（FakeProvider：id=name、sourceType=other、credibility=0.5、能力全 false、healthCheck NotFound）+ 维基元数据/能力断言（不联网）；
- E11-C 测试：每 Provider 本地 `QTcpServer` fixture 的成功/空结果/非 JSON/429 重试/超时/取消/配额失败；单源 500 不影响其他源；注册表能力筛选与可用性；无 Key 可选 Provider 不注册（不访问真实互联网）。

---

## 6. E11-A 具体实施计划

### 6.1 范围

**做**：`Domain/Discovery.h`（枚举/记录/映射）、`DiscoveryRepository`、schema v20 + 备份核心表扩展、`ISearchProvider` 元数据/能力/健康检查默认接口 + 维基元数据覆盖、对应测试与文档、本地门禁 + 变异测试 + CI 三车道复验。

**不做**：主题理解与关键词扩展、查询规划、新 Provider、结果融合、递归引擎、关系推理、覆盖度、LLM、异步 Job、界面改动、版本号/tag/Release（属 E11-B ~ J）。

### 6.2 `Domain/Discovery.h` 数据结构

枚举与字符串值（必须与 DDL 的 CHECK 值逐字一致）：

| 枚举 | 取值（字符串） |
|---|---|
| `DiscoveryTaskStatus` | `queued` / `running` / `paused` / `completed` / `failed` / `cancelled` |
| `DiscoveryNodeStatus` | `pending` / `expanding` / `expanded` / `skipped` / `failed` |
| `DiscoveryQueryStatus` | `pending` / `done` / `failed` / `skipped` |
| `DiscoveryResultStatus` | `new` / `duplicate_url` / `duplicate_hash` / `duplicate_similar` / `fetched` / `fetch_failed` / `parse_failed` / `skipped` |
| `DiscoveryRunStatus` | `running` / `paused` / `completed` / `failed` / `cancelled` |
| `DiscoveryStopReason` | `none`(空串) / `completed` / `max_depth` / `max_nodes` / `max_pages` / `max_queries` / `max_runtime` / `no_new_knowledge` / `cancelled` / `failed` |
| `SourceType` | `encyclopedia` / `community` / `official_docs` / `academic` / `general_web` / `code_host` / `other` |

映射函数（`inline`，Domain 纯函数）：
- `*ToString(...)`、`*FromString(const QString &)`（未知值安全回落：task→Queued、node→Pending、query→Pending、result→New、run→Running、stopReason→None、sourceType→Other；不抛异常）、`*Label(...)`（中文短标签，供后续界面用）。

记录结构（字段与 v20 列一一对应；时间均为 `Database::nowIsoUtc()` 文本，空串映射 SQL NULL）：

```cpp
struct DiscoveryTaskCounters {
    int totalNodes = 0, expandedNodes = 0, discoveredNodes = 0;
    int duplicateNodes = 0, pagesFetched = 0, pagesFailed = 0;
};

struct DiscoveryTaskRecord {
    qint64 id = 0, subjectId = 0;
    QString rootTopic, language;
    QString profileJson = QStringLiteral("{}"), configJson = QStringLiteral("{}");
    DiscoveryTaskStatus status = DiscoveryTaskStatus::Queued;
    QString stage = QStringLiteral("understanding"), stopReason;
    DiscoveryTaskCounters counters;
    QString errorMessage, startedAt, finishedAt, createdAt, updatedAt;
};

struct DiscoveryNodeRecord {
    qint64 id = 0, taskId = 0, subjectId = 0;
    qint64 parentNodeId = 0, parentKnowledgeId = 0, knowledgeId = 0;
    QString keyword, normalizedKeyword;
    int depth = 0;
    double priority = 0.0;
    DiscoveryNodeStatus status = DiscoveryNodeStatus::Pending;
    int expandCount = 0, retryCount = 0;
    QString sourceOrigin, reason, lastError, createdAt, updatedAt;
};

struct DiscoveryQueryRecord {
    qint64 id = 0, taskId = 0, nodeId = 0;
    QString provider, queryText, language, dimension, intent;
    double priority = 0.0;
    DiscoveryQueryStatus status = DiscoveryQueryStatus::Pending;
    int resultCount = 0, fetchedCount = 0;
    QString errorMessage, executedAt, createdAt;
};

struct DiscoveryResultRecord {
    qint64 id = 0, taskId = 0, nodeId = 0, queryId = 0;
    QString provider, sourceName;
    SourceType sourceType = SourceType::Other;
    double credibility = 0.0;
    QString title, normalizedTitle, url, normalizedUrl, snippet, language, publishedAt;
    QString contentHash;
    DiscoveryResultStatus collectionStatus = DiscoveryResultStatus::New;
    QString errorMessage, dedupGroupKey;
    qint64 resourceId = 0;
    QString fetchedAt, createdAt;
};

struct DiscoveryRunRecord {
    qint64 id = 0, taskId = 0;
    int runIndex = 0;
    DiscoveryRunStatus status = DiscoveryRunStatus::Running;
    QString stopReason;
    int nodesAdded = 0, nodesDuplicate = 0, pagesFetched = 0, pagesFailed = 0, queriesExecuted = 0;
    QString errorMessage, startedAt, finishedAt;
};
```

### 6.3 `DiscoveryRepository` 方法契约

所有方法：参数校验（null 输出、非法 id/空文本 → `InvalidArgument`）；SQL 参数绑定；连接用 `m_db.acquireForCurrentThread()`；SQL 失败 → `DatabaseError`（message 含表名/操作与 SQLite 原因）；单行查/改不到 → `NotFound`（`find*` 与状态更新）。

| 分组 | 方法 | 行为 |
|---|---|---|
| Task | `createTask(const DiscoveryTaskRecord &task, qint64 *outId)` | 校验 `subjectId>0`、`rootTopic` 非空；插入（status 取传入值，默认 queued；stage 默认 `understanding`；`profile_json/config_json` 默认 `{}`）；写 created/updated；回填 id |
| | `findTask(qint64 id, DiscoveryTaskRecord *out)` | 按 id 读全字段（含 counters） |
| | `listTasks(qint64 subjectId, int limit, QList<...> *out)` | 按 `created_at DESC, id DESC`；`limit<=0` 取 20，上限 200 |
| | `updateTaskStatus(qint64 id, DiscoveryTaskStatus status, const QString &stage, const QString &stopReason, const QString &errorMessage)` | 更新状态/阶段/停止原因/错误/updated_at；`running` 且 `started_at` 为空时写 started_at；`completed/failed/cancelled` 写 `finished_at=now`；`running/paused` 清空 `finished_at`（恢复后重新计）；不存在 → NotFound |
| | `updateTaskCounters(qint64 id, const DiscoveryTaskCounters &counters)` | 覆盖写 6 个计数 + updated_at；不存在 → NotFound |
| | `deleteTask(qint64 id)` | 删除任务（外键级联子表）；不存在 → NotFound |
| Node | `addNode(const DiscoveryNodeRecord &node, qint64 *outId, bool *inserted)` | 校验 `taskId>0/subjectId>0/keyword/normalizedKeyword` 非空、`depth>=0`；`INSERT ... ON CONFLICT(task_id, normalized_keyword) DO NOTHING`；插入成功 `inserted=true`；已存在则回读已有 id、`inserted=false`、返回 ok（幂等）；外键/CHECK 违规 → DatabaseError |
| | `findNode(qint64 id, ...)` / `findNodeByKeyword(qint64 taskId, const QString &normalizedKeyword, ...)` | 读单节点；缺失 NotFound |
| | `listNodes(qint64 taskId, int statusFilter, int limit, QList<...> *out)` | `statusFilter<0` 不过滤；排序 `depth ASC, priority DESC, id ASC`（BFS + 同层优先级）；`limit<=0` 取 200，上限 1000 |
| | `setNodeStatus(qint64 id, DiscoveryNodeStatus status, const QString &lastError = {})` | 更新 status/last_error/updated_at；缺失 NotFound |
| | `markNodeExpanding(qint64 id)` | `status='expanding'`、`expand_count=expand_count+1`、updated_at；缺失 NotFound |
| | `recordNodeRetry(qint64 id, const QString &lastError)` | `status='pending'`、`retry_count=retry_count+1`、last_error、updated_at；缺失 NotFound |
| | `countNodesByStatus(qint64 taskId, DiscoveryNodeStatus status, int *out)` | 计数（含 0） |
| Query | `addQuery(const DiscoveryQueryRecord &query, qint64 *outId)` | 校验 `taskId>0`、provider/queryText 非空；默认 pending；写 created_at |
| | `finishQuery(qint64 id, DiscoveryQueryStatus status, int resultCount, int fetchedCount, const QString &errorMessage)` | 写状态/计数/错误/executed_at；缺失 NotFound |
| | `listQueries(qint64 taskId, QList<...> *out)` | 按 id ASC |
| Result | `addResult(const DiscoveryResultRecord &result, qint64 *outId)` | 校验 `taskId>0`、url/normalizedUrl 非空；写 source_type 字符串、resourceId 0→NULL、collection_status 默认 new、created_at |
| | `findResult(qint64 id, ...)` / `listResults(qint64 taskId, ...)` | 读单条 / 按 id ASC 列表 |
| | `markResultCollection(qint64 id, DiscoveryResultStatus status, qint64 resourceId, const QString &contentHash, const QString &errorMessage)` | 更新 collection_status/content_hash/error_message/resource_id（0→NULL）/fetched_at；缺失 NotFound |
| Run | `startRun(qint64 taskId, DiscoveryRunRecord *out)` | `run_index = COALESCE(MAX(run_index),0)+1`（按任务）；status running、started_at now；回填 id/runIndex/startedAt；`out` 为空 → InvalidArgument |
| | `finishRun(qint64 id, DiscoveryRunStatus status, const QString &stopReason, int nodesAdded, int nodesDuplicate, int pagesFetched, int pagesFailed, int queriesExecuted, const QString &errorMessage)` | 写状态/停止原因/计数/错误/finished_at；缺失 NotFound |
| | `listRuns(qint64 taskId, QList<...> *out)` | 按 run_index ASC |

说明：不在此层做主题归一、URL 规范化、去重分组等业务判断（属 E11-B/D/E），仓储只负责可靠持久化与约束执行。

### 6.4 实施步骤（S1–S8）

| 步骤 | 内容 | 产出 / 验证 |
|---|---|---|
| S0 | 用户确认本计划 | 确认前不动源码 |
| S1 | `Domain/Discovery.h` + `Acquisition.h` 接口扩展 + `WikipediaSearchProvider` 元数据覆盖；`CMakeLists.txt` 加入源文件 | 编译通过，现有测试不受影响 |
| S2 | `Database` v20：`kMigrationV20`、`latestSchemaVersion=20`、`applyMigrations` 分支；`BackupService::coreTables` +5 | 新库开 v20；旧库自动升级 |
| S3 | `DiscoveryRepository.{h,cpp}` 按 §6.3 实现 | 所有方法参数绑定/线程连接/错误语义一致 |
| S4 | 测试：新建 `test_discovery_repo.cpp`；更新 `test_database.cpp`；新增 `test_acquisition_service`/`test_backup` 用例；机械更新 22 文件 25 处 schema 断言 | 编译 0 warning |
| S5 | 本地门禁：`QT_DIR=/c/msys64/ucrt64 BUILD_DIR=build-e11a bash scripts/run_tests.sh` | 44/44 套件、0 warning、用例数实测（预计 616+约 18–20，按实测回填） |
| S6 | 变异测试（3 项，逐一执行并恢复）：① 去掉 `UNIQUE(task_id, normalized_keyword)` → `nodeEnqueueIsIdempotentPerTaskKeyword` 必须失败；② `listNodes` 排序去掉 `priority DESC`（改 `depth ASC, id ASC`）→ `pendingNodesOrderedByDepthThenPriority` 必须失败；③ v20 迁移漏掉 `discovery_runs` 建表（或漏一条索引）→ schema/迁移测试必须失败 | 3/3 变异被用例捕获，恢复后全绿 |
| S7 | 文档：新增 `docs/E11_A_DISCOVERY_FOUNDATION.md`；更新 `docs/TEST_AUTOMATION.md`、`docs/FINAL_ACCEPTANCE_TEST_PLAN.md`、`PROJECT_PLAN.md`（E11-A 行、D85、当前批次、测试计数） | 文档与实测数字一致 |
| S8 | 提交（`feat(E11-A): …`）→ push main → 等待 CI 三车道复验 → 回填 CI → 汇报 | 不 tag、不发 Release、版本仍 0.0.4；**等用户确认后再进 E11-B** |

### 6.5 新增测试清单（`kf_discovery_repo`，约 16 个测试槽）

1. `v20SchemaCreatesDiscoveryTablesAndConstraints`：5 表 + 索引存在；非法 status / depth 被 CHECK 拒绝；
2. `v19DatabaseUpgradesToV20KeepingExistingData`：模拟 v19 库（删 5 表 + `user_version=19`）+ 预置主题/资料/片段/知识点/证据/关系 → 重开升 v20，旧数据逐表保留，新表可写；
3. `failedV20MigrationRollsBackWithoutBumpingVersion`：预置冲突 `discovery_tasks(x INTEGER)` → 打开失败含 `migration v20 failed`，`user_version` 仍 19，且同批后续表（`discovery_nodes` 等）不存在；
4. `taskCreateFindListAndValidation`：创建/回读默认字段（status=queued、stage=understanding、profile/config=`{}`、时间非空）、列表排序与 limit、非法输入拒绝、不存在 NotFound；
5. `taskStatusTransitionsSetTimestamps`：queued→running（started_at 写入、finished_at 空）→paused→running→completed（finished_at 写入、stopReason 保留）；failed/cancelled 终态；缺失任务 NotFound；
6. `taskCountersUpdateAndDelete`：计数覆盖写入并可回读；删除后 findTask NotFound；重复删除 NotFound；
7. `nodeEnqueueIsIdempotentPerTaskKeyword`：同任务同 `normalized_keyword` 第二次 `inserted=false` 且 id 相同；不同任务同名可建；同任务不同词可建；
8. `pendingNodesOrderedByDepthThenPriority`：混合 depth/priority/status 的节点，`listNodes(task, Pending, ...)` 顺序为 depth 升序 → 同层 priority 降序 → id 升序；`limit` 生效；
9. `nodeExpansionStateAndCounts`：`markNodeExpanding` 后 expanding + expand_count=1；`setNodeStatus(Expanded, "")`；`recordNodeRetry` 回 pending + retry_count+1 + last_error；`countNodesByStatus` 正确；
10. `queryLogPersistsOutcome`：add/finish/list，状态/计数/错误/executed_at 回读；
11. `resultLogTracksCollection`：add（默认 new、sourceType/credibility 回读）、`markResultCollection(Fetched, resourceId, hash, "")` 回读 resourceId/hash/fetchedAt；失败状态带 errorMessage；`resourceId=0` 落 NULL；
12. `runLifecycleIncrementsRunIndex`：同一任务连续 startRun 得到 run_index 1、2；finishRun 写计数/停止原因/finished_at；listRuns 升序；
13. `deleteTaskCascadesDiscoveryChildren`：建 task+node+query+result+run 后 `deleteTask`，子表全为 0；
14. `deleteSubjectCascadesDiscoveryData`：删除主题后任务及其全部子表归零；
15. `transactionRollbackOnDiscard`：`DbTransaction` 内 createTask + addNode + addResult 后不提交，析构回滚 → 三表零行；
16. `foreignKeysRejectMissingParents`：`createTask(subjectId=999)`、`addNode(taskId=999)`、`addResult(taskId=999)` 均 DatabaseError；
17. `repositoryWorksFromWorkerThreadWithOwnConnection`：`std::thread` 内用 `DiscoveryRepository`（`acquireForCurrentThread`）创建任务，主线程用自身连接读到同一行；线程结束调用 `Database::releaseCurrentThreadConnections()`。

（最终 Qt Test `Totals:` 以实测为准；另 `kf_acquisition_service` +1、`kf_backup` +1；套件 43 → 44。）

### 6.6 风险与应对

| 风险 | 应对 |
|---|---|
| `latestSchemaVersion` 从 19→20 触发 22 个测试文件 25 处断言失败 | 机械更新为 20（仅版本常量断言）；不改业务断言；`test_database` 升级测试补 v20 表存在断言 |
| `BackupService::coreTables()` 14→19 影响摘要文案/预览行数 | 已核对 `test_backup`/`test_settings` 无硬编码 14 的断言；新增发现表备份往返用例；文档说明表数变化 |
| `test_perf` 建库/迁移上界因 5 张新表变慢 | 本地实测；若超阈值按实测数据评估并如实记录，不悄悄放宽断言 |
| 节点自引用外键级联删除子树在旧 SQLite 上的行为 | 运行在项目实际 SQLite（Qt 6.9 / MSYS2 ucrt64）上以测试锁定（删父节点子树级联、删任务归零） |
| `INSERT ... ON CONFLICT DO NOTHING` 需 SQLite ≥ 3.24 | Qt 6 要求及本机/CI 的 SQLite 均满足；测试覆盖幂等路径；如 CI 异常再改用「先查后插 + 事务」 |
| 迁移失败测试依赖冲突对象注入，可能随 DDL 顺序变化 | 冲突 `discovery_tasks` 缺 `subject_id` 列，必然使后续 `CREATE INDEX idx_dtask_subject ON discovery_tasks(subject_id, created_at)` 失败；测试断言错误文案含 `migration v20 failed`，不依赖具体 SQLite 英文细节 |
| 工作线程 SQL 连接残留 -wal/-shm | 测试与实现遵循 `releaseCurrentThreadConnections()`；E11-I 后台任务沿用 |

### 6.7 交付物与节奏

- 提交信息：`feat(E11-A): 发现基础设施（Domain/Discovery + DiscoveryRepository + schema v20 + Provider 元数据接口）`
- 文档提交可合并或另 `docs(E11-A): 验收记录 + 计数/CI 回填 [skip ci]`
- push main 后等待 CI 三车道全 success（不创建 tag、不触发 Release、版本保持 0.0.4），回填文档后向用户汇报本批测试结果与代码变更总结，**等待用户确认后再开始 E11-B**。

---

## 7. E11-A 验收标准

### 7.1 架构与约束

- [ ] 只改 E11-A 范围文件；`Presentation/`、`AcquisitionService` 行为、E04/E08/E10 流程零改动；现有 16 页导航与控件 objectName 不变。
- [ ] `Domain/Discovery.h` 不依赖 Qt Widgets / 网络 / SQL；仅值对象、枚举与内联映射函数。
- [ ] `DiscoveryRepository` 全部 SQL 参数绑定、统一 `acquireForCurrentThread()`、统一 `AppError` 错误语义（无静默失败）。
- [ ] `ISearchProvider` 追加的虚函数均有默认实现；现有 Provider/Fake 无需改签名；业务层不出现来源名写死分支。
- [ ] 不写任何 LLM 代码；不引入真实联网测试；版本保持 0.0.4；未创建 tag / Release。

### 7.2 Schema v20 与迁移

- [ ] 新库 `schemaVersion()==20`，5 张表、全部索引、CHECK 约束、外键与级联按 §4.2 生效。
- [ ] 模拟 v19 库带真实数据升级 v20 后，旧数据逐表保留、新表可读可写、`user_version=20`。
- [ ] v1→v20、v4→v20 升级链测试通过；更高版本库（99）仍被拒绝打开。
- [ ] 迁移中途失败回滚：`open()` 返回 `DatabaseError`（含 `migration v20 failed`），版本仍 19，后续表不残留。
- [ ] `BackupService::coreTables()` 含 5 张发现表；含发现任务/节点的备份→校验→恢复往返成功，`tableRows` 一致。

### 7.3 Repository 契约

- [ ] §6.3 所有方法均有成功/失败路径测试（含 NotFound、InvalidArgument、DatabaseError）。
- [ ] 节点入队幂等：同任务同归一关键词不重复建节点，第二次返回 `inserted=false` 且 id 不变；跨任务允许同名。
- [ ] 待扩展节点排序为 `depth ASC, priority DESC, id ASC`，`limit` 生效。
- [ ] 状态流转（任务/节点/查询/结果/运行）与时间戳（started_at/finished_at/executed_at/fetched_at）符合 §6.3。
- [ ] 删除任务级联清子表；删除主题级联清任务及子表；事务回滚零残留；外键违规被拒。
- [ ] 工作线程使用自身连接创建任务成功且主线程可读，收尾无连接残留。

### 7.4 Provider 接口（E11-A 部分）

- [ ] 默认 FakeProvider：`providerInfo().id==name()`、`sourceType=="other"`、`credibility==0.5`、能力全 false、`healthCheck` 返回 `NotFound`（不误报健康）。
- [ ] `WikipediaSearchProvider`：`id=="wikipedia"`、`sourceType=="encyclopedia"`、`termsUrl` 非空、`requiresKey==false`、`keywordSearch/suggest/outline/fullText==true`、`languages` 按端点推断；**不发起任何网络请求**；`search/suggest/expand` 行为不变。

### 7.5 回归与门禁

- [ ] 本地门禁 `build-e11a`：**44/44 套件通过、0 warning**；用例总数按实测回填（预计 616 + 约 18–20）。
- [ ] 现有 43 套件全部通过（含 `kf_acquisition`、`kf_acquisition_service`、`kf_acquisition_ui`、`kf_knowledge`、`kf_relation`、`kf_backup`、`kf_perf` 等），除 schema 版本常量断言外无既有断言被改弱或删除。
- [ ] 变异测试 3/3 被新增用例捕获（去 UNIQUE、去 priority 排序、迁移漏表），恢复后全绿；结果写入 `docs/E11_A_DISCOVERY_FOUNDATION.md`。
- [ ] CI 三车道（macOS arm64 / macOS Intel x64 / Windows x64）全 success；文档回填 CI run 号与最终用例数。

### 7.6 文档与交付

- [ ] `docs/E11_A_DISCOVERY_FOUNDATION.md` 完整记录：v20 DDL、迁移/回滚口径、Repository 契约、Provider 接口扩展、测试清单与实测结果、变异测试、门禁与 CI 数字、已知限制（本批尚无发现引擎/无新 Provider/界面未变）。
- [ ] `docs/E11_MASTER_PLAN.md` 决策状态已确认；`PROJECT_PLAN.md` 增加 E11-A 行（状态「进行中/验收通过（本地）→ CI 回填」）、D85 记录 E11 确认口径、当前批次更新为 E11-B（待确认）；`docs/TEST_AUTOMATION.md` 与 `docs/FINAL_ACCEPTANCE_TEST_PLAN.md` 计数与套件清单更新（44 套件、新增 `kf_discovery_repo`）。
- [ ] 交付汇报包含：本批改动文件清单、测试输出（44/44、0 warning、用例数、变异测试）、CI 结论、下一步 E11-B 计划入口，并**停下等待用户确认**。

---

**等待用户确认本计划后，从 S1 开始实施 E11-A；未确认前不改动任何源码或数据库。**
