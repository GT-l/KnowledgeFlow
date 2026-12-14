# B00 阶段二数据与算法评估基线

- 批次：B00（阶段二入口），2026-12-13
- 前置：阶段一 A01–A13 已验收，v0.3.0 已发布
- 依据：`PROJECT_PLAN.md` §4 B00、`docs/PHASE_EXECUTION_PROMPTS.md` §B00、`docs/ARCHITECTURE.md` §9
- 纪律：**不替换、不调优 A07 现有算法**；只建立数据质量审计、可复现样本与指标基线，供 B01/B02 对照。

---

## 1. 结论

1. 已新增只读数据审计器 `DataQualityAudit`，覆盖 schema 版本、13 张表行数、12 类孤儿引用、无证据知识点、重名与空正文；测试库上干净库通过、注入孤儿后被正确检出。
2. 已建立固定评估样本 `b00-terms-v1`（6 文档 / 13 条正标注），指标计算按「术语 + 证据跨度 ≥80% 重叠」匹配，结果可跨次复现。
3. A07 现有 `RuleTokenizer + StopWordList + TermCorpusBuilder + HybridTermExtractor` 在该样本上的基线：**TP=5，FP=19，FN=8，Precision=0.2083，Recall=0.3846，F1=0.2703**。这是基线，不是通过阈值；B01/B02 必须以此为对照，禁止改标签凑数。
4. 本机用户数据库 `~/Library/Application Support/KnowledgeFlow/data/knowledgeflow.db` 实测为 **schema v1、13 张表均 0 行**（2026-12-09/10 遗留）。它没有真实业务数据，不能作为质量样本；本次只读检查未修改它。

---

## 2. 数据质量审计

### 2.1 实现

`src/Infrastructure/DataQualityAudit.h/.cpp`：`DataQualityAudit::run(Database&, DataQualityReport*)`，纯只读，不写库、不触发迁移。输出：

| 字段 | 含义 |
|---|---|
| `schemaVersion` | `PRAGMA user_version`，期望等于 `Database::latestSchemaVersion()`（B00 当时为 3；B01 起为 4） |
| `rowCounts` | 13 张表各自行数 |
| `orphanCounts` | resources.subject、segments.resource、knowledge.subject/parent、evidence.knowledge/resource、relations.source/target、tasks.plan、questions.subject、records.question、study/review.knowledge |
| `pointsWithoutEvidence` | 无 `knowledge_sources` 的知识点数（观察项，不直接判失败） |
| `duplicateSubjectNames` / `duplicateKnowledgeNames` | 同名重复组数 |
| `emptyResources` | 空正文资料数（观察项） |
| `issues` | schema 不符、孤儿、重名会写入；`ok()` 为 `issues.isEmpty()` |

测试：`kf_evaluation::cleanDatabasePassesQualityAudit`、`kf_evaluation::auditDetectsOrphanRows`。后者临时关闭外键注入一条无效 `resources.subject_id=999`，审计必须报 `orphan resources.subject`。

### 2.2 本机真实库实测（只读）

```
path      = ~/Library/Application Support/KnowledgeFlow/data/knowledgeflow.db
user_version = 1
subjects/resources/.../user_settings = 全部 0 行
```

判断：该库是阶段一早期空库，尚未被新版程序打开迁移。**不能据此得出"阶段一数据质量良好"的结论**，只能说明没有样本。后续需要真实数据质量结论时，必须在有业务数据的环境运行同一审计器并附报告。

---

## 3. 评估样本 `b00-terms-v1`

固定 6 篇文档，13 条正标注（UTF-16 偏移由 `QString::indexOf` 计算，断言能回切原文）：

| 文档 | 内容主题 | 正标注 |
|---|---|---|
| d1 | 中文技术 | 互斥锁 / 数据竞争 / 共享数据 |
| d2 | 中文技术 | 互斥锁 / 数据竞争 / 锁定机制 |
| d3 | 英文技术 | Mutex / critical section |
| d4 | 英文技术 | mutex / critical section |
| d5 | 中文算法 | 复习引擎 / 复习间隔 / 难度因子 |
| d6 | 噪声页 | 无（负样本文档） |

样本内嵌在 `src/tests/test_evaluation.cpp`，版本名固定；修改样本必须同时更新本节与基线数字，并在项目计划记录原因。

---

## 4. 指标定义与实现

`src/Domain/Evaluation.h/.cpp`：`EvaluationConfusion { tp, fp, fn }` + `precision() / recall() / f1()`。

- `Precision = TP / (TP + FP)`，无预测记 0（不写 NaN）。
- `Recall = TP / (TP + FN)`，无标注记 0。
- `F1 = 2PR / (P + R)`，`P+R=0` 记 0。

`src/Infrastructure/EvaluationMetrics.h/.cpp`：`evaluateTerms()` 按「文档 id + 术语文本 + 跨度重叠 ≥ 0.8」匹配；一个预测跨度只能匹配一个标注，避免重复计数。

---

## 5. 当前基线（A07 原算法，未改动）

命令：

```bash
ctest --test-dir build -R '^kf_evaluation$' --output-on-failure
./build/kf_evaluation_tests -v1   # 查看 qInfo 的基线行
```

实测输出：

```
B00 baseline: tp=5 fp=19 fn=8 precision=0.2083 recall=0.3846 f1=0.2703
```

| 指标 | 数值 | 说明 |
|---|---:|---|
| TP | 5 | 术语与证据跨度均命中的标注 |
| FP | 19 | 算法输出但未标注/跨度不匹配的候选 |
| FN | 8 | 标注了但算法未给出的知识点 |
| Precision | 0.2083 | 候选噪声偏多 |
| Recall | 0.3846 | 领域词召回不足 |
| F1 | 0.2703 | 综合基线，供 B01/B02 对照 |

> **FIX-02 复测（2026-12-14）**：归一规则升级（`b01-norm-v2`，保留 `+ # . /`）与混合评分归一化（`hybrid-tfidf-textrank/2.0.0`）后，**B00 基线 F1 仍为 0.2703**（tp=5 fp=19 fn=8，候选集合未变，仅分数口径与排序改变）；B01 去重对照由 (3,19,10 / F1 0.1714) 变为 **(4,18,9 / F1 0.2286)**，原因是混合评分归一化改变了候选排序，被抑制的别名变体由中文「互斥锁」变为英文「mutex」。

解读：这与 A07 已记录的算法边界一致——自研词表对冷门领域分词边界不准，组合词发现依赖语料规模。B00 **不为此调参**；B01（去重与相似度）和 B02（分类聚类）应优先用该样本验证"是否减少 FP / 提升 F1"。

---

## 6. 测试与门禁

新增 `kf_evaluation` 套件（7 用例）：

1. `confusionMetricsHandleEmptyAndPartialCases`：空/完美/部分/全错边界。
2. `baselineSampleIsReproducible`：两次运行指标完全一致；标注可回切原文。
3. `baselineMetricsStayInValidRange`：指标落在 [0,1]，并打印基线。
4. `cleanDatabasePassesQualityAudit`：新库 schema=3、无孤儿、审计通过。
5. `auditDetectsOrphanRows`：注入孤儿必须被检出。
6. `initTestCase` + Qt 隐式 init/cleanup。

全量门禁：`bash scripts/run_tests.sh` 本地 14/14 通过；CI run `49061655460` 三车道全 success（首次 run `49061136323` 的 Intel 车道抓出主题时间戳毫秒差，已修复）。

---

## 7. 下一步

- B01：术语归一与相似度。必须复用 `b00-terms-v1`，在同一指标口径下报告是否降低 FP。
- B02：分类聚类。需扩展样本到多主题，并保护用户确认分类不被重算覆盖。
- 真实数据审计：拿到有业务数据的库后运行 `DataQualityAudit`，把报告附到 B00 附录；在此之前不声称"阶段一数据质量达标"。
