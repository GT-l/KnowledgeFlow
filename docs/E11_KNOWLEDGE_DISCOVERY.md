# E11 智能知识发现与知识体系构建引擎 · 功能与使用说明

> 日期：2026-12-16
> 版本：随 **v0.0.5** 发布（开发期版本保持 0.0.4）
> 范围：E11-A ~ E11-J 全部批次已完成（本地验收通过，CI 记录已回填：E11-E/F run `49784276436`、E11-I run `49791112068`、E11-J 最终 run `49809730914` 三车道 success；E11-G/H 的 run 因后续 push 部分取消、同代码由 run `49791112068` 复验；已发布 v0.0.5）
> 相关文档：`docs/E11_MASTER_PLAN.md`（总方案与决策 D-E11-1~9）、各批验收记录 `docs/E11_A_*.md` ~ `docs/E11_J_INTEGRATION.md`、`docs/E11_BENCHMARK_RESULTS.md`

---

## 1. 能力概览

E11 在既有「网络采集」页（E04/E08/E10）之上新增一条**从主题到知识体系**的发现链路：

1. **主题理解**：输入根主题（如「C++」），规则 + 领域包给出领域画像与多维度关键词计划；关键词携带来源、原因、推荐查询、知识类型、优先级与验证状态。
2. **多来源检索**：中文维基百科 + StackExchange / arXiv / Crossref / GitHub / 官方文档目录（Brave 可选，默认关闭）；未配置任何 Key 也可用（维基 + 不需要 Key 的来源）。不抓 DuckDuckGo HTML 等页面。
3. **结果融合与内容分析**：URL/标题/内容哈希/相似度判重，多来源证据合并，`<a href>` 链接抽取，结果状态机。
4. **递归发现**：BFS + 优先级队列，逐层搜索 → 融合 → 抓取 → 候选知识抽取 → 子节点入队 → 生成候选知识点与证据，受深度/节点/页面/查询/运行时间/staleRounds 约束；支持暂停、继续、取消、检查点续跑与单节点重新扩展。
5. **知识分类、关系推理与树构建**：候选树父子（用户确认/手调节点受保护）、规则估计难度/重要性/时长、关系推理器按线索词产出 `is_a/implements/uses/extends/prerequisite/contains/contrast/applies_to/similar` 关系（仅 `pending` + 证据，不自动确认）。
6. **估计覆盖度与缺口**：9 维度规则评分（0–100）与缺口列表（`dimension_zero`/`dimension_low`/`empty_content`/`missing_prerequisite`/`single_source`），缺口可转为扩展任务。
7. **可选 LLM 增强**：OpenAI 兼容客户端，**默认关闭**、仅环境变量配置；未启用/失败自动回落规则路径，主流程不依赖 LLM。
8. **界面**：网络采集页新增「知识发现」五区（主题配置 / 关键词计划 / 进度 / 知识树预览 / 覆盖度），最终候选仍必须到「知识体系」页人工确认。

---

## 2. 架构与主要模块

| 层 | 模块 | 职责 |
|---|---|---|
| Domain | `Domain/Discovery.h` | 发现任务/节点/查询/结果/运行记录、枚举与中文标签、`DiscoveryConfig`、进度与统计、关键词/画像/查询计划结构 |
| Domain | `Domain/Coverage.h` | 覆盖度 9 维度、权重、缺口与评估记录结构 |
| Domain | `Domain/Llm.h` | `ISemanticEnhancer` 端口（主题/维度/关键词/摘要/关系） |
| Domain | `Domain/Relation.h`（扩展） | 新关系类型 `is_a/implements/uses/extends` 与旧六类共存、别名映射 |
| Infrastructure | `DiscoveryRepository.{h,cpp}` | 任务 CRUD/状态、节点幂等入队与排序、查询日志、结果采集状态机、运行 `run_index` 事务自增、证据查询 |
| Infrastructure | `DomainProfileStore.{h,cpp}` | 内置 `resources/discovery/domain_profiles.json` + 用户目录覆盖/扩展（通用 12 维度 + 8 领域包） |
| Infrastructure | `ProviderHttpClient` / `RobotsTxtCache` | 每来源限流、有界重试、JSON/XML MIME、robots 缓存（404/410 允许，错误保守拒绝） |
| Infrastructure | 各 Provider + `ProviderRegistry` | Wikipedia/StackExchange/arXiv/Crossref/GitHub/OfficialDocs/Brave；元数据/能力/语言/健康检查/默认注册 |
| Infrastructure | `SearchFusion` / `HtmlLinkExtractor` | 规范化、判重、证据合并；HTTP(S) 链接抽取 |
| Infrastructure | `KnowledgeTreeBuilder` / `DiscoveryRelationInferrer` | 候选树构建与保护；规则关系推理与持久化 |
| Infrastructure | `CoverageRepository` / `OpenAiCompatibleEnhancer` | 覆盖度落库；可选 LLM 客户端（环境变量配置、输出校验、失败回落） |
| Application | `TopicUnderstandingService` / `QueryPlanner` | 主题画像与关键词扩展；查询规划（维度/预算/来源均衡/确定性排序） |
| Application | `KnowledgeCandidateExtractor` | 页面标题/内链/加粗/纯文本候选抽取，模板标题过滤（算法 `e11-extract-v1`） |
| Application | `KnowledgeDiscoveryEngine` / `DiscoveryControl` | 递归发现引擎（算法 `e11-engine-v1`）、暂停/取消/续跑/单节点扩展 |
| Application | `KnowledgeDiscoveryJob` / `DiscoveryRuntime` | QtConcurrent 异步包装（主线程进度/完成信号、有界析构、线程连接回收）；真实来源回调装配 |
| Application | `KnowledgeTreeBuilder`、`DiscoveryRelationInferrer`、`CoverageService` | 分类/关系/覆盖度应用服务 |
| Presentation | `AcquisitionPage`（五区升级）、`MainWindow`、`main.cpp` | 发现界面与装配；不直接联网/写库；数据库缺失明确显示不可用 |

**数据流**：主题 → 领域/关键词 → 查询规划 → Provider 搜索 → 融合落库 → 抓取页 → 候选提取 → 节点入队 → 候选知识点/证据 → 知识树预览 → 人工到「知识体系」确认 → 关系推理/覆盖度评估（可选）→ 缺口转扩展任务。

---

## 3. 数据库与迁移（schema v20 → v22）

| 版本 | 批次 | 变更 |
|---|---|---|
| **v20** | E11-A | 新增 5 张发现表：`discovery_tasks`、`discovery_nodes`、`discovery_queries`、`discovery_results`、`discovery_runs` + 10 个索引（CHECK 与代码枚举一致，外键显式 `ON DELETE`）；`BackupService::coreTables()` 14 → 19 |
| **v21** | E11-F | 仅追加列：`knowledge_sources.origin_type`（默认 `source_quote`）、`knowledge_points.content_origin`（默认空 = 历史数据未知） |
| **v22** | E11-G | 新增 `coverage_assessments` 表（含 weights/scores/gaps JSON 与算法版本）+ 两索引；`BackupService::coreTables()` 19 → 20 |

- 迁移只做**追加**，旧库自动升级，失败事务回滚；`kf_database` 覆盖从旧版本升级到最新 schema 的路径。
- 备份核心表 20 张（含 `coverage_assessments`）；发现相关表随主题删除按外键级联清理。

---

## 4. 使用方式（界面）

1. 打开「网络采集」页，在页面顶部选择学习主题（归档主题只读，可分析但不可启动写操作）。
2. 在「知识发现 · 主题配置」输入根主题（如 `C++`），点「分析主题」：显示领域识别与置信度，生成关键词计划（可按维度查看原因/推荐查询，勾选需要的词、手动增删改）。
3. 设置深度（默认 4）、最大节点数（默认 40）、最大页面数（默认 30），勾选允许的来源（未勾选任何来源时为离线模式，仅本地/已采集内容）。
4. 点「开始发现」：后台线程执行，界面实时显示阶段、计数与进度条；可「暂停」「继续」「取消」，取消后保留已落库结果与待扩展节点，再次开始可续跑。
5. 发现完成后，「知识树预览」显示节点（知识点/状态/父级），选中节点查看内容、来源证据与关系；可对选中节点「重新扩展」「合并到…」「改挂到新父级」。
6. 点「评估覆盖度（估计）」查看 9 维度加权估计分与缺口（仅估算，不代表完整覆盖）。
7. 候选知识点不会自动确认：切到「知识体系」页（发现结束会自动聚焦到该主题），人工审核确认/编辑/合并。

---

## 5. 配置与环境变量

| 变量 | 说明 |
|---|---|
| `KF_BRAVE_API_KEY` | 可选：配置后注册 Brave 搜索来源；未配置不注册并记录 note |
| `KF_GITHUB_TOKEN` | 可选：提高 GitHub 搜索配额 |
| `KF_CROSSREF_MAILTO` | 可选：Crossref 联系地址 |
| `KF_LLM_ENABLED` | 可选：必须为 `1/true/yes/on` 才启用 LLM 增强（**默认关闭**） |
| `KF_LLM_BASE_URL` / `KF_LLM_MODEL` / `KF_LLM_FALLBACK_MODEL` | 可选：OpenAI 兼容端点、主模型、回退模型 |
| `KF_LLM_API_KEY` | 可选：仅请求头使用，不入日志/错误 |
| `KF_LLM_TIMEOUT_MS` / `KF_LLM_MAX_RETRIES` | 可选：超时与有界重试次数 |

- 无 Key 时搜索边界：维基百科、StackExchange、arXiv、Crossref、GitHub、官方文档目录；Brave 等需 Key 来源默认关闭。
- 领域包覆盖：内置通用 12 维度模板 + C++/Python/数据结构/操作系统/机器学习/Qt/神经网络/数据库 8 个领域包；可在用户数据目录 `discovery/domain_profiles.json` 覆盖/扩展（损坏的用户文件不会拖垮内置数据）。
- 官方文档目录：内置 7 来源 47 条目（中英），支持用户自定义文件。

---

## 6. 口径与红线（D-E11-1 ~ D-E11-9）

- **无 Key 可用**：默认可在无任何 API Key 下完成主题分析、检索与发现；需 Key 的来源仅环境变量启用，默认关闭。
- **LLM 可选**：默认关闭，独立于主流程；任何 LLM 失败回落规则算法，不阻断发现；Key 不落盘不入库不出日志。
- **候选不自动确认**：所有候选为 `Candidate`+`auto`（或规则生成标记），必须人工确认；不覆盖用户确认/手调节点/内容/父级。
- **树与关系分离**：父子层级只表达归属；关系类型表达语义，保留旧六类并新增 `is_a/implements/uses/extends`，别名兼容旧数据。
- **统一称「估计覆盖度」**：评分基于已采集内容与规则估算，界面/文档/报告不得宣称完整覆盖或全网穷尽。
- **关键词带元数据**：来源、原因、推荐查询、知识类型、优先级、验证状态。
- **离线基准必跑**：`kf_discovery_benchmark` 已纳入全量门禁，结果见 `docs/E11_BENCHMARK_RESULTS.md`。
- **开发期不提前发版**：E11-A ~ E11-J 开发期版本保持 0.0.4、不打 tag；全部完成后统一发布 v0.0.5。

---

## 7. 已知限制

- 真实网络发现受来源可用性、限流、robots、页面结构与网络环境影响；离线基准只验证算法管线，不代表真实网页质量。
- 发现界面不提供历史任务列表与按任务续跑入口；取消后再次开始会新建任务。
- 关键词的「推荐查询」目前仅展示，不单独作为查询发起。
- LLM 增强默认关闭，界面不提供在线开关；发现引擎当前不自动调用 LLM 增强。
- 单页抓取上限 2MB、仅接受文本/HTML 等白名单 MIME、不执行 JS、不处理登录/Cookie。
- 需要 Key 的来源（Brave 等）默认关闭；未配置 Key 时不会出现在可用来源范围。
- 更细的界面/算法限制见 `docs/E11_J_INTEGRATION.md`、各批验收文档与 `docs/KNOWN_LIMITATIONS.md`。
