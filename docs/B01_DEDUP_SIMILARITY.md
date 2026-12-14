# B01 知识点去重与相似度

- 批次：B01（阶段二），2026-12-14
- 前置：B00 已验收，阶段一 A01–A13 完成，v0.3.0 已发布
- 依据：`PROJECT_PLAN.md` §4 B01、`docs/PHASE_EXECUTION_PROMPTS.md` §B01、`docs/B00_DATA_ALGORITHM_EVALUATION.md`、`docs/ARCHITECTURE.md` §9
- 纪律：**不替换 A07 算法、不修改 B00 标注**；算法只产出「可能重复」，合并必须由用户确认。

---

## 1. 结论

1. 已实现术语归一 `TermNormalizer`（**b01-norm-v2**，FIX-02 起）与文本相似度 `TextSimilarity`（**b01-sim-v2**），可离线复现、无第三方依赖、无 LLM。
2. 已实现重复候选检测 `DuplicateDetector`（**b01-dedup-v2**）：同主题内两两比较，白名单别名归一命中记 1.0，其余用字符二元组 Dice / 词元 Jaccard 打分。
3. 新增 schema v4 的 `knowledge_duplicates` 表，持久化算法名、版本、参数分数、原因、审核状态和合并去向；`suggested/confirmed/rejected/merged` 明确区分「可能重复」与用户结论。
4. 用户确认后复用 A08 `KnowledgeService::merge`，证据/子节点/关系迁移与来源标记沿用既有实现，并在新表留下合并历史；同一对被排除后不会再次建议。
5. B00 样本对照：检测到 1 组别名重复（`Mutex` / `mutex`）；若**强行删除**别名变体，指标从 `TP=5 FP=19 FN=8 F1=0.2703` 变为 `TP=3 FP=19 FN=10 F1=0.1714`。结论：**B01 不直接改写 A07 输出**，只提供候选供人工确认；FP 未下降，F1 反而下降，原因见 §5。

---

## 2. 术语归一（b01-norm-v2）

| 项 | 内容 |
|---|---|
| 输入 | 任意术语 / 知识点名称文本 |
| 输出 | `NormalizedTerm { normalized, aliasApplied, algorithmVersion }` |
| 前置条件 | 输入可为空；空值返回空 normalized |
| 参数 | `aliasesEnabled`（默认 true） |
| 规则 | 全角 ASCII/空格折半角 → 英文小写 → **纯标点折叠为空格并折叠空白**；**有语义符号 `+ # . /` 予以保留**（判定规则：符号必须「贴在词上」，即相邻跳过符号本身能找到字母/数字；`.` 额外要求其后接字母数字，故句末句号仍折叠）→ 可选同义词映射 |
| 别名示例 | 互斥锁 / 互斥量 / mutex锁 → `mutex`；临界区 → `critical section`；数据竞争 → `data race`；复习间隔 → `review interval`；**并发 → 多线程**（项目语境下的同概念判断，FIX-02 新增；并支持「整串未命中时按词元命中」） |
| 复杂度 | O(n)，n 为字符数 |
| 低置信度 | 别名表只覆盖已知同义词；未覆盖表达交给相似度路径，不做猜测归一 |
| 单元测试 | `normalizationFoldsCaseWidthAndAliases`、`symbolBearingTermsAreNotCollapsed`（FIX-02 新增：5 组仅差符号的反例不得折叠为同键）、`symbolAliasPairIsStillSimilar`（FIX-02 新增：`C++ 并发` → `c++ 多线程` 命中别名，相似度 1.0） |

别名只作用于**比较键**，原文、证据文本与偏移均不改动（ARCHITECTURE §6/§9）。

---

## 3. 文本相似度（b01-sim-v2）

| 项 | 内容 |
|---|---|
| 输入 | 两段文本 + 是否启用别名 |
| 输出 | `SimilarityResult { score ∈ [0,1], reason }` |
| 前置条件 | 任一输入为空返回 0 |
| 参数 | 别名开关由调用方传入；阈值由 `DedupOptions::suggestThreshold` 控制 |
| 算法 | 归一后完全相等 → 1.0（`normalized-exact` / `alias-exact`）；**两侧带符号词元集合不同（如 `C++` vs `C`、`.NET` vs `NET`）→ 相似度 ×0.5 且 reason=`symbol-mismatch`**（FIX-02 新增兜底：符号是术语身份的一部分，防止今后新增符号时漏网；0.5 必然低于默认阈值 0.72）；否则取「去空格字符二元组 Dice」与「词元 Jaccard」的较大值 |
| 复杂度 | O(n+m) 建集合 + 交集，n/m 为归一后长度 |
| 失败/低置信度 | 分数接近阈值仅代表可能重复；不做自动合并，别名未覆盖的同义表达可能漏检 |
| 单元测试 | `similarityIsSymmetricAndBounded` |

二元组路径照顾中文（无空格长词），词元路径照顾英文多词；混合语言取最大值，避免单一路径失真。

---

## 4. 重复候选检测与审核（b01-dedup-v2）

### 4.1 检测

- 输入：同一主题 `KnowledgeNode` 列表 + `DedupOptions`。
- 过滤：`merged` / `archived` / 空名称不参与；跨主题配对直接跳过。
- 比较：名称单独算一次，名称+关键词+简介（截断 120 字）再算一次，取较高分。
- 输出：`DuplicateCandidate`，按分数降序，限制 `maxCandidatesPerSource`（默认 3）与 `maxCandidates`（默认 100）。
- 复杂度：O(n² · L)；大主题应分批或先按关键词倒排缩小比较集（B02 可扩展）。
- 低置信度：低于阈值（默认 0.72）直接丢弃；结果状态一律 `suggested`，不冒充确定结论。

### 4.2 审核与历史

| 状态 | 含义 | 触发 |
|---|---|---|
| `suggested` | 可能重复 | 算法检测（INSERT OR IGNORE，重复检测幂等） |
| `confirmed` | 用户确认重复 | `DuplicateService::accept` |
| `rejected` | 用户排除 | `DuplicateService::reject`，同一对不再建议 |
| `merged` | 已完成合并 | 合并成功后回填 `merged_into_id`，同时清理涉及 source 的悬挂建议 |

合并沿用 A08 语义：来源节点 `review_status='merged'` 且 `merged_into_id=target`，证据/子节点/关系迁到目标，关键词并集，目标名称与内容保留。`knowledge_duplicates` 额外记录算法、版本、分数、原因和审核时间，构成完整历史。

### 4.3 数据库迁移 v4

```sql
CREATE TABLE knowledge_duplicates (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
  source_id INTEGER NOT NULL REFERENCES knowledge_points(id) ON DELETE CASCADE,
  target_id INTEGER NOT NULL REFERENCES knowledge_points(id) ON DELETE CASCADE,
  score REAL NOT NULL, reason TEXT NOT NULL DEFAULT '',
  algorithm TEXT NOT NULL DEFAULT '', algorithm_version TEXT NOT NULL DEFAULT '',
  status TEXT NOT NULL DEFAULT 'suggested'
    CHECK (status IN ('suggested','confirmed','rejected','merged')),
  merged_into_id INTEGER REFERENCES knowledge_points(id) ON DELETE SET NULL,
  created_at TEXT NOT NULL, reviewed_at TEXT NOT NULL DEFAULT ''
);
CREATE UNIQUE INDEX idx_kdup_pair ON knowledge_duplicates(source_id, target_id);
CREATE INDEX idx_kdup_subject_status ON knowledge_duplicates(subject_id, status);
```

`Database::latestSchemaVersion()` 由 3 升到 4；v1→v4 逐级事务迁移在 `kf_database` 中验证。

---

## 5. B00 样本对照与解释

同一 `b00-terms-v1` 样本、同一 B00 指标口径（术语原文 + 证据跨度 ≥80% 重叠），实测：

| 处理 | TP | FP | FN | P | R | F1 |
|---|---:|---:|---:|---:|---:|---:|
| A07 原输出（B00 基线） | 5 | 19 | 8 | 0.2083 | 0.3846 | 0.2703 |
| 删除 B01 检测到的别名变体后（B01 初版，b01-norm-v1） | 3 | 19 | 10 | 0.1364 | 0.2308 | 0.1714 |
| 同上（FIX-02 后，b01-norm-v2 / b01-dedup-v2） | 4 | 18 | 9 | 0.1818 | 0.3077 | 0.2286 |
| B00 基线复测（FIX-02 后，killed A07 候选未变） | 5 | 19 | 8 | 0.2083 | 0.3846 | **0.2703（未变）** |

解释：B00 指标以**术语原文字符串**匹配，`Mutex` 与 `mutex` 分别对应不同文档的标注跨度；删掉其中一个变体会同时删掉该术语在所有文档中的证据跨度，TP 下降而 FP 不变。因此 B01 的价值不在「减少 A07 候选的 FP」，而在**给人工整理提供可追溯的重复建议**，避免用户在同一主题里保留两个同义知识点。强行改 A07 输出属于 B02/更后续批次的工作，必须重新定义指标口径并与 B00 基线分开报告。

FIX-02 复测说明：混合评分归一化（b01-sim/b01-dedup v2）改变了**候选排序**，被抑制的别名变体由中文「互斥锁」变为英文「mutex」，因此该行的 TP/FP 口径与初版不同（F1 0.1714 → 0.2286）。**B00 基线 F1 本身未变（0.2703）**，因为 B01 不改写 A07 的候选集合，只提供建议。

---

## 6. 测试与门禁

新增 `kf_dedup` 套件（**12 项**，含 init/cleanup）：归一、相似度对称性与边界、重复检测、阈值与上限、持久化幂等、排除后不再建议、确认合并与历史、B00 对照；FIX-02 新增 `symbolBearingTermsAreNotCollapsed`（仅差符号的术语不得折叠为同键）与 `symbolAliasPairIsStillSimilar`（`C++ 并发` 与 `C++ 多线程` 仍判为相似）。

本地门禁（2026-12-14，MSYS2 UCRT64 / Qt 6.9.1，纯英文预检目录规避 moc 中文路径限制）：

```
bash scripts/run_tests.sh
→ 15/15 套件通过，0 warning
```

CI 门禁：run `49188063642` 的 `macos-15-intel (x64)`、`macos-latest (arm64)`、`windows-latest (x64)` 三车道 Build + CTest + 打包全 success。

文档与口径：`docs/TEST_AUTOMATION.md`（套件计数）、`src/tests/EvaluationSample.h`（B00 样本唯一副本，B00/B01 共用）。

---

## 7. 未完成 / 已知限制

- B01 未发版；本轮只 push 不发包。CI run `49188063642` 三车道全 success（首次 run `49186803861` 被 Apple clang 未使用成员告警阻断，已修复）。
- 未提供 UI 入口：重复候选目前通过 `DuplicateService` API 访问，UI 审核界面属于后续批次。
- 别名表是人工维护的小词典，未覆盖全部中英同义表达；相似度阈值对短词与噪声文本敏感。
- **FIX-02 限制**：符号保留集合目前仅 `+ # . /`，`-`、`@`、`~` 等仍按纯标点折叠，「A-B」与「A B」仍可能折叠为同键；别名 `并发 → 多线程` 属项目语境判断，在「高并发/并发数」语境下不匹配（token 级精确匹配，故不影响既有行为）。
- O(n²) 检测对超大主题未做分批/倒排优化；B02 聚类可复用候选集时再评估。
- Windows 真机 UI 与 DPI 仍按 D1 归 A13 人工验收范畴；本次只验证库层与算法层。
