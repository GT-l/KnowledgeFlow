# E04 联网获取知识链路 · 网络采集页（v0.0.1 源码） 

> 批次：E04（阶段五「体验收口」· 联网获取知识链路第一版）。
> 用户 2026-12-15 指令：「开始补联网获取知识那条链路，E04 先做一版，没有服务端，也不做Apple开发者账号」。
> 版本：仍为 **0.0.1**（本批不发版，只进 `main` 源码；发版需另行确认）。

## 1. 背景与范围

v0.0.1 此前界面只有「本地资料导入」；A05 采集、A06 解析、A07 候选的服务层与库级管线虽已验收，但没有界面入口。E04 把这条链路接到界面：

**输入关键词（中文维基百科公开 API）→ 预览搜索结果 → 选择要抓取的文章 →（或直接粘贴 http/https 网页地址）→ 抓取并落库 → A06 清洗解析 → A07 提取候选知识点 → 到「知识体系」页人工确认。**

边界（按用户指令）：

- **无服务端**：不部署任何后端，不引入账号/遥测/云成本；只访问公开 API 与用户指定的网页；
- **无 Apple 开发者账号**：不处理 macOS 签名/公证；
- 不接入 LLM（生成式模型仍默认关闭，不参与判定）；
- **无 schema 变更**：仍为 **v19**，复用 `resources` / `resource_segments` / `knowledge_points` 等既有表。

## 2. 交付内容

### 2.1 服务层：`Application/AcquisitionService.{h,cpp}`

| 方法 | 行为 |
|---|---|
| `search(subjectId, keyword, maxResults, out)` | 校验主题可写（`SubjectGuard`，归档主题拒绝）、关键词非空、条数 1–50；调用可插拔搜索来源（默认中文维基百科公开 API `https://zh.wikipedia.org/w/api.php`）；只返回 http/https 条目；**只预览，不落库** |
| `collectSelected(subjectId, items, token, out)` | 校验主题可写、非空选择；① 复用 A05 `CollectResourcesUseCase::collectItems` 抓取落库；② 对本次落库资料逐条走 A06 `ParseResourcesUseCase`（按内容形态选择 `HtmlContentParser` / `PlainTextParser`）；③ 复用 A07 `BuildKnowledgeCandidatesUseCase::build` 对主题已清洗资料重算候选。返回逐项统计与逐条失败原因 |

- 默认搜索端点/条目基址为中文维基百科；构造参数可注入 `endpoint` / `wikiBaseUrl` / `AcquisitionOptions`（测试用本地 fixture，不访问外网）。
- 抓取复用既有 `HttpFetcher` 限制：超时、单页 2 MB、MIME 白名单（`text/html` / `application/xhtml+xml` / `text/plain` / `application/json`）、重定向、429/5xx 重试上限；**非 UTF-8 页面明确失败，不猜测编码**。
- 失败如实统计并写入 `Result::errors`：抓取失败落 `resources.status='failed'` + `error_message`；解析失败落 `status='failed'` + `error_message`；候选一律 `review_status='candidate'`、`source_type='auto'`，**不会自动成为正式知识点**，也不覆盖用户已确认的候选。

### 2.2 既有代码配合改动

- `CollectResourcesUseCase` 新增 `collectItems(subjectId, language, items, token, progress, out)`：只抓取调用方已选定的结果，与 `collect()` 共用同一套 URL/内容哈希去重、限流、重试与失败落库逻辑；`collect()` 行为与测试保持不变。
- `WikipediaSearchProvider` 构造新增可选 `wikiBaseUrl` 参数（默认仍为 `https://en.wikipedia.org/wiki`，既有 `kf_acquisition` 断言不变），条目 URL 由基址 + 词条名生成；供本地 fixture 测试与中文维基端点使用。

### 2.3 界面：`Presentation/pages/AcquisitionPage.{h,cpp}`

- 导航 15 → **16 项**：在「资料导入」后新增「网络采集」（`MainWindow::PageAcquisition`）。
- 控件（objectName）：`acqSubjectCombo`、`acqKeywordEdit`、`acqMaxResultsSpin`（1–20，默认 10）、`acqSearchButton`、`acqResultList`、`acqSelectAllButton`、`acqCollectButton`、`acqUrlEdit`、`acqUrlFetchButton`、`acqStatus`；不可用标签 `acqUnavailable`。
- 页面只调用 `AcquisitionService`：不直接联网、不解析、不写库、不自算候选。
- 行为口径：
  1. 搜索成功：结果列表逐条显示「标题 — 来源 + 摘要」，状态「搜索到 N 条结果…」；
  2. 未选择结果点抓取：提示「请先在搜索结果中选中要抓取的文章（可点「全选」）…」，不发请求、不落库；
  3. 抓取完成：按「提交 N 篇 → 抓取保存 / 跳过（已采集过或重复）/ 失败；解析成功 / 跳过（重复正文）/ 失败；候选新建 / 更新 / 跳过」逐项显示；有失败项时红色显示并列出前 5 条原因；
  4. 候选生成后明确提示到「知识体系」页人工确认；无新候选时如实说明（候选提取需要足够重复术语）；
  5. 直接网址：只接受 `http://` / `https://` 且主机非空的地址；不依赖搜索来源即可抓取单个网页；
  6. 归档主题：下拉标注「（已归档）」，搜索被 `SubjectGuard` 拒绝，状态显示「搜索失败：…（归档主题只读，不能联网采集）」；
  7. 服务或主题服务缺失：显示「网络采集服务不可用…」（`acqUnavailable`），不创建任何操作按钮；
  8. 主线程同步执行：抓取/解析期间界面等待（v1 限制，页面已写明）。

### 2.4 装配

- `MainWindow::AppServices` 增 `application::AcquisitionService *acquisition`，`MainWindow::buildPages()` 创建 `AcquisitionPage` 并在数据不可用时置空所有服务；`main.cpp` 构造 `AcquisitionService acquisition(db)` 并注入。
- `CMakeLists.txt`：`kf_core` 加 `AcquisitionService.{h,cpp}`；`kf_presentation` 加 `AcquisitionPage.{h,cpp}`；新增 `kf_acquisition_service_tests`（套件 `kf_acquisition_service`）与 `kf_acquisition_ui_tests`（套件 `kf_acquisition_ui`）。

## 3. 测试与门禁

| 套件 | 用例数 | 覆盖 |
|---|---|---|
| `kf_acquisition`（A05，既有） | 14（不变） | 采集管线、Wikipedia Provider（默认 en 基址断言不变） |
| `kf_acquisition_service`（新增 L2） | 9 | fixture 搜索返回结果且不落库；选中抓取保存 2 篇 → 解析 2 篇 → 候选新建（candidate/auto + 证据）；重复采集跳过 2 篇且用户已确认候选受保护（`candidatesSkipped >= 1`）；部分失败（500）如实统计并落库 cause；纯脚本空页面解析失败不伪装成功（资源 status=failed + error_message）；归档主题搜索与采集均 `PermissionDenied`；非法参数拒绝（空关键词/条数越界/不存在主题/空选择/空输出） |
| `kf_acquisition_ui`（新增 L3） | 9 | 导航 16 项含「网络采集」且真实页面与控件齐全、主题下拉含真实主题；服务缺失显示不可用且无按钮；搜索 2 条 → 全选 → 抓取保存 2 篇/解析成功 2 篇/候选提示 → 知识体系树出现同数量「候选」节点（未自动确认）；未选择直接抓取给出提示且不落库；空关键词与 HTTP 500 显示真实原因且不伪装 0 结果；归档主题标注「已归档」且搜索失败含 `archived` 与「归档主题只读」；直接粘贴非 http 地址被拒，直接抓取 http 页面保存 1 篇并提取候选（资源标题/URL 正确） |
| 其他套件 | 导航断言同步 | `kf_ui`（2 处）、`kf_import_ui`、`kf_learning_path_ui`、`kf_exam_ui`、`kf_report_ui` 导航断言 15 → 16 |

- 本地门禁：`BUILD_DIR=build-e04 bash scripts/run_tests.sh` → **43/43 套件通过、0 warning、598 项用例**（580 → 598：新增 9 + 9）；`build-shadow` 以 `-Wshadow` 探测新代码无遮蔽告警。
- 无 schema 变更（仍 v19）；测试全部使用本地 fixture HTTP 服务，不访问真实外网。
- 结论：**验收通过（本地 43/43 套件、0 warning、598 项用例；CI run `49522203353` 三车道全 success，release skipped）**。
- CI：commit `0894e34` → run `49522203353`（2026-12-15T10:46:55Z 创建，10:54:39Z 完成）：`windows-latest (x64)`、`macos-latest (arm64)`、`macos-15-intel (x64)` 三车道 Build + CTest + 打包全 **success**；`release` job **skipped**（非 tag，不发版）。

## 4. 仍开放限制（已写入 `docs/KNOWN_LIMITATIONS.md`）

1. 搜索来源固定为维基百科公开 API（默认中文维基，暂不支持界面切换语言/来源）；若当前网络无法访问维基百科，可直接粘贴可访问网页地址（`acqUrlEdit`）。
2. 直接网址只抓**单个页面**：不递归爬站、不执行 JS、不处理登录/Cookie/反爬，也不接受 PDF/图片等非文本 MIME（`HttpFetcher` 白名单直接拒绝）。
3. 页面只接受 UTF-8 文本（非 UTF-8 明确失败，不做编码猜测）。
4. 抓取、解析与候选提取在界面主线程同步执行，网络慢时界面等待；无进度条与页面取消按钮（服务层 `CancellationToken` 已支持）。
5. 候选提取需要正文存在足够重复术语（`minTermFrequency=2`）；候选质量未做金标准评估，需人工确认。
6. 仍有：同步无服务端（C08 仅协议设计）、无 Apple 签名公证、Windows 真机未验收。

## 5. 版本与下一步

- 版本仍为 **0.0.1**，未发新版；GitHub Release 仍为 v0.0.1（3 个安装包）。
- 若要把网络采集页交付给普通用户：需按 E03 流程升版本（如 0.0.2）、构建本地 DMG 并打 tag 触发 CI 三车道与 Release；是否发版由用户确认。
- 后续可选：采集放后台线程 + 进度/取消按钮、支持更多来源或自定义搜索端点、候选审核/去重/关系界面（B01–B04 仍为库级管线）。
