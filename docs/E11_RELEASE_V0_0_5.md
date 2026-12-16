# 发布 v0.0.5（E11 智能知识发现与知识体系构建引擎）

> 批次：E11-A ~ E11-J 合并发版（阶段五「体验收口」）。
> 触发：用户授权「直接做完，然后发包发版」——完成 E11 剩余批次后统一发布 v0.0.5。
> 版本：**0.0.4 → 0.0.5**（`CMakeLists.txt` / `README.md` / `docs/USER_GUIDE.md` / tag `v0.0.5` 一致）。

## 1. 本版变更（v0.0.4 → v0.0.5）

**新增 E11 智能知识发现与知识体系构建引擎（E11-A ~ E11-J），schema 自动迁移 v19 → v22**（旧数据目录可直接沿用）：

- **基础设施与领域模型（E11-A）**：`Domain/Discovery.h`、`DiscoveryRepository`、5 张发现表（`discovery_tasks` / `discovery_nodes` / `discovery_queries` / `discovery_results` / `discovery_runs`）+ 10 索引；Provider 元数据/能力/健康检查接口；备份核心表 14 → 19。
- **主题理解与关键词计划（E11-B）**：通用 12 维度模板 + 8 个领域包（C++ / Python / 数据结构 / 操作系统 / 机器学习 / Qt / 神经网络 / 数据库）数据驱动（内置 Qt 资源，可由用户文件覆盖/扩展）；关键词携带来源、原因、推荐查询、知识类型、优先级与验证状态；`QueryPlanner` 多维度查询规划与来源均衡。
- **多来源检索（E11-C）**：维基百科 + StackExchange / arXiv / Crossref / GitHub / 官方文档目录（7 来源 47 条目）；Brave 仅配置 `KF_BRAVE_API_KEY` 时注册；每来源限流、429/5xx 有界重试、robots 合规缓存、单源失败隔离；无任何 Key 也可用（不抓 DuckDuckGo HTML）。
- **结果融合与内容分析（E11-D）**：URL 规范化、标题归一与同义、SHA-256 内容哈希、相似度判重、多来源证据合并、`<a href>` 链接抽取、结果采集状态机与事务批量落库。
- **递归知识发现引擎（E11-E）**：根节点入队 → BFS + 优先级 → 搜索融合 → 抓取 → 候选知识提取（模板标题过滤/标题层级/内链/加粗）→ 子节点幂等入队 → 候选知识点与证据；深度/节点/页面/查询/运行时间/staleRounds 停止条件；暂停/取消/检查点续跑/单节点重新扩展。
- **知识分类、关系推理与树构建（E11-F）**：候选树父子与用户确认/手调节点保护；规则估计难度/重要性/时长；关系推理器输出 `is_a/implements/uses/extends` + 旧六类（别名兼容），仅 `pending` + 证据、不自动确认；schema v19 → **v21** 仅追加 `knowledge_sources.origin_type` / `knowledge_points.content_origin`。
- **估计覆盖度与知识缺口（E11-G）**：9 维度规则评分（0–100，权重可配）与缺口类型（零覆盖/低覆盖/空内容/缺前置/来源单一）；缺口可转为扩展任务；schema v21 → **v22** 新增 `coverage_assessments`；`BackupService` 核心表 19 → 20；统一称「估计覆盖度」，不作完整覆盖/全网/穷尽承诺。
- **可选 LLM 增强与无 AI 降级（E11-H）**：OpenAI 兼容 `/chat/completions` 客户端，**默认关闭**、仅环境变量配置（`KF_LLM_ENABLED` 等，Key 只进请求头不入日志/错误）；输出 schema/节点 id/关系类型/sourceIds/URL 校验；任何失败回落规则路径，主流程不依赖 LLM。
- **异步发现任务（E11-I）**：`KnowledgeDiscoveryJob`（QtConcurrent 工作线程 + 主线程 Mailbox 轮询，`progress` 先于 `finished` 且全部主线程发出）；暂停/继续/取消；析构 3 秒有界等待；工作线程 SQLite 连接回收；检查点续跑新建 run。
- **知识发现界面与离线基准（E11-J）**：「网络采集」页新增五区（主题配置 / 关键词计划 / 进度 / 知识树预览 / 覆盖度；外层可滚动，旧 E04/E08/E10 控件与操作保留）；`DiscoveryRuntime` 装配真实来源回调；发现结束自动聚焦「知识体系」页，最终候选仍为「候选」需人工确认；新增离线基准 `kf_discovery_benchmark`。
- **回归测试**：新增 E11 套件 `kf_discovery_repo` / `understanding` / `sources` / `engine` / `relations` / `coverage` / `llm` / `async` / `ui` / `benchmark`，全量 43 套件 616 项 → **53 套件 752 项**；每批 4/4（E11-A 3/3）变异测试被捕获；本地全量门禁 **53/53 套件通过、0 warning**。

## 2. 本地门禁与离线基准

- 本地门禁：`QT_DIR=/c/msys64/ucrt64 BUILD_DIR=build-e11d bash scripts/run_tests.sh` → **53/53 套件通过、0 warning、752 项用例**（`warnings.txt` 0 字节，2026-12-16）。
- 本地 DMG：**未在本机产出**——当前开发机为 Windows / MinGW 环境，缺少 macOS 专有的 `hdiutil` / `macdeployqt`；按诚实口径不虚报本地产物，安装包以 §4 的 CI 三车道产物为准。
- 离线基准（`docs/E11_BENCHMARK_RESULTS.md`）：8 主题（C++ / 数据结构 / 数据库 / 操作系统 / 计算机网络 / 机器学习 / 前端开发 / 线性代数）召回/精确/父子/证据覆盖率均 100.0%、重复率 0.0%；C++ 关系分类准确率 87.5%（7/8）；全部达到阈值（召回 ≥90%、精确 ≥85%、父子 ≥90%、重复 ≤5%、证据 ≥90%、关系分类 ≥75%）。该基准为可复现合成 fixture，仅验证算法管线，不代表真实网页发现质量；离线运行、不访问外网。
- bundle 版本：`CMakeLists.txt` 已设为 `0.0.5`，CI 打包脚本读取该值命名产物（`KnowledgeFlow-0.0.5-*`）。

## 3. 升级说明与数据兼容

- 数据库 schema 由 v19 自动升级到 **v22**（只追加表/列，不删除旧数据；迁移失败事务回滚）；备份核心表 20 张（新增 5 张发现表 + `coverage_assessments`）。
- 旧的采集/细化/展开/知识体系/学习流程保持原行为；旧数据目录可直接沿用，建议升级前在「设置」页做一次备份。
- 发现结果一律为「候选」，不会自动确认；用户已确认/手调节点/内容/父级受保护。
- 无 Key 时可用维基百科 + 免 Key 来源；需 Key 来源（Brave / GitHub Token / Crossref mailto）与 LLM 仅通过环境变量启用，默认关闭。
- 界面说明：知识发现位于「网络采集」页内（不新增导航页），页面纵向滚动；不列出历史发现任务、不提供按任务续跑入口；离线基准不代表真实网页质量。

## 4. CI 与 GitHub Release

- commit：`61ac400`（tag `v0.0.5` 指向 `61ac400`；版本号与发布说明在 `ec617ef`，发版前 CI 修复在 `c1fe0ab` / `61ac400`）
- tag：`v0.0.5`
- tag run：`49812374372`（2026-12-16T13:51:31Z ~ 14:02:33Z）三车道 + release job 全部 **success**（macOS arm64 13:51:34Z ~ 13:58:33Z；Windows x64 13:51:34Z ~ 14:00:46Z；macOS Intel x64 13:51:35Z ~ 14:02:03Z；release 14:02:06Z ~ 14:02:32Z）
- main run：`49809730914`（head `61ac400`，2026-12-16T13:37:59Z ~ 13:50:07Z）三车道 success、release skipped
- [Release v0.0.5](https://github.com/GT-l/KnowledgeFlow/releases/tag/v0.0.5)（2026-12-16T14:02:29Z 发布）资产：

| 资产 | 字节数 |
| --- | ---: |
| `KnowledgeFlow-0.0.5-macOS-arm64.dmg` | 28,964,771 |
| `KnowledgeFlow-0.0.5-macOS-x64.dmg` | 29,074,599 |
| `KnowledgeFlow-0.0.5-Windows-x64.zip` | 40,320,522 |

- 发版前 CI 失败与修复（如实记录）：
  1. **macOS 两车道门禁失败**（runs `49795774723` / `49798607420`）：`AcquisitionPage` 外层改为 `QScrollArea` 后，`kf_acquisition_ui` 旧用例在 macOS QPA 命中测试下点击滚动区外控件无效（Windows 走 widget 直接发事件才通过）；`c1fe0ab` 新增 `clickControl()`（`ensureWidgetVisible` + `processEvents` + `qWait` 后点击），同时去掉基准测试未使用计数变量、放宽发现界面测试超时；run `49804430112` 中 macOS Intel x64 车道转为 success。
  2. **Windows 车道 `kf_discovery_async` 竞态失败**（run `49804430112`）：取消用例用 `QTimer::singleShot(30, …cancel())`，慢 runner 上取消早于首个搜索结果落库；`61ac400` 改为在首次抓取回调中 `QMetaObject::invokeMethod(..., Qt::QueuedConnection)` 排队到主线程取消，并放宽事件循环 tick 断言与析构连接检测超时。
  3. **CI 自诊断**：`ec617ef` 在 `Full regression gate` 后新增 `Report gate failure details` 步骤（门禁失败时把 `warnings.txt` / `ctest.log` / `build.log` 关键行输出为 Actions 注解），`61ac400` 修正其 `emit` 函数退出码。

## 5. 下载与验证

- macOS：打开 `KnowledgeFlow-0.0.5-macOS-{arm64,x64}.dmg` → 拖入「应用程序」→ 从启动台运行（不要直接从 DMG 运行）。未签名 / 未公证，首次打开请**右键 → 打开**。
- Windows x64：解压 `KnowledgeFlow-0.0.5-Windows-x64.zip` 到可写目录 → 运行 `KnowledgeFlow.exe`（便携版；保留同目录 `platforms/`、`sqldrivers/` 等插件目录）。
- 验证知识发现：左侧「网络采集」→ 向下滚动到「知识发现」→ 选择主题、输入根主题（如 `C++`）→ 点「分析主题」查看领域识别与关键词计划 → 点「开始发现」（后台进度，可暂停/继续/取消）→ 完成后「知识树预览」出现节点，可查看详情/证据/关系、重新扩展/合并/改父级 → 点「评估覆盖度」查看估计分与缺口 → 切到「知识体系」页确认候选。
- 验证兼容：旧搜索/细化关键词/展开知识点/抓取网址流程仍可用；数据库自动迁移到 v22。

## 6. 已知限制

见 `docs/KNOWN_LIMITATIONS.md`、`docs/E11_KNOWLEDGE_DISCOVERY.md` §7、`docs/E11_J_INTEGRATION.md` §5。本版开放：知识发现界面位于「网络采集」页内且不列出历史任务；关键词「推荐查询」仅展示、不单独发查询；真实发现质量受来源可用性/限流/robots/页面结构影响（离线基准仅验证管线）；LLM 增强默认关闭且发现引擎当前不自动调用；导入/采集/备份仍主线程执行；同步无服务端；Windows 真机 UI 待人工验收；macOS 未签名未公证。
