# B10 学习分析可视化（热力图 / 正确率趋势 / 薄弱项 / 复习统计）

- 算法版本：`b10-analysis` / `b10-analysis-v1`
- 实现：`Domain/Analysis.h`、`Infrastructure/AnalysisRepository.{h,cpp}`、
  `Application/AnalysisService.{h,cpp}`、`Presentation/pages/{ActivityHeatmap,MyLearningPage,PlanPage,TodayPage,WrongPage,StatsPage}.{h,cpp}`
- 套件：`kf_analysis`（14 项：服务 7 + 界面 5 + 恢复/边界 2）
- 无数据库迁移（本批只读聚合，schema 仍为 v13）

## 1. 这一批解决什么问题

B00–B09 把「知识体系 + 计划 + 复习 + 组卷」都做成了库级能力，但界面上**我的学习 / 学习计划 /
今日任务 / 错题本 / 学习统计**五页仍是占位页——用户能看到算法结论，却无法点击操作。
B10 把五页接入真实服务，并补上唯一缺失的可视化：学习热力图与正确率趋势。

## 2. 数据口径（全部可追溯到记录）

| 指标 | 来源 | 聚合方式 |
|---|---|---|
| 每日学习分钟 | `study_records`（`completed_at` 非空） | `date(started_at)` 分组，`SUM(duration_seconds)`，分钟向下取整 |
| 每日完成任务数 | `daily_tasks.status='completed'` | 按 `daily_tasks.date` 分组计数 |
| 每日答题/答对 | `question_records` JOIN `questions` | `date(answered_at)` 分组，`COUNT(*)`、`SUM(is_correct)` |
| 薄弱项 | `knowledge_mastery`（B07 结论） | 直接复用 `MasteryService::weakPoints`（非 uncertain 且 < 0.55） |
| 复习统计 | `review_states` / `review_records` | 复用 `ReviewService::stats` |
| 题库/正确率/时长/计划 | 复用 `StatsService::summary` | 与 A12 同一口径，不在分析层另算一份 |

三条硬规则：

1. **无活动日补 0**：区间内每一天都出现在 `days` 里，0 是「确定没有学习」，不是缺失数据。
2. **趋势只画答题正确率**：B07 只持久化当前掌握度快照，没有历史序列，
   所以不画「掌握度曲线」——那是把代理指标冒充模型输出。
3. **样本不足不出点**：一天答题 < 3 次不画点、不插值，缺口数量写进 `gaps`。

## 3. 能力边界（刻意不做）

- **不做掌握度历史**：需要新增 `mastery_history` 表并由每次计算追加，属于数据模型变更，
  留到有真实需求时再评估（当前所有图表都能用答题流水解释）。
- **不做跨主题汇总**：分析以 `subject_id` 为边界；跨主题汇总会掩盖不同主题的样本量差异。
- **不做趋势预测/拟合**：样本方差与季节效应都未知，画回归线等于编造结论。
- **不把「学习时长」当掌握度**：热力图只表达投入，不表达效果；两者在页面上分开陈述。
- **时区**：按 UTC 日期聚合（`date(started_at)`）。跨时区用户可能看到 ±1 天偏移，
  已在 `Domain/Analysis.h` 注释中声明；不做本地时区猜测，保证同一数据库在任何机器上结果一致。

## 4. 缺口与降级（必须如实说）

| 情形 | 界面/返回 | 说明 |
|---|---|---|
| 区间内完全没有记录 | `gaps` 追加「没有已完成的学习记录或答题记录：热力图与趋势为空是真实结果，不是加载失败」 | 空状态与故障态必须能区分（沿用 FIX-04 F-27 口径） |
| 某天答题 < 3 次 | 不出点 + 「有 N 天答题不足 3 次」 | 不插值 |
| 掌握度尚未计算 | 「薄弱项为空不代表没有薄弱环节，请先执行一次掌握度计算」 | 不把「没算」显示成「没有薄弱项」 |
| 有知识点证据不足 | 「N 个知识点答题证据不足（少于 3 次），不计入薄弱项」 | 沿用 B07 的 uncertain 定义 |
| 复习状态未登记 | 「到期队列为空不代表已经复习完」 | 与 B06 口径一致 |
| 服务缺失/读库失败 | 页面渲染 `state=error` 的「不可用」说明 | 不伪装成空数据 |

## 5. 界面接入清单

| 页面 | 服务 | 关键交互 | objectName（供测试） |
|---|---|---|---|
| 我的学习 | `LearningService` + `StudyPlanService` | 记录时间线（倒序）、摘要 | `myLearningPage` / `myLearningList` / `myLearningSummary` |
| 学习计划 | `StudyPlanService` + `AdaptivePlanService` | 生成 / 重新生成 / 取消 / 预览重排 / 应用重排 | `planPage` / `planGenerateButton` / `planMetrics` / `planTaskList` |
| 今日任务 | `StudyPlanService` + `LearningService` | 开始 / 完成（真实耗时）/ 放弃 | `todayPage` / `todayTaskList` / `todayStartButton` |
| 错题本 | `StatsService` | 按题目聚合的错题只读视图 | `wrongPage` / `wrongList` |
| 学习统计 | `AnalysisService` | 热力图 / 趋势 / 薄弱项 / 复习统计 / 缺口 | `statsPage` / `statsHeatmap` / `statsGaps` |

容量不足的提示保留 A09/FIX-05 口径：显示「未排 N 项 + 预计延长天数 + 所需每日分钟数」，
不允许显示成「计划已全部安排」。设置页仍属 C07，保持显式占位。

## 6. 本批未验证

- 真实用户数据下的图表可读性（无真实语料，只有构造数据）。
- Windows/macOS 真机 DPI 与深色模式下的配色对比度（L5 真机验收，C10 前完成）。
- 研讨级结论：热力图与学习效果的相关性未做统计检验，**不作为学习建议依据**。
