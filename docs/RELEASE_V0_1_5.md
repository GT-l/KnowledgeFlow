# v0.1.5 发版说明（结构化知识卡与双工作台界面重构）

发布日期：2026-12-25。本版针对用户反馈「知识点只有一句半句的专业解释、不像完整知识体系，界面与流程需重新设计，清理无用文件」进行专项重构（基线 v0.1.4 之后远程 `main` 文档提交 `0628143`）。版本号从 0.1.4 升为 **0.1.5**。**无数据库 schema 迁移，沿用 v29。**

## 1. 更新总览

| 方向 | 改前问题 | v0.1.5 变更及验收依据 |
|---|---|---|
| 「一句半句」根因 | 非 LLM 候选抽取器把 `evidenceText` 直接写成关键词本身（上限 120 字），后续只能拿术语名硬凑一句简介；页面主标题还会被套娃成子节点 | `KnowledgeCandidateExtractor` 先用 `HtmlContentParser` 解析段落，命中后 `passageForKeyword` 截取所在标题段及相邻段落真实上下文（上限 900 字），过滤页面主标题 `cleanDoc.title` 套娃；新增 `extractorCapturesSectionBodyAsEvidence` 回归测试 |
| 知识点本体不完整 | 正文只是零散片段或一句话，缺命题、机制、反例、练习与自测 | 新增 `KnowledgeCard`（`src/Domain/KnowledgeCard.h/.cpp`，schema `kf.knowledge-card.v1`）与 `KnowledgeCardBuilder`（`src/Application/KnowledgeCardBuilder.h/.cpp`）：按定义、关键命题、为什么重要、核心机制/步骤、正例、反例与边界、常见误区、知识关系、分层练习、自测与答案、来源证据组织为 JSON 卡片存入 `content`；公开资料未覆盖的维度如实写入 `missingAspects` 不编造；`completeness()` 评估 0–10 维度完整度 |
| 课程与任务正文 | 课程生成仅用简介/证据模板，卡片结构在展示或保存时易丢失 | `ContentGenerationService` 由卡片字段驱动概念、目标、原理、步骤、示例、对比、误区、关系、练习、自测与小结章节，原理保留「资料依据与展开」原文块；`KnowledgeCardBuilder::fromPlainText` 支持 `【...】` 标记回读，兼容旧纯文本；首页预览、知识体系页、采集页、学习正文统一识别卡片；知识页未修改正文直接保存保留原 JSON（`knowledgePageSavePreservesStructuredCard` 测试锁定） |
| 首页流程与审阅 | 结果只给树与原文框，看不出体系结构与知识卡质量 | 首页改为「01 主题建模与检索 → 02 审阅知识体系 → 03 确认计划与学习」三步流程条；双栏工作台（左可筛选/展开的知识树 + 右知识卡预览）；「体系概览」统计一级模块数、知识条目数、结构化卡数、平均维度完整度与含示例条目数 |
| 知识体系页 | 详情偏表单、长文本堆叠，主题切换后样式不刷新 | 改为「知识目录树 + 常驻操作按钮栏 + 三 Tab（知识卡阅读 / 编辑与结构 / 来源证据）」；阅读器含定义高亮框、分节条目、完整度进度条与资料缺口提示；`changeEvent` 跟随系统浅/深色实时重绘 |
| 主窗口框架 | 页面位置感弱，进入今日学习路径深 | 新增 52px 顶栏（面包屑、`跟随系统 · 自动深浅色` 徽章、「进入今日学习 →」按钮）；沉浸式学习会话同时隐藏侧栏与顶栏；保留 6 主导航 + 9 高级工具二级区 + 独立设置的既有契约 |
| 本地数据清理与计时 | 根目录残留 24 个历史隔离构建目录；每日总结在 UTC+8 凌晨漏算当天完成课时 | 清理约 12.7 GB 历史构建产物；`LearningLoopRepository::countLessonsCompletedOnDate` 改为按本地时区日期比较课时 `completed_at` |

## 2. 升级说明

- 数据库 schema **无迁移**（沿用 v29）；旧库、旧课程、已确认/归档知识点照常读取，旧纯文本正文自动兼容显示。
- 已存在的旧候选只有名称/短简介的，会在再次发现或首页兜底整理时尝试补齐正文并构建知识卡；资料不足的维度以「资料诚实缺口」提示，不填充模板空话。
- AI 增强生成的微课（`model_generated`）正文与非占位简介继续受保护，不被规则回填覆盖。
- 无新增第三方依赖；科技风浅/深色主题继续自动跟随系统，可用环境变量 `KF_THEME=dark` 或 `KF_THEME=light` 手动固定。

## 3. 验收证据摘要

- 发版前本地全量门禁（Windows / Qt 6.9.1 / MSYS2 UCRT64 GCC / Ninja / Release）：`cd /k && QT_DIR=/c/msys64/ucrt64 BUILD_DIR=build-release-e12r bash /k/scripts/run_tests.sh` → **73/73 套件通过、0 warning**（Total 109.69s，UTC 2026-12-25T01:21:29Z；报告 `build-release-e12r/test-results/`）。
- 新增/更新测试：抽取上下文证据与卡片定义抽取（`extractorCapturesSectionBodyAsEvidence`）、知识卡未修改保存不覆盖 JSON 及主动修改正常保存（`knowledgePageSavePreservesStructuredCard`），并保持既有首页、导航折叠箭头与课程章节断言全部通过。
- 视觉核查：离屏渲染浅/深色首页与知识体系页截图（加载微软雅黑字体）人工检查，确认层级清晰、卡片分节可读、树名称不截断、进度条无重叠。

## 4. CI 与 GitHub Release

- 提交与标签：release 提交 `a737ac231e6a0a82895724fccbe15eec66acd49e`（基于 `origin/main` `0628143`），annotated tag `v0.1.5` 指向该提交；本地与远程 `main` 已推送（本机 git 走 `-c http.version=HTTP/1.1` 规避代理 502）。
- CI 运行：
  - `main` push run `51701140404`：completed / **success**。
  - tag `v0.1.5` run `51701157664`：Windows x64 / macOS x64 / macOS arm64 三条构建车道 + `release` job **全部 success**（未使用强制放行参数）。
- **GitHub Release v0.1.5 已发布**（release id `496808390`，`published_at` 2026-12-25T01:38:10Z，draft=false，prerelease=false）：
  - 地址：https://github.com/GT-l/KnowledgeFlow/releases/tag/v0.1.5
  - `KnowledgeFlow-0.1.5-macOS-arm64.dmg`：29,788,205 B，SHA-256 `35a0e8bd5e3aabfe2e058b95ddc677dc2d94f6f10f6dd41b59a7255c2eeb8262`（本次 arm64 产物已验证：编译 + 回归全通过）
  - `KnowledgeFlow-0.1.5-macOS-x64.dmg`：29,954,530 B，SHA-256 `a7659c3162d81451e22743f2d55a59768f3978d00cbbce99f59e83e51d312066`
  - `KnowledgeFlow-0.1.5-Windows-x64.zip`：40,990,902 B，SHA-256 `5eb55e6d9d7988bf3f8481689aaa5031108dce66cdb6b959c05601ee18ae101a`

## 5. 本地打包产物（Windows x64 便携包，用于本机验收）

- 文件：`dist/KnowledgeFlow-0.1.5-Windows-x64.zip`
- 大小：36,976,737 字节；SHA-256：`2e745a62ffa2470a854abcea6a092a5f940b15b3698ed8a563e2b6984d4f9ce8`
- 内容：46 个文件——`KnowledgeFlow.exe`（本轮 Release 新构建）、Qt 6.9.1 运行库（Core / Gui / Network / Sql / Widgets）、`platforms/qwindows.dll`、`sqldrivers/qsqlite.dll`（仅 SQLite 驱动）、`styles` / `imageformats` / `tls` / `networkinformation` / `generic` 插件与 MSYS2 UCRT64 运行库闭包；zip 根目录为 `KnowledgeFlow-0.1.5-Windows-x64/`，CRC 校验通过。
- 启动冒烟：`PATH` 限制为「包目录 + `C:\Windows\System32` + `C:\Windows`」、`APPDATA` 指向临时目录后启动 `KnowledgeFlow.exe`，8 秒后进程保持存活；日志显示 `KnowledgeFlow starting` 与 `opened ... knowledgeflow.db (schemaVersion=29)`，无 Qt 平台插件错误。
- 使用：解压到可写目录 → 双击 `KnowledgeFlow.exe`；请保留同目录 DLL 与插件子目录，勿单独拷贝 exe。

## 6. 已知限制

- 无 LLM 时的规则抽取质量取决于抓取到的公开网页资料本身：资料页面未讲解到的维度只会如实标缺口，不会凭空补全专业细节。
- 真实大模型教学内容质量本机未实测（无 Key，仅离线规则链路与既有 Mock 协议测试覆盖）。
- macOS 包未签名未公证，首次打开需右键 → 打开；其余与 `docs/KNOWN_LIMITATIONS.md` 一致。

## 7. 主要修改文件

- 领域与应用层（新增）：`src/Domain/KnowledgeCard.h/.cpp`、`src/Application/KnowledgeCardBuilder.h/.cpp`
- 应用与基础设施（修改）：`src/Application/KnowledgeCandidateExtractor.h/.cpp`、`KnowledgeDiscoveryEngine.cpp`、`ContentGenerationService.cpp`、`LearningContentService.cpp`、`src/Infrastructure/LearningLoopRepository.cpp`
- 表现层：`src/Presentation/MainWindow.h/.cpp`、`Theme.cpp`、`pages/HomePage.h/.cpp`、`pages/KnowledgePage.h/.cpp`、`pages/AcquisitionPage.cpp`
- 构建与测试：`CMakeLists.txt`、`src/tests/test_discovery_engine.cpp`、`src/tests/test_knowledge.cpp`
- 文档：`README.md`、`PROJECT_PLAN.md`、`docs/USER_GUIDE.md`、本文件
