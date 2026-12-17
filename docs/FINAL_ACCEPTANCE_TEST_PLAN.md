# KnowledgeFlow 最终验收测试计划（单一事实源）

- 版本：v2.14（2026-12-17，v0.0.7 一步式知识发现发布：`kf_quick_discovery` 3 项，54 套件 / 755 用例；本地 54/54、0 warning；CI main run `49960733474` 三车道 success，tag run `49960819483` 三车道 + release job 全 success，Release v0.0.7 三资产 29,058,800 / 29,115,601 / 40,356,438 字节）；此前 v2.13（2026-12-16，v0.0.5 发布回填：完成 E11-E ~ E11-J 的 CI 记录回填并**发布 v0.0.5**——tag `v0.0.5`（→ `61ac400`）tag run `49812374372` 三车道 + release job 全 success，Release v0.0.5（2026-12-16T14:02:29Z 发布）产出 3 个安装包（macOS arm64 DMG 28,964,771 B / macOS x64 DMG 29,074,599 B / Windows x64 zip 40,320,522 B）；main run `49809730914`（head `61ac400`）三车道 success、release skipped；发版前 CI 失败修复：macOS 滚动区点击 `c1fe0ab`、Windows 异步取消竞态与 CI 自诊断步骤 `61ac400`）；此前 v2.12（2026-12-16，E11-J 回填：**知识发现界面、统一入口与离线基准**——`AcquisitionPage` 五区升级（`QScrollArea` + 主题配置/关键词计划/进度/知识树预览/覆盖度，旧 E04/E08/E10 控件与 objectName 保留）、`DiscoveryRuntime` 真实来源回调装配、`MainWindow`/`main.cpp` 接线；`kf_discovery_ui` 10 项（8 槽）+ `kf_discovery_benchmark` 4 项（2 槽，8 主题离线基准全达标）；无 schema 变更（仍 v22）；53 套件 / 752 用例、本地 53/53、0 warning、`build-e11d`；变异测试 4/4 被捕获；版本保持 0.0.4、未打 tag/未发 Release；CI 最终 run `49809730914`（head `61ac400`）三车道 success、release skipped）；此前 v2.11（2026-12-16，E11-I 回填：**异步发现任务、进度、暂停/继续/取消与断点续跑**——新增 `KnowledgeDiscoveryJob`（QtConcurrent 后台线程、shared_ptr + Mailbox、主线程 40ms 轮询、`onFinished` 先排空进度、`progress` 先于 `finished` 且全部主线程发出、`start` 幂等、pause/resume/cancel、析构 3 秒有界等待、工作线程线程连接回收）；暂停安全点不发新查询、取消保留结果与 pending 节点并写 cancelled、新 Job 对同一 taskId 从检查点续跑并新建 run；新增 `kf_discovery_async` 10 项（8 槽，全离线 fixture）；无 schema 变更（仍 v22）；51 套件 / 738 用例、本地 51/51、0 warning、`build-e11d`；变异测试 4/4 被捕获；版本保持 0.0.4、未打 tag/未发 Release；CI run `49791112068`（head `5c5941a`）三车道 success、release skipped）；此前 v2.10（2026-12-16，E11-H 回填：**可选 LLM 增强与无 AI 降级**——新增 `OpenAiCompatibleEnhancer`（OpenAI 兼容 `/chat/completions`、think/围栏剥离、容错 JSON、模型回退链、429/1302/1305 退避重试、超时、schema/节点 id/关系类型/sourceIds/URL 校验、关键词 `source=Llm/Unverified`、维度 `origin=llm`、摘要拒绝证据外 URL）+ 环境变量配置默认关闭/Key 不泄露 + `createSemanticEnhancerFromEnvironment` 工厂回落 `NullSemanticEnhancer`；`TopicUnderstandingService` 失败自动回落规则路径；无 schema 变更（仍 v22）；50 套件 / 728 用例、本地 50/50、0 warning、`build-e11d`；变异测试 4/4 被捕获；版本保持 0.0.4、未打 tag/未发 Release；CI run `49789069501`（head `df56e7e`）Windows success、两 macOS 与 release 被后续 push 按 concurrency 取消（同代码由 run `49791112068` 三车道 success 复验））；此前 v2.9（2026-12-16，E11-G 回填：**估计覆盖度评估与知识缺口发现**——新增 `Domain/Coverage.h`、`CoverageService`（9 维度规则评分与明细、权重可配加权总分 0–100、`dimension_zero`/`dimension_low`/`empty_content`/`missing_prerequisite`/`single_source` 缺口、`assessAndSave` 三 JSON 落库、`createExpansionTask` 缺口转发现任务 + pending 节点、固定「估计覆盖度」声明不含完整覆盖/全网/穷尽）、`CoverageRepository`（save/find/listBySubject/remove，task_id 可空）；schema **v21 → v22**（`coverage_assessments` + 两索引）；`BackupService::coreTables()` 19 → 20；49 套件 / 718 用例、本地 49/49、0 warning、`build-e11d`；变异测试 4/4 被捕获；版本保持 0.0.4、未打 tag/未发 Release；CI run `49787182707`（head `6e91e64`）Windows/arm64 success、macOS Intel 被后续 push 按 concurrency 取消（同代码由 run `49791112068` 三车道 success 复验））；此前 v2.8（2026-12-16，E11-F 回填：**知识分类、关系推理与树构建** + E11-E **递归式知识发现引擎**——schema **v20 → v21** 追加 `knowledge_sources.origin_type`/`knowledge_points.content_origin`；新增 `KnowledgeCandidateExtractor`（模板标题过滤/h1-h6/内链/加粗/纯文本）、`KnowledgeDiscoveryEngine`（多层 BFS/搜索融合/抓取/候选入队/预算与 staleRounds 停止/取消续跑补抓/单节点扩展/进度）、`DiscoveryControl`、`KnowledgeTreeBuilder`（归一合并/用户节点保护/规则估计）、`DiscoveryRelationInferrer`（线索词优先级/禁止仅凭共现/名称包含/证据/幂等）；`RelationType` 增 is_a/implements/uses/extends 与旧别名；`DiscoveryRepository::setNodeKnowledgeId`、`KnowledgeRepository` 新列写读；48 套件 / 708 用例、本地 48/48、0 warning、`build-e11d`；变异测试 E11-E 4/4、E11-F 4/4 被捕获；版本保持 0.0.4、未打 tag/未发 Release；CI run `49784276436`（head `61c9662`）三车道 success、release skipped）；此前 v2.6（2026-12-16，E11-D 回填：**结果融合与内容分析**——新增 `FusionInput`/`FusedEvidence`/`FusedResult`/`FusionStats`/`FusionOptions`/`FusionOutcome` 与结果采集状态机 `canTransitionDiscoveryResultStatus`/`isDuplicateDiscoveryResultStatus`、`SearchFusion`（URL/标题规范化、内容哈希、URL/哈希/标题/同义词/文本相似度判重、多来源证据合并、与既有结果判重、统计与参数校验）、`HtmlLinkExtractor`（相对/协议相对解析、去 fragment/去重/同源标记/文本清洗/噪声块排除/上限）、`DiscoveryRepository` 结果方法（`findResultByNormalizedUrl`/`findResultByContentHash`/`addResultsBatch` 事务回滚/`updateResultStatus` 状态机校验、`markResultCollection` 状态机校验）；无 schema 变更（仍 v20）、版本保持 0.0.4、未打 tag/未发 Release；46 套件 / 686 用例、本地 46/46、0 warning、`build-e11d`；4/4 变异测试被捕获；CI run `49766535326`（head `8220796`，2026-12-16T09:41:12Z ~ 09:50:30Z）三车道（macOS arm64 / macOS Intel x64 / Windows x64）全 success、release skipped；此前 v2.5（2026-12-16，E11-C 回填：**多来源 Provider 架构与统一注册/检索**——新增 `SearchResultItem` 来源追溯字段、`ProviderHttpClient`（限流/仅429-5xx有界重试/取消/JSON+XML MIME）、`RobotsTxtCache`（规则缓存/错误保守拒绝）、StackExchange/arXiv/Crossref/GitHub/OfficialDocs/Brave 六 Provider 与 Wikipedia healthCheck、`resources/discovery/official_docs.json`（7 来源 47 条目嵌入）、`ProviderRegistry` + `registerDefaultProviders`（默认 6 来源/可选 Brave）、`AcquisitionService::searchMulti`（多来源隔离/语言能力筛选/显式来源/取消/归档/不做跨源去重）、`main.cpp` 装配；无 schema 变更（仍 v20）、版本保持 0.0.4、未打 tag/未发 Release；46 套件 / 678 用例、本地 46/46、0 warning、`build-e11c`；4/4 变异测试被捕获；CI run `49735514053`（head `ffd9a21`，2026-12-16T06:30:57Z ~ 06:40:30Z）三车道（macOS arm64 / macOS Intel x64 / Windows x64）全 success、release skipped（非 tag，版本保持 0.0.4））；此前 v2.4（2026-12-16，E11-B 回填：**主题理解、专业关键词扩展与查询规划**——`Domain/Discovery.h` 增 E11-B 值对象（关系/验证/来源枚举+映射、画像/维度/关键词/配置/规划查询），`Domain/Llm.h` 端口 + `NullSemanticEnhancer`，`resources/discovery/domain_profiles.json`（12 通用维度 49 模板 + 8 领域包 614 词，经 `kf_resources.qrc` 嵌入），`DomainProfileStore`（内置+用户覆盖）、`TopicUnderstandingService`、`QueryPlanner`；无 schema 变更（仍 v20）、版本保持 0.0.4、未打 tag/未发 Release；45 套件 / 656 用例、本地 45/45、0 warning、`build-e11b`；4/4 变异测试被捕获；CI run `49726039935`（head `98753a0`，2026-12-16T05:23:29Z ~ 05:32:16Z）三车道（macOS arm64 / macOS Intel x64 / Windows x64）全 success、release skipped（非 tag，版本保持 0.0.4））；此前 v2.3（2026-12-16，E11-A 回填：**知识发现基础设施**——`Domain/Discovery.h`（枚举/映射/5 表记录结构）、`DiscoveryRepository`（任务/节点/查询/结果/运行仓储）、schema **v19 → v20**（5 张发现表 + 10 索引，纯建表、旧库自动升级、失败回滚）、`BackupService::coreTables()` 14 → 19、`ISearchProvider` 元数据/能力/健康检查默认接口与维基元数据覆盖（不联网）；版本保持 0.0.4、未打 tag/未发 Release；44 套件 / 637 用例、本地 44/44、0 warning、`build-e11a`；3/3 变异测试被捕获；CI run `49713969503` 三车道（macOS arm64 / macOS Intel x64 / Windows x64）全 success、release skipped（非 tag））；此前 v2.2（2026-12-16，E09 回填：**发布 v0.0.4（E08 关键词细化 + E10 知识点展开）**——commit `3d3dc14` + tag `v0.0.4` → tag run `49698415976` 三车道（macOS arm64 / macOS Intel x64 / Windows x64）+ release job 全 success，[Release v0.0.4](https://github.com/GT-l/KnowledgeFlow/releases/tag/v0.0.4) 仅 3 个安装包（macOS arm64 DMG 28,496,972 B、macOS x64 DMG 28,564,615 B、Windows x64 zip 40,023,579 B）；main run `49698752289` 三车道 success、release skipped；无 schema 变更（仍 v19）；43 套件 / 616 用例，本地 43/43、0 warning）；此前 v2.1（2026-12-16，E10 回填：**知识点展开**——按维基条目结构（章节大纲 + 内链相关条目）把关键词拆成「根条目 → 章节 / 相关条目」候选知识点树，仅展开一层、不接 LLM、无 schema 变更（仍 v19）；43 套件 / 616 用例口径；本地 43/43、0 warning；按用户选择暂缓 v0.0.4 合并修复，与 E08 一起发布 v0.0.4，CI run `49735514053`（head `ffd9a21`，2026-12-16T06:30:57Z ~ 06:40:30Z）三车道（macOS arm64 / macOS Intel x64 / Windows x64）全 success、release skipped（非 tag，版本保持 0.0.4））；此前 v2.0（2026-12-15，E08 回填：**关键词细化两步流程**——输入简单词→opensearch 取回更详细候选词→用户勾选确认→用所选词正式搜索，保留原直接搜索入口；无代码生成式 AI、无 schema 变更（仍 v19）；43 套件 / 609 用例口径；本地 43/43、0 warning；CI 首轮 arm64 车道排队取消（非代码失败），复验 run 49577965492 三车道全 success、release skipped；未发版、版本仍 0.0.3）；此前 v1.9：E07 回填：**发布 v0.0.3 补丁版**——只含 E06 修复（采集后知识体系空白 + 搜索不可达兜底），无新功能 / 无 schema 变更（仍 v19）；43 套件 / 602 用例口径；tag v0.0.3 run 49561418969 三车道 + release 全 success，Release v0.0.3 仅 3 个安装包；本机无 `hdiutil`/`macdeployqt` 未产本地 DMG，以 CI 产物为准）；此前 v1.8：E05 回填：**发布 v0.0.2，将 E04 联网获取知识链路（「网络采集」页，16 个导航页）随安装包发出**（版本 0.0.1 → 0.0.2；无代码 / 无 schema 变更（仍 v19）；43 套件 / 598 用例口径；tag v0.0.2 run 49527984899 三车道 + release 全 success，Release v0.0.2 仅 3 个安装包）；此前 v1.7：E04 回填（联网获取知识链路接入「网络采集」页；中文维基百科搜索预览 + 勾选抓取 → 清洗解析 → 候选知识点；或直接粘贴 http/https 网页 URL 单页抓取；无服务端、无 Apple 开发者账号、无 LLM、无 schema 变更；CI run 49522203353 三车道全 success（release skipped））；此前 v1.6：E03 版本重置并从 v0.0.1 发布（tag run 49504427798 三车道 + release 全 success，Release 仅 3 个安装包）；运行事实以 `docs/TEST_AUTOMATION.md` 与 `PROJECT_PLAN.md` 为准）
- 审计基线：`ac9b57d`（C4003 修复后）；本轮去重优化的提交号以推送后的 `main` 为准
- 进度锚点：§2（每批次结束必须回填）、§5 覆盖矩阵、§9 缺口登记、§10 实施进度
- 配套文档：
  - 门禁执行与套件清单：`docs/TEST_AUTOMATION.md`（**运行事实唯一来源**，本计划不复述套件计数）
  - 用例库：`docs/FINAL_ACCEPTANCE_TEST_CASES.md`（294 条登记用例）
  - 验收标准：`docs/ACCEPTANCE_TESTS.md`
  - 批次状态：`PROJECT_PLAN.md`
- 本文件已合并原 `*_MATRIX / *_GAPS / *_DATA / *_EXECUTION / *_PROGRESS / *_REPORT_TEMPLATE` 六份文档；那些文件已移出仓库，避免多处口径打架。
- 最终报告路径：`docs/FINAL_ACCEPTANCE_REPORT.md`（尚未产生，禁止预写通过）。

---

## 1. 目标与边界

建立可执行、有证据链、能区分「已实现 / 部分实现 / 未实现」的验收体系。要证明的不只是编译和启动，而是：数据可追溯、算法可复现、异常不破数据、断网仍可学习、迁移可靠、双平台行为一致、大数据量稳定。

本计划**不做**：

- 修改业务代码、提前实现产品功能；
- 把占位页、空表、接口声明当作通过；
- 用 CI 编译成功替代真机 UI 验收；
- 修改 `PROJECT_PLAN.md` 的批次状态。

---

## 2. 当前进度锚点

| 项 | 结论 | 证据 |
|---|---|---|
| 阶段 / 批次 | 阶段一 A00–A13、阶段二 B00–B12、阶段三 C00–C10 全部验收；阶段四界面整合 D01–D05 全部验收；阶段五 E01 自动备份定时触发、**E04 联网获取知识链路（网络采集页）验收通过**、**E05 已发布 v0.0.2（含「网络采集」页，16 个导航页；Release 仅 3 个安装包）**、**E07 已发布 v0.0.3（E06 补丁版，只含采集后知识体系空白修复 + 搜索不可达兜底，Release 仅 3 个安装包）**、**E08 关键词细化流程验收通过（本地 + CI，43 套件 / 609 用例，CI run 49577965492 三车道全 success）**、**E10 知识点展开验收通过（本地；43 套件 / 616 用例）**、**E09 已发布 v0.0.4（E08 关键词细化 + E10 知识点展开，tag run `49698415976` 三车道 + release job 全 success，Release 仅 3 个安装包）**、**E11-A 知识发现基础设施验收通过（本地；44 套件 / 637 用例、schema v20、3/3 变异测试、版本仍 0.0.4 未发版；CI run `49713969503` 三车道全 success、release skipped）**、**E11-B 主题理解与专业关键词扩展验收通过（本地 + CI；45 套件 / 656 用例、无 schema 变更仍 v20、4/4 变异测试、版本仍 0.0.4 未发版；CI run `49726039935` 三车道全 success、release skipped）**、**E11-C 多来源 Provider 架构与统一注册/检索验收通过（本地 + CI；46 套件 / 678 用例、无 schema 变更仍 v20、4/4 变异测试、版本仍 0.0.4 未发版；CI run `49735514053`（head `ffd9a21`，2026-12-16T06:30:57Z ~ 06:40:30Z）三车道（macOS arm64 / macOS Intel x64 / Windows x64）全 success、release skipped（非 tag，版本保持 0.0.4））**、**E11-D 结果融合与内容分析验收通过（本地；46 套件 / 686 用例、0 warning、无 schema 变更仍 v20、4/4 变异测试、版本仍 0.0.4 未发版；CI run `49766535326`（head `8220796`，2026-12-16T09:41:12Z ~ 09:50:30Z）三车道全 success、release skipped）**、**E11-E 递归式知识发现引擎验收通过（本地；47 套件 / 698 用例、0 warning、无 schema 变更、4/4 变异测试、版本仍 0.0.4 未发版；CI run `49784276436`（head `61c9662`）三车道 success、release skipped）**、**E11-F 知识分类、关系推理与树构建验收通过（本地；48 套件 / 708 用例、0 warning、schema v21、4/4 变异测试、版本仍 0.0.4 未发版；CI run `49784276436`（head `61c9662`）三车道 success、release skipped）**、**E11-G 估计覆盖度评估与知识缺口发现验收通过（本地；49 套件 / 718 用例、0 warning、schema v22、4/4 变异测试、版本仍 0.0.4 未发版；CI run `49787182707`（head `6e91e64`）Windows/arm64 success、macOS Intel 被后续 push 按 concurrency 取消（同代码由 run `49791112068` 三车道 success 复验））**、**E11-H 可选 LLM 增强与无 AI 降级验收通过（本地；50 套件 / 728 用例、0 warning、无 schema 变更仍 v22、4/4 变异测试、版本仍 0.0.4 未发版；CI run `49789069501`（head `df56e7e`）Windows success、两 macOS 与 release 被后续 push 按 concurrency 取消（同代码由 run `49791112068` 三车道 success 复验））**、**E11-I 异步发现任务、进度、暂停/继续/取消与断点续跑验收通过（本地；51 套件 / 738 用例、0 warning、无 schema 变更仍 v22、4/4 变异测试、版本仍 0.0.4 未发版；CI run `49791112068`（head `5c5941a`）三车道 success、release skipped）**、**E11-J 知识发现界面、统一入口与离线基准验收通过（本地；53 套件 / 752 用例、0 warning、无 schema 变更仍 v22、4/4 变异测试、版本仍 0.0.4 未发版；CI 最终 run `49809730914`（head `61ac400`）三车道 success、release skipped）**；E02（v1.1.0 发布）已撤回；E03 已发布 v0.0.1（旧 Release/tag 已删除） | `PROJECT_PLAN.md` §4/§5、`docs/D05_PHASE4_ACCEPTANCE.md`、`docs/E01_AUTO_BACKUP_SCHEDULE.md`、`docs/E03_RELEASE_V0_0_1.md`、`docs/E04_ONLINE_ACQUISITION.md`、`docs/E05_RELEASE_V0_0_2.md` |
| 已实现 | A01–A13、B00–B12、C00–C10 全部服务层；阶段三具备界面入口的能力全部接入真实页面（D01 备份恢复、D02 导入、D03 学习路径、D04 限时考试与学习报告）；阶段五 E01 自动备份调度（设置页启用/间隔/状态 + 60 秒定时检查）；E04 联网获取知识链路（`AcquisitionService` + 「网络采集」页：中文维基搜索预览/直接 URL 单页抓取 → 复用 A05 采集/A06 解析/A07 候选）；E11-A 发现基础设施（`Domain/Discovery.h` + `DiscoveryRepository` + schema v20 + Provider 元数据接口）；E11-B 主题理解/关键词扩展/查询规划（`DomainProfileStore` + 领域包数据 + `TopicUnderstandingService` + `QueryPlanner` + `Domain/Llm.h` 端口 + `NullSemanticEnhancer`，无界面）；E11-C 多来源 Provider 架构（`ProviderHttpClient` + `RobotsTxtCache` + StackExchange/arXiv/Crossref/GitHub/OfficialDocs/Brave Provider + `ProviderRegistry` 默认注册 + `AcquisitionService::searchMulti`，保持旧构造与中文维基默认、无界面）；E11-D 结果融合与内容分析（`SearchFusion` + `HtmlLinkExtractor` + `DiscoveryRepository` 结果落库/状态机，无界面）；E11-E 递归式知识发现引擎（`KnowledgeCandidateExtractor` + `KnowledgeDiscoveryEngine` + `DiscoveryControl` + `setNodeKnowledgeId`，无界面）；E11-F 知识分类/关系推理与树构建（schema v21 + `RelationType` 扩展 + `KnowledgeTreeBuilder` + `DiscoveryRelationInferrer`，无界面）；E11-G 估计覆盖度评估（schema v22 + `CoverageService` + `CoverageRepository`，无界面）；E11-H 可选 LLM 增强（`OpenAiCompatibleEnhancer` 真实 OpenAI 兼容客户端 + 环境变量默认关闭 + 输出校验与规则回落，无界面）；E11-I 异步发现任务（`KnowledgeDiscoveryJob`：QtConcurrent 后台线程、Mailbox 主线程进度、pause/resume/cancel、析构有界等待、线程连接回收、检查点续跑）；E11-J 知识发现界面与离线基准（`AcquisitionPage` 五区升级 + `DiscoveryRuntime` + `MainWindow`/`main.cpp` 接线；候选仍需人工确认；`kf_discovery_benchmark` 8 主题离线基准全达标）；同步（C08）仅协议设计（无服务端） | 源码与 54 个测试套件（755 项用例） |
| 未实现 | 无非界面能力未实现项；界面侧未接入：导入后台线程 / 进度条、路径手工调序、联网采集主线程同步/无进度取消；自动备份仅应用运行期间触发（非系统级定时任务）；同步服务端待单独决策（见 `docs/KNOWN_LIMITATIONS.md`） | `docs/KNOWN_LIMITATIONS.md`、`docs/D05_PHASE4_ACCEPTANCE.md`、`docs/E01_AUTO_BACKUP_SCHEDULE.md`、`docs/E04_ONLINE_ACQUISITION.md` |
| 占位页 | **无**：最后一个占位页 `PlaceholderPage` 已在 D01 删除；导航 16 项全部为真实页面（`kf_ui` 断言无「尚未实现」） | `src/Presentation/MainWindow.cpp`、`test_ui.cpp`、`docs/D05_PHASE4_ACCEPTANCE.md` |
| 采集/解析 UI | **已接入「网络采集」页（E04）**：默认中文维基百科公开 API 关键词搜索（只预览不落库）+ 勾选抓取 + 直接粘贴 http/https 单页 URL；抓取保存后清洗解析并生成候选（人工确认）；服务层测试用本地 fixture，不访问外网 | `docs/E04_ONLINE_ACQUISITION.md`、`docs/decisions/0005-搜索来源与采集方案.md` |
| LLM | E11-H 已实现可选 OpenAI 兼容客户端 `OpenAiCompatibleEnhancer`（`/chat/completions`、think/围栏剥离、容错 JSON、模型回退链、429/1302/1305 退避重试、输出 schema/节点 id/关系类型/sourceIds/URL 校验、摘要拒绝证据外 URL）；**默认关闭**、仅环境变量配置（`KF_LLM_ENABLED` 必须显式开启，Key 只进请求头不入日志/错误）；未启用/失败统一 `LlmUnavailable` 并回落规则路径，主流程不依赖 LLM | 全仓检索、`docs/E11_MASTER_PLAN.md`、`docs/E11_H_LLM_ENHANCEMENT.md` |
| 本地门禁 | 以 `docs/TEST_AUTOMATION.md` §2 与 `build-*/test-results/summary.md` 为准（2026-12-17 v0.0.7 后基线：54 套件 / 54 通过 / 0 warning / 755 项用例、schema v22） | 本计划不复述数字 |
| CI | 阶段四 D04 验收 run `49476795071`、E01 run `49485121151` 三车道全 success；E02 run `49499852142` 已被版本重置撤回；**E03 v0.0.1 tag run `49504427798` 三车道 + release job 全 success**（Release v0.0.1 仅 3 个安装包）；**E04 run `49522203353` 三车道全 success、release skipped**；**E05 v0.0.2 tag run `49527984899` 三车道（Windows x64 / macOS Intel x64 / macOS arm64）+ release job 全 success**，Release v0.0.2 仅 3 个安装包（macOS arm64/x64 DMG + Windows x64 zip）；**E07 v0.0.3 tag run `49561418969` 三车道 + release job 全 success**，Release v0.0.3 仅 3 个安装包；E06 main run `49555327530` 三车道 success（release skipped）；**E08 main run `49577965492` 三车道全 success（release skipped；首轮 49574114407 的 arm64 车道排队取消，非代码失败）**；**E09 v0.0.4 tag run `49698415976` 三车道（macOS arm64 / macOS Intel x64 / Windows x64）+ release job 全 success**，Release v0.0.4 仅 3 个安装包（macOS arm64 DMG 28,496,972 B / macOS x64 DMG 28,564,615 B / Windows x64 zip 40,023,579 B），main run `49698752289` 三车道 success、release skipped；**E11-A main run `49713969503`（head `a151bfa`，2026-12-16T03:55:19Z ~ 04:15:24Z）三车道（macOS arm64 / macOS Intel x64 / Windows x64）全 success、release skipped（非 tag，版本保持 0.0.4）**；**E11-B main run `49726039935`（head `98753a0`，2026-12-16T05:23:29Z ~ 05:32:16Z）三车道（macOS arm64 / macOS Intel x64 / Windows x64）全 success、release skipped（非 tag，版本保持 0.0.4）**；**E11-C main run `49735514053`（head `ffd9a21`，2026-12-16T06:30:57Z ~ 06:40:30Z）三车道（macOS arm64 / macOS Intel x64 / Windows x64）全 success、release skipped（非 tag，版本保持 0.0.4）**；**E11-D main run `49766535326`（head `8220796`，2026-12-16T09:41:12Z ~ 09:50:30Z）三车道（macOS arm64 / macOS Intel x64 / Windows x64）全 success、release skipped（非 tag，版本保持 0.0.4）**；**E11-E/E11-F main run `49784276436`（head `61c9662`）三车道（macOS arm64 / macOS Intel x64 / Windows x64）全 success、release skipped（非 tag，版本保持 0.0.4）**；**E11-G main run `49787182707`（head `6e91e64`）Windows x64 / macOS arm64 success、macOS Intel 与 release 被后续 push 按 concurrency 取消（同代码由 run `49791112068` 三车道 success 复验）**；**E11-H main run `49789069501`（head `df56e7e`）Windows x64 success、两 macOS 与 release 被后续 push 取消（同代码由 run `49791112068` 三车道 success 复验）**；**E11-I main run `49791112068`（head `5c5941a`）三车道全 success、release skipped（非 tag，版本保持 0.0.4）**；**E11-J 最终 main run `49809730914`（head `61ac400`）三车道全 success、release skipped（非 tag；途中 runs `49795774723` / `49798607420` / `49804430112` 失败已由 `c1fe0ab` / `61ac400` 修复）**；**v0.0.5 tag run `49812374372`（tag `v0.0.5` → `61ac400`，2026-12-16T13:51:31Z ~ 14:02:33Z）三车道 + release job 全 success，Release v0.0.5 仅 3 个安装包（macOS arm64 DMG 28,964,771 字节 / macOS x64 DMG 29,074,599 字节 / Windows x64 zip 40,320,522 字节）** ；**CI（v0.0.7）main run `49960733474`（head `d62af9c`，2026-12-17T02:36:40Z ~ 02:47:52Z）三车道全 success、release skipped；tag run `49960819483`（tag `v0.0.7` → `d62af9c`，2026-12-17T02:37:18Z ~ 02:50:01Z）三车道 + release job 全 success**，Release v0.0.7 仅 3 个安装包（macOS arm64 DMG 29,058,800 B / macOS x64 DMG 29,115,601 B / Windows x64 zip 40,356,438 B） | CI（v0.0.8）main run `49990483625`（head `9efbe7c`）三车道全 success、release skipped；**tag run `49991724944`（tag `v0.0.8` → `9efbe7c`）三车道 + release job 全 success**，Release v0.0.8 仅 3 个安装包（macOS arm64 DMG 29055359 B / macOS x64 DMG 29121678 B / Windows x64 zip 40357235 B）| | GitHub Actions |

---

## 3. 测试文件清单与去重决策

### 3.1 源码测试文件（8 个，全部保留）

| 文件 | CTest | 独占职责 | 不与其他文件合并的理由 |
|---|---|---|---|
| `test_smoke.cpp` | `kf_smoke` | AppPaths / AppError / Logger / Config 最小可验证行为 | A01 基础件，不涉及业务 |
| `test_database.cpp` | `kf_database` | 迁移 v1→v3、外键、事务、Repository 层 CRUD | 验证 DB 契约，与 Service 层分离 |
| `test_ui.cpp` | `kf_ui` | 主窗口结构、导航选中互斥、占位页诚实性 | 只测壳层，不依赖业务数据 |
| `test_subjects.cpp` | `kf_subjects` | SubjectService 规则 + SubjectsPage 真实数据 | Service 层重名/校验与 Repository 层不是同一层 |
| `test_acquisition.cpp` | `kf_acquisition` | 本地 `QTcpServer` fixture：状态码、超时、取消、重试、去重 | 采集入口与解析入口不同 |
| `test_parsing.cpp` | `kf_parsing` | 固定 HTML fixture：正文、偏移、清洗、去重 | 与采集的「空正文」断言对象不同 |
| `test_nlp.cpp` | `kf_nlp` | 分词、停用词、TF-IDF/TextRank/混合抽取、候选落库与证据 | 算法层确定性验证 |
| `test_knowledge.cpp` | `kf_knowledge` | 人工确认/编辑/合并/归档、环检测、排序、知识树 UI | Application/Presentation 层，A08 专属 |

`src/tests/TestSupport.h`：本轮把 `test_nlp.cpp` 与 `test_parsing.cpp` 里逐字重复的 `newSubject()` SQL 抽取为共享 inline helper `testsupport::insertSubjectRaw()`；需要业务校验的场景仍走 `SubjectService`，不共用该 helper。

### 3.2 语义相近但保留的用例（不删覆盖）

| 近似用例 | 差异 | 决策 |
|---|---|---|
| `test_database::duplicateNameRejected` / `test_subjects::duplicateNameRejected` / `test_knowledge::duplicateNameRejected` | Repository 唯一约束 / Service 业务规则 / 知识点命名 | 三层不同，保留 |
| `test_nlp::confirmedKnowledgeIsNotOverwritten` / `test_knowledge::confirmProtectsFromAlgorithmRerun` | 端到端 UseCase 跳过 / Repository upsert 保护 | 入口不同，保留 |
| `test_acquisition::emptyBodyIsNotSuccess` / `test_parsing::emptyBodyFailsAndKeepsRawStatus` | 采集不落空正文 / 解析不改状态 | 批次不同，保留 |
| `restartPersistsData` / `survivesRestart` / `candidatesSurviveRestart` / `treeSurvivesRestart` | 主题 / 主题服务 / 候选 / 知识树，各自独立库状态 | 实体不同，保留 |
| `test_ui::navigationSwitchesPages` / `allNavButtonsNavigable` | 页面切换结果 / 9 个按钮互斥选中 | 断言不同，保留 |

结论：没有重复测试源文件；真实重复只有 fixture 插入 SQL，已提取共享 helper。文档层面的重复计数已统一到 `TEST_AUTOMATION.md`。

---

## 4. 分层策略

沿用 `docs/ACCEPTANCE_TESTS.md` §1，不另立层级。

| 层 | 落地方式 | 当前状态 |
|---|---|---|
| L1 单元 | Qt Test：纯算法、规则、校验 | 已建立（`kf_smoke`、`kf_nlp` 等部分） |
| L2 集成 | `QTemporaryDir` 隔离 DB、本地 `QTcpServer` fixture | 已建立（database / acquisition / parsing / knowledge） |
| L3 UI | Qt Test 驱动真实 Widget | 部分（ui / subjects / knowledge） |
| L4 E2E | 真实业务链 + DB/日志双重断言 | 未建立（A09–A12 未实现） |
| L5 真机 | 安装包、DPI、对话框、退出清理 | 未建立 |
| L6 性能稳定安全 | 可重复数据集 + 计时/内存 + 注入 | 未建立 |

确定性纪律（强制）：

1. 测试库用 `QTemporaryDir`，禁真实用户目录。
2. 网络用本地 `QTcpServer` fixture，禁真实外网作为 CI 必要条件。
3. 用例间不得共享可变状态；每个用例自建数据（G-ENG-01/02 待修）。
4. 时间相关测试注入可控 Clock；随机算法固定 seed。
5. 数据可重复生成，用例清理自己的临时文件。
6. 失败给出可定位日志；禁止 catch 后忽略、跳过关键测试、改预期掩盖缺陷。
7. 新增用例必须进 CTest，或在执行手册中注明独立运行方式。

异常注入范围：网络（状态码、超时、取消、超大响应、非法编码、重定向）、数据（损坏 DB、缺列、未来版本、外键违规、Unicode/长文本）、流程（退出时后台任务、重复点击、中断恢复）。注入点必须可配置、可复现。

---

## 5. 覆盖矩阵（模块 × 分层）

符号：`✅` 已覆盖；`◐` 部分覆盖；`⬜` 待补测；`⛔` 待实现；`N/A` 不适用；`👤` 人工验证。未实现功能不计入通过率。P0 = 发布阻断。

| # | 模块 | 实现状态 | L1 | L2 | L3 | L4 | L5 | L6 | 风险 |
|---|---|---|---|---|---|---|---|---|---|
| 1 | 启动关闭与基础环境 | 真实启动路径，无退出清理 | ◐ | ⬜ | ⬜ | ⬜ | 👤 | ⬜ | P1 |
| 2 | 数据库一致性 | v1→v4 逐级事务迁移，14 表（FIX-01 引入 v5） | ✅ | ✅ | — | ⬜ | 👤 | ⬜ | P0 |
| 3 | 主题管理 | Service + Page + Dialog 真实 CRUD | ✅ | ✅ | ◐ | ⬜ | 👤 | ⬜ | P1 |
| 4 | 网络采集 | E04 已接入「网络采集」页（维基搜索预览/勾选抓取/直接 URL 单页；v0.0.2 已随安装包发布） | ✅ | ✅ | ✅ | ⬜ | 👤 | ⬜ | P1 |
| 5 | 网页解析 | 管线已实现；E04 网络采集页与 D02 资料导入页均调用解析（无独立解析视图） | ✅ | ✅ | ◐ | ⬜ | 👤 | ⬜ | P1 |
| 6 | NLP 提取 | 8 个算法类 + UseCase | ✅ | ✅ | — | ⬜ | 👤 | ⬜ | P1 |
| 7 | 知识点与知识树 | Repository/Service/Page 已实现 | ✅ | ✅ | ◐ | ⬜ | 👤 | ⬜ | P0 |
| 8 | 去重分类关系图 | B01–B04 已实现（去重/相似度/人工合并、类别建议、关系抽取、依赖图与 DAG 页）；B05–B09 已实现（估时/复习/掌握度/自适应/组卷） | ✅ | ✅ | ◐ | ⬜ | 👤 | ⬜ | P2 |
| 9 | 学习计划 | A09 + B05 估时 + B08 自适应重排已实现（UI 仍为占位页，属 B10） | ✅ | ✅ | ⬜ | ✅ | 👤 | ⬜ | P1 |
| 10 | 每日学习 | A10 已实现（UI 仍为占位页）；B12 未开始 | ✅ | ✅ | ⬜ | ✅ | 👤 | ⬜ | P1 |
| 11 | 题库测试 | A11 + B09 组卷（专项/章节/综合/错题强化 + 覆盖与缺口）**已接入真实界面** | ✅ | ✅ | ⬜ | ✅ | 👤 | ⬜ | P1 |
| 12 | 错题复习掌握度 | A12 / B06 SM-2 / B07 掌握度 / B09 错题强化组卷已实现（界面属 B10） | ✅ | ✅ | ◐ | ✅ | 👤 | ⬜ | P1 |
| 13 | Adaptive Pacing | B12 未开始，算法文档先行 | ⛔ | ⛔ | ⛔ | ⛔ | ⛔ | ⛔ | P2 |
| 14 | LLM 可选增强 | 无实现 | N/A | N/A | N/A | N/A | N/A | N/A | P3 |
| 15 | 统计报告 | A12 已实现（错题本/摘要）；B10 可视化 / C06 导出未开始 | ✅ | ✅ | ⬜ | ✅ | 👤 | ⬜ | P2 |
| 16 | 文件导入 | C01–C03 未开始 | ⛔ | ⛔ | ⛔ | ⛔ | ⛔ | ⛔ | P2 |
| 17 | 多主题隔离 | 按 subject_id 隔离；跨主题引用未实现 | ✅ | ◐ | ⬜ | ⛔ | 👤 | ⬜ | P1 |
| 18 | 备份恢复升级 | C07 未开始；迁移已测 | ⛔ | ◐ | ⛔ | ⛔ | ⛔ | ⛔ | P1 |
| 19 | 双平台 | CI 三车道编译+CTest | — | ✅ | — | — | 👤 | — | P0 |
| 20 | 性能稳定性 | 无基线 | ⬜ | ⬜ | ⬜ | ⬜ | 👤 | ⬜ | P1 |
| 21 | 安全隐私 | 参数绑定/UA/无明文 Key；无专项测试 | ⬜ | ◐ | ⬜ | ⬜ | 👤 | ⬜ | P1 |
| E2E | 10 条用户旅程 | A09–A12 已实现，`kf_integration` 建立 5 个自动化闭环用例（完整学习闭环 / 重启恢复 / 并发防重），其余旅程按用例库登记 | — | — | — | ◐ 5 / ⛔ 5 / N/A 1 | 👤 | — | P0 |

平台维度：`macos-15-intel (x64)` 与 `windows-latest (x64)` 是阻断门禁；`macos-latest (arm64)` 按 D30 非阻断，结果如实标注，不计入阻断通过率。CI 编译+CTest 不等于真机 UI 通过。

覆盖统计口径见 `docs/TEST_AUTOMATION.md` §2；本计划不维护第二份计数。

---

## 6. 测试文件与数据规范

用例编号与状态见 `docs/FINAL_ACCEPTANCE_TEST_CASES.md`（`<模块>-<三位序号>`，E2E 用 `E2E-00x`）。待实现用例只登记，不写通过、不进入通过率。

测试数据原则：

1. 可重复生成；同一提交 + 同一数据版本 = 同一预期。
2. 测试库用 `QTemporaryDir`，网络用本地 fixture；数据与断言分离，禁止为通过而改预期。
3. 数据版本与用例编号绑定；真实语料优先于手写短句。
4. fixture 只模拟输入与环境，不模拟「功能已成功」。

目标目录结构（T3–T5 建立，当前尚未落盘，不虚构）：

```
tests/data/
├── db/          # schema_v1/v2/v3.sqlite + manifest.json（真实旧版库，不用 DROP COLUMN 模拟）
├── http/        # 200/404/GB18030/畸形 JSON/超大响应/自签 TLS fixture
├── html/        # 正文、噪声、多级标题、表格、畸形嵌套 + expected.json
├── corpus/      # 7 类语料 + labels.jsonl（doc_id/term/span/is_knowledge_point/confidence）
├── performance/ # generate_dataset.py --seed 20261212 固定生成
└── clock/       # fixed_timeline.json，注入时间而非读当前时间
```

偏移统一按 UTF-16 索引（与 `QString` 一致），代理对需标注长度。NLP 指标：`Precision=TP/(TP+FP)`、`Recall=TP/(TP+FN)`、`F1=2PR/(P+R)`；按「术语 + 证据跨度」匹配，跨度重叠 ≥80% 记 TP。算法名/版本/参数/数据版本随结果落盘，指标不达标如实报告。

---

## 7. 执行手册

### 7.1 本地门禁（唯一入口）

```bash
cd /path/to/KnowledgeFlow
bash scripts/run_tests.sh
QT_DIR="$HOME/Qt/6.9.3/macos" BUILD_DIR=build-release bash scripts/run_tests.sh
cat build/test-results/summary.md
```

门禁步骤：CMake configure（显式 `CMAKE_PREFIX_PATH`）→ Ninja build → 0-warning 硬检查 → CTest（`--output-junit`）→ 报告落盘。**`BUILD_DIR` 必须在仓库根目录内**；脚本对仓库外目录直接拒绝（G-ENG-04 契约），不再产出误导性的 AUTOMOC 相对路径编译错误。退出码非 0 禁止打包、发版、合入。

单套件/单用例调试（不能替代全量门禁）：

```bash
ctest --test-dir build -R '^kf_knowledge$' --output-on-failure
./build/kf_knowledge_tests mergeIntoDescendantRejected
```

### 7.2 CI

触发：任意分支 push、PR、`workflow_dispatch`、`v*` tag（发版）。三车道执行同一脚本，上传 `test-results-<os>-<arch>` artifact 与安装包 artifact。

| 车道 | runner | 门禁 |
|---|---|---|
| macOS x64 | `macos-15-intel` | 阻断 |
| macOS arm64 | `macos-latest` | 非阻断（D30） |
| Windows x64 | `windows-latest` | 阻断；MSVC 需 `ilammy/msvc-dev-cmd` + `CC=cl CXX=cl` |

### 7.3 Windows 本地预检（可选，非门禁）

```bash
export PATH=/c/msys64/ucrt64/bin:$PATH   # 否则误加载其它 Qt DLL 报 0xc0000139
cmake -S . -B build-win -G Ninja -DCMAKE_PREFIX_PATH=/c/msys64/ucrt64
cmake --build build-win --parallel
ctest --test-dir build-win --output-on-failure --timeout 180
```

MSYS2 Qt 6.9.1 与基线 6.9.3 的差异必须如实记录。`build-win` 仍须在仓库根目录下。

### 7.4 真机验收（T7，人工 + 脚本）

- Windows：解压 portable zip 到含中文/空格的路径 → 启动 → 建主题 → 知识树确认候选 → 退出 → 重启验证数据；DPI 100/125/150/200%、多显示器、文件对话框、退出清理。
- macOS：DMG → Gatekeeper（ad-hoc 签名）→ 应用目录运行 → 主要流程 → 退出 → 重启验证；最低 14.0、Intel/Apple Silicon、Retina、深色模式、文件/数据目录权限。
- 记录 OS、硬件、截图、DB 路径、日志、失败项。未实测项写「未验证」，不得写「通过」。
- 外网 Wikipedia 冒烟仅人工做，不进门禁、不作为 CI 依赖；不得绕过 robots/登录墙/付费墙/验证码。

### 7.5 执行节奏与失败处理

每次 push / PR / 手动触发跑全量门禁；大修改后先本地全量门禁，再 push 让 CI 三车道复验；发布前执行 T8 完整验收。失败后修复 → **全量重跑**（禁止 `--rerun-failed` 掩盖）→ 在 `PROJECT_PLAN.md` 记录原因/影响/验证结果。

---

## 8. 发布标准（全部满足才允许写「达到发布条件」）

| 门禁 | 通过条件 |
|---|---|
| 缺陷 | P0 = 0，P1 = 0；P2/P3 已评估并记录是否阻断 |
| 编译告警 | 0（含 MSVC `warning Cxxxx`） |
| 自动化测试 | 失败 0；被跳过的关键测试 0 |
| 核心业务路径 | 10 条 E2E 中适用的 9 条全部有验收用例并通过 |
| 数据迁移 | v1→v2→v3 全路径通过，含失败回滚与旧数据完整性 |
| 关键算法 | 边界与确定性通过；有真语料评估指标，不达标如实报告 |
| 平台 | Windows x64、macOS x64 阻断门禁全绿；arm64 如实标注；真机 UI 完成 |
| 未实现功能 | 明确标注，不计入通过率 |
| 证据 | 每项结论附 commit / 命令 / 日志 / 平台 |

代码覆盖率不设统一百分比门槛；未接入就写「未接入」。

---

## 9. 缺口登记册（去重后唯一版本）

状态说明：本轮关闭 G-ENG-04（脚本契约）与 G-PLT-05（CI 已回填）；其余保持开放。

### 9.1 测试工程自身（G-ENG）

| 编号 | 缺口 | 证据 | 级别 | 状态 |
|---|---|---|---|---|
| G-ENG-01 | `test_subjects` 用共享 `m_id` 形成顺序依赖 | `test_subjects.cpp:41,72,81,145` | P1 | 开放（T3） |
| G-ENG-02 | `treeSurvivesRestart` 改共享连接，后续用例依赖 | `test_knowledge.cpp:398-429` | P1 | 开放（T3） |
| G-ENG-03 | 多套件默认连接名可能冲突 | `Database::close()` 会 removeDatabase | P2 | 开放（T3） |
| G-ENG-04 | 仓库外构建目录 AUTOMOC 相对 include 失败 | 实测 `/tmp/kf-audit-ac9b57d` 失败、仓库内 `build/` 成功 | P1 | **已用契约关闭**：`run_tests.sh` 拒绝仓库外 BUILD_DIR |
| G-ENG-05 | JUnit 只到套件级，无用例级明细 | `ctest.xml` 仅 8 个 testcase | P2 | 开放（T3） |
| G-ENG-06 | fixture 全内联，无统一 `tests/data/` | `src/tests/*.cpp` | P2 | 开放（T4） |
| G-ENG-07 | 无可控 Clock / 固定随机种子 | 无注入接口；限流测试 interval=0 | P1 | 开放（T5） |
| G-ENG-08 | `main.cpp:28` 函数内 `static Database` | 生命周期跨 QApplication 析构 | P3 | 观察项（T6） |

### 9.2 功能未实现（G-FUN）

| 编号 | 缺口 | 级别 | 阶段 |
|---|---|---|---|
| G-FUN-01 | 计划/学习/测试/错题主链路**已接入真实界面**（阶段一/二页面 + D01–D04），旅程级 UI 自动化仍缺（**原 UI 缺口已关闭**） | P1 | T4 |
| G-FUN-02 | 采集与解析无 UI 入口（**已关闭**：E04 接入「网络采集」页；仍限维基百科公开 API / 直接 URL 单页 / 主线程同步，见 `docs/KNOWN_LIMITATIONS.md` §4） | P1 | T4 |
| G-FUN-03 | 阶段二算法 B00–B12 已全部实现并验收（**已关闭**） | P2 | T5 |
| G-FUN-04 | 阶段三 C00–C10 已全部实现并验收（v1.0.0 已发布），界面已在 D01–D04 接入；仅 C08 同步无服务端（**原实现缺口已关闭，同步服务端待单独决策**） | P2 | T6 |
| G-FUN-05 | LLM 无实现（仅错误码） | P3 | N/A，不为测试引入功能 |

### 9.3 已实现功能的覆盖缺口（G-COV）

| 编号 | 模块 | 未覆盖点 | 级别 | 阶段 |
|---|---|---|---|---|
| G-COV-01 | 启动关闭 | 首次/连续/重复启动、异常退出、目录权限、配置损坏、DB 占用/损坏、退出时任务 | P1 | T3/T7 |
| G-COV-02 | 数据库 | 迁移中断/回滚、并发、大数据量、Unicode、DB 损坏恢复、删除主题全关联表 | P0 | T5 |
| G-COV-03 | 主题管理 | 特殊字符、重复点击、删除确认取消、归档恢复、多主题隔离 | P1 | T3 |
| G-COV-04 | 采集 | 更多状态码、错误 JSON、超大响应、重定向循环、TLS/DNS、退出取消、robots/UA | P1 | T5 |
| G-COV-05 | 解析 | 多级标题、嵌套列表、表格、Emoji、非法嵌套、极长正文、哈希稳定性 | P1 | T3 |
| G-COV-06 | NLP | 真语料 P/R/F1、数值边界、跨进程确定性、词典缺失、噪声网页 | P1 | T5 |
| G-COV-07 | 知识树 | 大量节点、无来源、多来源证据、合并后引用、归档保护 | P0 | T5 |
| G-COV-08 | 多主题隔离 | 切换、同名、跨主题引用/合并/删除 | P1 | T4 |
| G-COV-09 | 安全隐私 | 日志脱敏、HTML 注入、路径穿越、SQL 注入、临时文件清理 | P1 | T6 |

### 9.4 平台与证据（G-PLT）

| 编号 | 缺口 | 级别 | 状态 |
|---|---|---|---|
| G-PLT-01 | Windows 真机 UI/DPI/对话框/退出清理未验证（D1 归 A13） | P0 | 开放 |
| G-PLT-02 | macOS 14.0 最低版本未实测 | P1 | 开放 |
| G-PLT-03 | arm64 CI 非阻断车道 | P1 | 开放（如实标注） |
| G-PLT-04 | 性能/稳定性基线不存在 | P1 | 开放 |
| G-PLT-05 | C4003 修复后 CI 结果未回填 | P0 | **已关闭**：run `48955020537` 三车道全 success |
| G-PLT-06 | 本地/CI 用例级结果未汇总 | P2 | 开放 |

处理纪律：先修 G-ENG-01/02/03/05/07 再扩用例；G-FUN-* 由产品批次解决；每个缺口关闭必须回填用例编号、命令、日志路径、提交号、平台。

---

## 10. 实施进度（T0–T10）

| 阶段 | 目标 | 产出 | 状态 |
|---|---|---|---|
| T0 | 完整仓库审计 | 审计结论 + 缺口登记 | ✅ 完成 |
| T1 | 覆盖矩阵与风险分级 | §5 矩阵 + §9 缺口 | ✅ 完成（已并入本文件） |
| T2 | 测试文档 | 本计划 + 用例库 + 数据规范 + 执行手册 + 报告模板 | ✅ 完成（去重合并） |
| T3 | 补齐已实现功能自动化测试 | 顺序依赖修复、边界用例、用例级报告 | 🟡 进行中：15 套件 / 163 项；G-ENG-01/02/03/05 仍开放；FIX-01~FIX-05 每批补回归用例 |
| T4 | E2E 框架与用户旅程 | E2E-001～010 框架 | 🟡 部分完成：`kf_integration` 5 用例（A13 验收），10 条旅程按用例库逐条登记 |
| T5 | 异常注入与一致性 | 迁移中断、DB 损坏、算法评估集 | 🟡 部分完成：采集注入（状态码/超时/取消/重试/超大响应）已覆盖；迁移 v1→v4 路径已测；DB 损坏/迁移中断注入未做 |
| T6 | 性能、稳定性、安全 | 数据集、基线、注入测试 | ⬜ 待开始 |
| T7 | 双平台矩阵 | 真机执行记录 | ⬜ 待开始 |
| T8 | 发布前完整验收门禁 | 全部门禁证据 | ⬜ 待开始 |
| T9 | 全量执行与回归 | 缺陷清零 + 回归日志 | ⬜ 待开始 |
| T10 | 最终验收报告 | `docs/FINAL_ACCEPTANCE_REPORT.md` | ⬜ 待开始 |

---

## 11. 最终报告模板（T10 使用）

> 每项结论必须附真实证据（提交号 / 命令 / 日志路径 / 平台 / 时间）。无证据写「未执行」或「未验证」，禁止写「通过」。

- **报告头**：报告版本、测试版本/Commit、日期、执行人、依据计划/用例库。
- **环境与构建**：OS/硬件、编译器、Qt 路径版本、CMake/生成器、SQLite 版本、构建命令与结果、告警数。
- **执行汇总**：模块数、用例总数、通过/失败/阻塞/未执行/跳过/待实现数、覆盖率口径。
- **缺陷清单**：编号、级别、模块、标题、复现步骤、根因、状态、修复提交、回归证据、是否阻断。
- **分模块结果**：按 §5 的 21 个模块填 ✅/◐/⬜/⛔/N/A 与证据。
- **E2E-001～010**：前置、数据、操作、预期 vs 实际、DB/日志验证、自动化方式、平台、结论。
- **平台验收**：三个 CI 车道编译/CTest + 真机 UI/DPI/对话框/退出/安装包。
- **专项**：数据库完整性、算法评估、性能稳定性、安全隐私。
- **未完成与风险**：原因、影响、建议、是否阻断。
- **发布结论**：逐条勾 §8 门禁；□ 达到发布条件　□ 未达到（原因：____）；测试负责人 / 项目负责人签字与日期。

---

## 12. 维护规则

- 新增批次验收后，只更新对应模块行与证据链接，不整体重写矩阵。
- 任何 ✅ 必须附当前提交的实际命令与日志路径；引用旧提交证据必须标注提交号。
- 未实现功能从 ⛔ 改为 ✅ 的前提：真实代码落地 + 用例进入 CTest（或注明独立执行方式）+ 实测通过。
- 运行事实只在 `TEST_AUTOMATION.md` 与 `build/test-results/` 维护；本计划不复述第二份计数。
- 用例编号与状态只在 `FINAL_ACCEPTANCE_TEST_CASES.md` 维护；缺口状态只在本文件 §9 维护。
