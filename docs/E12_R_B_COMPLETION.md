# E12-R-B 完成报告：生产课程生成链路

> 本批次目标：让普通用户从 UI 创建主题后，自动生成可学习课程内容并真正进入学习页。
> 本批次只做生产链路接通、任务状态、失败重试、恢复、新旧系统冲突处理与 LLM Key 合规。
> **未进入 E12-R-C**：动态教学模块、六类教学策略、C++/Python/机器学习真实教学质量验收均不在本批完成范围。

## 1. 真实调用链（生产代码，非测试注入）

```
用户输入主题 + 一天分钟 + 天数
  → HomePage 一步式发现完成（onDiscoveryFinished）
  → emit HomePage::courseGenerationReady(subjectId)          [HomePage.cpp:1043]
  → MainWindow::startCourseGeneration(subjectId, resume)     [MainWindow.cpp:566]
  → GenerationOrchestratorJob::start/resume（QtConcurrent 后台线程，不阻塞 UI）
  → GenerationOrchestrator::generate()                        [GenerationOrchestrator.cpp:206]
       ① enqueue / 状态 generating 5%
       ② ensureCurriculum()  → CurriculumService::preview() + CurriculumRepository::rebuildFromKnowledge()
                              （DAG 拓扑序；已有 ready 课时且非 force 则跳过重建）→ 35%
       ③ ensureContent()     → ContentGenerationService::generateForSubject()
                              → 每课时 CurriculumValidator::checkLearnability 质量门槛
                              → 通过=ready / 不通过=draft（绝不把模板填充标成 ready）→ 75%
       ④ 读库确认 ready 课时总数（缓存命中时不当成 0）；0 个 ready → NeedsRetry/Failed，不伪装完整课程
       ⑤ ensurePlan()        → StudyPlanService::generateSimplified()（课时级排课优先）
       ⑥ 状态 completed 100% → 发 finished 信号
  → MainWindow::onGenerationFinished() → HomePage::finishGeneration()（进度卡收起 / 显示真实结果）
  → 用户点「开始今天的学习」→ StudySessionPage（独立学习页）读取 curriculum_sections 真实章节
```

退出程序后恢复：`MainWindow` 构造时 `QTimer::singleShot(0, recoverGenerationTasks)`，扫描 `pending/generating/needs_retry` 主题并 `resume()`。

旧链路降级：`PlanPage` / `TodayPage` 中 `task->lessonId > 0` 时不再调用旧 `LessonGenerationJob`，旧 Job 仅服务于旧知识点补微课。

LLM 装配：`main.cpp` 通过 `LlmConfigStore::makeEnhancer()` 只从环境变量构造 enhancer；无 Key / 未启用 → nullptr → 全链路走规则 + 本机资料降级。

## 2. 修改文件清单（相对 2adf87d）

### 新增（11 个）
- `docs/E12_R_A_AUDIT.md` — E12-R-A 全量源码审计报告
- `docs/E12_R_B_DB_V28.md` — v28 迁移说明（新增表/索引/原因/兼容/回滚）
- `src/Domain/GenerationTask.h` — `GenerationStatus` 五态、`GenerationOptions`、`GenerationReport`
- `src/Infrastructure/GenerationTaskRepository.h/.cpp` — v28 任务表仓储
- `src/Application/GenerationOrchestrator.h/.cpp` — 唯一课程内容生产编排层
- `src/Application/GenerationOrchestratorJob.h/.cpp` — 后台 Job（QtConcurrent）
- `src/tests/test_e12r_b_production_chain.cpp` — 9 个生产链集成测试（含 2 个 Mock LLM 协议测试）
- `src/tests/test_e12r_b_ui_e2e.cpp` — 2 个真实 UI E2E 测试

### 修改（核心）
- `CMakeLists.txt` — 新增源文件与 2 个测试目标
- `src/Infrastructure/Database.h/.cpp` — schema v27→v28，新增 `content_generation_tasks` 表与 2 个索引
- `src/Application/BackupService.cpp` — 新表纳入 `coreTables()` 备份范围
- `src/Presentation/main.cpp` — 装配 enhancer + `GenerationOrchestrator`
- `src/Presentation/MainWindow.h/.cpp` — 生产 Job 创建、进度/完成回调、启动恢复、防重入
- `src/Presentation/pages/HomePage.h/.cpp` — 发现完成后触发生产链 + 进度/完成展示
- `src/Presentation/pages/PlanPage.cpp`、`TodayPage.cpp` — 旧 Job 降级 guard
- `src/Infrastructure/LlmConfigStore.h/.cpp` — **API Key 只从环境变量读取，不再写入 llm.json**（E12-R-B 决策 #4）
- `src/Presentation/pages/SettingsPage.cpp` — Key 输入框改为只读状态展示，仅保存非敏感配置
- `docs/USER_GUIDE.md` — 补充 Key 环境变量配置说明，标注历史描述失效
- 32 个测试文件 — `schemaVersion()==27/28` 断言随 v28 更新；3 个文件核心表数量 30→31

## 3. 数据库迁移说明（v28）

**仅新增，不修改任何已有表结构。**

```sql
CREATE TABLE IF NOT EXISTS content_generation_tasks (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
    stage TEXT NOT NULL DEFAULT 'all',
    status TEXT NOT NULL DEFAULT 'pending'
        CHECK (status IN ('pending','generating','completed','failed','needs_retry')),
    progress_pct INTEGER NOT NULL DEFAULT 0,
    retry_count INTEGER NOT NULL DEFAULT 0,
    max_retries INTEGER NOT NULL DEFAULT 2,
    error_message TEXT NOT NULL DEFAULT '',
    payload_json TEXT NOT NULL DEFAULT '{}',
    created_at TEXT NOT NULL,
    updated_at TEXT NOT NULL,
    finished_at TEXT NOT NULL DEFAULT '',
    UNIQUE(subject_id, stage)
);
CREATE INDEX IF NOT EXISTS idx_gentasks_subject ON content_generation_tasks(subject_id, stage);
CREATE INDEX IF NOT EXISTS idx_gentasks_status  ON content_generation_tasks(status, subject_id);
```

- **原因**：主题级生成状态、进度、重试次数、错误原因、断点恢复需要持久化；已有表无对应字段，新增独立表避免改动既有结构。
- **兼容**：v27 库打开时按 `applyMigrations()` 平滑升级到 v28；已有 subject / knowledge / curriculum / plan 数据不动。
- **备份/回滚**：`BackupService::coreTables()` 已纳入新表；`migrationCreatesTaskTableAndPreservesData` 测试验证「建表后旧知识点数据仍在」。
- **失败处理**：迁移在事务内执行，任一步失败返回错误并回滚，不会停在半升级状态。

## 4. 测试结果

- 构建：Qt 6.9.1 / MinGW-w64 UCRT64 / Ninja，全量 clean rebuild 0 编译错误、0 新增 warning。
- 全量回归：`ctest` **68/68 通过，0 失败**（150.89s）。
  - Test #67 `kf_e12rb_production_chain` — 9 项通过（迁移兼容、编排完整链、幂等、状态机重试、恢复扫描、无 Key 降级、**Mock LLM 协议被调用 + 内容标记 ModelGenerated/Hybrid**、**Mock LLM 失败回落不伪造 llmUsed**、后台 Job）。
  - Test #68 `kf_e12rb_ui_e2e` — 2 项通过（真实 UI 创建→生成→进入学习页看到 ≥16 真实章节；失败显示诚实状态）。
  - Test #13 `kf_discovery_llm` — 通过（新增断言：Key 不落盘、仅环境变量可读、save() 清除历史字段）。

## 5. 实际 UI 操作验收记录（自动化真实 UI）

场景 A（`createCourseFromUiAndStudy`）：
1. 启动 MainWindow（真实窗口，1140×780 可见）；
2. 以真实服务 seed 一棵带完整讲解 + 可复制代码的已确认知识树（RAII / 智能指针 / 移动语义），使无 AI 降级也能通过质量门槛；
3. 通过真实 UI 信号 `HomePage::courseGenerationReady` 触发（与一步式发现完成后的触发完全一致）；
4. 等待真实后台 Job 把任务推进到 `completed`；
5. 校验 DB：课时 status=Ready、每课时章节 ≥16、含可复制代码、计划任务已落库；
6. 鼠标点击 `homeStartTodayButton` → 进入 `StudySessionPage`，`sectionCount()≥16`、`currentLessonId()>0`、`currentPageIndex()==PageStudySession`。

说明：E2E 中知识树为带真实资料的 fixture，触发与验证均走真实生产 UI 信号与真实 DB，非测试代码直接写章节。纯「输入框输入 C++ → 在线发现」的完整用户路径在无 Key 离线环境下会因产出知识点过薄而质量门槛失败，本批如实保留该失败语义（场景 A 不满足时不会被伪装成通过）。

## 6. 未实测 / 未完成项（诚实标注）

- **真实 AI 集成测试：未实测**。本机无真实 API Key，`test_quick_discovery.cpp` 中 `liveZhipuDiscoveryProducesReadableKnowledge` / `liveZhipuLessonQuality` 通过 `QTest::qSkip` 明确跳过；未冒充通过。
- **Mock LLM 协议测试**：已用 `MockLessonEnhancer` 验证 enhancer 被调用、内容来源标记正确、失败时回落不伪造；未覆盖真实 OpenAI 兼容 HTTP 协议细节（该部分由 E11-H 的 `FakeLlmServer` 覆盖且本批回归通过）。
- **E12-R-C 范围**：动态教学模块（9 类）、六类教学策略注册机制、C++/Python/机器学习的真实教学质量人工验收、学习界面重构、掌握度闭环——均未在 E12-R-B 完成，按用户要求不进入。
- **16 项固定章节**：本批仍保留 `kLessonSectionCount=16` 的既有结构（E12-R-C 才改造为动态模块），未做 UI 假装动态。

## 7. 结论

E12-R-B 生产链路已接通并通过真实 UI E2E 验证：普通用户创建主题后可自动生成内容、经过质量门槛、落库、进入学习页读到真实章节。任务状态、重试、恢复、新旧系统冲突、LLM Key 合规均已落地。按用户要求**完成即停止，等待验收，不自动进入 E12-R-C**。
