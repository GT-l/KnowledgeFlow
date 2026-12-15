# C05 高级考试与组卷 · 交付说明

> 后续更新：**D04** 已把开考 / 作答 / 交卷 / 超时 / 成绩 / 历史 / 趋势接入「限时考试」页（`docs/D04_EXAM_REPORT_UI.md`），并为 `ExamService` 增补只读 `find()` / `paper()` 接口；本文件保留服务层口径。

> 批次：C05（阶段三第六批）。依赖 B09（组卷引擎）、A11（判分）。
> 门禁：本地 **32/32 套件、0 warning、491 项用例**（478 → 491，新增 `kf_exam` 13 项）；schema v18 → **v19**（`exams`）。

## 1. 交付内容

| 层 | 文件 | 说明 |
|---|---|---|
| Domain | `Exam.h` | `Exam`/`ExamOptions`/`ExamStatus`/`ExamResult`/`ScoreBucket`/`ExamSummary`/`ExamAnalytics` |
| Infrastructure | `ExamRepository.{h,cpp}` | `exams` 读写（insert/find/findBySession/list/finish），交卷只更新 active 行 |
| Application | `ExamService.{h,cpp}` | 开考/交卷/超时/成绩分析/考试历史编排 |
| Database | `Database.{h,cpp}` | v19 迁移：`exams` + 两索引 |
| 测试 | `src/tests/test_exam.cpp` | `kf_exam` 13 项 |

## 2. 核心口径

1. **复用不重造**：组卷直接调 B09 `QuizCompositionService`（题目蓝图、覆盖率、难度分布、缺口七态都由它负责），判分直接调 A11 `QuizService::submitAnswer`（JSON 契约）。C05 只加「限时考试会话 + 成绩分析」。
2. **题库不足明确提示**：请求题量 > 可用题量时按**实际题量**开考，`shortfall` 如实落库并回传，不伪造题目；完全无可用已审核题目则拒绝开考（OutOfCapacity）。
3. **三种终态**：`active` → `submitted`（交卷）/ `expired`（超时）。已结束不可再交卷（AlreadyExists），防重复篡改成绩。
4. **成绩算法**：得分 = 正确数 / 实际题量 × 100（**未作答算错**），四舍五入取整；只统计真实 `question_records`，不编造。
5. **成绩分析**：按难度（题目自身字段）与知识点分桶，桶内写 total/correct/正确率；主题级趋势取已结束考试，按开始时间升序，`<3 场标 insufficientData` 且文案写「仅供参考」。
6. **C00 门禁**：归档主题不能开考；主题删除级联清考试记录。

## 3. schema v19

```sql
exams(id, subject_id → subjects ON DELETE CASCADE, name, paper_session_id,
      time_limit_minutes CHECK(>0), question_count, status CHECK(active|submitted|expired),
      started_at, ended_at, score CHECK(0..100), correct_count, answered_count,
      total_seconds, shortfall)
idx_exam_subject(subject_id, started_at)
idx_exam_status(status)
```

`paper_session_id` 同时关联 `quiz_papers.session_id` 与 `question_records.session_id`（B09 的 session 约定），成绩分析靠它取到真实答题流水。

## 4. 测试（`kf_exam` 13 项）

开考（组卷落记录 + 缺口 none）、题库不足如实报告实际题量、交卷按答题流水算 100 分、超时只答 1/2 题算 50 分且标超时、终态不可重复交卷、成绩按难度/知识点分桶、历史与趋势（3 场全对平均 100）、样本不足诚实提示、参数校验（题量/时限）、归档主题拒绝、级联删除。

## 5. 已知缺口与取舍

1. **限时是「记录时限 + 超时状态」，不是后台强制计时器**：倒计时/超时判定由 UI 层按 `startedAt + timeLimitMinutes` 判断后调用 `expire()`；D04 已在「限时考试」页接入（页面停留时每秒刷新、到期自动 `expire()`；关闭应用期间不判超时，重新载入时判定）。
2. **题目蓝图/覆盖率/难度分布完全来自 B09**：本批不重复实现，也不对这些指标做效度评估（沿用 B09 已知限制）。
3. **成绩是绝对正确率**：不是标准分/百分位，不跨考试比较难度（不同卷难度不同）。
4. **趋势样本要求 3 场**：少于 3 场明确标注仅供参考，不给「平均分 100」这种看似精确但无意义的结论。
5. **考试开始后题目变化不影响已存成绩**：成绩是交卷时的快照；试卷本身来自 B09 快照，可复查。
