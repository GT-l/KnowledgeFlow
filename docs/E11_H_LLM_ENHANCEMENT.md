# E11-H 验收记录：可选 LLM 增强与无 AI 降级

> 日期：2026-12-16
> 代码基线：`6e91e64`（E11-G 提交后）；版本仍 **0.0.4**（E11 开发期保持，全部批次完成发版 v0.0.5）
> 依据：`docs/E11_MASTER_PLAN.md`（E11-H 行；D-E11-3、D-E11-6）
> 范围：**仅 E11-H**（`OpenAiCompatibleEnhancer` 真实 OpenAI 兼容客户端 + 环境变量配置默认关闭 + JSON/证据/URL 校验 + 模型回退/限流退避/超时 + 失败回落规则路径；无 schema 变更）
> 状态：**本地验收通过**（50/50 套件、0 warning、728 项用例、`build-e11d`；E11-H 4/4 变异测试被捕获；CI run `49789069501` Windows success、两 macOS 与 release 被后续 push 按 concurrency 取消，同代码由 run `49791112068` 三车道 success 复验）

---

## 1. 本批交付内容

| 交付 | 文件 | 说明 |
|---|---|---|
| OpenAI 兼容增强器 | `src/Infrastructure/OpenAiCompatibleEnhancer.{h,cpp}`（新增） | 实现 `ISemanticEnhancer` 全部 5 个接口：`enhanceTopic`/`suggestDimensions`/`suggestKeywords`/`summarize`/`suggestRelations`；`available()/name()=="openai-compatible"`；`fromEnvironment()` 与 `configFromEnvironment()`；环境变量配置默认关闭；POST `<baseUrl>/chat/completions`；Token/超时/429/1302/1305 分类处理；输出 schema/URL/证据锚点校验 |
| 增强器工厂 | `OpenAiCompatibleEnhancer.{h,cpp}` | `createSemanticEnhancerFromEnvironment(QString *noteOut = nullptr)`：启用且配置完整返回真实实现，否则返回 `NullSemanticEnhancer` 并给出不含 Key 的原因说明 |
| 构建 | `CMakeLists.txt`（修改） | `kf_core` 增 `OpenAiCompatibleEnhancer.{h,cpp}`；新增测试目标 `kf_discovery_llm_tests`（add_test `kf_discovery_llm`，链接 Qt6::Network/Test/Sql） |
| 测试 | `src/tests/test_discovery_llm.cpp`（新增，10 项） | 8 个测试槽 + init/cleanup；全部使用本地 `QTcpServer` fixture，不访问外网；全量 718 → **728** |

**明确未改动**：`Presentation/*` 页面（LLM 界面开关/状态留 E11-J）、`Database`（**无 schema 变更，仍 v22**）、Provider、`AcquisitionService`、`resources/*`、`project VERSION 0.0.4`、tag / Release。`TopicUnderstandingService` 的现有 LLM 端口接线与失败回落逻辑被真实客户端端到端复用（测试覆盖）；`KnowledgeTreeBuilder`/`DiscoveryRelationInferrer` 的 LLM 建议接入点为可选端口（本批未强制启用，规则路径独立完成）。

---

## 2. 配置（只读环境变量，默认关闭，不泄露 Key）

| 环境变量 | 默认 | 说明 |
|---|---|---|
| `KF_LLM_ENABLED` | 未启用 | 必须显式为 `1/true/yes/on` 才启用；仅设 Key 不会启用 |
| `KF_LLM_BASE_URL` | 空 | OpenAI 兼容 API 根地址（如 `https://api.openai.com/v1`，也可是本地兼容服务） |
| `KF_LLM_MODEL` | 空 | 主模型 |
| `KF_LLM_FALLBACK_MODEL` | 空 | 主模型重试耗尽后的回退模型（与主模型相同则忽略） |
| `KF_LLM_API_KEY` | 空 | 仅用于请求头 `Authorization: Bearer <key>`；不写入配置/数据库/日志/错误文本 |
| `KF_LLM_TIMEOUT_MS` | 20000 | 单次请求超时，clamp [50, 120000] |
| `KF_LLM_MAX_RETRIES` | 2 | 每个模型额外重试次数，clamp [0, 5] |

- `available()`：`enabled` 且 API Key、Base URL、模型非空且 Base URL 为 http/https 有效地址。
- `configFromEnvironment(apiKeyOut, noteOut)`：读取配置并给出不可用原因（「未启用（默认关闭…）」/「配置不完整…」），任何情况下都不包含 Key 内容。
- 未启用/配置不完整：所有增强方法返回 `LlmUnavailable` 并清空输出；输出指针为空返回 `InvalidArgument`。

---

## 3. 请求与响应处理

### 3.1 请求

- `POST <baseUrl 去尾斜杠>/chat/completions`，头：`Content-Type: application/json`、`Accept: application/json`、`Authorization: Bearer <key>`（仅 Key 非空）。
- 请求体：`model`、`temperature=0.2`、`stream=false`、`response_format={"type":"json_object"}`、`messages=[system(角色约束+输出 JSON schema), user(主题/画像/证据等紧凑 JSON)]`；system 明确要求「只输出 JSON、不得编造来源/URL/证据、只依据给定证据」。
- 单次响应读取上限 2MB；超时 abort 返回「请求超时」；响应状态与错误码从响应 JSON 的 `error.code` 或根 `code` 解析（兼容数字与字符串）。

### 3.2 重试、限流退避与模型回退

- 模型序列：`[KF_LLM_MODEL]` +（`KF_LLM_FALLBACK_MODEL` 非空且不同则追加）。
- 每个模型最多 `maxRetries + 1` 次尝试：
  - 429 或错误码 1302/1305：判定限流，按 `30ms × (attempt+1)` 线性退避后重试；耗尽后切换下一个模型；
  - 5xx / 网络错误 / 超时：有界重试，耗尽后切换下一个模型；
  - 2xx：解析外层 JSON → `choices[0].message.content` → 剥离推理标签/围栏 → 解析内容 JSON；空内容/非 JSON/缺 choices 记为失败，重试/回退；
  - 4xx（非 429）：不重试（直接失败并按模型链回退）。
- 若全部模型失败，返回最后一次 `LlmUnavailable` 错误（消息仅含状态/错误码/超时等，绝不含请求头或 Key）。

### 3.3 输出清洗与容错解析

- 剥离 `...</think>` 块（大小写不敏感、跨行）、残留的 `</think>` 前缀（取最后一个关闭标签之后的内容）与 `<think>` 标记。
- 剥离 Markdown 代码围栏（` ```json ... ``` `）。
- 先整体 `QJsonDocument::fromJson`；失败时截取首尾 `{...}` 之间再做容错解析；仍失败返回 `LlmUnavailable("模型返回内容不是有效 JSON")`。

### 3.4 各接口 schema 校验与安全约束

| 接口 | 输出 schema | 校验/清洗 |
|---|---|---|
| `enhanceTopic` | 对象：`primaryDomain/direction/specificField`(string)、`knowledgeTypes/relatedFields/synonyms/englishNames/abbreviations/broader/narrower/adjacent/basics/advanced/practical/confusable`(string[]) 、`confidence`(0–1) | 至少含 1 个已知字段否则 schema 失败；任意字段含 `http(s)://` 即拒绝（无输入 URL 可引用）；列表去空/去重/截断（≤20 项、单项 ≤80 字符）；`confidence` 非有限值回落 0.35 并 clamp [0,1]；`generatedBy="llm"` |
| `suggestDimensions` | 对象：`dimensions:[{key,name,description,knowledgeType,weight,seedKeywords[]}]` | 缺数组/非数组 → 失败；逐项丢弃空 key/name、重复 key（不区分大小写）、含 URL 项；最多 10 项；`weight<=0` 或非有限回落 0.8 并 clamp [0,1]；`origin="llm"`、`appliesToRoot=false` |
| `suggestKeywords` | 对象：`keywords:[{keyword,dimension,relationToRoot,knowledgeType,priority,reason,language}]` | 缺数组 → 失败；丢弃空词、与已有词（keyword/normalizedKey 小写）重复、输出内重复、含 URL 项；最多 30 项；`relationToRoot` 经 `keywordRelationKindFromString` 解析，未知回落 `Related`、`Root` 改 `Related`；`priority` 非正/非有限回落 0.3 并 clamp；空 dimension → `"llm"`、空知识类型 → `"LLM 建议"`、空 reason → `"LLM 建议（未验证）"`、空语言 → `"zh"`；**强制 `source=Llm`、`validationStatus=Unverified`**、`normalizedKey` 留空由调用方归一 |
| `summarize` | 对象：`summary`(string) | 无证据文本（空/全空白）→ `InvalidArgument` 且不发起请求；空/缺 `summary` → 失败；摘要中每个 `http(s)://` URL 必须出现在输入证据文本中（忽略句末标点），否则拒绝并清空输出；截断 ≤800 字符 |
| `suggestRelations` | 对象：`relations:[{from,to,type,confidence,reason,sourceIds[]}]` | 空有效节点输入 → 成功空结果且不发起请求；缺数组 → 失败；`from/to` 必须在输入节点 id 中且不相等；`type` 必须属于 10 个已注册关系类型（非候选默认）；`sourceIds` 必须非空且全部是输入节点 id；`reason` 含未在输入证据文本中出现的 URL → 丢弃；同一 `(from,to,type)` 去重；`confidence` 非有限丢弃、否则 clamp [0,1]；最多 100 条；丢弃条目不影响其余合法建议 |

---

## 4. 与规则路径的关系（无 AI 降级）

- LLM 独立于发现主流程：`TopicUnderstandingService` 仅在 `request.llmEnhanced && enhancer && enhancer->available()` 时调用；任何失败逐阶段写入 `warnings` 并保留规则结果（`profile.generatedBy` 保持 `rule-v1`），成功时才标记 `llm+rule-v1` 并提高置信度（既有逻辑）。
- LLM 关键词始终 `source=llm`、`validationStatus=unverified`、优先级受上限约束；维度 `origin=llm`、`appliesToRoot=false`（不覆盖通用/领域包维度）。
- 无 Key / 未启用时 `createSemanticEnhancerFromEnvironment()` 返回 `NullSemanticEnhancer`，全流程按规则运行，不产生任何网络请求。

---

## 5. 测试与验收

- 新增 `kf_discovery_llm` 套件（10 项 = 8 槽 + init/cleanup，全部本地 `QTcpServer` fixture）：
  1. `environmentDefaultsOffAndNeverExposesKey`：默认关闭不可用、所有方法 `LlmUnavailable` 并清空输出、空输出指针 `InvalidArgument`；仅 Key 不启用仍不可用；启用但缺模型 → 配置不完整；完整配置 `available()`、模型/回退模型/超时/重试解析；note/name/错误均不含 Key；工厂启用返回 `openai-compatible`、未启用返回 `null`；`NullSemanticEnhancer` 语义不变；
  2. `enhanceTopicParsesOpenAiResponseAndStripsThink`：`{"draft":...}</think>` + ` ```json ` 围栏解析成功、全部字段与 confidence clamp；请求行 `POST /v1/chat/completions`、Authorization/Content-Type、model/response_format/双消息断言；非法 JSON/缺字段/含未提供 URL 均被拒并清空；
  3. `suggestDimensionsAndKeywordsValidateAndMarkUnverified`：维度合法项保留、空 key/重复/含 URL 丢弃、origin/appliesToRoot；关键词已有词去重、空词/含 URL 丢弃、非法 relation 回落 Related、默认 dimension/知识类型/语言/reason、source=Llm 且 Unverified；缺数组失败并清空；
  4. `summarizeRejectsFabricatedUrlAndRequiresEvidence`：证据内 URL 允许（含中文句号）；证据外幻觉 URL 拒绝并清空；缺 summary/空 summary 拒绝；无证据/空白证据 `InvalidArgument` 且不发请求；
  5. `suggestRelationsValidatesIdsTypesSourcesAndUrls`：3 节点输入，10 条候选中仅 3 条合法保留（含 confidence clamp 1.0）；未知节点 id、自环、非法类型、未知 sourceIds、空 sourceIds、伪造 URL 原因、重复 `(from,to,type)` 全部丢弃；缺 relations 数组失败；无效节点输入空结果不发请求；
  6. `malformedResponsesFailSafelyAndTolerantParsingWorks`：外层非 JSON、choices 为空 → `LlmUnavailable`；仅有 `</think>` 前缀与 JSON 前后带说明文字的容错解析成功；
  7. `retriesOnRateLimitAndFallsBackToFallbackModel`：主模型 429（错误码 1302）退避重试 → 503 重试耗尽 → 切换 fallback 成功（请求模型序列 `[primary, primary, fallback]`）；429（1305）重试一次成功（2 次请求）；401 双模型失败返回 `LlmUnavailable` 且错误不含 Key；
  8. `timeoutAndFailuresFallBackToRulePathInService`：服务器永不响应 → 超时（150ms 配置）返回 `LlmUnavailable`、耗时 <3s、消息不含 Key；真实 enhancer 接入 `TopicUnderstandingService` 成功路径（画像/维度/关键词三阶段，`llm+rule-v1`、量子纠缠 `source=Llm/Unverified`、`quantum_exp` `origin=llm`）；服务器全 500 的失败回落路径（`rule-v1`、warnings 含 LLM、规则关键词「智能指针」仍产出且无 LLM 来源词）。
- 本地全量门禁：**50/50 套件通过、0 warning、728 项用例**（`build-e11d`，`warnings.txt` 0 字节）。
- 变异测试 **4/4 被捕获**（备份 `/tmp/e11ef_mut_backup/OpenAiCompatibleEnhancer.cpp`，恢复后 `diff -q` 一致并复跑全绿）：
  1. 禁用 think/围栏剥离（直接返回原文）→ 1 项失败（`enhanceTopicParsesOpenAiResponseAndStripsThink`）；
  2. 移除 fallback 模型链 → 1 项失败（`retriesOnRateLimitAndFallsBackToFallbackModel`）；
  3. 跳过 `sourceIds` 输入节点校验 → 1 项失败（`suggestRelationsValidatesIdsTypesSourcesAndUrls`）；
  4. 跳过关系类型合法性校验 → 1 项失败（`suggestRelationsValidatesIdsTypesSourcesAndUrls`）。
- 无 schema 变更（仍 v22）；版本保持 0.0.4、未打 tag、未发 Release。

### CI 记录

- commit：`df56e7e`
- main run：`49789069501`（2026-12-16T11:45:59Z ~ 11:58:32Z，conclusion **cancelled**：后续 E11-I 提交 `5c5941a` 的 push 触发新 run，按仓库 `concurrency`（`cancel-in-progress: true`）取消了本次 run）
- 三车道（macOS arm64 / macOS Intel x64 / Windows x64）：Windows x64 **success**（11:46:39Z ~ 11:55:04Z）；macOS Intel x64 **cancelled**（11:46:40Z ~ 11:58:31Z）、macOS arm64 **cancelled**（11:56:42Z ~ 11:58:15Z，排队较久、刚开始即被取消）；两 macOS 车道由后续累计代码的 run `49791112068`（head `5c5941a`，含 E11-H 全部改动）三车道 success 复验
- release job：cancelled（非 tag，本批不打 tag、不发 Release，版本保持 0.0.4）

---

## 6. 已知限制

- 真实联网 OpenAI 兼容服务未在自动化测试中访问（全部本地 fixture）；实际服务可用性/计费/模型输出质量依赖用户环境与所选模型。
- 请求/响应不做流式解析（`stream=false`），不统计 token 用量；不实现工具调用/多模态。
- 4xx 非限流错误按模型链触发一次回退（不重试）；模型回退仅两级（主模型 + 一个 fallback）。
- LLM 输出仅作为「建议」：主题画像只补缺、维度不覆盖规则维度、关键词强制未验证且优先级上限 0.5；`KnowledgeTreeBuilder`/`DiscoveryRelationInferrer` 当前仍以规则路径为主，LLM 关系建议端口已就绪但未在引擎内自动调用（留 E11-J 界面/任务装配按配置启用）。
- UI 尚无 LLM 开关/状态显示（留 E11-J，配置保持纯环境变量）。

---

## 7. 下一步

**E11-I 异步任务、进度、暂停、取消与断点恢复**（`KnowledgeDiscoveryJob` QObject + QtConcurrent 工作线程 + 信号/Mailbox + 析构有界等待 + 线程连接回收；`kf_discovery_async` 测试）。
