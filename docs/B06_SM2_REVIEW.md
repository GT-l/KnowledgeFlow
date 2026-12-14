# B06 SM-2 复习引擎

> 批次：B06 ｜ 算法版本：`b06-sm2-v1` ｜ schema：v10（`review_states`）
> 代码：`src/Domain/Review.h`、`src/Infrastructure/Sm2Scheduler.*`、`ReviewRepository.*`、`src/Application/ReviewService.*`
> 测试：`src/tests/test_review.cpp`（18 项，`kf_review` 套件）

## 1. 目标与边界

按 SM-2 维护每个知识点的「下次复习时间」，并回答：

1. 评 0–5 分后，间隔从多少变成多少、为什么？
2. EF 怎么变、有没有下限？
3. 忘了一次会不会把长期难度判断也清零？
4. 今天该复习哪些？逾期几天？

**只做记忆调度，不判断理解能力。** 「复习间隔变长」不等于「掌握了」——掌握度由 B07 单独估计，两者输入不同、结论也可能不同（例如能按时复习但测验一直错）。

## 2. 评分映射（0–5）

| 分值 | 含义 |
|---|---|
| 5 | 完全记得 |
| 4 | 犹豫后正确 |
| 3 | 勉强正确 |
| 2 | 错误，但看到答案能想起 |
| 1 | 错误，想不起来 |
| 0 | 完全空白 |

`quality < 3` 视为失败；`≥ 3` 视为成功。映射本身由调用方决定（B09 组卷后再接），引擎只接受整数并强校验范围。

## 3. 状态更新规则

```
EF' = EF + (0.1 − (5−q) × (0.08 + (5−q) × 0.02))，下限 1.3

成功（q ≥ 3）：
  repetition' = repetition + 1
  1 次 → 1 天；2 次 → 6 天；之后 → round(上次间隔 × EF')
  间隔上限 maxIntervalDays（默认 365）

失败（q < 3）：
  repetition' = 0
  间隔' = 1 天
  lapses' = lapses + 1
  EF 仍按公式下调（EF 是「这个知识点对你有多难」的长期量，
  一次失败不应该把它重置成初始值）

到期日 = 复习日 + 间隔（日历加法，不做 30 天近似）
```

性质（有测试守着）：首次 1 天、第二次 6 天、第三次按 EF 增长；EF 有 1.3 下限；间隔有上限；闰日/跨月按日历；同一输入同一输出。

## 4. 持久化

| 表 | 作用 |
|---|---|
| `review_records`（v1 起） | 事实流水：每次评分一行（quality / 前后间隔 / EF / 时间 / 算法版本），**永不更新** |
| `review_states`（v10 新增） | 当前状态：一个知识点一行（UNIQUE），到期队列与 EF 从这里读 |

两者在**同一事务**写入：只写流水会让到期队列不变，只写状态会丢历史。

## 5. 日期与时间

- 复习日期由调用方传入（`QDate`），引擎不读系统时间——跨月、闰日、指定日期补录都可测；
- `last_reviewed_at` / `updated_at` 用 ISO 8601 UTC（`Database::nowIsoUtc()`），界面负责本地时区展示；
- 到期判断用 `due_date <= 查询日期`，`overdueDays = 查询日期 − 到期日`（0 = 今天到期）。

## 6. 到期队列

```sql
review_states s JOIN knowledge_points k
  ON k.id = s.knowledge_id AND k.review_status='confirmed' AND k.merged_into_id IS NULL
WHERE s.subject_id = ? AND s.due_date <= ?
ORDER BY s.due_date ASC, k.importance DESC, s.knowledge_id ASC
```

- 只复习**已确认**知识点；
- 排序：逾期久的优先，其次重要性高的；
- `limit` 由调用方给（B08 用时间预算裁剪），0/-1 表示不限；
- 队列为空就返回空，不塞未到期项凑数。

`enroll(subject, dueDate)` 为尚未建立状态的已确认知识点建初始状态（到期日 = dueDate），幂等，返回本次新建数量。

## 7. 错误路径

| 场景 | 结果 |
|---|---|
| quality ∉ [0,5] | `InvalidArgument` |
| 日期无效 | `InvalidArgument` |
| 知识点不存在 | `NotFound` |
| 知识点是候选/已归档 | `InvalidArgument`（候选还没定稿，复习它没有意义） |
| 尚未登记状态就评分 | 允许：视为今天首次复习，从 EF 2.5 开始（不静默跳过） |

## 8. 验证

- 本地门禁：20/20 套件、0 warning、298 项用例（新增 `kf_review` 18 项）；
- 覆盖：首次/第二次/第三次间隔、q=5 与 q=3 的 EF 变化、失败重置与 lapses、EF 下限、间隔上限、闰日与跨月、非法分数/日期、试算不落库、评分写流水+状态、未登记直接评分、候选拒绝、到期队列过滤与排序与 limit、enroll 幂等、空主题统计不编造均值、重启后状态持久化。

## 9. 已知限制

- 未做「复习效果」评估（缺真实遗忘曲线数据）；参数是经典 SM-2 默认值，尚未按用户校准；
- SM-2 不区分题目难度与知识点难度，只吃评分本身；
- 时区按 UTC 记录，跨时区用户在午夜前后可能看到「今天/明天」差异（界面按本地日期查询可缓解）；
- 未接入界面（B06 只交付服务层与调度算法）；复习页属后续批次。
