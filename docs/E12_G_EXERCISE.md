# E12-G：练习、自测与结果反馈（六种题型 / 判分 / 错因 / 重学推荐）

> 日期：2026-12-19
> 范围：schema v25 → v26（`lesson_exercises`）、`Domain/Exercise.h`、`ExerciseRepository`、
> `ExerciseService`（从真实章节派生六种题型 / 判分与错因 / 针对性重学推荐 / 自测默认不显示答案）。

## 1. 根因（E12-A §4 + §5）

旧流程只有「3 个 QLabel 的内容面板」：自测题的参考答案直接拼进正文（`formatLessonContent`），
用户未作答就能看到答案；没有题目实体、没有判分、没有错因、答错后不知道该重看哪一节。
题型只有单选/判断等零散枚举，缺简答与编程题。

## 2. 实现

### 2.1 数据层（schema v26）

- 新增 `lesson_exercises` 表：
  - `lesson_id REFERENCES curriculum_lessons(id) ON DELETE CASCADE`，
    `knowledge_id REFERENCES knowledge_points(id) ON DELETE SET NULL`；
  - `question_type CHECK IN ('single','multiple','judge','blank','short_answer','coding')`；
  - `stem`、`options_json`、`answer_json`、`explanation`、`wrong_reason`；
  - `difficulty CHECK BETWEEN 1 AND 5`、`source CHECK IN ('generated','user','verified')`、`created_at`；
  - 索引 `idx_lexercises_lesson(lesson_id, id)`、`idx_lexercises_knowledge(knowledge_id)`。
- `BackupService::coreTables()` 纳入 `lesson_exercises`（27 → 28）。
- 未改旧表：答案/解析/错因与题干同表，读取时由服务按 `includeAnswers` 过滤。

### 2.2 领域与仓储

- `Domain/Exercise.h`：`ExerciseType` 六种题型（`single/multiple/judge/blank/short_answer/coding`）
  与 `toString/exerciseTypeFrom/exerciseTypeLabel/allExerciseTypes`；`Exercise`、`ExerciseResult`
  （`correct/partial/score/wrongReason/feedback/correctAnswerText/explanation/recommendedSections/
  recommendedLessonId/recommendedKnowledgeId`）。
- `Infrastructure/ExerciseRepository`：`insert/find/listForLesson/removeGeneratedForLesson/remove`；
  只做持久化与 JSON 映射。

### 2.3 应用层 `ExerciseService`

**出题纪律：只从课时已落库的真实章节文字派生，内容不足就不出对应题型，不用占位题凑数。**

| 题型 | 真实素材来源 | 生成规则 |
|---|---|---|
| 单选 | 常见误区 + 概念卡/核心原理 | 误区原文作正确项（「哪一项是常见误区」），概念/原理陈述作干扰项；选项按 `lessonId` 轮转，正确答案不恒为 A |
| 多选 | 概念卡/核心原理 + 常见误区 | ≥2 条正确陈述 + ≥1 条误区作错误项（至少 2 对 1 错才出题） |
| 判断 | 概念卡 + 常见误区 | 概念对拼「「术语」是定义」→ 真；误区拼「学习时应当…」→ 假 |
| 填空 | 概念卡概念对 | 概念卡「术语——定义」/「A 是 B」句挖空术语 |
| 简答 | 自测（`self_check`） | 拆题目与「参考答案」，参考答案切出要点词（关键词）作判分依据 |
| 编程 | 示例围栏代码块 | 抽取关键标识符（函数/类型名）作结构要求 + 参考实现；**结构判定，不实际编译运行** |

- `generateForLesson`：先读课时所属主题过归档只读门禁；同事务内先清旧 `generated` 题
  （保留 `user/verified` 手工题），再写入新题；事务开在 `acquireForCurrentThread()` 连接上。
- `listForLesson(includeAnswers=false)`：**自测默认不显示答案**，`answerJson/explanation/wrongReason`
  全部不下发；`includeAnswers=true` 才返回（供教师/复盘）。
- `submitAnswer`：不写数据库（掌握度由 E12-H 闭环消费），按题型判分并返回
  `correct/partial/score/wrongReason/feedback/correctAnswerText/explanation/recommendedSections`：
  - 单选/多选：单选下标精确匹配；多选按交并比给分，区分「漏选 / 多选（选了错误项）/ 错选且漏选」；
    答错推荐重学「概念卡 / 常见误区」；
  - 判断：布尔精确匹配，答错给正确判断 + 原文出处；推荐「常见误区 / 概念卡」；
  - 填空：规范化（去标点空白、忽略大小写）后与可接受答案比对，答错给出参考答案与概念卡出处；
  - 简答：按参考答案要点词覆盖度判分（原文命中记 1，否则按字符二元组覆盖率；≥60% 且无漏点判对，
    ≥25 给部分分，否则判错），缺什么要点就列出什么；推荐重学「自测 / 概念卡」；
  - 编程：按 `requiredTokens` 词边界匹配（70%）+ 括号配对/多行/长度结构分（30%），
    区分关键结构缺失、括号不匹配、两者兼有、实现过短；推荐重学「示例 / 示例讲解」；
    参考实现作为 `correctAnswerText` 返回。
- `createExercise`：手工题校验（合法题型、非空题干、选项数与答案下标、判断布尔、填空答案、
  简答参考、编程 requiredTokens、来源限 `generated/user/verified`）；`removeExercise` 先过归档门禁。
- `isValidResponse(type, responseJson)`：界面提交前的格式校验（单选恰 1 个非负整数下标、
  多选非空、判断布尔、填空/简答非空文本、编程非空代码）。
- `algorithmVersion() = "e12g-exercise-v1"`。

### 2.4 已有限制（如实标注）

- 简答判分为**要点词覆盖 + 二元组近似**，不理解语义；参考答案是模板句时判分偏宽或偏严，
  需结合 E12-H/后续 LLM 增强，本批未接入 LLM。
- 编程题只做结构判定（标识符 + 括号配对 + 长度），**不编译、不运行**。
- 本批未改界面：`StudySessionPage` 展示/作答练习的交互留待 E12-I 统一信息架构时接入。

## 3. 测试（`src/tests/test_e12g_exercise.cpp`，11 槽 + init/cleanup，共 13 项通过）

1. 六种题型从真实 16 项章节派生；题干/答案/解析/错因非空；单选/多选选项数量与答案约束；判断题真/假各一
2. `listForLesson(false)` 答案/解析/错因全部隐藏，`includeAnswers=true` 才下发
3. 重新生成只替换 `generated` 题，`verified` 手工题保留；旧自动题 id 不再存在
4. 单选答对/答错、多选全对/漏选（partial）/多选错误项/完全错选；重学推荐与知识点回传
5. 判断真/假判分、填空正确/错误判分与反馈文案
6. 简答：完整覆盖判对、只答一半 partial 且列出缺失要点、跑题判错
7. 编程：结构完整判对、缺关键标识符 partial、括号不匹配、两者兼有；参考实现回传
8. 响应格式校验（六种题型合法/非法）、非法 JSON/越界下标/不存在题目错误码
9. 手工题创建校验、删除、重复删除 NotFound；无章节课时不出题（InvalidArgument）
10. 归档主题只读：生成/新增/删除 PermissionDenied，读取与判分不受影响
11. schema v26 断言、备份核心表 28 张含 `lesson_exercises`、DDL 列与 CHECK 约束拒绝非法题型/来源
12. 既有 62 槽全部回归通过

## 4. 验证

- 本地全量门禁：**63/63 套件通过、0 warning**（macOS arm64 / Qt 6.9.3 / Ninja）。
- schema v25 → v26；版本保持 0.0.13，未打 tag（E12-J 统一发 v0.1.0）。
- 限制：掌握度→复习→自适应闭环在 E12-H；界面接入在 E12-I；简答/编程判分为规则近似（见 §2.4）。
