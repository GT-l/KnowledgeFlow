# B05 难度与工作量评估

> 批次：B05 ｜ 算法版本：`b05-effort-v1` ｜ schema：v9（`knowledge_effort_estimates`）
> 代码：`src/Domain/Effort.h`、`src/Infrastructure/EffortEstimator.*`、`EffortRepository.*`、`src/Application/EffortService.*`
> 测试：`src/tests/test_effort.cpp`（16 项，`kf_effort` 套件）

## 1. 目标与边界

输出每个**已确认**知识点的难度（1–5）与预计学习分钟数，并回答三个问题：

1. **为什么是这个分？** 每个特征的原始值、归一化值、权重、贡献逐项给出；
2. **这个估计有多可信？** 数据缺口直接压低 confidence，缺口原因写清楚；
3. **用户能不能改？** 能。人工值与算法值**分列保存**，重跑评估不吞人工值。

不做的事（如实标注）：

- 没有「真实学习时长」金标准，**未做估时准确率评估**（MAE/RMSE 均无数据支撑）；
- 不预测遗忘曲线（属 B06/B07），不调度任务（属 B08）；
- 不评估候选/已归档知识点——它们还没定稿。

## 2. 特征（全部可从库里数出来）

| 特征 | key | 来源 | 归一化 | 默认权重 |
|---|---|---|---|---|
| 文本量 | `length` | 名称 + 简介 + 正文的字符数 | `log1p(x)/log1p(4000)` | 0.32 |
| 关键词数 | `terms` | `knowledge_points.keywords` 逗号分隔计数 | `min(1, x/12)` | 0.18 |
| 来源证据数 | `evidence` | `knowledge_sources` 行数 | `min(1, x/5)` | 0.14 |
| 前置依赖数 | `prereq` | 指向本点的已确认 `prerequisite` 关系 | `min(1, x/3)` | 0.16 |
| 子知识点数 | `breadth` | 未合并、未归档的直接子节点 | `min(1, x/6)` | 0.10 |
| 关联题目数 | `quiz` | `verified` / `pending_review` 题目 | `min(1, x/5)` | 0.10 |

文本量用对数压缩：100 字到 4000 字确实差很多，但线性会让长文全部顶格，失去区分度。

## 3. 评分与分档

```
score = Σ (weightᵢ / Σweight) × normalizedᵢ        ∈ [0,1]
difficulty = 1 (score<0.12) | 2 (<0.30) | 3 (<0.50) | 4 (<0.72) | 5 (≥0.72)
minutes = clamp(baseMinutes(8) + score×52 + min(20, prereq×4), 5, 180)
```

性质（有测试守着）：

- **单调**：任一特征变大，score 不减；score 变大，难度不降、分钟不减；
- **确定性**：无随机、无时间依赖，同一输入必然同一输出；
- **有界**：权重不要求和为 1，Estimator 先归一化；全 0 权重退回默认并在 explanation 说明，不做静默除零。

## 4. 不确定性

| 缺口 | 扣减 |
|---|---|
| 正文 < 80 字 | −0.35 |
| 没有来源证据 | −0.25 |
| 没有关键词 | −0.15 |
| 名称为空 | −0.10 |

`confidence = 1 − Σ扣减`（下限 0），`uncertainty > 0.25` 视为「不确定」。缺口同时写入 `data_gaps`，界面/回执可直接展示「为什么不可信」，而不是只给一个低分。

## 5. 人工覆盖

- 表里 `algorithm_*` 与 `user_*` 是两组列：算法列由重跑刷新，`user_*` 只由用户写入；
- `effectiveMinutes()` = 人工值 → 算法值；`effectiveDifficulty()` 同理；
- 覆盖必须满足 difficulty ∈ [1,5]、minutes ∈ [1,1440]；撤销覆盖用 `clearOverride`，不存在「传 0 偷偷清空」的隐式语义；
- 覆盖前必须已有评估行（`NotFound`），避免凭空写一个没有算法对照的人工值；
- 人工动作**不改写** `algorithm_*`，也不把 confidence 伪造成 1.0（ARCHITECTURE §9）。

## 6. 与学习计划的集成

`PlanRepository::listConfirmedKnowledge` 改为：

```sql
LEFT JOIN knowledge_effort_estimates e ON e.knowledge_id = k.id
COALESCE(e.user_difficulty, e.algorithm_difficulty, k.difficulty)
COALESCE(e.user_minutes,    e.algorithm_minutes,    k.estimated_minutes)
```

没有评估行时行为与 A09 完全一致（回归不破）；有评估行后，排课消费的是「有效估时」。B08 的自适应计划同样复用这条口径。

## 7. 数据质量

审计新增 `knowledge_effort_estimates` 计数与 `effort.knowledge` 孤儿检查：评估行指向已删除知识点时会被报出，而不是留在界面上成为空白条目。

## 8. 验证

- 本地门禁：19/19 套件、0 warning、280 项用例（新增 `kf_effort` 16 项）；
- 覆盖：特征计数、长文更高分、单调性、缺口不确定性与缺口列表、权重归一化与非法权重回退、人工覆盖保留算法值、重跑保留覆盖、撤销覆盖、覆盖校验与错误路径、排课消费有效估时、归档/候选排除、空主题说明、重开进程后持久化。

## 9. 已知限制

- 无估时金标准，**未做准确率评估**；当前只保证「可解释 + 单调 + 确定性」；
- 特征只覆盖库里已有的结构化信息，不理解内容语义（例如「证明复杂」本身）；
- 文本量对中文按字符计，长英文单词与代码片段的难度差异未单独建模；
- 权重是全局默认值，尚未按主题/用户画像自适应（可在后续批次基于真实学习时长校准）。
