# E06 功能流程测试用例与实测报告

- 基线：`e8e4419`（v0.0.2，43 套件 / 598 项用例，schema v19）
- 触发：用户报告两个现象——
  1. 「点击搜索搜索失败：`network error 2: Connection closed` / `fetch timeout after 15000 ms: https://zh.wikipedia.org/w/api.php?...`」
  2. 「抓取 `https://www.runoob.com/cplusplus/cpp-tutorial.html` → 保存 0 / 跳过 1 / 失败 0，解析 0/0/0，候选新建 0 / 更新 30 / 跳过 0，提示『候选已生成：请到知识体系页查看』，但知识体系什么都没有」
- 门禁：`QT_DIR=/c/msys64/ucrt64 BUILD_DIR=build-e06 bash scripts/run_tests.sh` → **43/43 套件、0 warning**；用例 598 → **602**（`kf_acquisition_ui` 9 → 13）
- CI：commit `10b4aae` → [run `49555327530`](https://github.com/GT-l/KnowledgeFlow/actions/runs/49555327530)（event `push`，2026-12-15T13:49:46Z ~ 13:59:29Z）：`macos-15-intel (x64)` / `windows-latest (x64)` / `macos-latest (arm64)` 三车道 Build + CTest + 打包全 success，`release` job skipped（非 tag，不发版）
- 本文只写**功能流程**（用户可感知的端到端路径），不重复 L1 算法单测；全部用本地 `QTcpServer` fixture，不访问真实外网。

## 1. 诊断结论（先说清楚哪个是缺陷、哪个是环境）

| 现象 | 定性 | 依据 | 处理 |
|---|---|---|---|
| 搜索失败 `network error 2` / `fetch timeout after 15000 ms` | **环境不可达**（非代码缺陷） | 本机实测 `curl` 对 `zh.wikipedia.org` 与 `en.wikipedia.org` 均报 `schannel: failed to receive handshake`（TLS 握手失败），而 `runoob.com` HTTP 200。代码中该端点由 E04 默认配置 `https://zh.wikipedia.org/w/api.php`（D78②），错误文案来自 `HttpFetcher.cpp:136/150`，如实上报、未伪装成功 | 不假装搜索能成功；在搜索失败提示中明确给出**直接粘贴 URL** 兜底路径（同一采集/解析/候选管线，不依赖维基搜索 API） |
| 候选更新 30 个但知识体系空白 | **真缺陷（UI 刷新遗漏）** | 候选确实写入 `knowledge_points`（`review_status='candidate'`、`source_type='auto'`），`KnowledgeRepository::listNodes` 只排除 `merged`，不过滤候选。根因：全部 13 个页面里只有 `KnowledgePage` 与 `DependencyPage` **没有 `showEvent`**——其余 11 页每次显示都重新取数，这两页只靠构造时一次 `refresh()`。用户采集完点「知识体系」，看到的是构造时的旧快照。另一叠加因素：采集页与知识页各自独立选主题，采集用主题 A、知识页停在主题 B 时也会「什么都没有」 | ① 两页补 `showEvent`；② `AcquisitionPage` 产出候选时发 `candidatesReady(subjectId)`，MainWindow 让知识页 `focusSubject()` 定位到刚采集的主题；③ 新增 4 个端到端回归用例 |

用户文案精确定位到远端 `src/Presentation/pages/AcquisitionPage.cpp:359-371`（E04），本地在拉取前是 C02 旧代码——已 `git pull --ff-only` 到 `e8e4419` 后开展工作。

## 2. 功能流程测试用例

### 2.1 搜索 → 预览 → 抓取 → 解析 → 候选 → 知识体系确认（主链路）

| 步骤 | 操作 | 预期 | 实测 | 映射用例 |
|---|---|---|---|---|
| 1 | 选主题，输入关键词「互斥锁」，点搜索 | 返回 2 条结果；仅预览不落库 | ✅ resultList 2 条；resources raw/cleaned 均 0 | `searchAndCollectBuildsCandidates` |
| 2 | 全选 → 点「抓取并提取候选」 | 抓取保存 2 篇、解析成功 2 篇、候选新建 >0；候选为 `candidate`/`auto`，带证据 | ✅ 状态文案含「抓取保存 2 篇」「解析：成功 2 篇」「候选知识点」；cleaned=2、failed=0 | 同上 |
| 3 | 切到「知识体系」页（**不手动刷新**） | 左侧树显示刚生成的候选 | ✅ 补 `showEvent` 后可见；**变异测试**：禁用 `showEvent` 的 refresh 后此断言失败 | `knowledgePageRefreshesOnNavigateWithoutManualRefresh` |
| 4 | 选中候选，点「确认候选」 | 状态从 Candidate 变 Confirmed；仍可见 | ✅ 已有 A08 用例覆盖（`kf_knowledge`） | `kf_knowledge::confirmCandidate` |

### 2.2 重复采集（用户报告的具体场景）

| 步骤 | 操作 | 预期 | 实测 | 映射用例 |
|---|---|---|---|---|
| 1 | 首次采集同一批文章 | 保存 2 / 候选生成 | ✅ | `recollectSkipsDuplicateButRefreshesCandidatesOnNavigate` 前半 |
| 2 | 离开页面再回来，重新搜索并抓取同一批 | 保存 0 / 跳过 2 / 提示「本次未新增资料」+「候选已生成」 | ✅ 状态文案逐项断言通过 | 同用例中段 |
| 3 | 切到「知识体系」页 | 候选仍可见（已刷新，不是空快照） | ✅ **变异测试**：禁用修复后此断言失败 | 同用例末段 |

### 2.3 多主题隔离（采集主题 ≠ 知识页原选中主题）

| 步骤 | 操作 | 预期 | 实测 | 映射用例 |
|---|---|---|---|---|
| 1 | 知识页停在某主题 B；到采集页选主题 A 采集 | 采集成功后知识页主题自动切到 A | ✅ `knowledgeCombo->currentData() == A` | `collectFocusesKnowledgePageOnCollectedSubject` |
| 2 | 切到知识页 | 显示 A 的候选，不串到 B | ✅ 树中候选数 >0；**变异测试**：禁用 `focusSubject` 后主题断言失败 | 同上 |

### 2.4 搜索来源不可达（用户报告的网络报错）

| 步骤 | 操作 | 预期 | 实测 | 映射用例 |
|---|---|---|---|---|
| 1 | 搜索接口返回 500（fixture 模拟网络/服务不可达） | 显示「搜索失败：… 500」且结果列表为空，不伪装 0 条 | ✅ | `searchNetworkFailureShowsDirectUrlFallback`、`searchFailureShowsReason` |
| 2 | 同一失败提示中 | 出现「直接粘贴网址」「http/https」「同样会生成候选知识点」的兜底引导 | ✅ 新增文案断言 | `searchNetworkFailureShowsDirectUrlFallback` |
| 3 | 在 URL 框粘贴 `http://127.0.0.1:PORT/wiki/互斥锁` 并抓取 | 保存 1 / 解析成功 1 / 候选生成；不依赖搜索 API | ✅ | `directUrlCollectsAndExtracts` |
| 4 | 粘贴 `ftp://…` | 明确提示「请粘贴以 http:// 或 https:// 开头的有效网页地址」，零落库 | ✅ | 同上 |

### 2.5 失败与边界（诚实性）

| 步骤 | 操作 | 预期 | 实测 | 映射用例 |
|---|---|---|---|---|
| 1 | 不选结果直接抓取 | 提示「请先…选中」，零落库 | ✅ | `collectWithoutSelectionAsksToSelect` |
| 2 | 空关键词搜索 | 提示关键词必填，不发请求 | ✅ | `searchFailureShowsReason` |
| 3 | 归档主题搜索/采集 | `PermissionDenied`，消息含「归档主题只读」，零落库 | ✅ | `archivedSubjectSearchFailsHonestly` + `kf_acquisition_service::archivedSubjectCannotSearchOrCollect` |
| 4 | 采集页服务注入 nullptr | 显示「网络采集服务不可用」，不创建操作按钮 | ✅ | `acquisitionPageStatesUnavailable` |
| 5 | 抓取结果部分 500 | saved/failed 分别为 1，失败落 `status='failed'` + `error_message`，逐条原因显示 | ✅ | `kf_acquisition_service::partialFailureIsReportedAndPersisted` |

### 2.6 依赖图页刷新（同步修复的另一遗漏页）

| 步骤 | 操作 | 预期 | 实测 | 映射用例 |
|---|---|---|---|---|
| 1 | 在知识页确认关系后切到「知识依赖」页 | 依赖图重建，显示最新关系 | ✅ 补 `DependencyPage::showEvent`；既有 `kf_dependency` 覆盖图内容 | `kf_dependency` + 本次 `showEvent` 修复 |

## 3. 变异测试（证明新用例不是假阳性）

把 `KnowledgePage::showEvent` 中的 `refresh()` 与 `focusSubject()` 临时注释后重跑：

```
The following tests FAILED:
  36 - kf_acquisition_ui (Failed)
Totals: 10 passed, 3 failed
FAIL: knowledgePageRefreshesOnNavigateWithoutManualRefresh() 'shown > 0' FALSE
FAIL: collectFocusesKnowledgePageOnCollectedSubject() Compared values are not the same
FAIL: recollectSkipsDuplicateButRefreshesCandidatesOnNavigate() 'shown > 0' FALSE
```

恢复修复代码后全部 13 项通过、43/43 套件门禁全绿。这说明 3 个回归用例确实能抓住「候选已生成但知识体系空白」这一缺陷。

## 4. 已知限制（不掩盖）

- 本机 `zh.wikipedia.org` / `en.wikipedia.org` 均 TLS 握手失败，真实联网搜索（非 fixture）无法在本机验证；代码路径与 fixture 一致，可达网络环境下应可用，但**未宣称已实测外网搜索成功**。
- 抓取/解析仍在主线程同步执行，网络慢时界面会等待（E04 v1 限制，见 D78⑦）。
- 候选提取依赖正文中有足够重复的术语；若「本次未产生新的候选」，页面会给出解释而非静默（见 2.5 与 `AcquisitionPage` 文案）。
- 「直接粘贴 URL」只抓单页、不爬站、不执行 JS、非 UTF-8 明确失败。
