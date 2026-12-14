# B03 知识关系抽取

- 批次：B03（阶段二），2026-12-14
- 前置：B00（评估基线）、B01（相似度/归一）已验收，B02 已验收
- 依据：`PROJECT_PLAN.md` §4 B03、`docs/PHASE_EXECUTION_PROMPTS.md` §B03、`docs/PRODUCT_REQUIREMENTS.md` §6、`docs/ARCHITECTURE.md` §9
- 纪律：**禁止仅凭共现推断确定依赖**；每条自动关系必须有证据、来源、置信度与审核状态。

---

## 1. 结论

1. 已实现关系抽取 `RelationExtractor`（**b03-relation-v1**）：前置、后续、包含、相似、对比、应用六类候选，全部确定性规则、可离线复现。
2. 前置/后续**必须有显式线索词**；只有共现的候选一律丢弃并计入 `droppedNoDependencyCue`，回执里明确写出「仅共现不构成依赖」。
3. 新增 schema v8：`knowledge_relations` 补 `reason`/`algorithm`/`algorithm_version`/`created_at`/`reviewed_at`，新表 `relation_evidence` 保存「资料 + 片段 + 原文 + 片段内偏移 + 命中线索」。
4. 自动关系一律 `source_type='auto'` + `review_status='pending'`；用户确认/排除受保护，重跑不改写。B04 只允许 `confirmed` 或高可信规则关系进入严格学习依赖。
5. 本批**没有关系抽取准确率数字**：没有「关系三元组」人工标注集，任何 P/R/F1 都会是自造口径。本批只验证规则契约、反例纪律、证据完整性与审核保护（见 §8）。

---

## 2. 六类关系与触发条件

| 类型 | 方向 | 触发条件 | 置信度 |
|---|---|---|---:|
| `contains` 包含 | source ⊃ target | 名称 A 严格包含名称 B（A 更长，B ≥ 2 字）；无需片段 | 0.60 |
| `prerequisite` 前置 | source 先于 target | 同一片段内 A 先出现、B 后出现（间距 ≤ 60 字），A..B 窗口含前置线索词 | 0.62 |
| `follow_up` 后续 | source 是 target 的后续 | 同上，窗口含后续线索词；方向为「后出现者 → 先出现者」 | 0.60 |
| `similar` 相似 | 对称（按 id 定向） | 同片段共现 + 名称相似度 ≥ `similarThreshold`（默认 0.55） | `min(0.85, 0.4 + 0.55×sim)` |
| `contrast` 对比 | 对称（按 id 定向） | 同片段共现 + 窗口含对比线索词 | 0.50 |
| `applies_to` 应用 | source 是方法，target 是场景 | 同片段共现 + A 后窗口含应用线索词 | 0.48 |

线索词表（`RelationExtractor.cpp`，可审计）：

- 前置：`基础` `前提` `前置` `依赖` `建立在` `先学` `先掌握` `入门` `需要先`
- 后续：`后续` `进阶` `延伸` `深入学习` `再学`
- 对比：`相比` `不同于` `区别` `相反` `对比` `差异` `容易混淆`
- 应用：`应用于` `用于` `应用到` `用在` `实践` `案例` `场景` `落地`

**刻意剔除的弱词**：`然后`、`接着`、`进一步`、`之后` 等普通衔接词不作为后续线索——一段流水叙述（「先讲了 A，然后讲 B」）不等于学习顺序。`之后` 只在明确的「后续」语义下才可能被间接覆盖，本批不接受。

---

## 3. 反例纪律：仅共现不构成依赖

这是本批最重要的产品约束（PRD §3「仅凭关键词共现不能推断知识依赖」），实现上有三处硬约束：

1. `prerequisite` / `follow_up` 的生成分支被 `findFirstCue(...)` 的命中位置守卫，无命中即跳过；
2. 跳过后计入 `droppedNoDependencyCue`，并在 `RelationResult::notes` 写明「N 处知识点共现没有依赖线索，未生成前置/后续关系」；
3. 回归用例 `cooccurrenceAloneIsNotDependency` 用「索引 和 查询优化 都是数据库性能的重要话题」这样的真实共现句，断言前置/后续数量为 0。

同样的保守取向还体现在：

- 名称相似但**从未共同出现** → 不生成 `similar`（有名称相似度，但没有语境证据）；
- 跨主题提及 → 不生成关系（`droppedCrossSubject` 计数，防御性丢弃）；
- 同名知识点（例如两个「索引」）→ 整体排除并写 note，不猜指向；
- `contains` 与 `prerequisite` 可以共存（「A 包含 B」不排斥「B 是 A 的前提」），
  但同一对知识点不会同时并存 `prerequisite(A→B)` 与 `follow_up(B→A)`（依赖对去重）。

---

## 4. 证据与置信度

除 `contains` 外，每条关系必须至少带一条片段证据：

| 字段 | 含义 |
|---|---|
| `resource_id` / `segment_id` | 证据来自哪份资料、哪个片段 |
| `evidence_text` | 证据原文（截断 160 字） |
| `evidence_start` / `evidence_end` | 片段清洗文本内偏移（可回到片段定位） |
| `cue` | 命中的线索词（如 `基础`、`相比`、`应用于`） |
| `weight` | 该证据的权重（与关系置信度一致） |

`contains` 的证据是「名称包含」本身（`cue="名称包含"`，`resource_id=0`），
它的可验证性来自名称字符串，不需要资料片段。

`reason` 字段是人类可读的依据，例如：

- `线索词「基础」：索引 先于 查询优化`
- `名称包含：「数据库索引原理」⊃「数据库索引」`
- `名称相似度 0.78（阈值 0.55）`

同一关系在多个片段命中的证据会合并（按 `resourceId+segmentId+start` 去重），
最多保留 `maxEvidencePerRelation`（默认 3）条；置信度取最高值。

---

## 5. 审核与保护

| 状态 | 含义 | 触发 |
|---|---|---|
| `pending` | 算法候选 | 抽取（`source_type='auto'` 或 `'rule'`） |
| `confirmed` | 用户确认 | `RelationService::accept` |
| `rejected` | 用户排除 | `RelationService::reject`，算法不再重提同一条 |

保护规则：

1. `confirmed` / `rejected` 的关系不会被重跑改写（`UPDATE ... WHERE review_status='pending' AND source_type<>'user'`，命中 0 行计入 `protectedCount` 并在 notes 说明）；
2. 用户手工建立（`source_type='user'`）的关系同样不可被算法覆盖；
3. `accept` 幂等；已排除的关系不能确认，已确认的不能排除；
4. 关系与证据在同一事务内写入，不产生「有关系、无证据」的悬挂行；
5. 审核只改关系状态，**不动知识树结构**（与 B02 的分类确认区分：分类确认会改父节点，关系确认不会）。

---

## 6. 数据库迁移 v8

```sql
ALTER TABLE knowledge_relations ADD COLUMN reason TEXT NOT NULL DEFAULT '';
ALTER TABLE knowledge_relations ADD COLUMN algorithm TEXT NOT NULL DEFAULT '';
ALTER TABLE knowledge_relations ADD COLUMN algorithm_version TEXT NOT NULL DEFAULT '';
ALTER TABLE knowledge_relations ADD COLUMN created_at TEXT NOT NULL DEFAULT '';
ALTER TABLE knowledge_relations ADD COLUMN reviewed_at TEXT NOT NULL DEFAULT '';

CREATE TABLE relation_evidence (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  relation_id INTEGER NOT NULL REFERENCES knowledge_relations(id) ON DELETE CASCADE,
  resource_id INTEGER REFERENCES resources(id) ON DELETE CASCADE,
  segment_id INTEGER REFERENCES resource_segments(id) ON DELETE CASCADE,
  evidence_text TEXT NOT NULL DEFAULT '',
  evidence_start INTEGER NOT NULL DEFAULT -1,
  evidence_end INTEGER NOT NULL DEFAULT -1,
  cue TEXT NOT NULL DEFAULT '',
  weight REAL NOT NULL DEFAULT 0
);
CREATE INDEX idx_relev_relation ON relation_evidence(relation_id);
```

`Database::latestSchemaVersion()` 7 → 8。`kf_database` 的 v1→最新 与 v4→最新 降级-升级测试同步补上「删掉 v7/v8 新表与新列再升级」的步骤，并断言 `knowledge_classifications` 与 `relation_evidence` 都被重建。

数据质量审计加入 `relation_evidence` 行数与三个孤儿检查（`relationEvidence.relation/resource/segment`）。

---

## 7. 参数

| 参数 | 默认 | 作用 |
|---|---:|---|
| `minConfidence` | 0.45 | 低于该值不落库 |
| `similarThreshold` | 0.55 | 名称相似度阈值（低于 B01 的 0.72：B01 找「应合并」，B03 找「相关但不同」） |
| `maxMentionGap` | 60 | 同片段两次提及的最大间距（字符） |
| `cueWindow` | 24 | 线索词搜索窗口半径（字符） |
| `maxRelations` | 200 | 单次抽取上限 |
| `maxPerSource` | 8 | 单个知识点作为 source 的关系上限 |
| `maxEvidencePerRelation` | 3 | 每条关系保留的证据条数 |

---

## 8. 测试与门禁

新增 `kf_relation` 套件（**15 项**，含 init/cleanup）：

| 用例 | 验证 |
|---|---|
| `containsComesFromNameSubset` | 名称包含生成 `contains`，方向正确、`source_type='rule'` |
| `cooccurrenceAloneIsNotDependency` | **仅共现不产生前置/后续**，`droppedNoDependencyCue ≥ 1` 且 notes 有说明 |
| `prerequisiteNeedsExplicitCue` | 「索引 是 查询优化 的基础」→ 前置(索引→查询优化)，证据含 `cue=基础`、真实 resource/segment/offset |
| `followUpNeedsExplicitCue` | 「后续」线索 → `follow_up(查询优化→索引)`，且同一对无反向 `prerequisite` |
| `contrastFromCue` | 「相比」→ 对比关系，定向到 (min,max) |
| `appliesToFromCue` | 「应用于」→ 应用关系（方法→场景） |
| `similarNeedsThresholdAndSharedSegment` | 无片段不生成；同片段共现 + 名称相似才生成 |
| `everyAutomaticRelationCarriesEvidence` | 每条关系都有证据；非 contains 证据必须指向真实资料/片段且偏移有效 |
| `confirmedRelationIsProtected` | 确认后重跑状态不变、置信度不变、pending 列表不含它 |
| `rejectedRelationIsNotSuggestedAgain` | 排除后不再出现、不能确认 |
| `crossSubjectNodesProduceNoRelations` | 跨主题节点不参与、无证据主题不产生关系 |
| `maxPerSourceIsRespected` | 单 source 关系数受 `maxPerSource` 限制 |
| `missingRelationReturnsNotFound` | 不存在的 accept/reject 返回 `NotFound` |

本地门禁（2026-12-14，MSYS2 UCRT64 / Qt 6.9.1）：

```
bash scripts/run_tests.sh
→ 17/17 套件通过，0 warning，243 项用例（228 → 243）
```

CI 门禁：run `49238254792` 首轮两条 macOS 车道失败——`RelationService.h` 的私有成员 `m_db` 只在构造函数初始化列表出现，被 Apple clang `-Wunused-private-field` 拦下（Windows/MSVC 不报）。删除该成员（本类事务与 SQL 全走 Repository/KnowledgeService）后 run `49239761705` 三车道（windows-latest x64 / macos-15-intel x64 / macos-latest arm64）Build + CTest 全 success。细节见 `PROJECT_PLAN.md` §7 B03 记录与决策 D44。

---

## 9. 未完成 / 已知限制

- **没有关系抽取准确率评估**：缺「A 是 B 的前置」的人工标注集，无法计算 P/R/F1。需要先标注（建议每主题 10–20 条三元组），再定义口径。
- 未提供 UI 入口：关系通过 `RelationService` API 访问（`detect`/`list`/`listEvidence`/`accept`/`reject`），关系图与审核界面属 B04 及后续批次。
- 线索词是人工维护的封闭词表：覆盖不到的表达（「先修」「打好地基」「承上启下」）会漏检；词表扩充属持续维护，不改变算法结构。
- `contains` 依赖名称子串，可能把「数据库索引」与「索引」判为包含（通常是正确的），也可能在「索引结构」这类名称上产生不合适的包含（需要用户排除）。
- 只处理**同一片段内**的共现：跨段落、跨资料的关系（A 在资料 1、B 在资料 2）不产生，这是保守取向。
- `applies_to` 的方向按「先出现者 = 方法」推断，自然语言中「X 场景使用 Y 方法」会被判为 `applies_to(X→Y)`，方向可能相反；置信度压到 0.48 并要求用户确认。
- 未做去重与 B01 的交叉校验：`similar` 关系与 B01 的「可能重复」建议可能同时存在（含义不同：B03 说「相关但不同」，B01 说「可能该合并」），需要用户在两个界面分别决策。
- 关系抽取只扫描 `status='cleaned'` 的片段，未清洗资料不参与（与 A07 候选提取口径一致）。
