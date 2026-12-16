# E11-D 验收记录：结果融合与内容分析

> 日期：2026-12-16
> 代码基线：`85481e0`（E11-C 文档回填后）；版本仍 **0.0.4**（D-E11-7/9：不提前改版本、不打 tag、不发 Release）
> 依据：`docs/E11_MASTER_PLAN.md`（D-E11-1~9；第 8 节 E11-D 行）
> 范围：**仅 E11-D**（`SearchFusion` 结果规范化/去重/同义归并/多来源证据合并 + `HtmlLinkExtractor` + `DiscoveryRepository` 结果落库与采集状态机）
> 状态：**本地验收通过**（46/46 套件、0 warning、686 项用例、`build-e11d`；4/4 变异测试被捕获；CI run `49766535326`（head `8220796`，2026-12-16T09:41:12Z ~ 09:50:30Z）三车道全 success、release skipped）

---

## 1. 本批交付内容

| 交付 | 文件 | 说明 |
|---|---|---|
| 融合值对象与状态机 | `src/Domain/Discovery.h`（修改） | 新增 `FusionInput` / `FusedEvidence` / `FusedResult` / `FusionStats` / `FusionOptions` / `FusionOutcome`；新增 `canTransitionDiscoveryResultStatus`（结果采集状态机）与 `isDuplicateDiscoveryResultStatus` |
| 结果融合器 | `src/Application/SearchFusion.{h,cpp}`（新增） | URL 规范化、标题归一化（复用 `TermNormalizer`，可选别名表）、内容哈希（SHA-256）、判重顺序（归一 URL → 内容哈希 → 归一标题/同义词 → 文本相似度 `TextSimilarity`）、多来源证据合并与 `dedup_group_key`、与既有结果判重（重复项只标记 `duplicate_*` 不新建组）、统计与参数校验 |
| HTML 链接抽取 | `src/Infrastructure/HtmlLinkExtractor.{h,cpp}`（新增） | 抽取 `<a href>` 的 http/https 链接：相对地址基于 baseUrl 解析、协议相对地址解析、去 fragment、去重、跳过锚点/mailto/javascript/tel/data/ftp、先移除注释/script/style、清洗链接文本、标注是否同源、上限控制 |
| 仓储扩展 | `src/Infrastructure/DiscoveryRepository.{h,cpp}`（修改） | 新增 `findResultByNormalizedUrl`、`findResultByContentHash`、`addResultsBatch`（事务批量插入，失败整体回滚）、`updateResultStatus`；`markResultCollection` 增加状态机校验（非法迁移 → `InvalidArgument`） |
| 构建 | `CMakeLists.txt`（修改） | `kf_core` 增 `SearchFusion.{h,cpp}`、`HtmlLinkExtractor.{h,cpp}` |
| 测试 | `src/tests/test_discovery_sources.cpp`（扩展 8 个测试槽） | 套件由 22 项 → **30 项**（28 槽 + init/cleanupTestCase）；全量用例 678 → **686** |

**明确未改动**：`Presentation/*` 界面（仍 16 页，本批不做发现 UI）、`Database`（**schema 仍 v20，无迁移**）、各 Provider 与 `ProviderRegistry` / `AcquisitionService`、`Domain/Llm.h`、`resources/*`、`CMakeLists.txt` 的 `project VERSION 0.0.4`、tag / Release。未写任何真实 LLM 客户端代码。

---

## 2. `SearchFusion` 语义

### 2.1 规范化

- **URL（`normalizeUrl`）**：仅接受 `http`/`https`（其余返回空串 → 该输入标记 `skipped`）；scheme/host 小写；去默认端口（80/443）；去 `#fragment`；去 tracking 参数（`utm_*` 前缀与 `gclid/gclsrc/dclid/fbclid/msclkid/yclid/mc_cid/mc_eid/igshid/spm/ref/ref_src/ref_url/_hsenc/_hsmi`）；去尾斜杠（根路径保留 `/`）；剩余查询参数按键、值排序。输出 `QUrl::FullyEncoded`。
- **标题（`normalizeTitle(title, aliasesEnabled=false)`）**：复用 `TermNormalizer`（全角折叠、小写、折叠标点空白、保留 `+ # . /` 等技术符号）；`aliasesEnabled=true` 时应用术语别名表（如 `互斥锁` / `互斥量` / `mutex锁` → `mutex`，`并发` → `多线程`），实现同义词归并。
- **内容哈希（`contentHash`）**：换行统一、空白折叠、trim 后取 SHA-256 十六进制；空文本返回空串。输入优先使用 `contentText`（可用正文/摘要全文），为空时回退 `snippet`。
- **`makeInput`**：`SearchResultItem` → `FusionInput`，保留 `providerId/sourceName/sourceType/credibility/snippet/publishedAt/language` 及可选查询关键词/维度。

### 2.2 判重顺序与证据合并

对每条输入（合法 URL）：

1. **与既有结果判重**（调用方传入的 `existingResults`，通常来自 `DiscoveryRepository::listResults`）：依次按归一 URL → 内容哈希 → 归一标题（含别名）→ 标题/内容相似度匹配；命中则将记录标记为 `duplicate_url` / `duplicate_hash` / `duplicate_similar`，`dedupGroupKey` 指向既有结果分组键，`collectionStatus` 不为 `new`，**不新建组**。
2. **批内判重**：同样顺序匹配已建组；命中则把该输入作为一条证据追加到 `FusedResult::evidences`（保留各自来源元数据），记录标记为对应重复状态并回填 `dedupGroupKey`；组可信度更新为各证据最大值，`sourceType` 取最高可信度证据的类型。
3. **新组**：建立 `FusedResult`（`dedupGroupKey = "url:" + 归一 URL`，`primaryIndex=0`，首条证据状态 `new`），记录状态 `new`。
4. **非法/非 http(s) URL**：记录标记 `skipped`、`dedupGroupKey` 为空、`errorMessage="invalid url"`，不参与分组；`normalizedUrl` 保留去空白后的原值以便非空 URL 的跳过记录落库追溯。

**相似度**：
- 标题相似（`matchSimilarTitles`，默认开）与内容相似（`matchSimilarContent`，默认开）使用 `TextSimilarity::scoreValue`（复用 B01 文本相似度，含技术符号不一致折减）；阈值 `similarThreshold` 默认 **0.82**（保守高于 B01 建议阈值 0.72）。
- 内容相似要求两侧归一文本长度均 ≥ `minContentSimilarChars`（默认 30），避免短摘要误合并。
- 可通过 `FusionOptions` 关闭标题/内容相似或别名表；`aliasesEnabled=false` 时 `Mutex` 与 `互斥锁` 不归并。
- 未直接使用 `KnowledgeVectorizer`：其 TF-IDF 向量面向固定语料批量聚类，本批融合为逐条增量判重；相似文本复用 `TextSimilarity`，`KnowledgeVectorizer` 留给 E11-F 的候选归并/聚类（已知设计取舍，如实记录）。

**统计不变量**（测试断言）：
`uniqueCount + duplicateUrlCount + duplicateHashCount + duplicateSimilarCount + skippedCount == inputCount`；
`existingDuplicateCount` 是重复数中命中既有结果的部分；`synonymMergedCount` 是因别名表命中的重复数（含在 `duplicateSimilarCount` 中）；`multiSourceGroupCount` 是证据数 ≥ 2 的组数。

- 空输入返回成功空结果；`out == nullptr`、`similarThreshold ∉ (0,1]`、`minContentSimilarChars < 0` → `InvalidArgument`。
- 已知限制：相似归并是阈值启发式，可能把主题相近的不同页面合并为证据（可关闭）；非法 URL 的 `skipped` 记录若原始 `url` 为空则无法通过 `addResultsBatch` 落库（`discovery_results.url/normalized_url` 非空约束，调用方应过滤或仅落非空 URL 记录）。

---

## 3. `HtmlLinkExtractor`

- 输入 HTML + `baseUrl` + `maxLinks`（≤0 视为默认 200）。
- 先移除 `<!-- -->`、`<script>…</script>`、`<style>…</style>` 噪声块；正则匹配 `<a ...>...</a>` 提取 `href`（双引号/单引号/无引号），解码基础实体（`&amp; &lt; &gt; &quot; &#39; &apos; &nbsp;`）。
- 跳过空 href、`#锚点`、`mailto:`、`javascript:`、`tel:`、`data:`、`ftp:`；相对地址基于 `baseUrl` 解析，协议相对 `//host/path` 继承 baseUrl scheme；仅保留 http/https 且 host 非空；去 fragment；host 小写；按最终 URL 去重（保留首次出现）；`internal` 标记是否与 baseUrl 同 scheme/host/有效端口；链接文本去标签/解码实体/折叠空白。
- 已知限制：正则解析非完整 HTML5 解析器（不处理畸形嵌套、`<base>` 标签等）；只做发现阶段内链候选，不作安全边界。

---

## 4. 结果落库与采集状态机

### 4.1 状态机（`Domain/Discovery.h`）

允许迁移（同状态幂等）：

| 当前状态 | 允许迁移到 |
|---|---|
| `new` | `fetched` / `fetch_failed` / `parse_failed` / `skipped` |
| `duplicate_url` / `duplicate_hash` / `duplicate_similar` | `skipped` |
| `fetch_failed` | `fetched`（重试成功）/ `parse_failed` / `skipped` |
| `fetched` | `parse_failed` / `skipped` |
| `parse_failed` | `skipped` |
| `skipped` | 终态，不可迁出 |

### 4.2 `DiscoveryRepository` 新方法

- `findResultByNormalizedUrl(taskId, normalizedUrl, out)`：任务内按归一 URL 查询；代表记录优先（`new`/`fetched`/`fetch_failed`/`parse_failed` 优先于 `duplicate_*`，同类按 id 升序）；非法参数 → `InvalidArgument`，不存在 → `NotFound`。
- `findResultByContentHash(taskId, contentHash, out)`：同上按内容哈希查询，空哈希 → `InvalidArgument`。
- `addResultsBatch(results, outIds)`：事务批量插入（复用 `addResult` 校验与绑定）；任一条失败（含外键/CHECK/UNIQUE）整体回滚；空列表为成功 no-op；`outIds` 先清空。
- `updateResultStatus(id, status, errorMessage)`：状态机校验后更新 `collection_status` 与 `error_message`；非法迁移 → `InvalidArgument`，不存在 → `NotFound`。
- `markResultCollection(...)`：保留原行为（更新状态/内容哈希/错误/resource_id/fetched_at），新增状态机校验；`new → fetched`、`new → fetch_failed` 等合法路径与旧测试保持一致。

### 4.3 典型调用链（E11-E 复用）

`AcquisitionService::searchMulti` 结果 → `SearchFusion::makeInput` → `SearchFusion::fuse(inputs, repo.listResults(taskId), options, &outcome)` → `repo.addResultsBatch(outcome.records)` → 对 `outcome.groups` 中新建唯一组抓取/解析 → `markResultCollection` / `updateResultStatus` 推进状态。重复输入以 `duplicate_*` 行留存（同 `dedupGroupKey`），不新建采集对象。

---

## 5. 测试与验收

- 扩展 `kf_discovery_sources` 套件（8 个新测试槽，合计 28 槽 / **30 项**）：
  1. `searchFusionNormalizesUrlVariants`：scheme/host 小写、默认端口去除、自定义端口保留、fragment 去除、tracking 参数去除、查询参数排序、尾斜杠、根路径、编码 query、非法/非 http(s) 拒绝；
  2. `searchFusionNormalizesTitlesAndHashesContent`：标题归一化、别名同义、技术符号保留、内容哈希空值与空白归一/确定性；
  3. `searchFusionDeduplicatesUrlVariantsAndMergesMultiSourceEvidence`：URL 变体去重、多来源同页证据合并、`makeInput` 字段、来源追溯字段完整、组可信度/来源类型合并规则、计数不变量；
  4. `searchFusionDeduplicatesContentHashTitleSimilarityAndSynonyms`：内容哈希重复、同义标题归并（`synonymMergedCount`）、标题相似归并、不同主题不误合并、组证据与分组键；
  5. `searchFusionSimilarityThresholdAndOptionsControlMerging`：摘要相似归并、关闭相似开关、阈值收紧、别名开关关闭不归并；
  6. `searchFusionMarksExistingDuplicatesAndSkipsInvalidUrls`：与既有结果按 URL/哈希/标题判重只标记不新建组、非法 URL skipped、空输入/参数校验；
  7. `searchFusionPersistsResultsAndRepositoryEnforcesStateMachine`：融合结果事务批量落库、规范化/来源/分组字段回读、按 URL/哈希查询（代表优先）、状态机合法/非法迁移、`markResultCollection` 校验、批量失败回滚、空批次；
  8. `htmlLinkExtractorExtractsResolvedUniqueHttpLinks`：绝对/相对/协议相对解析、去 fragment、去重、跳过锚点/非 http(s)、噪声块排除、文本清洗、同源标记、上限与默认值、无 baseUrl 行为。
- 本地全量门禁：**46/46 套件通过、0 warning、686 项用例**（`build-e11d`，`warnings.txt` 0 字节）。
- 变异测试 **4/4 被捕获**（备份 `/tmp/e11d_mut_backup/`，恢复后 `diff -q` 一致并复跑全绿）：
  1. 去掉 URL 尾斜杠归一 → 4 项用例失败；
  2. 禁用批内内容哈希判重 → 2 项用例失败；
  3. 禁用 `updateResultStatus` 状态机校验 → 1 项用例失败；
  4. 去掉 HTML 链接 fragment 清除 → 1 项用例失败。
- 无 schema 变更（仍 v20）；版本保持 0.0.4、未打 tag、未发 Release。

### CI 记录

- commit：`8220796`
- main run：`49766535326`（head `8220796`，2026-12-16T09:41:12Z ~ 09:50:30Z）
- 三车道（macOS arm64 / macOS Intel x64 / Windows x64）：全 success（`macos-latest (arm64)` 09:41:17Z~09:48:37Z、`macos-15-intel (x64)` 09:41:17Z~09:49:29Z、`windows-latest (x64)` 09:41:15Z~09:50:29Z）；release job skipped
- release job：skipped（非 tag，本批不打 tag、不发 Release，版本保持 0.0.4）

---

## 6. 已知限制

- 相似归并基于阈值（标题/摘要文本相似度），属保守启发式；不做向量语义模型/跨语言语义匹配（LLM 语义增强归 E11-H，默认关闭）。
- 未做跨任务/跨主题去重（仅在任务内与传入的既有结果范围内判重）。
- 未实现结果采集执行本身（抓取/解析落 `resources` 由 E11-E 递归引擎复用既有 `collectItems`/`ParseResourcesUseCase` 完成）。
- `HtmlLinkExtractor` 为轻量正则实现，不解析 `<base>`、畸形 HTML 与 CSS/JS 动态链接。
- 未落库 `discovery_queries` 执行调度、未写界面（留 E11-E / E11-J）。

---

## 7. 下一步

**E11-E 递归式知识发现引擎**（`KnowledgeDiscoveryEngine`、`KnowledgeCandidateExtractor`、预算/停止条件、暂停/取消、检查点），待用户确认后开始。
