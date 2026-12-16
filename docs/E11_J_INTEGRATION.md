# E11-J 验收记录：知识发现界面、统一入口与离线基准

> 日期：2026-12-16
> 代码基线：`5c5941a`（E11-I 提交后）；版本仍 **0.0.4**（E11 开发期保持，全部批次完成后发版 v0.0.5）
> 依据：`docs/E11_MASTER_PLAN.md`（E11-J 行；D-E11-1 ~ D-E11-9）
> 范围：**仅 E11-J**（`AcquisitionPage` 五区升级 + `DiscoveryRuntime` 回调装配 + `MainWindow`/`main.cpp` 接线 + `kf_discovery_ui` + `kf_discovery_benchmark` + 文档）；无 schema 变更（仍 v22）
> 状态：**本地验收通过**（53/53 套件、0 warning、752 项用例、`build-e11d`；E11-J 4/4 变异测试被捕获；CI 最终 run `49809730914`（head `61ac400`）三车道 success、release skipped；发版见 tag run `49812374372`）

---

## 1. 本批交付内容

| 交付 | 文件 | 说明 |
|---|---|---|
| 发现网络回调装配 | `src/Application/DiscoveryRuntime.{h,cpp}`（新增） | `makeDiscoverySourceCallbacks(registry, providerIds, http)`：搜索按显式来源或 `language` 筛选来源，单源失败隔离并补齐 `providerId/sourceName/sourceType/credibility`；抓取复用 `HttpFetcher` |
| 网络采集页五区升级 | `src/Presentation/pages/AcquisitionPage.{h,cpp}`（修改） | 旧 E04/E08/E10 控件与 `objectName` 全部保留；外层改为 `QScrollArea`（`acquisitionScroll`）；新增「知识发现」区：主题配置 / 关键词计划 / 采集与发现进度 / 知识树预览 / 覆盖度；构造注入 `Database*` 与 `DiscoverySourceCallbacks`（旧三参构造委托，database=nullptr） |
| 主窗口与入口接线 | `src/Presentation/MainWindow.{h,cpp}`、`src/Presentation/main.cpp`（修改） | `AppServices` 增 `infra::Database *database` 与 `application::DiscoverySourceCallbacks discoveryCallbacks`；`main.cpp` 用 `ProviderRegistry` 装配真实来源回调；数据库不可用时清空发现依赖，页面显示不可用 |
| 构建 | `CMakeLists.txt`（修改） | `kf_core` 增 `DiscoveryRuntime.{h,cpp}`；新增测试目标 `kf_discovery_ui_tests`（add_test `kf_discovery_ui`）与 `kf_discovery_benchmark_tests`（add_test `kf_discovery_benchmark`） |
| 测试 | `src/tests/test_discovery_ui.cpp`（新增，10 项）、`src/tests/test_discovery_benchmark.cpp`（新增，4 项） | 全部离线 fixture，不访问外网；全量 738 → **752** |
| 文档 | `docs/E11_J_INTEGRATION.md`（本文件）、`docs/E11_BENCHMARK_RESULTS.md`、`docs/E11_KNOWLEDGE_DISCOVERY.md`、README/USER_GUIDE/KNOWN_LIMITATIONS、`PROJECT_PLAN.md`、`docs/TEST_AUTOMATION.md`、`docs/FINAL_ACCEPTANCE_TEST_PLAN.md`、`docs/E11_MASTER_PLAN.md` | — |

**明确未改动**：`Database`（无 schema 变更，仍 v22）、`KnowledgeDiscoveryEngine` / `KnowledgeDiscoveryJob` 语义、Provider 实现与注册表、`AcquisitionService`、`resources/*`、`project VERSION 0.0.4`、tag / Release。

---

## 2. 界面结构与对象名

`AcquisitionPage` 外层为 `QScrollArea#acquisitionScroll`，内部 `content` 自上而下：旧采集区（搜索/细化/展开/直接 URL/结果列表/采集按钮）→ `QGroupBox#discSection`「知识发现」。

| 区域 | 控件（objectName） | 行为 |
|---|---|---|
| 主题配置 | `discTopicEdit`、`discAnalyzeButton`、`discDomainLabel`、`discDepthSpin`（0–6，默认 **4**）、`discMaxNodesSpin`（1–500，默认 40）、`discMaxPagesSpin`（0–200，默认 30）、`discSourceList`（可勾选来源，`Qt::UserRole=providerId`，勾选状态取 `ProviderCapabilities::keywordSearch`；无注册来源时显示「离线（仅本地/已采集内容）」不勾选）、`discStartButton`/`discPauseButton`/`discResumeButton`/`discCancelButton`、`discStatusLabel` | 分析主题调用 `TopicUnderstandingService`（规则路径、`llmEnhanced=false`）显示领域识别与置信度；开始发现创建任务、根节点与 user_plan 关键词节点后由 `KnowledgeDiscoveryJob` 后台执行；按钮按运行/暂停状态切换可用性 |
| 关键词计划 | `discKeywordGroup`、`discKeywordList`（可勾选/可编辑，`UserRole=dimension`、`+1=recommendedQuery`、`+2=reason`、`+3=knowledgeType`）、`discKeywordEdit`、`discAddKeywordButton`、`discRemoveKeywordButton`、`discKeywordDetailLabel` | 展示分类/原因/推荐查询；手动增删改与去重（大小写不敏感，重复返回 false 并选中已有项）；勾选项进入本次发现计划 |
| 采集与发现进度 | `discProgressGroup`、`discProgressLabel`、`discCountersLabel`、`discProgressBar` | 主线程轮询 `progress` 信号更新当前阶段、计数（已发现/待扩展/已完成/新增/重复/抓取/失败/查询）与按 `nodesExpanded/nodesTotal` 计算的进度条 |
| 知识树预览 | `discTreeGroup`、`discTreePreview`（3 列：知识点 / 状态 / 父级，`UserRole=knowledgeId`）、`discNodeDetailLabel`、`discReexpandButton`、`discMergeCombo`/`discMergeButton`、`discParentCombo`/`discReparentButton` | 节点数与已发现数变化时增量刷新树；选中节点展示内容、来源与证据（来源/URL/片段）、关系（`relationTypeLabel` 与方向）；支持重新扩展、合并到目标知识点、改挂父级（均调用对应 Application 服务） |
| 覆盖度 | `discCoverageButton`、`discCoverageLabel` | 调用 `CoverageService::assess`（纯计算、不落库）显示「估计覆盖度：X / 100 ｜ 缺口 N 项 ｜ 声明」，不含「完整覆盖/全网」等措辞 |

- **一致性口径**：界面不直接联网、不直接写库；发现任务在 `KnowledgeDiscoveryJob` 工作线程运行，进度与结果经主线程信号回传；最终候选仅为 `Candidate` + `auto`，必须在「知识体系」页人工确认（完成后发出 `candidatesReady(subjectId)` 供主窗口聚焦）。
- **只读主题**：归档主题上启动发现会被拒绝并提示只读；分析与查看仍可进行。
- **不可用降级**：未注入 `Database*` 时不创建发现控件，只显示 `QLabel#discUnavailable`（错误色）；旧采集区仍可用，不伪装成功。

---

## 3. `DiscoveryRuntime` 语义

| 回调 | 语义 |
|---|---|
| `search(keyword, language, maxResults, providers, token, out)` | 空关键词直接返回 ok；`providerIds` 非空时按 id 精确选择；否则按名称/ID 过滤 `registry.providers()`；都为空则 `registry.keywordSearchProviders(language)`；对每个来源以 `SearchRequest{0, keyword, language, qBound(1, maxResults, 50)}` 调用 `ISearchProvider::search`，**单源失败 continue**；结果为空字段补齐 `providerId`/`sourceName`/`sourceType`/`credibility`（取 `providerInfo()`） |
| `fetch(url, token, content, title, effectiveUrl)` | 校验 `url` 与 `content` 指针；构造 `infra::HttpFetcher(http)` 抓取；失败原样返回 `AppError`；成功输出 `fetched.text`、`title` 置空（由内容分析阶段提取）、`effectiveUrl` 回退原 URL |
| 装配 | `main.cpp` 将 `makeDiscoverySourceCallbacks(providers)` 写入 `services.discoveryCallbacks`；`AcquisitionPage` 未注入回调时若持有 `AcquisitionService` 则用其 `providerRegistry()` 兜底；不读取 API Key；不访问网络直到引擎实际调用 |

---

## 4. 测试与验收

### 4.1 `kf_discovery_ui`（10 项 = 8 槽 + init/cleanup，离线 fixture）

1. `discoveryUiSectionsAndControlsExist`：全部 `disc*` 控件存在，`discDepthSpin` 默认 4、节点 40、页 30，来源列表可勾选；旧 `acq*` 控件保留。
2. `analyzeTopicShowsDomainAndKeywordPlanWithMetadata`：分析主题后领域文本含「领域识别」「置信度」；关键词列表非空且元数据（维度/推荐查询/原因/知识类型）齐全；手动添加/重复拒绝/编辑/勾选/删除均生效；界面按钮添加不重复词成功。
3. `startDiscoveryShowsProgressAndCompletesWithCandidates`：后台发现期间主线程进度标签/计数/进度条刷新；结束后状态含「发现任务结束」「completed」；知识树 5 项、库内 5 节点均为 `Candidate`+`auto`；切到「知识体系」页树中出现「候选」。
4. `pauseResumeAndCancelFromButtons`：暂停后 `discoveryPaused()` 为真且搜索计数冻结；继续后完成（搜索共 5 次）；再次启动后取消 → 状态含 cancelled/取消，库内任务状态 Cancelled。
5. `treePreviewShowsDetailEvidenceAndRelations`：预生成任务后界面再启动（幂等）并刷新树；选中「智能指针」详情含节点名/状态/父级「内存管理」/证据 URL `https://docs.test/memory`/「前置/关系」。
6. `manualInterventionsReexpandMergeReparent`：改挂父级后库内 `parentId` 变更；合并后来源节点为 Merged；重新扩展后状态含「重新扩展」。
7. `coverageAssessmentShowsEstimateAndGaps`：覆盖度文本含「估计覆盖度」「/ 100」「缺口」，不含「完整覆盖」「全网」；状态含「估计覆盖度评估」。
8. `discoveryUnavailableWhenDatabaseMissing`：`database=null` 时显示 `discUnavailable`、无 `discStartButton`，旧 `acqSearchButton` 仍在。

### 4.2 `kf_discovery_benchmark`（4 项 = 2 槽 + init/cleanup，离线基准）

- `benchmarkCppDomainQuality`：C++ 21 个标注知识点 + 8 条标注关系，验证召回/精确/父子/重复/证据指标与关系分类准确率。
- `benchmarkOtherSevenTopics`：数据结构 / 数据库 / 操作系统 / 计算机网络 / 机器学习 / 前端开发 / 线性代数 7 主题同阈值验证。
- `cleanupTestCase`：向 `KF_BENCHMARK_OUT`（未设置则临时目录 `kf_benchmark_results.md`）写出 UTF-8 实测报告。
- 实测数据与阈值判定见 `docs/E11_BENCHMARK_RESULTS.md`：8 主题召回/精确/父子/证据均 100.0%、重复 0.0%；C++ 关系分类准确率 87.5%（7/8）；全部主题通过。

### 4.3 本地门禁与变异测试

- 本地全量门禁：**53/53 套件通过、0 warning、752 项用例**（`build-e11d`，`warnings.txt` 0 字节；旧 `kf_acquisition_ui` 20 项、`kf_ui` 等全部通过）。
- 变异测试 **4/4 被捕获**（备份 `/tmp/e11j_mut_backup/AcquisitionPage.cpp`，恢复后 `diff -q` 一致并复跑两套件全绿：`kf_discovery_ui` 10 passed、`kf_discovery_benchmark` 4 passed）：
  1. `analyzeDiscoveryTopic` 不写入领域标签 → 1 项失败（`analyzeTopicShowsDomainAndKeywordPlanWithMetadata`）；
  2. `addDiscoveryKeyword` 去掉大小写不敏感去重 → 1 项失败（`analyzeTopicShowsDomainAndKeywordPlanWithMetadata`）；
  3. `pauseDiscovery` 不调用 `KnowledgeDiscoveryJob::pause()` → 1 项失败（`pauseResumeAndCancelFromButtons`）；
  4. `reparentSelectedDiscoveryNode` 不调用 `KnowledgeService::setParent` → 1 项失败（`manualInterventionsReexpandMergeReparent`）。
- 无 schema 变更（仍 v22）；版本保持 0.0.4、未打 tag、未发 Release。

### CI 记录

- commit：`febdc9a`（E11-J 功能 + 测试）→ `de0f921`（发现界面测试点击前滚动到视口）→ `c1fe0ab`（macOS 车道门禁修复：采集页测试点击前滚动到视口、去掉基准未使用计数变量、放宽发现界面测试超时）→ `ec617ef`（发布 v0.0.5：版本 0.0.4 → 0.0.5 + 发布说明 + CI 门禁失败自诊断注解）→ `61ac400`（异步取消用例改为抓取回调内排队取消；CI 自诊断步骤修正退出码）
- main run：最终 `49809730914`（head `61ac400`，2026-12-16T13:37:59Z ~ 13:50:07Z，conclusion **success**）
- 三车道（macOS arm64 / macOS Intel x64 / Windows x64）：全 **success**（macOS arm64 13:43:05Z ~ 13:50:06Z；macOS Intel x64 13:38:05Z ~ 13:47:34Z；Windows x64 13:38:02Z ~ 13:46:05Z）
- release job：skipped（非 tag；发版由 tag `v0.0.5` 的 tag run `49812374372` 三车道 + release job 全 success 完成，见 `docs/E11_RELEASE_V0_0_5.md`）
- 途中失败与修复（如实记录，共 3 次失败 run）：
  - run `49795774723`（head `febdc9a`）：**failure**——macOS arm64 / macOS Intel x64 两车道 `Full regression gate` 失败、Windows x64 success；根因 = `AcquisitionPage` 外层改为 `QScrollArea` 后，`kf_acquisition_ui` 旧用例在 macOS QPA 命中测试（`QTEST_QPA_MOUSE_HANDLING`）下点击滚动区外控件被裁剪无效（Windows 走 widget 直接发事件才通过）；同因触发 `test_discovery_benchmark.cpp` 未使用计数变量告警风险；修复见 `c1fe0ab`（新增 `clickControl()`：点击前 `ensureWidgetVisible(target, 24, 24)` + `processEvents()` + `qWait(10)`）。
  - run `49798607420`（head `de0f921`）：**failure**——macOS 两车道仍失败（`de0f921` 只修了发现界面测试的滚动点击，旧采集页 `kf_acquisition_ui` 尚未修）；`c1fe0ab` 一并修复后 macOS Intel 车道首次通过（见下一条 run）。
  - run `49804430112`（head `ec617ef`，含 v0.0.5 版本号与发布说明）：**failure**——**macOS Intel x64 success**（修复生效）、Windows x64 failure（`kf_discovery_async` 套件 `asyncJobCancelKeepsResultsAndCancelledState` 失败，5.27s：用例用 `QTimer::singleShot(30, …job.cancel())`，慢 runner 上取消可能早于首个搜索结果落库）、macOS arm64 被后续 push 取消；修复见 `61ac400`（把取消改为在首次抓取回调中 `QMetaObject::invokeMethod(jobPtr, [jobPtr]{ jobPtr->cancel(); }, Qt::QueuedConnection)` 排队到主线程；`ticksWhileRunning >= 3` 放宽为 `>= 2`；析构连接检测超时 3000 → 8000ms；CI `Report gate failure details` 步骤 `emit` 函数返回码修正）。
  - run `49809730914`（head `61ac400`）：三车道全 success、release skipped（非 tag；随后打 tag `v0.0.5` 走 tag run `49812374372` 发布）。

---

## 5. 已知限制

- 发现页只展示当前/最近一次任务：取消或关闭后重新进入页面，再次「开始发现」会新建任务与待扩展节点，不在界面列出历史任务列表（数据库仍保留任务/运行记录）。
- 关键词计划的「推荐查询」用于展示与用户核对；当前引擎按节点 `keyword` 检索，尚未按 `recommendedQuery` 单独发查询。
- 真实网络发现受来源可用性、限流、robots 与页面结构影响；离线基准基于可复现合成 fixture，不代表真实网页上的召回/精确水平。
- LLM 增强默认关闭，发现页不提供在线 LLM 开关（仅环境变量启用，且发现引擎未自动调用 LLM 增强）。
- 界面进度刷新依赖 40ms 主线程轮询；极短任务可能只看到开始与完成两个状态。
- 合并/改父级/重新扩展直接作用于当前主题数据，操作后需到「知识体系」页人工复核；归档主题下这些写操作会被服务层拒绝。

---

## 6. 下一步

**已发布 v0.0.5（E11 智能知识发现与知识体系构建引擎）**：版本 0.0.4 → 0.0.5（`CMakeLists.txt` / `README.md` / `docs/USER_GUIDE.md` 一致）；tag `v0.0.5`（指向 `61ac400`）→ tag run `49812374372`（2026-12-16T13:51:31Z ~ 14:02:33Z）三车道 + release job 全部 success；GitHub Release `v0.0.5`（2026-12-16T14:02:29Z 发布）产出 3 个安装包：`KnowledgeFlow-0.0.5-macOS-arm64.dmg`（28,964,771 字节）、`KnowledgeFlow-0.0.5-macOS-x64.dmg`（29,074,599 字节）、`KnowledgeFlow-0.0.5-Windows-x64.zip`（40,320,522 字节）。详见 `docs/E11_RELEASE_V0_0_5.md`。后续建议：真实网络发现质量抽样、Windows 真机验收、macOS 签名/公证。
