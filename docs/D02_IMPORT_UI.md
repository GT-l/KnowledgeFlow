# D02 资料导入界面 · 交付说明

> 批次：D02（阶段四「界面整合」第二批）。依赖 C01–C03（本地文件导入框架与格式解析）。
> 门禁：本地 **38/38 套件、0 warning、549 项用例**（540 → 549，新增 `kf_import_ui` 9 项）；无 schema 变更。CI：首轮 run `49465551871` Windows x64 与 macOS arm64 全 success；macOS Intel 车道回归门禁步骤通过，但「Upload test reports」artifact 服务超时（基础设施抖动，见 `PROJECT_PLAN.md` D71）；复验 run `49466678479` **三车道全 success**。

## 1. 交付内容

| 层 | 文件 | 说明 |
|---|---|---|
| Presentation | `pages/ImportPage.{h,cpp}` | 「资料导入」页：主题选择 + 选文件导入 + 任务列表（含失败原因）+ 重试/取消 |
| Presentation | `MainWindow.{h,cpp}` | 新增 `PageImport`（导航 11 → 12 项，位于「学习主题」之后）；`AppServices` 增加 `import` |
| Presentation | `main.cpp` | 创建 `ImportService` 并注入 |
| 测试 | `src/tests/test_import_ui.cpp` | `kf_import_ui` 9 项（含 init/cleanupTestCase） |
| 测试 | `src/tests/test_ui.cpp` | 导航项 11 → 12 |

**无 schema 变更**：导入任务表（v16 `import_jobs`）及解析列全部复用，不新增表/列。界面只调用 `ImportService`，不直接解析文件、不直接写库。

## 2. 页面行为口径

1. **主题选择**：下拉列出真实学习主题（`SubjectService::list`）；暂停/归档主题附状态后缀（如「（已归档）」），选中归档主题导入时由服务层拒绝并显示原因。没有主题时禁用导入按钮并提示先去「学习主题」创建。
2. **选文件导入**：文件对话框多选，支持扩展名 `.txt/.md/.markdown/.html/.htm/.pdf/.docx/.epub`（最终识别仍以服务层魔数为准）。对每个文件 `enqueue` → `run`，逐条汇总「完成 / 失败 / 重复内容」及原因；结果标签写明「本次处理 N 个文件：成功 X，失败 Y」。
3. **任务列表**：来自 `ImportService::list(subjectId)`（落库状态），每行显示 `#id [状态] 文件名（类型，第 n 次）`；成功附「→ 资料 #id」，重复附「重复内容（未新增资料，指向已有资料 #id）」，失败附落库的「原因：…」。
4. **重试 / 取消**：必须先在列表选中任务。重试调用 `retry` 后立即 `run`（`attempts` 累加），仍失败如实显示「重试后仍失败：原因」；取消调用 `cancel`，已结束任务由服务层拒绝并说明。
5. **服务不可用**：`ImportService` 或 `SubjectService` 为 nullptr 时显示「导入服务不可用」，不创建任何操作按钮。
6. **页面声明限制**：单文件 20 MB、PDF 需未加密且有文本层、DOCX/EPUB 表格结构不保留/图片不做 OCR、仅接受 UTF-8 与带 BOM 的 UTF-16、失败原因落库显示。

## 3. 测试（`kf_import_ui`）

| 用例 | 断言 |
|---|---|
| `importPageIsWiredAndNavigable` | 导航 12 项含「资料导入」，真实 `ImportPage`，主题下拉含真实主题，操作控件齐全 |
| `importPageStatesUnavailable` | 服务缺失时显示「不可用」且无导入按钮 |
| `importFilesSucceedsAndListsJob` | 导入 Markdown 成功 1 件，状态「成功 1，失败 0」+「完成：notes.md」，列表行含「已完成」「资料 #」，落库任务 Completed 且 resourceId>0 |
| `importFailureShowsPersistedReasonThenRetryFailsAgain` | 空正文文件失败 0 件，列表行含「失败」「原因：」，重试仍失败显示「仍失败」，`attempts` 2 |
| `duplicateImportIsLabelledInList` | 同文件二次导入标注「重复内容」，列表行标明重复 |
| `cancelQueuedJobFromList` | 服务层入队的 queued 任务出现在列表，选中取消后状态 Cancelled 并显示「已取消」 |
| `archivedSubjectImportFailsHonestly` | 归档主题下拉标注「已归档」，导入 0 件并显示失败原因 |

（加 `initTestCase` / `cleanupTestCase` 共 9 项 QTest 输出。）

## 4. 已知缺口与取舍

1. **同步执行**：`run()` 在界面线程同步执行，20 MB 文件可能造成短暂卡顿；未做后台线程与进度条（单文件上限受控，后续如需要再移入工作线程）。
2. 不支持拖拽导入、目录批量导入、导入后自动触发 A07 候选提取（候选提取仍在「知识体系」页按既有流程进行）。
3. 重试后立即执行，不提供「只入队稍后执行」的队列调度界面。
4. 导入界面之外的阶段三能力（学习路径、限时考试、报告导出）当时仍留后续 UI 批次；学习路径已在 D03、限时考试与报告导出已在 D04 接入。
