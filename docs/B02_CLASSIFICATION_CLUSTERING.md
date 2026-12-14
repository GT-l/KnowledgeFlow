# B02 自动分类与聚类

- 批次：B02（阶段二），2026-12-14
- 前置：B01 已验收（重复候选与相似度），阶段一 A01–A13 完成
- 依据：`PROJECT_PLAN.md` §4 B02、`docs/PHASE_EXECUTION_PROMPTS.md` §B02、`docs/PRODUCT_REQUIREMENTS.md` §3/§6、`docs/ARCHITECTURE.md` §9
- 纪律：**不自动创建类别节点、不自动改知识树**；算法只产出「类别建议」，落树必须由用户确认。

---

## 1. 结论

1. 已实现知识点文档向量化 `KnowledgeVectorizer`（**b02-vec-v1**）：名称/关键词/简介/内容 → 分词 → TF-IDF → L2 归一，零第三方依赖、完全可复现。
2. 已实现聚类 `KnowledgeClusterer`（**b02-cluster-v1**）：贪心 leader 聚类 + 质心余弦，输出簇成员、代表节点、凝聚度与共有术语（证据）。
3. 新增 schema v7 的 `knowledge_classifications` 表，持久化建议、置信度、置信度构成、证据、算法版本与人工结论。
4. 置信度不是拍脑袋的 0/1：由「与质心余弦」「与代表余弦」「簇规模」三项按显式公式合成，阈值以下直接丢弃；低样本场景的置信度天然偏低。
5. 用户确认后在同一事务内「改父节点 + 标记 confirmed」；已 confirmed / rejected 的建议受保护，后续重跑不改写。用户手工归类（`source_type='user'` 且有父节点）的知识点直接不参与自动分类。
6. **本批没有分类准确率数字**：现有 B00 样本是术语级标注，没有「知识点→类别」的人工金标准，任何 F1 都会是自造口径。B02 只报告契约级验证（聚类正确分组、可复现、降级与保护），分类质量评估留到有标注数据后再做（见 §7）。

---

## 2. 文档向量（b02-vec-v1）

| 项 | 内容 |
|---|---|
| 输入 | `KnowledgeNode` 列表（名称、关键词、简介、内容） |
| 文本拼接 | `name + " " + name`（名称重复一次提权）+ keywords + description（截断 300 字）+ content（截断 1200 字） |
| 分词 | 复用 A07 `ITokenizer`（`RuleTokenizer`：词典 + 双向最大匹配 + 技术记号扫描） |
| 过滤 | 停用词、长度 < 2 字符、纯数字 |
| 词权重 | `tf = 1 + ln(count)`；`idf = ln((N+1)/(df+1)) + 1`（平滑，避免除零） |
| 稀疏控制 | 每文档保留 tf 最高的 200 个特征后再统计 df/idf |
| 归一化 | 权重做 L2 归一（`norm = 1`），余弦相似度退化为点积 |
| 复杂度 | O(Σ 文档 token 数 + 特征数)；单主题一次构建 |
| 输出 | `DocumentVector { knowledgeId, language, weights, norm, tokenCount }` |
| 空向量 | 有效特征 < 3 的文档返回空向量，**不计入聚类**，由调用方计入 `skippedSparse` 并写进降级说明（不静默丢弃） |

语言只在回执里报告分布（`zh/en/mixed/unknown`），不阻断聚类：同一特征空间里，中英术语各自成为特征；跨语言同义表达（「互斥锁」vs「mutex」）不会被识别为同一特征，这是已知限制。

---

## 3. 聚类（b02-cluster-v1）

### 3.1 为什么不用 k-means

- 类别数未知：k-means 必须给定 k，会在「本来没有明显类别」的主题里强行切出 k 个簇，这与 PRD「不承诺聚出正确学科目录」直接冲突；
- 不可复现：k-means 依赖初始化，种子不同结果不同，测试无法断言具体分组；
- 噪声处理：k-means 会把噪声点强行塞进某个簇；leader 聚类让噪声自成一簇，再由 `minClusterSize` 过滤。

### 3.2 算法

1. 排序：按「特征数降序、知识点 id 升序」确定处理顺序（特征丰富的先做种子，结果唯一）；
2. 逐个与已有簇质心比较余弦，取最相似且 ≥ `minSimilarity` 的簇并入，受 `maxClusterSize` 限制；
3. 都不满足则自成一簇；
4. 每簇计算成员与质心的余弦、平均凝聚度 `cohesion`，取最相近成员为代表（并列取 id 小者）；
5. 丢弃成员数 < `minClusterSize`（默认 2）的簇；
6. 输出按「成员数降序、凝聚度降序、代表 id 升序」稳定排序。

共有术语（证据）取质心权重最高的词，并优先要求出现在 ≥ 2 个成员中——只在一个成员里出现的词无法解释「为什么归为一类」。

| 参数 | 默认 | 作用 |
|---|---:|---|
| `minSimilarity` | 0.35 | 并入既有簇的最小余弦 |
| `maxClusterSize` | 12 | 单簇上限，避免出现巨型「杂项簇」 |
| `minClusterSize` | 2 | 少于该数的簇不作为建议（单例 = 噪声） |
| `minFeatures` | 3 | 单文档最少有效特征 |
| `minDocuments` | 3 | 主题最少可比较文档，否则小样本降级 |
| `minConfidence` | 0.2 | 低于该值的建议不落库 |
| `maxSuggestions` | 100 | 单次建议上限 |

### 3.3 复杂度

O(n × k × L)，n = 文档数、k = 簇数、L = 平均特征数。这是有意的取舍：n 在单主题内通常是几十到几百，k 随 n 增长但远小于 n；相比 O(n²) 的两两比较，leader 聚类在每个文档只与质心比较一次。

---

## 4. 置信度与证据

对每个簇，代表节点自身不产生建议（它作为父节点），其余成员生成建议：

```
simCentroid = cos(member, centroid)          // 成员与簇质心
simRep      = cos(member, representative)    // 成员与代表
base        = 0.7 × simCentroid + 0.3 × simRep
normalized  = clamp01((base - minSimilarity) / (1 - minSimilarity))
sizeWeight  = min(1, 成员数 / (minClusterSize + 1))   // 2 成员 = 2/3，≥3 = 1
confidence  = normalized × sizeWeight
```

设计理由：

- `minSimilarity` 以下的相似度没有任何「类别」意义，归一化把阈值映射为 0 分，避免「刚过阈值就得 0.9」；
- 与质心的权重高于与代表：质心代表整簇共性，代表只是其中最接近中心的个体；
- 规模权重压住「两个词碰巧相似」：2 成员簇最高只能到 0.67，样本越多才越敢给高置信度；
- 置信度低于 `minConfidence` 直接丢弃并计入 `droppedLowConfidence`，不落库。

证据字段：

- `reason`：`centroid=0.62 rep=0.58 cohesion=0.57 size=4`（置信度构成，可复核）；
- `evidence`：`共有术语：神经网络 / 深度学习 / 训练；与代表「神经网络模型」相似度 0.71`。

---

## 5. 人工确认与保护

| 状态 | 含义 | 触发 |
|---|---|---|
| `suggested` | 待确认 | 聚类产出（`ON CONFLICT(subject_id,knowledge_id) DO NOTHING` + 仅更新 suggested 行） |
| `confirmed` | 用户已确认 | `ClassificationService::accept`：同一事务内改父节点 + 标记确认 |
| `rejected` | 用户已排除 | `ClassificationService::reject`：不动知识树，同一知识点不再自动重提 |

保护规则（都有回归用例）：

1. 用户手工归类（`source_type='user'` 且 `parentId > 0`）的知识点**不参与**聚类，`skippedProtected` 计数；
2. `confirmed` / `rejected` 行不会被后续检测改写（UPDATE 带 `WHERE status='suggested'`，命中 0 行计入 `protectedCount` 并在回执 notes 说明）；
3. `accept` 复用 A08 的父节点校验：自环、跨主题、父节点已合并/归档、多节点环一律拒绝；失败整体回滚，不会出现「建议已确认但树没动」；
4. `accept` 幂等：重复确认返回成功且不改动；`rejected` 的建议不能再次确认，`confirmed` 的不能排除。

分类确认**只改父子关系**，不把知识点内容标记为已确认（`review_status` 不变）——内容是内容审核（A08），归类的归类，两件事不能互相冒充。

---

## 6. 数据库迁移 v7

```sql
CREATE TABLE knowledge_classifications (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
  knowledge_id INTEGER NOT NULL REFERENCES knowledge_points(id) ON DELETE CASCADE,
  suggested_parent_id INTEGER NOT NULL REFERENCES knowledge_points(id) ON DELETE CASCADE,
  cluster_key TEXT NOT NULL DEFAULT '',
  confidence REAL NOT NULL DEFAULT 0,
  reason TEXT NOT NULL DEFAULT '',
  evidence TEXT NOT NULL DEFAULT '',
  algorithm TEXT NOT NULL DEFAULT '',
  algorithm_version TEXT NOT NULL DEFAULT '',
  status TEXT NOT NULL DEFAULT 'suggested'
    CHECK (status IN ('suggested','confirmed','rejected')),
  created_at TEXT NOT NULL DEFAULT '',
  decided_at TEXT NOT NULL DEFAULT '',
  UNIQUE (subject_id, knowledge_id)
);
CREATE INDEX idx_kcls_subject_status ON knowledge_classifications(subject_id, status);
CREATE INDEX idx_kcls_parent ON knowledge_classifications(suggested_parent_id);
```

`Database::latestSchemaVersion()` 6 → 7；`kf_database` 验证 v1→v7 与 v4→v7 逐级升级路径，并断言新表存在。数据质量审计同步纳入该表（行数 + `classifications.knowledge/parent` 孤儿检查）。

---

## 7. 降级策略（都必须显式说明）

| 场景 | 行为 | 回执 |
|---|---|---|
| 可比较知识点 < `min(3, minDocuments)` | 不聚类、不落库，返回库中已有 suggested | `notes`：「可比较知识点仅 N 个（阈值 3），样本不足」；`considered` 仍如实给出 |
| 有效特征不足的文档 | 空向量，不参与聚类 | `skippedSparse` 计数 + `notes` |
| 有效文档数仍低于阈值 | 不聚类 | `notes`：「有效文本特征不足…」 |
| 没有簇达到阈值 | 不产生建议 | `notes`：「未发现达到相似度阈值的知识簇；单例已被过滤」 |
| 混合语言 | 照常聚类 | `notes`：「语言分布：en=N, zh=M（跨语言同义表达可能不被识别）」 |
| 建议数超上限 | 按置信度截断 | `notes`：「建议数超过上限 100，已按置信度截断」 |
| 命中已确认/排除 | 不改写 | `notes`：「N 条建议已被用户确认/排除，本次未改写」 |

**关键约束**：降级时不清空历史建议。用户在界面上看到的仍是上次的结果，只是本次没有产生新的——避免「样本一少，界面就以为建议全没了」。

---

## 8. 测试与门禁

新增 `kf_classification` 套件（**13 项**，含 init/cleanup）：

| 用例 | 验证 |
|---|---|
| `vectorsReflectSharedTerms` | 向量 L2 归一；同族余弦 > 跨族余弦；空向量不冒充有效 |
| `clusteringGroupsRelatedPoints` | 两个语义族各自聚成一簇（各 3 成员），不混族，簇有共有术语证据 |
| `clusteringIsDeterministic` | 同一输入两次聚类，代表/成员/术语完全一致 |
| `detectPersistsSuggestionsWithEvidence` | 建议落库；置信度区间、reason、evidence、名称回填；重复检测不产生重复行且 `newCount=0` |
| `confirmedSuggestionIsProtected` | accept 后父节点改变、状态 confirmed；重跑不改写；再次 accept 幂等 |
| `rejectedSuggestionIsNotSuggestedAgain` | 排除后不动树、不再出现在建议列表、不能确认 |
| `smallSampleDegradesWithExplicitNote` | 2 个知识点 → 空建议 + 「样本不足」说明 |
| `sparseDocumentsAreSkippedAndExplained` | 停用词/单字名称 → `skippedSparse=3` + 「有效文本特征不足」 |
| `userClassifiedNodesAreNotReclassified` | 人工归类节点 `skippedProtected=1`，人工父节点不被改动 |
| `acceptRollsBackWhenParentCycleDetected` | 人为造环 → accept 报 `InvalidArgument`，事务回滚（父节点未变、建议仍 suggested） |
| `reviewMissingSuggestionReturnsNotFound` | 不存在的建议 accept/reject 返回 `NotFound` |

本地门禁（2026-12-14，MSYS2 UCRT64 / Qt 6.9.1，`K:/KnowledgeFlow`）：

```
bash scripts/run_tests.sh
→ 16/16 套件通过，0 warning，228 项用例（215 → 228）
```

CI 门禁：见 `PROJECT_PLAN.md` §7 B02 记录（三车道 Build + CTest + 打包）。

---

## 9. 未完成 / 已知限制

- **没有分类准确率评估**：缺「知识点→类别」人工金标准，B00 样本不能直接复用。下一步需要先标注一个小规模分类集（至少 3 个主题 × 20 个知识点），再定义 P/R/F1 口径。
- 未提供 UI 入口：建议通过 `ClassificationService` API 访问（`detect` / `list` / `accept` / `reject`），审核界面属于后续批次（与 B01 口径一致）。
- 类别建议是「挂到簇代表之下」，不是「创建类别节点」。自动建节点会污染知识树且难以撤销；如后续需要，应先有「类别节点」领域概念和删除/合并入口。
- 阈值默认值（0.35 / 0.2）是经验值，只在测试语料与项目内文档上校准过；中文短文本的余弦普遍偏低，实际主题可能大量落入「无簇」——这是保守取向，不是 bug。
- 词典覆盖有限：`RuleTokenizer` 只识别内置词典词与语料层组合词；词典外的领域新词会被切碎，导致向量特征稀疏。B02 未改 A07 词典（避免顺带改变 A07 的既有输出）。
- 聚类复杂度对超大主题（> 1000 知识点）未做分批，`maxClusterSize=12` 会让大主题产生很多簇；后续如需支持，应加「先倒排缩小候选集」的两阶段策略。
- 跨语言同义表达（互斥锁 / mutex）不会被聚类识别为同一特征；这属于术语归一（B01）的职责，B02 未把它引入向量空间。
