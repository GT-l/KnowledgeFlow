# E11-I 验收记录：异步发现任务、进度、暂停/继续/取消与断点续跑

> 日期：2026-12-16
> 代码基线：`df56e7e`（E11-H 提交后）；版本仍 **0.0.4**（E11 开发期保持，全部批次完成发版 v0.0.5）
> 依据：`docs/E11_MASTER_PLAN.md`（E11-I 行；D-E11-1、D-E11-5、D-E11-8）
> 范围：**仅 E11-I**（`KnowledgeDiscoveryJob`：QtConcurrent 后台线程 + 主线程轮询 Mailbox 发信号 + pause/resume/cancel + 析构有界等待 + 工作线程数据库连接回收 + 检查点续跑；无 schema 变更）
> 状态：**本地验收通过**（51/51 套件、0 warning、738 项用例、`build-e11d`；E11-I 4/4 变异测试被捕获；CI run `49791112068`（head `5c5941a`）三车道 success、release skipped）

---

## 1. 本批交付内容

| 交付 | 文件 | 说明 |
|---|---|---|
| 异步发现任务 | `src/Application/KnowledgeDiscoveryJob.{h,cpp}`（新增） | `QObject` 包装 `KnowledgeDiscoveryEngine::run`：`start(taskId)`、`pause()`、`resume()`、`cancel()`、`isRunning()/isPaused()/taskId()`；信号 `progress(...)`、`paused()`、`resumed()`、`finished(errorCode, errorMessage, stopReason, nodesAdded, nodesDuplicate, pagesFetched, pagesFailed, queriesExecuted, candidatesCreated)` |
| 构建 | `CMakeLists.txt`（修改） | `kf_core` 增 `KnowledgeDiscoveryJob.{h,cpp}`；新增测试目标 `kf_discovery_async_tests`（add_test `kf_discovery_async`，链接 `kf_core Qt6::Test Qt6::Sql Qt6::Concurrent`） |
| 测试 | `src/tests/test_discovery_async.cpp`（新增，10 项） | 8 个测试槽 + init/cleanup；全部离线 fixture，不访问外网；全量 728 → **738** |

**明确未改动**：`Presentation/*` 页面装配与 UI（留 E11-J）、`Database`（**无 schema 变更，仍 v22**）、`KnowledgeDiscoveryEngine` 同步语义、Provider、`AcquisitionService`、`resources/*`、`project VERSION 0.0.4`、tag / Release。

---

## 2. 线程模型与信号顺序

- **主线程（UI）**：拥有 `KnowledgeDiscoveryJob`（QObject 存活于创建线程）。`QFutureWatcher<Outcome>::finished` 与 40ms `QTimer` 均在主线程回调；所有 `progress`/`finished` 信号在主线程发出。
- **工作线程**：`QtConcurrent::run` 按值捕获 `Database*`、`DiscoverySourceCallbacks`、`std::shared_ptr<DiscoveryControl>`、`std::shared_ptr<Mailbox>` 与 `taskId`，**不捕获/不访问 `this`**（Job 提前析构也安全）。
- **Mailbox**：工作线程在引擎进度回调中仅做 `QMutex` 保护的批量追加（上限 256 条，超出丢弃并计数 `dropped`，防止 UI 卡顿时内存无界增长）；主线程 `drainProgress()` 交换队列后逐条 emit。
- **信号顺序保证**：`onFinished()` 先调用 `drainProgress()` 排空剩余进度，再发 `finished`，因此每批任务 `progress` 序列（含 `understanding` … `done`）严格先于 `finished` 到达；`finished` 的 `stopReason` 经 `discoveryStopReasonToString` 转为 `completed/max_depth/.../cancelled/failed`。
- **任务收尾**：工作线程 lambda 内 `ThreadConnectionGuard` 在返回前调用 `Database::releaseCurrentThreadConnections()`，回收线程池线程的 SQLite 线程私有连接（避免长期占用 `-wal/-shm`）。

---

## 3. 控制语义

| 调用 | 语义 |
|---|---|
| `start(taskId)` | 每个 Job 仅允许启动一次，重复调用忽略（`taskId()` 保持首次值）；创建新的 `DiscoveryControl` 并清空 mailbox 标志；`taskId` 不存在/非法由引擎以错误返回，仍通过 `finished` 收尾 |
| `pause()` | 调用 `DiscoveryControl::pause()`，引擎在安全点（节点循环、查询前、抓取前后）阻塞等待，暂停期间不发起新查询/抓取；首次暂停 emit `paused()`，重复暂停不重复 emit；未启动/已结束时为 no-op |
| `resume()` | 调用 `DiscoveryControl::resume()` 唤醒等待，若曾暂停 emit `resumed()` 并清零标志 |
| `cancel()` | 调用 `DiscoveryControl::cancel()`（终态，立即唤醒暂停等待）；引擎保留已落库结果与 pending 节点，任务/运行状态写 `cancelled`，`finished` 的 `stopReason="cancelled"`；`errorCode=0`（取消属正常停止） |
| 析构 | 先取消、停止轮询、断开 watcher，再对进行中的 future 做**有界等待**（`QDeadlineTimer` 3 秒，每 10ms 轮询）；即使超时，工作线程只持有 shared_ptr 与 `Database*`，不会悬挂访问已销毁的 Job |
| 续跑 | 引擎逐条落库即检查点；取消/中断后对同一 `taskId` 用新 Job 再次 `start`，只处理 `pending` 节点并创建新的 `discovery_runs` 记录（runIndex 递增） |

---

## 4. 测试与验收

- 新增 `kf_discovery_async` 套件（10 项 = 8 槽 + init/cleanup，全部离线 fixture）：
  1. `asyncJobEmitsProgressOnMainThreadBeforeFinished`：进度先于 `finished`、全部信号在主线程发出（DirectConnection 线程断言）、阶段覆盖 understanding/searching/fetching/extracting/done、计数与同步引擎一致（nodesAdded=4、pagesFetched=5、queries=5、candidates=5）、完成后线程连接集合回到启动前、任务/节点均为 Completed/Expanded；
  2. `asyncJobDoesNotBlockEventLoop`：回调加 15ms 搜索 + 25ms 抓取延时，期间主线程 5ms 定时器持续触发（计时/运行中计时 >3 次）且运行中可收到进度；
  3. `asyncJobPauseStopsNewQueriesAndResumeContinues`：启动即暂停 → 暂停后两段等待搜索计数保持不变且任务不结束、`isPaused()`/`paused()` 仅一次；继续后 `resumed()` 发出、搜索计数最终 5、完成与节点新增 4；
  4. `asyncJobCancelKeepsResultsAndCancelledState`：主线程运行中取消 → `stopReason="cancelled"`、任务/运行状态 Cancelled、结果与节点保留、线程连接已回收；
  5. `asyncJobResumesFromDatabaseCheckpointWithNewJob`：先由同步引擎制造取消检查点（内存管理 pending），新 Job 对同一 taskId 续跑：仅补跑 4 次查询、节点新增 3、最终 5 节点全部 Expanded、runs 为 `[Cancelled(runIndex=1), Completed(runIndex=2)]`、任务恢复 Completed；
  6. `asyncJobDestructorBoundedWaitAndReleasesThreadConnections`：抓取回调忽略取消且耗时 250ms，运行中析构 → 等待有界（<3s）、线程连接集合回到启动前、任务/运行落库为 Cancelled；
  7. `asyncJobInvalidTaskIdFinishesWithError`：不存在的 taskId → `finished(NotFound)` 且消息非空、`stopReason` 为空；taskId=0 → `finished(InvalidArgument)`；均不卡住；
  8. `asyncJobIgnoresDoubleStartAndNoOpControlBeforeStart`：启动前 pause/resume/cancel 为安全 no-op 不发信号；重复 `start(999999)` 被忽略（`taskId()` 不变、仅一次完成、errorCode=0）；完成后控制调用不再生效。
- 本地全量门禁：**51/51 套件通过、0 warning、738 项用例**（`build-e11d`，`warnings.txt` 0 字节）。
- 变异测试 **4/4 被捕获**（备份 `/tmp/e11i_mut_backup/KnowledgeDiscoveryJob.cpp`，恢复后 `diff -q` 一致并复跑全绿）：
  1. `onFinished` 不先 `drainProgress()` → 2 项失败（`asyncJobEmitsProgressOnMainThreadBeforeFinished`、`asyncJobResumesFromDatabaseCheckpointWithNewJob`）；
  2. 析构不调用 `cancel()` → 1 项失败（`asyncJobDestructorBoundedWaitAndReleasesThreadConnections`）；
  3. `pause()` 不调用 `DiscoveryControl::pause()` → 1 项失败（`asyncJobPauseStopsNewQueriesAndResumeContinues`）；
  4. 移除 `ThreadConnectionGuard`（不回收线程连接）→ 3 项失败（`asyncJobEmitsProgressOnMainThreadBeforeFinished`、`asyncJobCancelKeepsResultsAndCancelledState`、`asyncJobDestructorBoundedWaitAndReleasesThreadConnections`）。
- 无 schema 变更（仍 v22）；版本保持 0.0.4、未打 tag、未发 Release。

### CI 记录

- commit：`5c5941a`
- main run：`49791112068`（2026-12-16T11:57:51Z ~ 12:07:48Z，conclusion **success**）
- 三车道（macOS arm64 / macOS Intel x64 / Windows x64）：全 **success**（macOS arm64 11:58:34Z ~ 12:01:00Z；macOS Intel x64 11:58:34Z ~ 12:07:47Z；Windows x64 11:58:35Z ~ 12:05:14Z）
- release job：skipped（非 tag，本批不打 tag、不发 Release，版本保持 0.0.4）

---

## 5. 已知限制

- 进度抽取周期为 40ms，极短任务（<40ms）的中间进度在 `onFinished` 中一次性补发，不保留逐事件时间间隔。
- 暂停只在引擎安全点生效：正在执行中的单次搜索/抓取不会被中断（需要中断用取消）；取消也只能在当前回调返回后生效。
- 析构等待上限 3 秒；若外部回调长时间阻塞且不响应取消，Job 析构会超时返回，后台线程会继续运行至回调返回后自回收（工作线程不访问 Job 对象，安全但任务可能晚于 Job 生命周期结束）。
- 单任务单 Job 实例；取消后恢复需新建 Job（应用重启/重新进入任务页时同样从数据库检查点续跑）。
- 尚未接入 UI（E11-J 负责页面装配与按钮接线）与 LLM 自动调用装配。

---

## 6. 下一步

**E11-J 知识发现界面、统一入口与离线基准**：`AcquisitionPage` 五区升级（主题配置 / 关键词计划 / 采集与发现进度 / 知识树预览 / 候选进「知识体系」审核）、`MainWindow`/`main.cpp` 装配发现服务与 Provider、`kf_discovery_ui` 测试、`kf_discovery_benchmark` 离线基准、`docs/E11_BENCHMARK_RESULTS.md`、`docs/E11_KNOWLEDGE_DISCOVERY.md`、README/USER_GUIDE/KNOWN_LIMITATIONS 更新。
