# E10 知识点展开：按维基条目结构把关键词拆成知识点树

> 批次：E10（阶段五 · 体验收口）。
> 触发：用户 2026-12-16 报告「只搜索了关键词，然后得到一些该关键词的解释，但是不包含该关键词下包含的所有知识点，也没办法形成知识体系」。
> 方案（用户选定）：**维基条目结构展开**——以关键词命中的条目为根，取其章节大纲 + 内链相关条目作为候选知识点树，勾选后逐页抓取补全；不接 LLM。
> 发版：用户选择「暂缓 v0.0.4，合并修复」——本批与 E08 合并发布 v0.0.4。

## 1. 问题与根因

| 现象 | 根因 | 处理 |
|---|---|---|
| 只搜到该关键词的「解释」，不包含该关键词下包含的所有知识点 | `search()` 返回维基**条目**、`suggest()` 的 opensearch 也只是**条目名建议**；抓一篇条目只是一篇百科解释，天然不含子知识点 | 新增 `ISearchProvider::expand()`：一次 `action=parse&prop=sections\|links` 取条目章节大纲 + 内链相关条目，作为该关键词的候选知识点清单 |
| 没办法形成知识体系 | A07 `BuildKnowledgeCandidatesUseCase` 只做扁平词频/共现统计，丢弃片段里已有的 `heading_level` / `section_path`，且 `KnowledgeRepository::upsertCandidate` 写死 `parent_id=NULL`——候选没有父子关系，凑不成树 | 新增 `collectExpanded()`：按「根条目 → 章节 / 相关条目」写入 `parent_id` 生成候选知识点树；`KnowledgePage` 本来就按 `parentId` 渲染树形层级 |

**边界**：关键词展开只影响「知识点从哪来、怎么成树」，不改变抓取/解析管线；候选一律 `review_status='candidate'`、`source_type='auto'`，仍需到「知识体系」页人工确认，不自动成为正式知识点。

## 2. 实现口径

- **来源只读、不落库**：
  - `ISearchProvider::expand()` 默认返回 `NotFound`（「不支持条目结构展开知识点」），不破坏既有 `FakeProvider` 契约；
  - `WikipediaSearchProvider::expand()` 调公开 API `action=parse&page=<关键词>&prop=sections|links&redirects=1&format=json`：
    - 章节：`parse.sections[].line` + `toclevel` 建层级（`parentTitle` = 上一层最近章节），上限 100 条；
    - 相关条目：`parse.links[]` 只取主命名空间 `ns=0`，过滤条目自身与重复标题，上限 100 条；
    - MediaWiki 业务错误（HTTP 200 + `{"error":{code,info}}`，如 `missingtitle`）如实返回 `NotFound`；非 JSON 如实 `ParseError`；无章节也无链接如实 `NotFound`；不伪造空成功。
- **服务层（`AcquisitionService`）**：
  - `expandKnowledgePoints(subjectId, keyword, out)`：校验主题可写（归档 `PermissionDenied`）、关键词非空、输出非空；只读不落库；
  - `collectExpanded(subjectId, expansion, selectedTitles, token, out)`：
    - 所选知识点必须来自本次展开结果（拒绝任意标题绕过）；相关条目上限 49（加上根条目共 50 篇，复用 `CollectResourcesUseCase::collectItems` 的 50 篇限额）；归档主题拒绝；
    - 抓取根条目 + 所选相关条目（章节不另抓页面，证据来自根条目正文）；按 URL 用 `findByUrl` 定位每页资料（含此前已采集被跳过的），未清洗的走 A06 `parseOne`；
    - 写候选树（算法 `expansion-outline` / `v1`）：根条目（`parent_id=0`）→ 章节 / 相关条目挂在根下；嵌套章节父章节被勾选时挂父章节，父章节未选则挂根；与根条目同名不重复建节点；
    - 证据回指：章节 = 根条目同名标题段 + 该章节下第一段正文（解析结果里找不到同名标题段时退回「章节大纲」标题级证据，不编造正文）；相关条目 = 页面标题级 + 前两段正文；根条目 = 标题级 + 前两段正文；
    - 相关条目页面抓取失败：跳过该节点并在失败列表如实说明，不伪造证据；
    - **只落条目结构候选，不跑扁平词频候选**（避免术语把知识树打散）；普通搜索抓取 / 直接 URL 抓取仍走原 A07 术语候选，行为不变。
- **仓储**：`domain::KnowledgeCandidate` 增 `parentId`；`upsertCandidate` 的 INSERT 写 `parent_id`，UPDATE 用 `parent_id=COALESCE(parent_id,:p)`——只给还没有父节点的候选补挂，**不覆盖用户手工调整过的层级**。
- **界面（`AcquisitionPage`）**：
  - 新增「展开知识点」按钮（`acqExpandButton`）、可勾选列表（`acqExpansionList`，章节默认勾选、相关条目默认不勾选，子章节缩进显示）、「抓取所选知识点」按钮（`acqCollectExpandedButton`）；
  - 主题切换清空展开列表与结果；服务缺失时不创建这些控件；展开失败/网络不可达如实提示并给「直接粘贴网址」兜底；
  - 抓取成功发 `candidatesReady(subjectId)`，切到「知识体系」页自动聚焦到该主题并显示候选树。
- **同步执行**：展开、抓取、解析仍主线程同步执行（v1 限制）。

## 3. 测试与验证

- service 层新增 4 项（`kf_acquisition_service` 12 → 16）：
  - `expandReturnsSectionsAndLinksFromArticle`：fixture `action=parse` 返回 3 个章节（含 1 个二级章节）+ 2 个内链条目；校验层级 `parentTitle`、过滤 ns=14 分类、过滤自身与重复链接；展开不落任何资料/候选。
  - `expandRejectsInvalidAndArchived`：subjectId=0 / 空白关键词 / null 输出被拒；归档主题 `PermissionDenied`。
  - `expandReportsSourceFailureHonestly`：`missingtitle` 如实 `NotFound` 且消息含 code/info；非 JSON 如实 `ParseError`。
  - `collectExpandedBuildsKnowledgeTree`：勾选 2 章节 + 1 相关条目 → 抓取 2 页（根条目 + 信号量）、4 个候选节点（根 + 章节 ×2 + 相关条目），`parentId` 均指向根；章节证据确实来自根条目同名标题段（SQL 校验 resource_id 与 evidence_text）；重复执行不新增节点、只更新（Updated 4）。
- UI 层新增 3 项（`kf_acquisition_ui` 17 → 20）：
  - `expandShowsCheckableKnowledgePoints`：展开后列表 5 项、章节默认勾选 / 相关条目默认不勾选；全不勾选点抓取提示先勾选、不发请求不落库。
  - `collectExpandedBuildsTreeAndFocusesKnowledgePage`：展开 → 勾选 → 抓取 → 知识体系页出现「互斥锁」根节点，下挂 ≥3 个「候选」子节点（真实树形层级）。
  - `expandFailureShowsReasonAndFallback`：展开来源 500 → 状态含「展开知识点失败」「500」「直接粘贴网址」，列表为空。
- **变异测试**：
  - 禁用 `WikipediaSearchProvider::expand` 的章节 append → service 2 项失败（14 passed / 2 failed），恢复后通过。
  - 把 `AcquisitionService::collectExpanded` 的 `candidate.parentId = parentId` 改为 `0` → service 1 项失败（15/1）+ UI 1 项失败（19/1：`rootItem->childCount() >= 3`），恢复后通过。
- **本地门禁**：`QT_DIR=/c/msys64/ucrt64 BUILD_DIR=build-v004 bash scripts/run_tests.sh` → **43/43 套件、0 warning、616 项用例**（609 → 616，service +4 / UI +3）。全部 fixture 本地 HTTP 服务，不访问外网。
- **CI**：待 push + tag `v0.0.4` 后回填。

## 4. 已知限制

- **只展开一层**：根条目 → 章节 / 相关条目；抓取相关条目页面后，未把该页章节再作为子节点挂上去（通用章节名「概述」「历史」等跨页重名冲突需要带父作用域去重，留后续批次）。
- 章节是维基条目的章节标题（如「历史」「设计」「参见」），属于条目大纲级知识点，不等于完整课程大纲；维基条目没覆盖的领域不会凭空产生知识点。
- 展开结果完全取决于维基百科来源；本机实测维基百科 TLS 不可达，展开会如实报错，此时只能「直接粘贴网址」单页抓取（不产生结构树）。
- 一次最多抓取 49 个相关条目（抓取上限 50 篇/次，含根条目）；章节不额外抓页面。
- 展开 / 抓取 / 解析在主线程同步执行，无进度条 / 取消按钮；相关条目抓取失败会跳过该节点并在失败列表里说明。
- 结构候选与普通术语候选**不混用**：展开抓取只落结构树；想要术语候选可走普通「搜索」抓取或直接 URL 抓取。
