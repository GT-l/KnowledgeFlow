# E08 关键词细化：先生成更详细的词、用户确认后再正式搜索

> 批次：E08（阶段五 · 体验收口）。
> 触发：用户 2026-12-15 报告「网络采集需要先让用户输入简单的关键词，然后再根据该关键词生成更详细的关键词，当用户确定后正式以该关键词搜索；现在搜索到的内容和关键词关系不大」。
> 方案：维基百科公开 **opensearch** 建议接口生成候选词（用户选定：搜索建议 API，不接 LLM），保留原「直接搜索」入口（用户选定：保留）。

## 1. 问题与定性

| 现象 | 根因 | 处理 |
|---|---|---|
| 搜索到的内容和关键词关系不大 | `WikipediaSearchProvider::search` 把用户输入**原样**作为 `srsearch`（`srsearch=<输入>`），短词（如「C++」）走全文匹配，命中大量泛相关条目 | 增加「细化关键词」两步流程：输入简单词 → opensearch 取回更详细的候选词 → 用户勾选确认 → 用确认后的词正式搜索 |
| — | 界面此前是「输入 → 搜索」一步式，没有细化/确认环节 | 新增候选词可勾选列表 +「用所选词搜索」按钮；原「搜索」按钮保留，两种路径并存 |

**边界**：关键词细化只影响「用什么词搜索」，不改变抓取/解析/候选管线；候选知识点仍需到「知识体系」页人工确认，不自动成为正式知识点。

## 2. 实现口径

- **不依赖生成式 AI**：候选词来自维基百科 opensearch（`action=opensearch&search=&limit=&namespace=0&format=json`）真实存在的建议词，完全可解释、可复现；无 LLM、无密钥、无服务端。
- **只建议、不落库**：`ISearchProvider::suggest()` 默认返回 `NotFound`（「不支持关键词细化」，避免破坏既有 FakeProvider 契约）；`WikipediaSearchProvider` 覆盖实现，解析 `[输入词, [候选…], [描述…], [URL…]]`，非 JSON / 非 200 / 无候选一律如实报错，不伪造、不返回空结果冒充成功。
- **服务层校验**：`AcquisitionService::suggestKeywords(subjectId, keyword, maxSuggestions, out)` 做主题可写校验（归档主题 `PermissionDenied`）、关键词非空、条数 1–50；复用同一 provider，不另开网络栈。
- **界面层**：
  - 保留 `acqKeywordEdit` / `acqSearchButton`（直接搜索原词，`returnPressed` 仍触发直接搜索）。
  - 新增 `acqSuggestButton`（细化关键词）、`acqSuggestionList`（可勾选候选词，默认全不勾选）、`acqUseSuggestionsButton`（用所选词搜索）。
  - 勾选 1+ 词后点「用所选词搜索」：把勾选词以空格拼接、回填关键词框、调用原 `search()` 走正式搜索；未勾选时提示先勾选、不发请求。
  - 服务缺失时明说「不可用」且不创建任何操作按钮；细化/搜索的 `NetworkError`/`HttpStatusError` 追加「直接粘贴网址」兜底引导（沿用 E06）。
  - 主题切换同时清空候选词与搜索结果（避免旧词/旧结果跨主题串台）。
- **同步执行**：细化与搜索均在界面线程同步调用（v1 限制，沿用既有口径），网络慢时界面等待。

## 3. 测试与验证

- service 层新增 3 项（`kf_acquisition_service` 9 → 12）：
  - `suggestKeywordsReturnsRefinedWordsFromOpensearch`：fixture opensearch 返回 3 词（含描述），逐词核对；细化不落任何资源/知识点。
  - `suggestKeywordsRejectsInvalidAndArchived`：subjectId=0/空词/条数 0 与 51/null 输出被拒；归档主题 `PermissionDenied`。
  - `suggestKeywordsReportsFailureHonestly`：非 JSON 内容类型如实报 `ParseError`，不伪装空候选。
- UI 层新增 4 项（`kf_acquisition_ui` 13 → 17）：
  - `suggestRefinesThenSearchWithCheckedWords`：细化取回 3 词 → 勾选 2 个 →「用所选词搜索」→ 关键词框回填拼接词、结果列表由正式搜索路由填充、细化/搜索均不落库。
  - `directSearchStillWorksWithoutRefine`：原「输入 → 搜索」入口保留且可用。
  - `suggestFailureShowsFallback`：细化 500 → 状态含「细化关键词失败」「500」「直接粘贴」，候选列表为空。
  - `suggestUncheckedShowsPrompt`：有候选但全不勾选点搜索 → 提示先勾选，不发正式搜索请求。
- **变异测试**：
  - 禁用 `WikipediaSearchProvider::suggest` 的候选 append → `suggestKeywordsReturnsRefinedWordsFromOpensearch` 失败（11 passed / 1 failed），恢复后通过。
  - 禁用 `AcquisitionPage::searchWithSelectedSuggestions` 的关键词回填 → `suggestRefinesThenSearchWithCheckedWords` 失败（16 passed / 1 failed），恢复后通过。
- **本地门禁**：`QT_DIR=/c/msys64/ucrt64 BUILD_DIR=build-v003 bash scripts/run_tests.sh` → **43/43 套件、0 warning、609 项用例**（602 → 609，service +3 / UI +4）。全部 fixture 本地 HTTP 服务，不访问外网。
- **CI**：commit `28dca52` 首轮 [run `49574114407`](https://github.com/GT-l/KnowledgeFlow/actions/runs/49574114407)：`windows-latest (x64)` / `macos-15-intel (x64)` 两车道 Build + CTest + 打包 success，`release` skipped（非 tag）；`macos-latest (arm64)` 车道**排队 15 分钟后被 runner 取消**（无任何 step 执行，非代码失败，D71 同类基础设施抖动），整 run 判 failure。按 D71 惯例 push 触发复验：commit `85e4254` → [run `49577965492`](https://github.com/GT-l/KnowledgeFlow/actions/runs/49577965492)（2026-12-15T15:35:48Z ~ 15:47:26Z）三车道 `macos-latest (arm64)` / `macos-15-intel (x64)` / `windows-latest (x64)` Build + CTest + 打包**全 success**，`release` skipped（非 tag，不发版）。E08 至此本地 + CI 双验收通过。

## 4. 已知限制

- 候选词来自维基百科 opensearch 的建议词，质量取决于该来源；词本身更「像真实条目名」，但不保证语义上比原词更贴合用户意图——最终由用户勾选决定。
- 默认中文维基百科端点在部分网络环境（含本机）不可达；此时细化会如实报错并给出「直接粘贴网址」兜底，不假装成功。
- 细化与搜索在主线程同步执行，无进度条 / 取消按钮。
- 候选词以空格拼接送入 `srsearch`，走维基全文搜索；拼接方式不做语义加权、不保证多词同时命中。
