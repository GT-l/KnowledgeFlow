# E11-C 验收记录：多来源 Provider 架构与统一注册/检索

> 日期：2026-12-16
> 代码基线：`aca5705`（E11-B 文档回填后）；版本仍 **0.0.4**（D-E11-7/9：不提前改版本、不打 tag、不发 Release）
> 依据：`docs/E11_MASTER_PLAN.md`（D-E11-1~9，尤其 D-E11-2 无 Key 搜索边界）、E11-B 下一步
> 范围：**仅 E11-C**（多来源 Provider 实现、统一注册表、共享 HTTP 客户端、robots.txt 缓存、多来源搜索调度与 `main.cpp` 装配）
> 状态：**本地 + CI 双验收通过**（46/46 套件、0 warning、678 项用例、`build-e11c`；4/4 变异测试被捕获；CI run `49735514053`（head `ffd9a21`，2026-12-16T06:30:57Z ~ 06:40:30Z）三车道（macOS arm64 / macOS Intel x64 / Windows x64）全 success、release skipped（非 tag，版本保持 0.0.4））

---

## 1. 本批交付内容

| 交付 | 文件 | 说明 |
|---|---|---|
| 来源追溯与 XML MIME | `src/Domain/Acquisition.h`（修改） | `SearchResultItem` 增 `providerId` / `sourceType` / `credibility`；`HttpFetchOptions` 增 `headers`，`allowedMimeTypes` 增 `application/atom+xml` / `application/xml` / `text/xml` |
| HTTP 头支持 | `src/Infrastructure/HttpFetcher.{h,cpp}`（修改） | 按 `headers` 写请求头（`Accept` / `Authorization` / `X-Subscription-Token` 等仅放请求头）；Accept 增加 XML；二进制/未知类型仍 `ParseError` |
| 共享 Provider HTTP 客户端 | `src/Infrastructure/ProviderHttp.{h,cpp}`（新增） | 每来源限流（相邻请求 ≥ `retry.minIntervalMs`，可中断睡眠）、有界重试（仅 429/5xx、按 `retryDelayMs` 可中断等待）、4xx/超时/网络错误不重试、JSON/XML MIME 与错误语义；`cleanProviderText`（去标签/解码常见实体/空白归一）、`isoFromUnixSeconds`（UTC ISO） |
| robots.txt 缓存 | `src/Infrastructure/RobotsTxtCache.{h,cpp}`（新增） | 按 `scheme://host:port` 缓存；解析 `User-agent: *` 的 `Allow/Disallow`；最长匹配、等长 Allow 优先；404/410 允许；网络/HTTP 错误或非 `text/plain` **保守拒绝**并缓存原因；`clearCache()` |
| Wikipedia 健康检查 | `src/Infrastructure/WikipediaSearchProvider.{h,cpp}`（修改） | 复用 `ProviderHttpClient`；`healthCheck` 调 `action=query&meta=siteinfo&siprop=general&format=json`，响应缺 `query.general` → `ParseError` |
| 新来源 Provider | `src/Infrastructure/StackExchangeSearchProvider.{h,cpp}`、`ArxivSearchProvider.{h,cpp}`、`CrossrefSearchProvider.{h,cpp}`、`GitHubSearchProvider.{h,cpp}`、`OfficialDocsSearchProvider.{h,cpp}`、`BraveSearchProvider.{h,cpp}`（新增） | 各来源元数据/能力/健康检查/搜索解析；端点可注入本地 fixture；Brave 未配置 Key 不注册 |
| 官方文档目录数据 | `resources/discovery/official_docs.json`（新增）+ `resources/kf_resources.qrc`（修改） | schema `kf.discovery.official-docs` version `"1"`：7 个来源、47 条目录项（cppreference 11 / Qt 8 / MDN 6 / CMake 6 / GCC 5 / Clang 6 / Microsoft Learn 5），嵌入 `:/discovery/official_docs.json`，支持自定义文件路径 |
| 统一注册表 | `src/Application/ProviderRegistry.{h,cpp}`（新增） | `ProviderRegistry`：`addProvider/removeProvider/contains/find/all/keywordSearchProviders/infos/healthCheck/addNote/notes`；`registerDefaultProviders` 注册默认来源并处理可选 Brave 说明 |
| 多来源搜索调度 | `src/Application/AcquisitionService.{h,cpp}`（修改） | 删除硬编码 `m_provider`，改持有 `ProviderRegistry` + 默认来源 id；保留旧构造（注册中文维基）；新增注入注册表构造；新增 `searchMulti` 与 `providerRegistry()` |
| 应用装配 | `src/Presentation/main.cpp`（修改） | 读取 `KF_BRAVE_API_KEY` / `KF_GITHUB_TOKEN` / `KF_CROSSREF_MAILTO` 注册默认来源（日志记录数量与 notes，不输出密钥）；`AcquisitionService` 注入注册表，默认 `wikipedia` |
| 测试 | `src/tests/test_discovery_sources.cpp`（新增，20 个测试槽 / Qt Test 计 22 项）、`CMakeLists.txt`（新增 `kf_discovery_sources_tests` 与 CTest `kf_discovery_sources`） | 全部本地 `QTcpServer` fixture，**不访问真实外网**；套件 45 → **46** |

**明确未改动**：`Presentation/pages/*` 界面（仍 16 页与既有 objectName，本批不做发现 UI）、`Database`（**schema 仍 v20，无迁移**）、`DiscoveryRepository`、`Domain/Discovery.h`、`Domain/Llm.h`、`CMakeLists.txt` 的 `project VERSION 0.0.4`、tag / Release。未写任何真实 LLM 客户端代码。

---

## 2. 来源矩阵（Provider 元数据与边界）

| Provider id | 展示名 | sourceType | 可信度 | 语言声明 | requiresKey | 能力 | 条款/说明地址 | 默认状态 |
|---|---|---|---|---:|---|---|---|---|
| `wikipedia` | 维基百科 | `encyclopedia` | 0.70 | 按端点推断（默认应用注册为 `zh`） | false | keywordSearch / suggest / outline / fullText | Wikimedia Terms of Use | 默认注册（中文维基端点，保持 E04/E08/E10 行为） |
| `stackexchange` | Stack Exchange | `community` | 0.60 | `en` | false | keywordSearch / fullText | Stack Overflow public ToS | 默认注册 |
| `arxiv` | arXiv | `academic` | 0.80 | `en` | false | keywordSearch / fullText | arXiv API TOU | 默认注册 |
| `crossref` | Crossref | `academic` | 0.82 | `en` | false | keywordSearch / fullText | Crossref REST API 文档 | 默认注册（可选 `mailto` 仅环境变量） |
| `github` | GitHub | `code_host` | 0.65 | `en` | false（可选 Token 不强制） | keywordSearch / fullText | GitHub Terms of Service | 默认注册（可选 Token 仅环境变量） |
| `official-docs` | 官方技术文档 | `official_docs` | 0.88 | 由目录汇总（`zh`/`en`） | false | keywordSearch / outline / fullText | 目录 `termsUrl`（可配置） | 默认注册 |
| `brave` | Brave 通用网页搜索 | `general_web` | 0.55 | `zh`/`en` | **true** | keywordSearch / fullText | Brave Search API | **未配置 `KF_BRAVE_API_KEY` 不注册**，写入 notes 如实提示 |

- 可信度只是经验排序权重，不是客观真值。
- 来源元数据通过 `providerInfo()` 纯数据暴露；能力经 `capabilities()` 声明，业务层不靠 `if/else` 猜来源能力。
- 所有 Key/Token/邮箱仅从环境变量读取；日志与错误消息不包含密钥，`searchMulti` 不发起额外探测请求。

---

## 3. 各 Provider 解析与错误语义

### 3.1 Stack Exchange

- 搜索：`GET <endpoint>/search/advanced?order=desc&sort=relevance&q=<kw>&site=stackoverflow&pagesize=<limit>&filter=default`。
- 解析 `items[]`：`title`、`link`（仅 http/https）、`excerpt`/`body`/`tags` 摘要、`owner.display_name`、`creation_date`（Unix 秒 → UTC ISO）。
- `error_id` 且无 `items` → `NetworkError`；JSON 形状损坏 → `ParseError`；无结果 → `NotFound`。
- 健康检查：`GET <endpoint>/info?site=stackoverflow`（轻量、只读），要求响应结构可解析。

### 3.2 arXiv

- 搜索：`GET <endpoint>?search_query=all:<kw>&start=0&max_results=<limit>&sortBy=relevance&sortOrder=descending`。
- 用 `QXmlStreamReader` 解析 Atom：根 `feed`、`entry` 的 `title/id/summary/published/author/name/link href`；标题/摘要经 `cleanProviderText`；非 http/https 链接跳过；无条目 → `NotFound`；非 XML MIME/XML 损坏 → `ParseError`。
- 健康检查：`search_query=all:test&max_results=1` 要求可成功解析 feed（条目可为 0）。

### 3.3 Crossref

- 搜索：`GET <endpoint>?query=<kw>&rows=<limit>[&mailto=<env>]`。
- 解析 `message.items[]`：`title` 数组/字符串取首个非空（空则回退 DOI）、URL 非 http(s) 回退 `https://doi.org/<DOI>`、作者 `given family`（或 `name`）以 `, ` 连接、`issued.date-parts` → `YYYY-MM-DD`/`YYYY-MM`/`YYYY`、摘要优先 `abstract`（剥标签与实体）否则 `<container-title> · <type>`。
- 非 JSON 对象 / 缺 `message.items` → `ParseError`；空 → `NotFound`。
- 健康检查：`?rows=1[&mailto=]` 需存在 `message` 对象。

### 3.4 GitHub

- 基址 `https://api.github.com`（可注入本地 fixture）；搜索 `/search/repositories?q=<kw>&per_page=<limit>`；请求头 `Accept: application/vnd.github+json`，配置 Token 时追加 `Authorization: Bearer <token>`。
- 解析 `items[]`：`full_name`（或 `name`）、`html_url`、`owner.login`、`pushed_at`/`updated_at`/`created_at`、`description`（空则 `语言：<language> · ★ <stars>`）。
- 含 `message` 且无 `items` → `NetworkError("github api error: ...")`；非 JSON / 缺 `items` → `ParseError`；空 → `NotFound`。
- 健康检查：`GET /rate_limit`，读取 `resources.core.remaining`（回退 `rate.remaining`），detail 写明剩余配额；Token 不进入 URL 与错误消息。

### 3.5 OfficialDocs（数据驱动目录 + robots.txt 约束的目录页展开）

- 默认目录 `:/discovery/official_docs.json`（嵌入 Qt 资源），也可传入自定义路径；`schema` 必须为 `kf.discovery.official-docs`、version `"1"`；可覆盖 provider 级 `id/displayName/baseUrl/termsUrl/credibility`。
- 打开失败 → `FileSystemError`；JSON/结构/无 source/无可用条目 → `ParseError`，之后所有操作返回同一错误。
- `search()`：按 keyword 归一化匹配（标题全等 400、标题互含 `240 + len`、关键词匹配 `140 + len` 或全等 220、全部 token 出现在 title+keywords+summary 得 `60 + 5*tokens`）；按分数降序稳定排序、按来源语言过滤、条数上限 50；空 → `NotFound`。结果 `providerId=official-docs`、`sourceType=official_docs`、`credibility` 取目录来源值。
- `expand(keyword)`：若 keyword 是 http(s) URL 直接使用，否则选评分最高目录条目；先 `RobotsTxtCache::check(url)`，拒绝则 `PermissionDenied("robots.txt 拒绝抓取该官方文档页面：...")`；随后抓取页面（仅 `text/html` 或 `application/xhtml+xml`），用 `HtmlContentParser` 提取带标题的章节片段生成 `KnowledgePointNode`（`kind="section"`、`level`、`parentTitle`、`url` 为文档页地址、`description="章节"`，至多 100 条）；无标题 → `NotFound`。
- **边界**：只读目录与目录页目录结构，不抓取站内搜索结果页、不绕过登录/反爬。

### 3.6 Brave（可选 Key）

- 端点 `https://api.search.brave.com/res/v1/web/search?q=<kw>&count=<limit>`；请求头 `Accept: application/json` + `X-Subscription-Token: <key>`。
- 未配置 Key：`configured()==false`，`search/healthCheck` 返回 `InvalidArgument("通用网页搜索未配置（需环境变量 KF_BRAVE_API_KEY）")`；默认注册流程直接不注册，不把无 Key 当失败。
- 解析 `web.results[]`（title/url/description/age）；`type=="ErrorResponse"` 或含 `error` → `NetworkError`；缺 `web.results` → `ParseError`；健康检查 `q=test&count=1` 需含 `web` 对象。

---

## 4. 共享 HTTP 客户端与限流/重试

`ProviderHttpClient`（`Infrastructure/ProviderHttp.{h,cpp}`）：

- `fetch(url, token, out, extraHeaders)`：校验 http/https；同实例请求间以 `retry.minIntervalMs` 限流（可中断分段等待取消）；循环 `maxRetries + 1` 次尝试。
- 重试条件：仅 `HttpStatusError` 且状态码可重试（429 / 5xx，由 `HttpFetcher::isRetryableStatus` 判定）；4xx 明确拒绝、超时、网络错误不重试；等待 `retryDelayMs` 可被取消打断。
- `fetchJson(...)` 要求 MIME 为 `application/json`；`fetchXmlText(...)` 要求 `application/atom+xml` / `application/xml` / `text/xml`；支持将来源凭证/自定义头放入 `extraHeaders`，不拼入 URL。
- 取消：任何阶段检测 `token.isCancelled()` 返回 `UserCancelled`。
- `HttpFetcher` 同步扩展：`headers` 写入请求头；默认允许 MIME 增加 XML；未知/二进制类型仍 `ParseError("unsupported content type ...")`。

---

## 5. `ProviderRegistry` 与默认注册

- `addProvider(shared_ptr)`：空指针/无 id → `InvalidArgument`；重复 id → `AlreadyExists`；id 取 `providerInfo().id`，为空回退 `name()`。
- `removeProvider(id)` / `contains(id)` / `find(id)` / `all()` / `infos()`。
- `keywordSearchProviders(language)`：仅 `capabilities.keywordSearch == true`；`language` 非空时，capabilities 声明语言为空表示接受任意语言，否则需包含该语言（大小写不敏感）；保持注册顺序。
- `healthCheck(token)`：按注册顺序逐个调用、不因单源失败中断；返回 `QList<ProviderHealth>{providerId, displayName, AppError error, QString detail}`。
- `addNote/notes`：记录注册说明（去重、保序），如通用网页搜索未配置提示。
- `registerDefaultProviders(registry, options)`：空 registry → `InvalidArgument`；按顺序注册 Wikipedia（中文维基端点，保持应用既有默认）、StackExchange、arXiv、Crossref、GitHub、OfficialDocs；`braveApiKey` 为空时**不注册 Brave**并写入含 `KF_BRAVE_API_KEY` 的 note，非空时注册 Brave 且无 note。
- `main.cpp` 读取环境变量 `KF_BRAVE_API_KEY` / `KF_GITHUB_TOKEN` / `KF_CROSSREF_MAILTO`，注册成功记录来源数量与 notes，失败记录错误；`AcquisitionService(db, providers, "wikipedia")`。

---

## 6. `AcquisitionService` 多来源检索

- 旧构造保留：`AcquisitionService(db, endpoint, wikiBaseUrl, options)` → 注册中文维基亚号并设默认来源 `wikipedia`，既有 E04/E08/E10 测试与行为不变。
- 新构造：`AcquisitionService(db, const ProviderRegistry &, defaultProviderId = "wikipedia", options)`；`providerRegistry()` 只读暴露注册表；`suggestKeywords/search/expandKnowledgePoints/collectSelected/collectExpanded` 均经 `defaultProvider()` 取默认来源，未注册返回 `NotFound`。
- `searchMulti(subjectId, keyword, language, maxResultsPerProvider, providerIds, token, out)` 语义：
  - 输出指针/参数校验：`out == nullptr`、`subjectId <= 0`、关键词空白、`maxResultsPerProvider` 不在 `[1, 50]` → `InvalidArgument`；归档主题只读（`requireWritableSubject` → `PermissionDenied`）。
  - 来源选择：`providerIds` 为空时自动选择 `keywordSearchProviders(language)`（空 language 不筛语言）；显式 `providerIds` 按传入顺序处理（不做语言过滤），空/未注册/不支持关键词搜索逐项记为失败 outcome 并保留顺序。
  - 执行：逐个来源顺序调用（单线程同步，不并行）；预取消或执行中取消立即返回 `UserCancelled`，保留已得结果与 outcomes。
  - 结果过滤：仅保留有效 http/https URL，且每来源最多 `maxResultsPerProvider` 条；统一补齐/校准 `providerId`、`sourceType`、`sourceName`（displayName）、`credibility`（始终取来源元数据，避免默认值 0.5 冒充来源值）。
  - 失败隔离：单源异常（500/超时/解析失败等）记入 `ProviderOutcome.error` 与 `failedProviders`，继续处理其余来源；全部失败返回首个错误（无任何候选来源且无预失败 → `NotFound`）；只要有一个成功即返回 ok。
  - **不做跨来源 URL/内容去重与融合**（留 E11-D）；`items` 按来源顺序拼接。
- `main.cpp` 装配后默认来源仍为中文维基，其他来源可在注册表中查询/健康检查，后续 E11-D/E11-E 接入融合与调度。

---

## 7. 测试与验收

### 7.1 新增套件 `kf_discovery_sources`（20 个测试槽 / Qt Test 计 22 项）

全部使用本地 `FixtureServer`（`QTcpServer`，支持同路径响应队列用于 429→200、静默连接用于超时、请求头/目标记录）与 `FakeProvider`，**不访问真实外网**：

1. `httpFetcherAcceptsXmlMimeAndCustomHeaders`：XML MIME 允许、自定义头写入、二进制/未知 MIME 拒绝仍 `ParseError`。
2. `robotsTxtCacheParsesRulesCachesAndFailsClosed`：Allow/Disallow 最长匹配、等长 Allow 优先、缓存命中不重复请求、404/410 允许、网络/HTTP 错误与非文本保守拒绝且缓存拒绝原因。
3. `stackExchangeProviderParsesResultsAndMetadata`：本地 fixture 解析 2 条结果、实体清理、作者/时间、元数据/能力/条款、`providerId`/`sourceType`/`credibility`、错误 JSON/`error_id`/空 NotFound。
4. `arxivProviderParsesAtomFeedAndRejectsNonXml`：Atom 2 条解析、字节实体/多空白清理、多作者、错误 MIME/损坏 XML `ParseError`、空 `NotFound`。
5. `crossrefProviderParsesWorksAndMetadata`：标题数组/作者/日期/摘要清理、缺标题回退 DOI、缺 URL 回退 doi.org、mailto 查询参数仅请求参数。
6. `gitHubProviderParsesReposTokenAndQuotaErrors`：仓库解析/描述回退 `语言/★`、Bearer Token 仅请求头不出现在 URL/错误、API message → NetworkError、配额健康检查。
7. `officialDocsProviderSearchesEmbeddedCatalog`：嵌入目录加载（版本 `1`、7 来源 47 条目、zh/en）、标题/关键词/摘要匹配排序、语言过滤、限制条数、`NotFound`。
8. `officialDocsProviderUsesCustomCatalogData`：自定义目录文件、schema/version 校验、来源覆盖与语言/可信度汇总。
9. `officialDocsProviderReportsBrokenCatalogs`：打开失败 `FileSystemError`、损坏 JSON/缺 schema/无 source `ParseError` 且后续调用保持错误。
10. `officialDocsExpandFetchesTocAndRespectsRobots`：章节标题解析为 `KnowledgePointNode`、robots 允许时抓取、robots 拒绝 `PermissionDenied`、页面无标题 `NotFound`。
11. `braveProviderRequiresKeyAndParsesResults`：无 Key `configured()==false` + 明确 `InvalidArgument`、有 Key 解析 `web.results`、Key 仅在 `X-Subscription-Token` 头、错误响应 `NetworkError`。
12. `providersRetry429WithBoundAndReportTimeoutCancellation`：429→200 有界重试、4xx 不重试、重试次数上限、重试等待取消、超时 `NetworkError`、取消 `UserCancelled`、限流间隔。
13. `healthChecksReportReachabilityAndFailure`：各来源健康检查成功/失败（缺字段 `ParseError`、HTTP 错误）、detail 语义、凭证不泄露。
14. `providerRegistryQueriesCapabilitiesAndHealth`：注册/重复/空指针/移除/查找、能力查询（keywordSearch、语言过滤空语言通配）、健康检查逐项不中断、notes 去重。
15. `defaultProviderRegistrationHonorsOptionalBraveKey`：默认 6 来源顺序、无 Brave 时 note 含 `KF_BRAVE_API_KEY`、元数据/条款/可信度/能力齐全、中文维基保持 `zh`、提供 Key 注册第 7 来源、空 registry 拒绝。
16. `acquisitionServiceMultiSourceIsolatesProviderFailures`：单源 500/超时不影响正常来源、outcomes/计数、过滤 ftp、元数据补齐、全失败返回首个错误。
17. `acquisitionServiceMultiSourceAutoSelectsByLanguageAndCapability`：按语言自动筛选（zh/en 大小写）、空 language 全选、`keywordSearch=false` 不调用。
18. `acquisitionServiceMultiSourceHandlesExplicitProvidersAndErrors`：显式来源顺序、未注册/不支持/失败逐项记录并继续、显式不做语言过滤、每来源条数上限、全失败/全缺失错误、空注册表提示。
19. `acquisitionServiceMultiSourceValidatesInputsCancellationAndArchive`：参数校验、预取消、归档只读、取消保留已完成结果。
20. `acquisitionServiceUsesConfiguredDefaultProvider`：注入默认来源（suggest/expand/collect 等走配置来源）与未注册默认来源错误。

### 7.2 本地门禁

```
QT_DIR=/c/msys64/ucrt64 BUILD_DIR=build-e11c bash scripts/run_tests.sh
```

- 结果：**46/46 套件通过、0 failed、0 warning**（`warnings.txt` 0 字节）。
- 用例总数：**656 → 678**（仅新增 `kf_discovery_sources` 22 项：20 测试槽 + init/cleanupTestCase；既有 45 套件未改动）。
- 全部 46 个套件逐个运行的 Qt Test `Totals:` 求和为 678。

### 7.3 变异测试（4/4 被捕获，逐一执行后恢复并 `diff -q` 确认还原）

| # | 变异 | 预期失败用例 | 实测结果 |
|---|---|---|---|
| 1 | `AcquisitionService.cpp` 单源失败分支由 `continue` 改为立即 `return err`（破坏单源隔离） | 多源隔离/显式来源用例 | 2 项失败（20 passed / 2 failed）；恢复后全过 |
| 2 | `ProviderHttp.cpp` 重试条件失效（429/5xx 不再重试） | 429 重试用例 | 1 项失败（21 / 1）；恢复后全过 |
| 3 | `RobotsTxtCache.cpp` robots 不可达时改为允许（fail-open） | robots 保守拒绝与目录展开用例 | 2 项失败（20 / 2）；恢复后全过 |
| 4 | `AcquisitionService.cpp` 不按来源回填 `credibility`（保留默认 0.5） | 多源隔离用例 | 1 项失败（21 / 1）；恢复后全过 |

全量门禁在恢复后复跑：46/46、0 warning。

### 7.4 CI

- commit：`ffd9a21`（`feat(E11-C): 多来源 Provider 架构 + 注册表 + 多来源检索 + robots 缓存`）
- main run：`49735514053`（event `push`，head_branch `main`，2026-12-16T06:30:57Z ~ 06:40:30Z）→ **completed success**
  - `windows-latest (x64)`：06:30:59Z ~ 06:39:07Z success
  - `macos-latest (arm64)`：06:31:00Z ~ 06:36:20Z success
  - `macos-15-intel (x64)`：06:31:00Z ~ 06:40:29Z success
  - `release` job：skipped（非 tag；本批不打 tag、不发 Release，版本保持 0.0.4）

---

## 8. 已知限制（本批范围）

- 多来源搜索为**顺序执行**，未做并行调度/超时预算分摊；单个来源网络较慢会拖长整体耗时（E11-E/异步任务再优化）。
- **未做跨来源融合与去重**（URL 规范化、标题/内容哈希、相似度、同义合并、多来源证据合并均属 E11-D），`searchMulti.items` 只按来源拼接。
- OfficialDocs 仅做数据驱动目录匹配与目录页章节展开；不抓取站内搜索结果页，不访问需要登录/授权的文档。
- Brave 未配置 Key 时不注册；未做真实联网集成测试（所有测试使用本地 fixture，遵守「CI 不访问外网」口径）。
- 健康检查仅验证端点可达与基本结构，不代表配额充足或全量接口可用。
- 未将搜索结果写入 `discovery_queries` / `discovery_results`（留 E11-D/E11-E 接入发现调度与结果落库）。
- 未新增/修改数据库结构（schema 仍 v20），未升级 `Presentation/pages`（界面在 E11-J 统一整合），仅在 `main.cpp` 完成服务装配。
- `RobotsTxtCache` 为进程内内存缓存，未持久化；遵循 `User-agent: *` 规则组，未做站点专属 crawl-delay 解析。

## 9. 下一步

**E11-D（结果融合与内容分析）** 待用户确认后开始：URL 规范化与去重键、标题/内容哈希、相似度与同义归并、多来源证据合并与来源追溯字段落库、`HtmlLinkExtractor` 等（见 `docs/E11_MASTER_PLAN.md` §8）。
