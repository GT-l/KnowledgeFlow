# B07 掌握度模型

> 批次：B07 ｜ 算法版本：`b07-mastery-v1` ｜ schema：v11（`knowledge_mastery`）
> 代码：`src/Domain/Mastery.h`、`src/Infrastructure/MasteryCalculator.*`、`MasteryRepository.*`、`src/Application/MasteryService.*`
> 测试：`src/tests/test_mastery.cpp`（15 项，`kf_mastery` 套件）

## 1. 目标与边界

用真实学习记录估计「这个知识点你掌握到什么程度」，输出：

- `score ∈ [0,1]` 与 `confidence ∈ [0,1]`；
- `uncertain`（证据是否足够）与 `level`（薄弱/不稳/巩固中/熟练/稳定/证据不足）；
- 每个分量的权重、贡献与解释；
- 薄弱知识点列表（供 B08 计划优先补弱）。

**与 B06 的分工（明确区分）：**

| | B06 SM-2 | B07 掌握度 |
|---|---|---|
| 回答 | 下次什么时候复习 | 现在理解得怎么样 |
| 输入 | 每次复习评分 | 答题正确率、近期表现、复习质量、学习完成 |
| 输出 | 到期日 / 间隔 / EF | 掌握分数 / 置信度 / 等级 |
| 不等于 | 「间隔长」≠「会了」 | 「会了」≠「不用复习」 |

## 2. 证据

| 证据 | 来源 | 作用 |
|---|---|---|
| 答题次数/正确数 | `question_records` ⋈ `questions` | 主证据（理解） |
| 最近 N 次答题 | 同上，按时间升序取尾部窗口（默认 5） | 近期表现 |
| 复习次数/平均评分/遗忘次数 | `review_records` | 记忆保持（补充） |
| 已完成学习记录 | `study_records.completed_at` | 弱信号（是否真的学过） |
| 最近活动时间 | 三者最大值 | 衰减依据 |

只统计**已确认、未合并、未归档**知识点。证据查询固定 4 条 SQL，在内存按 `knowledgeId` 聚合（避免 N+1）。

## 3. 公式

```
accuracy       = (correct + prior×priorWeight) / (attempts + priorWeight)
recentAccuracy = (recentCorrect + prior) / (recentAttempts + 1)
reviewQuality  = averageQuality / 5        （无复习 → prior）
base           = 0.55×accuracy + 0.30×recentAccuracy + 0.15×reviewQuality
score          = prior + (base − prior) × recencyFactor
```

- `prior = 0.5`、`priorWeight = 2.0`：**贝叶斯收缩**。2 次全对得到 0.75 而不是 1.0——证据少就该靠近先验。
- **近期表现**单独 30%：早期全对、最近连错，不该仍显示「熟练」。
- **衰减**：`daysSinceLastActivity > staleDays(60)` 时，`recencyFactor = exp(−ln2 × 超期天数 / 21)`，把分数拉回先验；没有活动记录（−1）不衰减。
- **复习质量**只占 15%：能按时复习不等于理解正确，不能反客为主。

## 4. 置信度与不确定性

```
quizPart   = min(1, attempts / (minSamples×3))
reviewPart = min(1, reviews / 3)
studyPart  = min(1, studyCount / 2)
confidence = 0.80×quizPart + 0.12×reviewPart + 0.08×studyPart
uncertain  = attempts < minSamples(3)
若 uncertain → confidence 封顶 0.6
```

**`uncertain` 只看答题证据**：复习 20 次、不答题，仍然标记「证据不足」，并在解释里写明「复习次数不能替代答题证据」。这是本批最重要的产品约束——记忆调度与理解评估不得混为一谈。

## 5. 等级

| 条件 | 等级 |
|---|---|
| `uncertain` | 证据不足 |
| score < 0.35 | 薄弱 |
| < 0.55 | 不稳 |
| < 0.75 | 巩固中 |
| < 0.90 | 熟练 |
| ≥ 0.90 | 稳定 |

`isWeak()` = 非证据不足且 score < 0.55；`weakPoints()` 按分数升序取前 N 个（供 B08）。

## 6. 持久化

表 `knowledge_mastery`（v11，UNIQUE(knowledge_id)）保存**结论 + 当时的证据计数**：分数会随新记录变化，但「当时凭什么给 0.42」必须一起留下（答题/复习/学习次数、最近活动、分量 JSON、解释、算法版本）。

- 计算幂等：同一证据 + 同一参考日期 → 同一分数；重算只更新行，不堆历史；
- 参考日期由调用方传入（默认当天），衰减计算可测；
- 审计纳入表计数与 `mastery.knowledge` 孤儿检查。

## 7. 验证

- 本地门禁：21/21 套件、0 warning、313 项用例（新增 `kf_mastery` 15 项）；
- 覆盖：无证据→先验 0.5/置信 0/证据不足、5 次全对→收缩后 0.75–0.9、2 次全对仍不确定、近期连错拉低、只复习不测验仍不确定、高质量复习加分、120 天未活动衰减回先验、置信度随样本增长、等级阈值、重算幂等且只有一行、候选/归档排除、跨主题隔离、NotFound/参数错误、薄弱项排序与 limit、重启持久化。

## 8. 已知限制

- **未做掌握度预测效度评估**（需要「后续测验成绩」作为金标准做校准，当前无数据集）；
- 题目难度未进公式：同一知识点答对简单题与难题权重相同（B09 可按难度加权）；
- 未区分「猜对」与「确定答对」（题目侧未记录信心度）；
- 分数是启发式合成，不是 IRT/BKT 等心理测量模型；
- 未接入界面（掌握度页/热力图属 B10）。
