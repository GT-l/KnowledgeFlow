# 算法文档 · 基础 NLP 与候选知识点抽取（NLP Term Extraction v1）

- 算法版本：`rule-tokenizer/1.0.0` + `hybrid-tfidf-textrank/2.0.0`（FIX-02 起：混合分改用归一化子分并归一到 [0,1]）
- 落地批次：**A07**（依赖 A06 清洗结果）
- 模块归属：NLP（Infrastructure 实现 + Application 编排），不新增架构分层（ARCHITECTURE.md 不变）
- 合规声明：**纯传统算法，离线可复现，不依赖 LLM**。LLM 不参与判定知识点是否存在。

---

## 1. 目标与边界

从 A06 清洗后的资料片段中，抽取**候选知识点**（术语），每个候选必须携带：

- 证据片段（来源 resource + segment + 字符偏移），
- 评分与置信度，
- 算法名称与版本，
- 人工确认状态（初始一律 `candidate`，绝不自动置为 `confirmed`）。

**边界（ARCHITECTURE §9）**：本算法**不理解语义**，只发现统计上显著、在语料中反复共现的
词项。输出是**建议**，不是知识点认定。候选审核与知识树属 A08。

---

## 2. 流水线

```
CleanDocument(已清洗资料)
  → ResourceRepository.listSegments()          取片段（含 segment_id）
  → RuleTokenizer.tokenize()                   分词（中文双向最大匹配 / 英文扫描器）
  → StopWordList.isStopWord()                  停用词标记（不丢弃，保留标记）
  → TermCorpusBuilder.build()                  语料统计（tf/df）+ 组合词发现
  → ITermExtractor.extract()                   TF-IDF / TextRank / 混合评分
  → BuildKnowledgeCandidatesUseCase            生成候选 + 证据 + 置信度
  → KnowledgeRepository.upsertCandidate()      落库（candidate + knowledge_sources）
```

---

## 3. 各步骤规范

### 3.1 语言识别（`LanguageDetector`）

- **输入**：文本字符串。
- **输出**：`NlpLanguage` ∈ {Unknown, Chinese, English, Mixed}。
- **规则**：统计 CJK 表意文字数 c 与拉丁字母数 l（忽略空白与数字）；
  c=0 且 l=0 → Unknown；c ≥ l → Chinese；c×4 ≥ l → Mixed；否则 English。
- **参数**：阈值 4（硬编码，Mixed 判定）。
- **复杂度**：O(n) 单遍扫描。

### 3.2 分词（`RuleTokenizer` v1.0.0）

- **输入**：文本字符串。
- **输出**：`QList<TextToken>`，每个 token 带 `text`（归一化词形）、
  `surface`（原文）、`start`/**`length`（原文偏移）、`charCount`、
  `language`、`stopWord`。
- **中文算法**：内置词典 + **双向最大匹配**。正向切一次、反向切一次，
  取**词数较少**者；词数相同取正向结果。
  词典未覆盖时退化为单字，由语料层组合词发现兜底。
- **英文算法**：字母数字扫描器。保留技术记号：`std::vector`、`example.com`、
  `C++`、`C#`；全角字母折叠为半角（逐字符一一对应，不改变长度）。
- **停用词**：只打标记，不从输出里删除（可解释性要求）。
- **参数**：`maxWordLength = min(词典最长词, 6)`；匹配长度下限 2（单字兜底）。
- **偏移保证**：不做会改变长度的 Unicode 归一化；全角折叠在词形层面完成，
  因此原文切片恒等于 token 的 surface（有测试覆盖）。
- **复杂度**：中文 O(n·L)（L≤6，哈希查表），英文 O(n)。
- **局限**：无 HMM，未知领域词切不开（由 §3.4 兜住）；不做语义消歧；词典是工程辅助词表。

### 3.3 停用词（`StopWordList`）

- 内置中英文停用词表；中文含单字虚词与多字功能词；英文大小写不敏感。
- 判定：`isStopWord(token)`（英文按小写比较）。
- 词表规模随实现固化，属算法版本的一部分。

### 3.4 语料构建与组合词发现（`TermCorpusBuilder`）

**词级候选**：中文 token 长度 ≥ `minTermLength`、英文 token 长度 ≥ 2、
非停用词、非纯数字、长度 ≤ `maxTermLength`。

**组合词发现**（兜住词典未覆盖的领域词，如「光量子纠缠」）：

窗口 = 连续的中文 token（均非停用词）。一条窗口成为组合词候选须同时满足：

| # | 规则 | 默认参数 |
|---|---|---|
| a | 窗口长度 2..`maxCompoundLength` 个 token | 6 |
| b | 窗口字符数 ≤ `maxCompoundChars` | 6 |
| c | **窗口至少含一个单字 token**（否则只是词典词的普通短语，不是新词） | — |
| d | 语料出现次数 ≥ `minCompoundCount` | 2 |
| e | 分布在 ≥ `minCompoundDocs` 篇文档 | 2 |
| f | **极大性**：紧邻的更长窗口若出现次数相同 → 判定为长词片段，丢弃 | — |
| g | 不是停用词 | — |

规则 f 是抑制「短语垃圾」的关键：例如「光量子纠缠」反复出现时，
「光量子」「量子纠」「子纠缠」等片段因与更长窗口同频而被丢弃，只留最长者；
而「互斥锁保护共享数据」这类**全部由词典词拼成**的短语被规则 c 直接排除。

**输出**：`TermStatistics`（documentTermCounts / termFrequency / documentFrequency /
documentSpans），`documentSpans` 按起点排序，承载**术语→原文偏移**的映射。

### 3.5 术语评分

**TF-IDF**（`TfidfTermExtractor/1.0.0`）：

```
tf(t,d)  = count(t,d) / Σ count(t',d)
idf(t)   = ln((N + 1) / (df(t) + 1)) + 1
tfidf(t) = Σ tf(t,d) · idf(t)
```

结果按语料内最大值归一化到 [0,1]。

**TextRank**（`TextRankTermExtractor/1.0.0`）：

```
PR(i) = (1 - d) + d · Σ [ w(j,i) / Σ w(j,k) ] · PR(j)
d = 0.85，窗口 window = 5，迭代上限 100，收敛阈值 Σ|ΔPR| < 1e-6
```

节点按术语字典序遍历，排序与迭代均为确定性。

**混合**（`HybridTermExtractor/2.0.0`，FIX-02 修订）：

```
score(t) = w₁ · tfidf_norm(t) + w₂ · textrank_norm(t)     默认 w₁ = 0.6, w₂ = 0.4
```

- `tfidf_norm` / `textrank_norm` 取自 `TermScore::tfidfNormalized` / `TermScore::textRankNormalized`（各子提取器内部算出的 **0~1 归一化分**）。
- **1.0.0 的缺陷**：实现误取两路**原始分**（TF-IDF 原始分量级 ~1–10、TextRank 原始 PR 随语料规模在 ~1e-4~1.35 间），量纲不可比，w₁/w₂ 权重实际无意义；主导术语语料下还会算出 1.75 这类**越界分**。
- **2.0.0 的口径**：加权后再按语料内最大值归一到 **[0,1]，最高分 = 1**；`minScore` 过滤移到归一化**之后**，与对外分同口径。
- 当语料无法构造共现图（TextRank 结果为空）时**自动退化为纯 TF-IDF**（w₁=1, w₂=0），不伪造 TextRank 贡献。排序相同时按术语字典序，保证可重复。

### 3.6 候选生成与置信度（`BuildKnowledgeCandidatesUseCase`）

- **证据**：候选在每个文档中的所有出现位置，记录
  （resourceId, segmentId, evidenceText, evidenceStart, evidenceEnd, weight）。
  偏移语义：**片段清洗文本内**的字符区间；片段在原始 HTML 中的位置见
  `resource_segments.start_offset/end_offset`。标题级证据 `segmentId = 0`（库中为 NULL）。
- **摘要**：最佳证据所在句（系统整理文本，**不是原文断言**）。
- **关键词**：同文档共现的高分词，最多 5 个。
- **置信度**：

```
confidence = min(1, df/3) · min(1, 证据条数/2) · score
```

样本不足（单文档 / 单条证据）时置信度显著偏低，UI 应显示「数据不足」而非虚假高精度
（PRD §10）。

---

## 4. 参数总表（`TermExtractionOptions`）

| 参数 | 默认 | 含义 |
|---|---|---|
| `maxTerms` | 30 | 最多输出候选数 |
| `minTermFrequency` | 2 | 术语在语料中的最小总出现次数 |
| `minDocumentFrequency` | 1 | 术语最少出现文档数 |
| `minTermLength` | 2 | 中文术语最小字符数 |
| `maxTermLength` | 12 | 术语最大字符数 |
| `maxCompoundLength` | 6 | 组合词窗口最大 token 数 |
| `maxCompoundChars` | 6 | 组合词最大字符数 |
| `minCompoundCount` | 2 | 组合词最小出现次数 |
| `minCompoundDocs` | 2 | 组合词最少分布文档数 |
| `discoverCompounds` | true | 是否做组合词发现 |
| `tfidfWeight` | 0.6 | 混合评分权重 |
| `textRankWeight` | 0.4 | 混合评分权重 |
| `minScore` | 0.0 | 低于该分数丢弃 |

用例层额外参数：`maxEvidencePerCandidate = 5`、`maxKeywordsPerCandidate = 5`。

---

## 5. 复杂度与性能边界

- 分词：O(n·L)。
- 语料统计：O(总 token 数 + 窗口数)；窗口数 ≤ O(中文 token 数 · maxCompoundLength)。
- TF-IDF：O(术语数 · 文档数)。
- TextRank：O(迭代数 × 边数)，收敛通常 < 20 次迭代。
- 目标：单主题 100 篇资料 / 10,000 片段量级下，整体在秒级；A07 尚未做大样本压测，
  压测留待 B00 评估阶段（**未验证项**）。

---

## 6. 失败与低置信度情形

| 情形 | 行为 |
|---|---|
| 语料为空（无 cleaned 资料） | 返回成功，0 个候选，**不算失败** |
| 只有 raw / failed 资料 | 同上（不参与抽取） |
| 语料只有 1 篇文档 | TF-IDF 的 df 全部为 1，置信度按公式显著偏低（**不伪造精度**） |
| 共现图无法构造（无共现词对） | 自动退化为纯 TF-IDF，算法名与权重如实记录 |
| 术语无任何证据 | 不会入库（候选必须至少 1 条证据） |
| 用户已取消 | 返回 `ErrorCode::UserCancelled`，不落库 |
| 命中用户已确认 / 已合并 / 已归档 / 人工创建的同名知识点 | **Protected**：不覆盖、不重复创建 |
| 重复执行同一主题 | 幂等：更新既有自动候选，不产生重复行 |

---

## 7. 单元测试样例（验收依据）

`src/tests/test_nlp.cpp`（`kf_nlp` 套件，共 21 个用例）：

| # | 用例 | 期望 |
|---|---|---|
| T1 | `englishTokensAreCorrect` | 英文 9 个 token，保留 `std::vector` / `C++` |
| T2 | `chineseTokensAreCorrect` | 中文 8 个词（线程同步/依赖/互斥锁/保护/共享/数据/避免/数据竞争） |
| T3 | `stopWordsAreFiltered` | 中英文停用词被标记，内容词不被误杀 |
| T4 | `languageDetectionWorks` | zh/en/mixed/unknown 四种判定 |
| T5 | `tokenOffsetsPointBackToSource` | 每个 token 的偏移能切回原文 |
| T6 | `tfidfRankingIsReproducible` | 同一语料两次打分完全一致，最高分归一为 1 |
| T7 | `textRankRankingIsReproducible` | 同上 |
| T8 | `hybridRankingIsReproducible` | 同上，且算法名为 `hybrid-tfidf-textrank` |
| T9 | `compoundDiscoveryFindsDomainTerm` | 词典外的「光量子纠缠」被识别，df=3，3 条跨度可定位回原文 |
| T10 | `phraseGarbageIsRejected` | 「互斥锁保护」「保护共享」「共享数据」等短语垃圾**未**进入术语表 |
| T11 | `candidatesArePersistedAsCandidateStatus` | 全部为 `candidate` + `source_type='auto'`，算法与版本非空 |
| T12 | `everyCandidateHasTraceableEvidence` | 每个候选都有证据，偏移能在片段原文里对上 |
| T13 | `confirmedKnowledgeIsNotOverwritten` | 用户已确认的同名知识点不被覆盖（skipped>0，内容不变） |
| T14 | `rerunIsIdempotent` | 二次执行 created=0、updated>0，总数不变 |
| T15 | `emptyCorpusProducesNoCandidates` | 无 cleaned 资料 → 0 候选、0 失败 |
| T16 | `cancelledRunProducesNothing` | 取消返回 `UserCancelled`，0 条落库 |
| T17 | `candidatesSurviveRestart` | 重启数据库后候选与证据仍在 |
| T18 | `sparseEvidenceYieldsLowConfidence` | 单文档单证据场景 confidence < 0.5 |
| T19 | `hybridScoreIsNormalizedToUnitRange` | 混合分全部 ≤ 1、最高分 = 1、两个归一化字段 ∈ [0,1]、TextRank 确有参与、版本 = 2.0.0；落库后 `knowledge_points.score/confidence` 均 ≤ 1 |
| T20 | `tfidfTermScoreCarriesNormalizedValue` | TF-IDF 子提取器输出归一化字段 ∈ [0,1] |
| T21 | `textRankTermScoreCarriesNormalizedValue` | TextRank 子提取器输出归一化字段 ∈ [0,1] |

---

## 8. 与其他批次的关系

- **A08**（知识点人工整理与知识树）消费本批产出的候选：候选列表、确认、编辑、合并、
  父子分类、来源查看。§3.6 的 Protected 规则即 A08「保护用户手动确认结果」的技术保证。
- **B01**（去重与相似度）可复用 `ITermExtractor` 与语料统计，处理「互斥锁 vs 互斥量」
  这类词典粒度问题。
- **B02**（聚类）、**B03**（关系抽取）均以本批的文档切分与词项统计为输入。
- **B00**（算法评估）应使用真实语料重新评估本算法参数与
  `docs/decisions/0005-中文分词选型.md` 的结论。
