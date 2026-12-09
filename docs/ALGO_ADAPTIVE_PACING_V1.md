# 算法文档 · 学习状态识别与动态调量（Adaptive Pacing v1）

- 算法版本：`adaptive-pacing/1`
- 立项：D18 ②（2026-12-09 用户指令）
- 落地批次：**B12**（依赖 B07 掌握度模型、B08 自适应计划 V2；本文档先行交付，实现随 B12）
- 模块归属：Planning（调量执行）+ Learning/Statistics（信号来源），不新增架构分层（ARCHITECTURE.md 不变）
- 合规声明：**纯传统算法，离线可复现，不依赖 LLM**。LLM 最多参与"解释文案措辞"（0003 §5 边界），且必须有证据锚点，不参与判定。

## 1. 目标

从学习行为记录中识别两种异常状态，并据此调整每日任务量：

| 状态 | 含义 | 典型信号 |
|---|---|---|
| `struggle` 学习吃力 | 内容难度/容量超出当前能力 | 实际耗时远超预估、正确率显著低于个人基线、同一知识点反复答错 |
| `burnout_risk` 倦怠风险 | 动力/精力下降，任务挤压 | 计划完成率走低、单次学习时长缩短、会话中断增多、学习间隔拉大 |
| `overloaded` 计划超载 | 计划本身排量过大 | 每日实际可用时间长期小于计划时长 |
| `normal` / `insufficient_data` | 正常 / 样本不足 | — |

输出**可解释**的调整建议（列出触发信号与原始数字），不静默改计划。

## 2. 算法规范（ENGINEERING_RULES §5）

### 2.1 输入

统一取最近 **W = 14 天**窗口（参数 `window_days`）：

| 数据 | 来源表（A02 v1 已建） | 用途 |
|---|---|---|
| 任务实际/预计耗时 | `study_records` + `daily_tasks.estimated_minutes` | 过载时长比 |
| 每日计划/实际完成 | `daily_tasks`（status、date） | 完成率、超载 |
| 作答正确性 | `question_records`（is_correct、answered_at） | 正确率及趋势 |
| 知识点级错误 | `question_records` + `questions.knowledge_id` | 反复错误的知识点 |
| 会话节奏 | `study_records.started_at/completed_at` | 单次时长、间隔、中断 |

前置条件：上述表存在且由 A10/A11 真实写入；B12 不使用任何伪造或随机数据。

### 2.2 信号定义（全部为透明公式）

记窗口内样本集合，`n` 为样本数。

| # | 信号 | 公式 | 触发阈值 | 最小样本 |
|---|---|---|---|---|
| S1 | 过载时长比 | `ovr = median(actual_min / planned_min)`（planned>0 的已完成任务） | `ovr > 1.4` | n ≥ 5 |
| S2 | 正确率下滑 | `drop = baseline_acc − acc_7d`；baseline = 全量正确率（不足时用 0.70 默认） | `drop > 0.15` 且 `acc_7d < 0.6` | 窗口作答 n ≥ 10 |
| S3 | 知识点反复错误 | 同一 knowledge_id 窗口内错误次数 | `fails ≥ 3`（列出该知识点） | — |
| S4 | 计划完成率 | `cpl = completed_tasks / planned_tasks`（按天聚合后取均值） | `cpl < 0.5` | 有任务的天数 ≥ 5 |
| S5 | 会话萎缩 | `med_session < 0.5 × daily_minutes`（当次实际学习分钟中位数） | 触发 | 有效会话 n ≥ 5 |
| S6 | 间隔拉大 | 最近 7 天学习日数 `d7` 相比其前 7 天 `d7'` | `d7 ≤ d7' − 2` 且 `d7 ≤ 2` | — |
| S7 | 计划超载 | 计划完成天数中 `Σplanned > 每日实际可用` 的占比（用户实际完成时长作为可用时间代理） | 占比 > 0.6 | 有任务的天数 ≥ 5 |

### 2.3 分类规则（无 ML，加权计票，可追溯）

- `struggle`：S1 与 (S2 或 S3) 同时成立；或 S1+S2+S3 中任意两项成立且第三项样本不足。
- `burnout_risk`：S4 与 (S5 或 S6) 同时成立。
- `overloaded`：S7 成立且 S1 不成立（超载但单任务不吃力 → 是计划问题不是能力问题）。
- 同时命中多个 → 按优先级 `struggle > burnout_risk > overloaded`，其余作为次要状态一并报告。
- 置信度：`confidence = min(1, n_total / n_min) × 信号一致性`（一致性 = 支持信号数 / 适用信号数）；< 0.5 时标记 `low_confidence`，仍输出但 UI 显示"仅供参考"。

### 2.4 输出

```text
PacingAssessment {
  state: normal | struggle | burnout_risk | overloaded | insufficient_data
  confidence: float
  signals: [ {id, triggered, value, threshold, sample_count} ]   // 全量，含未触发的
  adjustment: {
    daily_minutes_factor: float   // ∈ [0.5, 1.0]；仅降低，不擅自加量
    max_new_points_per_day: int   // 建议新知识上限
    review_ratio_delta: float     // 建议复习占比上调
    split_suggestions: [ {knowledge_id, reason, proposed_chunk_minutes} ]  // 简化建议
  }
  explanation: [string]           // 人话解释，逐条引用信号原始数字
}
```

**调量映射**（写死、可解释）：

| 状态 | daily_minutes_factor | 新知识上限 | 复习占比 |
|---|---|---|---|
| struggle | 0.7 | 1 | +0.1 |
| burnout_risk | 0.6 | 1 | +0.1 |
| overloaded | 按实际可用时间重算 | 不变 | 不变 |
| normal / insufficient_data | 1.0（不动） | 不变 | 不变 |

**知识点简化（S3 触发者进入 split_suggestions）**：
- 建议 = 拆分为 2–3 个 ≤10 分钟的小任务块（`proposed_chunk_minutes`），按证据段落切分；**只产生建议，不直接改知识点**——执行须经用户在 UI 确认（产品约束：自动建议 ≠ 用户确认）。
- 可选 LLM 增强（0003 边界内）：对确认拆分后的小块生成通俗释义，必须回指 evidence_span，无锚点即丢弃。

### 2.5 应用约束（硬性）

1. 调整只影响**未来日期**的任务分配；已完成任务与历史记录一律不动（产品约束）。
2. 用户锁定任务（`locked_by_user`）不参与重排。
3. 每次评估结果持久化（输入窗口、参数、信号值、结论、算法版本），可复查可撤销。
4. `insufficient_data` 时 UI 显示"数据不足"，不得显示虚构百分比（PRD §10）。
5. 所有阈值参数进 `user_settings`，默认值即本表；改参数不改结论结构。

### 2.6 参数

`window_days=14`、`min_samples`（各信号表）、`overrun_ratio=1.4`、`acc_drop=0.15`、`acc_floor=0.6`、`repeat_fail=3`、`completion_floor=0.5`、`session_ratio=0.5`、`gap_days=2`、`overload_ratio=0.6`、`factor_struggle=0.7`、`factor_burnout=0.6`。

### 2.7 复杂度与性能边界

单主题窗口内记录 O(百) 量级，全信号一遍线性扫描 O(N)；中位数 O(N log N)。任何主题下 < 50ms（M1 实测量级），UI 线程可同步调用（仍建议后台线程，B12 实现时定）。

### 2.8 失败与低置信度情形

- 任一信号样本不足 → 该信号标记 `insufficient`，不参与判定。
- 全部关键信号样本不足 → `state = insufficient_data`，adjustment 全为默认。
- 数据异常（负耗时、时间倒流）→ 剔除该记录并计日志（`warning`），不计入分母。
- 评估失败不得阻断学习流程：UI 退回显示普通计划 + "状态评估暂不可用"。

### 2.9 单元测试样例（B12 验收依据）

| 用例 | 输入 | 期望 |
|---|---|---|
| T1 空数据 | 无记录 | `insufficient_data`，不产生调整 |
| T2 吃力 | 6 任务 actual/planned ∈ {1.5,1.6,1.45,1.5,1.55,1.5}，正确率 7d=0.45（基线 0.75） | `struggle`，factor=0.7 |
| T3 倦怠 | 完成率 0.4（≥5 天），会话中位 15min < 0.5×45 | `burnout_risk`，factor=0.6 |
| T4 超载 | 完成率正常但 70% 天数计划超实际可用 | `overloaded`，按实际重算 |
| T5 样本不足 | 仅 2 天记录 | 信号全部 `insufficient`，`insufficient_data` |
| T6 反复错误 | KP-7 错 3 次 | `split_suggestions` 含 KP-7 且块时长 ≤10min |
| T7 冲突信号 | S4 触发但 S5/S6 未触发 | 不判 `burnout_risk`，报告"证据不足" |
| T8 异常数据 | duration=-5 的记录 | 该记录被剔除，结果与无它时一致 |

## 3. 与现有批次的关系

- B12 在 B07（掌握度）之后实现：掌握度给"吃力"提供更稳的分母；B12 的 factor 作为 B08 自适应计划的输入之一。
- 阶段一（A09/A10）期间不实现，但 A09 的容量检查、A10 的耗时记录**必须按本文档字段落库**，避免 B12 时返工（特别是 `study_records.duration_seconds`、`daily_tasks.locked_by_user` 已在 A02 v1 schema 中预留）。
