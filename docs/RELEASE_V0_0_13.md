# v0.0.13 发版说明（微课级学习内容：分点讲解 / 示例 / 常见误区 / 自测 + 按需生成）

发布日期：2026-12-18。本版针对 v0.0.12 用户反馈「生成的任务还需要自己去找、去打开网址，仅仅是一堆介绍，根本学不到东西」；不涉及数据库 schema 变更（仍 v22，可直接沿用旧数据目录）。

## 1. 问题与根因

| 用户感受 | 根因 |
|---|---|
| 任务内容只是一堆介绍 | v0.0.12 的校对提示词把 `content` 限制为「1–3 句准确讲解，不超过 150 字」，只算简介，不是可学习的讲解；没有示例解析、误区与自测 |
| 还得自己打开网址找资料 | 只有抓到页面并校对过的节点有正文；由关键词生成的节点正文为空，学习内容回落到「来自公开资料的相关内容：《标题》：摘要」并把示例写成「打开来源资料《…》URL…，找到…」，把学习动作推回给用户 |
| 有些知识点打开任务还是空的 | 发现阶段 LLM 预算有限（免费模型逐页串行约 30–60 秒/页），不可能在几分钟内为几十个节点都写好正文，需要「用到时再生成」 |

## 2. 修复与改进

- **校对升级为「微课」输出**（`OpenAiCompatibleEnhancer::proofreadResource`）
  - 每页提炼 2–3 个知识点；`content` 要求 180–350 字分点讲解：是什么 / 为什么重要（解决什么问题）/ 核心原理或使用步骤（1. 2. 3.）；`example` 为完整示例并逐句解释；新增 `pitfalls`（常见误区）与 `selfCheck`（自测题 + 参考答案）。
  - 根主题总览使用独立导读提示词（是什么 / 包含哪些核心模块 / 建议学习顺序 + 示例 + 误区 + 自测）。
  - `ResourceKnowledgePoint` 增加 `pitfalls` / `selfCheck`，新增 `formatLessonContent` 统一拼装为保留多行分段的正文；`clippedLongText` 保留换行（旧实现把换行压成空格）。
  - 模型常把 `pitfalls` 返回为字符串数组、`selfCheck` 返回为 `{question, answer}` 对象；新增 `jsonTextValue` 宽松解析字符串 / 数组 / 对象，避免整段字段被静默丢弃。
  - 依据校验保留「原文依据必须来自页面」的约束，并支持模型略去括号补充的情况（最长公共子串 ≥ 8 字即视为有原文依据）；仍拒绝页面外 URL。
- **按需微课生成（打开任务即可学，不必打开网页）**
  - 新增 `LearningContentService::hasLessonContent / generateLesson`：节点正文为空、只有占位简介或仍是旧版一句话简介（`model_generated` 且 < 120 字）时，调用 LLM 生成 300–600 字微课（讲解 + 示例 + 常见误区 + 自测）并写回知识点。
  - 新增 `KnowledgeRepository::applyGeneratedLesson`：写入 `content`、`content_origin='model_generated'`，仅当原简介为空或占位时替换为模型给出的一句话定义；不覆盖用户自己填写的正文/简介。
  - 新增 `LessonGenerationJob`（QtConcurrent 后台线程 + 线程局部数据库连接回收）：今日任务页 / 学习计划页选中任务时若缺少实质正文，先显示「正在生成完整微课（讲解 / 示例 / 常见误区 / 自测）…」，后台完成后自动刷新为微课正文；结果写回本机，下次打开秒开。生成失败记录该节点并回落资料摘要，不反复重试。
  - `LearningContentPanel` 新增 `showGenerating` 进度态；`extractExample` 优先识别独立「示例：」小节并保留多行示例内容。
- **预算与超时**
  - 默认超时 60s → 90s（新提示词输出更长）。
  - LLM 模式发现预算收紧为最多 4 页 / 8 次查询 / 26 节点 / 120 秒，未在发现阶段校对的节点在打开任务时按需补齐。
- **测试**
  - `kf_discovery_llm`：新增 `generateLessonParsesStructuredLessonAndRejectsShallow`（数组 pitfalls、对象 selfCheck、过短与 URL 拒绝）、`generatedLessonIsStoredAndReused`；校对断言扩展到常见误区 / 自测；`max_tokens` 更新为 1800。
  - `kf_learning_content`：新增 `composeExtractsMultilineExampleSection`、`hasLessonContentMatchesLessonDepth`、`todayPageGeneratesLessonOnDemand`（本地 OpenAI 兼容 fixture 驱动今日页按需生成并验证写回）。
  - `kf_quick_discovery`：新增真实联网 `liveZhipuLessonQuality`；`liveZhipuDiscoveryProducesReadableKnowledge` 加强正文深度 / 结构 / 按需微课断言。

## 3. 主要变更文件

- 新增：`src/Application/LessonGenerationJob.{h,cpp}`、`docs/RELEASE_V0_0_13.md`。
- 修改：`src/Domain/Llm.h`、`src/Infrastructure/OpenAiCompatibleEnhancer.{h,cpp}`、`src/Infrastructure/LlmConfigStore.cpp`、`src/Infrastructure/KnowledgeRepository.{h,cpp}`、`src/Application/KnowledgeDiscoveryEngine.cpp`、`src/Application/LearningContentService.{h,cpp}`、`src/Presentation/pages/{HomePage,TodayPage,PlanPage}.{h,cpp}`、`src/Presentation/widgets/LearningContentPanel.{h,cpp}`、`src/tests/{test_discovery_llm,test_learning_content,test_quick_discovery}.cpp`、`CMakeLists.txt`。
- 文档：`README.md`、`docs/USER_GUIDE.md`、`PROJECT_PLAN.md`、本文件。

## 4. 验证

- 本地全量门禁：**55/55 套件通过、0 warning**。
- 真实智谱大模型联网验收（2026-12-18，`KF_LIVE_LLM_TEST=1`）：
  - `liveZhipuLessonQuality`（固定中文资料）：校对产出 2 条微课——`std::unique_ptr`（正文 282 字、示例 115 字、常见误区 78 字、自测 52 字）与 `RAII 原则`（正文 259 字、示例 198 字、常见误区 54 字、自测 55 字）；按需生成的 `RAII` 微课正文 399 字、示例 453 字、常见误区 132 字、自测 22 字。
  - `liveZhipuDiscoveryProducesReadableKnowledge`（主题「C++」端到端，耗时约 223 秒）：19 个节点中 **7 条带正文（373–802 字），全部含示例且含常见误区 / 自测**，无导航碎片标题；对无正文的根主题按需生成微课 **836 字**并写回。
- 首次打开无正文任务需等待 10–40 秒（免费模型速度约 30 token/秒）；生成后保存本机，后续即时显示。

## 5. CI 与 GitHub Release（回填）

- 发版提交：`7db4083`（release(v0.0.13)，含版本 0.0.12 → 0.0.13、微课级内容与按需生成、测试与发布说明）。
- 标签 `v0.0.13`（附注 tag，指向 `7db4083`）→ tag run `50259226454`（2026-12-18T08:42Z 创建，排队约 7 分钟后执行，08:55Z 完成）：**macOS arm64 / macOS Intel x64 / Windows x64 三车道全部 success，release job success**。
- main push run `50259196486`（head `7db4083`）：**success**。
- **Release v0.0.13**（2026-12-18T08:54:32Z 发布）仅 3 个安装包：
  - `KnowledgeFlow-0.0.13-macOS-arm64.dmg` — 29,324,719 字节
  - `KnowledgeFlow-0.0.13-macOS-x64.dmg` — 29,447,765 字节
  - `KnowledgeFlow-0.0.13-Windows-x64.zip` — 40,524,745 字节
- 产物验证：三车道均通过编译 + 0 warning + 全量回归门禁；Windows 包含 `platforms/qwindows.dll`、`sqldrivers/qsqlite.dll` 硬校验与启动冒烟；macOS 包含 `appicon.icns`。

## 6. 已知限制

- 免费模型（`glm-4-flash-250414`）有并发 / 频率限制，短时间连续请求可能返回 HTTP 429（错误码 1305），应用会自动重试并尝试备用模型；被限流时本次微课生成失败会回落资料摘要展示。
- 按需生成的微课以模型通用知识 + 已采集线索编写，适合入门学习；涉及版本 / 平台细节仍以官方文档为准。
- 发现阶段仍只校对抓到的网页正文（最多 3500 字），未访问页面外链接。
- API Key 只保存在本机 `%APPDATA%/KnowledgeFlow/data/llm.json`（macOS 为 `~/Library/Application Support/KnowledgeFlow/data/llm.json`），不会进入仓库、日志或安装包。
- macOS 安装包未签名 / 未公证（首次打开需右键 → 打开）；Windows 便携包以自动化冒烟与门禁为准。
