# D05 阶段四验收 · 界面整合收尾

> 批次：D05（阶段四 · 收尾验收，纯文档 + 覆盖核对，无代码/schema 变更）。
> 结论：**阶段四（D01–D05）完成**；阶段一~三能力（具备界面入口者）均已接入真实图形界面，导航 15 项全部为真实页面、无占位页。阶段四改动后经 E02 随 **v1.1.0** 发布（[Release v1.1.0](https://github.com/GT-l/KnowledgeFlow/releases/tag/v1.1.0)，2026-12-15），见 `docs/E02_RELEASE_V1_1_0.md`。

## 1. 阶段四批次总览

| 批次 | 交付 | 测试 | CI run |
|---|---|---|---|
| D01 | 「设置」页：外观如实说明 + 数据库路径 + 备份 / 校验 / 恢复预览 / 恢复到新文件；删除最后一个占位页 `PlaceholderPage` | `kf_settings` 10 | `49462674202` 三车道 success |
| D02 | 「资料导入」页：主题选择、多文件导入 TXT/MD/HTML/PDF/DOCX/EPUB、任务列表（失败原因）、重试 / 取消 | `kf_import_ui` 9 | `49466678479` 三车道 success（首轮 `49465551871` Intel artifact 上传服务瞬时超时，见 D71） |
| D03 | 「学习路径」页：目标勾选（仅已确认）、预览不落库、应用保存快照、查看快照（不漂移）、撤销保留历史；归档主题只读；README 主页精简 + `docs/KNOWN_LIMITATIONS.md` | `kf_learning_path_ui` 10 | `49472621058` 三车道 success |
| D04 | 「限时考试」页（C05）+ 「学习报告」页（C06）；`ExamService` 增只读 `find`/`paper`；导航 13 → 15 项 | `kf_exam` +1、`kf_exam_ui` 9、`kf_report_ui` 7 | `49476795071` 三车道 success |

本地最终门禁（D04 后实测）：**41/41 套件、0 warning、576 项用例**（`build-d04`），新增代码 `-Wshadow` 探测无告警；**无 schema 变更**（仍为 v19）。

## 2. 能力 → 界面 → 测试 覆盖矩阵

| 能力（批次） | 服务层 | 界面入口 | 测试证据 |
|---|---|---|---|
| 本地文件导入（C01–C03） | `ImportService` | 资料导入页（D02，导航第 3 项） | `kf_import` 13、`kf_import_formats` 20、`kf_import_docs` 19、`kf_import_ui` 9 |
| 个性化学习路径（C04） | `LearningPathService` | 学习路径页（D03，第 7 项） | `kf_learningpath` 14、`kf_learning_path_ui` 10 |
| 限时考试（C05） | `ExamService` + `QuizService` | 限时考试页（D04，第 11 项） | `kf_exam` 14、`kf_exam_ui` 9 |
| 学习报告导出（C06） | `ReportService` + `ReportExporter` | 学习报告页（D04，第 14 项） | `kf_report` 11、`kf_report_ui` 7 |
| 备份与恢复（C07） | `BackupService` | 设置页（D01，第 15 项） | `kf_backup` 11、`kf_settings` 10 |
| 同步（C08） | 纯计算协议 / 离线队列 | **无界面**（仅协议设计，无服务端，不做界面） | `kf_sync` 10 |
| 性能（C09） | 锚点查找优化 | 无独立界面（全局受益） | `kf_perf` 7 |
| 多主题隔离（C00） | `SubjectGuard` / 各服务门禁 | 学习主题页 + 各页归档标注 / 只读拒绝 | `kf_multi` 13 + 各界面套件归档用例 |
| 阶段一/二页面 | 主题 / 知识 / 依赖图 / 计划 / 今日 / 组卷 / 错题 / 统计 | 对应真实页面 | `kf_ui`、`kf_analysis`、`kf_pacing`、`kf_dependency` 等 |

## 3. 导航（15 项，与 `MainWindow::PageId` 一一对应）

首页 · 学习主题 · 资料导入 · 我的学习 · 知识体系 · 知识依赖图 · 学习路径 · 学习计划 · 今日任务 · 组卷测试 · 限时考试 · 错题本 · 学习统计 · 学习报告 · 设置（底部）

- `kf_ui`：`allNavButtonsNavigable` 断言 15 项可点击且选中互斥；`noPlaceholderPagesRemain` 遍历全部页面断言无「尚未实现」。
- 数据不可用时：错误横幅常驻 + 重试；数据页导航禁用、`navigateTo` 不切页；设置页仍可进入并如实说明备份服务不可用。
- 各页服务缺失（注入 `nullptr`）均有对应「不可用」提示且不创建操作按钮：`quizUnavailable`、`pathUnavailable`、`importUnavailable`、`examUnavailable`、`reportUnavailable`、`settingsUnavailable` 等。

## 4. 诚实性核对（D05 审计）

1. **无占位页、无伪成功**：`PlaceholderPage` 已删除；页面动作失败均显示服务层原因（含 `archived`、题库不足 `shortfall`、导出写入失败、恢复目标已存在等）。
2. **不重算业务规则**：界面只调用服务层；判分只在 `QuizService`，路径只由 `LearningPathBuilder` 计算，统计只在 `AnalysisService`，备份 / 校验 / 恢复只在 `BackupService`，报告数字只在 `ReportService`。
3. **快照与只读语义**：学习路径按快照展示（改名不漂移）、撤销软删除保留历史；归档主题可预览 / 读报告但写操作被服务层拒绝并显示原因。
4. **文档一致性（D04/D05 已回填）**：`README.md`、`docs/USER_GUIDE.md`、`docs/KNOWN_LIMITATIONS.md`、`docs/TEST_AUTOMATION.md`、`PROJECT_PLAN.md`（阶段四表、D69–D74 决策、D01–D05 记录）、`docs/C05_EXAM.md`、`docs/C06_REPORT_EXPORT.md`、`docs/D02_IMPORT_UI.md`、`docs/D03_LEARNING_PATH_UI.md`、`docs/FINAL_ACCEPTANCE_TEST_PLAN.md`（进度锚点 / 缺口登记更新）全部与当前实现一致；不再有「限时考试 / 报告导出无界面」「导航含占位页」等过时表述。
5. **同步仍仅协议设计**：全仓库无网络同步实现、无服务端；`KNOWN_LIMITATIONS.md` §4 明确写明，README 与用户指南均标注。

## 5. 仍开放的限制（与 `docs/KNOWN_LIMITATIONS.md` 一致）

- 自动备份仍是手动触发 + `BackupKind::Auto` 标记，无定时调度（**E01 已接入应用运行期间定时触发**，见 `docs/E01_AUTO_BACKUP_SCHEDULE.md`）。
- 导入与备份在主线程同步执行；导入不支持拖拽 / 目录批量、不自动触发候选提取；无进度条。
- 限时考试不是后台强制计时器（关闭应用期间不判超时，重新载入时按开始时间判定）；考试页仅按主题组卷、不保留切题未提交选项。
- 学习路径不支持手工调序 / 增删步骤（`PathDiff` 未接界面）。
- 报告固定窗口（1/7/30 天）、不落库、PDF 用系统字体、渲染在主线程。
- 同步无服务端；采集 / 去重 / 分类 / 关系审核等阶段一/二管线仍无独立页面（不属阶段四范围）。
- 平台：Windows 包未真机验收；macOS 包未签名未公证。

## 6. 阶段四判定与后续建议

- 阶段四验收：**通过（本地 41/41、0 warning、576 项用例；CI run `49476795071` 三车道 success）**。
- ~~未发新版~~ → **已完成发版**：D01–D04 与 E01 已随 **v1.1.0** 发布（2026-12-15，tag `v1.1.0` / CI run `49499852142` 三车道 + release 全 success；[Release v1.1.0](https://github.com/GT-l/KnowledgeFlow/releases/tag/v1.1.0) 含 macOS arm64/x64 DMG 与 Windows x64 zip）。发版详见 `docs/E02_RELEASE_V1_1_0.md`。
