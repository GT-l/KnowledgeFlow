# KnowledgeFlow 自动化测试与质量门禁规范

> 适用范围：阶段一 A00–A13 已完成；阶段二 B00 已建立评估基线，B01–B08 已按批次追加。
> 唯一门禁入口：`scripts/run_tests.sh`。CI 与本地执行同一脚本，避免「本地绿、CI 红」。
> 验收计划/缺口：`docs/FINAL_ACCEPTANCE_TEST_PLAN.md`；用例库：`docs/FINAL_ACCEPTANCE_TEST_CASES.md`；B00 基线：`docs/B00_DATA_ALGORITHM_EVALUATION.md`。本文件只写执行事实与套件口径。

## 1. 测试分层

| 层 | 覆盖对象 | 现有实现 | 执行方式 |
|---|---|---|---|
| L1 单元 | 纯算法、领域规则、输入校验 | 分词/停用词/语言识别/TF-IDF/TextRank/混合抽取（`kf_nlp`）、主题规则（`kf_subjects`）、基础错误与路径（`kf_smoke`）、指标与审计纯函数（`kf_evaluation`）、DAG 准入/环检测/拓扑排序/分层布局（`kf_dependency`） | CTest + Qt Test |
| L2 集成 | Repository + SQLite + 迁移 + 本地 fixture 网络 | 数据库 v1→v3（`kf_database`）；采集 200/403/404/429/500、超时/取消/重试/去重（`kf_acquisition`，本地 `QTcpServer`，不访问外网）；解析（`kf_parsing`）；知识/计划/学习/题库/统计链路（对应套件）；数据质量审计（`kf_evaluation`） | CTest + 临时隔离数据库 |
| L3 UI | 页面导航、真实数据绑定、表单与按钮行为 | 主窗口与无占位页/不可用诚实性（`kf_ui`）、主题页（`kf_subjects`）、知识树（`kf_knowledge`）、依赖图页顺序/环/修复（`kf_dependency`）、设置页备份/校验/恢复与自动备份调度（`kf_settings`）、资料导入页（`kf_import_ui`）、学习路径页（`kf_learning_path_ui`）、限时考试页（`kf_exam_ui`）、学习报告页（`kf_report_ui`） | Qt Test 驱动真实 Widget |
| L4 端到端 | 主题→采集→解析→提取→确认→计划→学习→测试→复习 | `kf_integration` 5 用例（完整闭环 + 重启恢复 + 并发防重），A13 已验收 | CTest + 临时隔离数据库 |
| G 门禁 | 配置、编译告警、全量回归、报告 | `scripts/run_tests.sh`：CMake configure → build → **0 warning 硬门禁** → CTest → JUnit/日志落盘 | 每次 push / PR / 手动 |

约束：测试用 `QTemporaryDir` 隔离数据库；网络测试一律用本地 fixture；禁止依赖真实外网、真实用户目录或执行顺序耦合。

## 2. 现有套件（本地实测 2026-12-14）

| CTest 名 | 目标 | QTest 输出项数（含 init/cleanup） | 主要验收映射 |
|---|---|---:|---|
| `kf_smoke` | `kf_tests` | 9 | A01 基础错误 / 路径 / 配置 |
| `kf_database` | `kf_db_tests` | 21 | A02 迁移、外键、事务、级联、重启；FIX-01 v4→v5 迁移与新列语义；FIX-02 线程连接跨库复用回归；FIX-04 查询失败不报 NotFound、PRAGMA 外键回读、候选与证据同事务；FIX-05 线程私有连接只由归属线程回收 |
| `kf_ui` | `kf_ui_tests` | 11 | A03 导航、空状态、占位页诚实性（D01 起：导航内不再有「尚未实现」页面，设置页未注入备份服务时诚实提示不可用）；FIX-04 数据库不可用横幅/禁用/重试、错误态与空状态文案可区分；B09 组卷页服务缺失时诚实提示 + 真实组卷→作答→判分→交卷统计 |
| `kf_subjects` | `kf_subject_tests` | 12 | A04 主题 CRUD、重名、删除影响统计；FIX-04 列表项自带主题 id（不依赖行号） |
| `kf_acquisition` | `kf_acquisition_tests` | 14 | A05 HTTP 状态、超时、取消、重试、去重；FIX-03 唯一索引兜底；FIX-04 采集中销毁 Job 不崩溃且有界结束；FIX-05 超大响应按容量错误中止（不读满内存） |
| `kf_parsing` | `kf_parsing_tests` | 11 | A06 正文抽取、清洗、哈希、去重 |
| `kf_nlp` | `kf_nlp_tests` | 23 | A07 分词、停用词、可重复抽取、证据与置信度；FIX-02 混合评分归一到 [0,1]；FIX-04 CJK 扩展 B 代理对保留且偏移可切回原文；FIX-05 规模回归（200 篇 × 60 词：两趟扫描/倒排索引可重复且限时） |
| `kf_knowledge` | `kf_knowledge_tests` | 22 | A08 确认/编辑/合并/归档、父子与环检测、排序、证据；FIX-01 归档后编辑拒绝、人工确认不改置信度；FIX-02 合并保留关系置信度与来源；FIX-04 新建参数落库 + 搜索保留祖先 |
| `kf_plan` | `kf_plan_tests` | 18 | A09 计划生成、容量检查、重排保护；FIX-01 用户配置持久化、不重复排课、计数非负；FIX-05 建计划与写任务同事务回滚、容量提示可执行 |
| `kf_learning` | `kf_learning_tests` | 14 | A10 今日任务、开始/完成、耗时、重启；FIX-01 放弃任务状态机 |
| `kf_quiz` | `kf_quiz_tests` | 27 | A11 题型、答案校验、审核状态、作答记录；FIX-01 JSON 评分契约与审核状态词表；FIX-03 空值归一；FIX-04 同种子组卷可复现且种子入会话记录 |
| `kf_stats` | `kf_stats_tests` | 5 | A12 错题本、统计摘要、无样本处理 |
| `kf_integration` | `kf_integration_tests` | 7 | A13 端到端闭环、重启恢复、并发防重 |
| `kf_evaluation` | `kf_evaluation_tests` | 8 | B00 指标边界、基线复现、数据质量审计；FIX-05 重复审核表状态分布与孤儿检查 |
| `kf_dedup` | `kf_dedup_tests` | 15 | B01 术语归一、相似度、重复候选、人工审核与合并历史；FIX-02 符号术语不得折叠；FIX-03 审核不存在候选返回 NotFound；FIX-04 限流按 source/target 双向计数；FIX-05 人工标注别名对正例/反例 + 具体数值断言 |
| `kf_classification` | `kf_classification_tests` | 13 | B02 文档向量（L2 归一/同族余弦更高）、聚类分组与可复现、建议落库与证据、确认/排除保护、小样本与稀疏文本降级、人工归类跳过、成环回滚、不存在建议返回 NotFound |
| `kf_relation` | `kf_relation_tests` | 15 | B03 六类关系（包含/前置/后续/相似/对比/应用）、**仅共现不构成依赖**的反例、证据完整性（资源/片段/偏移/线索词）、确认/排除保护、跨主题隔离、单 source 限额、缺失关系 NotFound |
| `kf_dependency` | `kf_dependency_tests` | 21 | B04 依赖准入（confirmed / 高可信规则 / pending 不算 / 低置信不算 / 相似对比应用不算 / 已排除不算 / 归档端点不算）、后续方向归一、拓扑顺序与层号确定性、环解释与建议边（优先未确认规则边）、环下游区分、修复先取消确认、孤立与多前置统计、空主题说明、分层布局不重叠、页面顺序与一键修复、NotFound/InvalidArgument |
| `kf_effort` | `kf_effort_tests` | 16 | B05 特征计数（文本/关键词/证据/前置/子节点/题目）、长文更高分、难度与分钟单调、数据缺口→不确定+缺口列表、权重归一化与全 0 回退、人工覆盖保留算法值、重跑保留覆盖、撤销覆盖、覆盖校验与 NotFound、排课消费有效估时、归档/候选排除、空主题说明、重开进程持久化 |
| `kf_review` | `kf_review_tests` | 20 | B06 SM-2：首次 1 天/第二次 6 天/第三次按 EF、q=5 与 q=3 的 EF 变化、失败归零间隔+lapses 且 EF 仍下调、EF 下限 1.3、间隔上限 365、闰日与跨月、非法分数/日期、试算不落库、评分写流水+状态同事务、未登记直接评分、候选拒绝、到期队列过滤/排序/limit、enroll 幂等、空主题统计不编造、重启持久化 |
| `kf_mastery` | `kf_mastery_tests` | 17 | B07 掌握度：无证据→先验 0.5/置信 0/证据不足、5 次全对收缩后 0.75–0.9、2 次全对仍不确定、近期连错拉低、只复习不测验仍不确定、高质量复习加分、120 天未活动衰减、置信度随样本增长、等级阈值、重算幂等单行、候选/归档排除、跨主题隔离、NotFound/参数错误、薄弱项排序与 limit、重启持久化 |
| `kf_adaptive` | `kf_adaptive_tests` | 16 | B08 自适应计划：已完成/锁定保留且不改期、前置强制先后、已掌握跳过、到期复习只排一次且不重复新学、复习超载标记、差异计数自洽、apply 写任务+历史、preview 不改库、循环依赖阻塞、容量不足计数、每日上限、锁定任务占预算、非 active 拒绝、二次 apply 幂等且历史累加 |
| `kf_quizengine` | `kf_quizengine_tests` | 20 | B09 组卷：覆盖优先铺满知识点、同 seed 复现/异 seed 不同序、章节子树不外溢、综合难度蓝图 4/4/2、错题池只含错题且已掌握跳过、错得多的先做、题池不足/未审核/难度区间空/题型过滤空/覆盖率不可达逐项如实报告、落库按原顺序还原、历史新→旧、preview 不落库、参数非法清单、`questionOptions` 只对选择题返回选项 |
| `kf_analysis` | `kf_analysis_tests` | 14 | B10 学习分析：空区间如实说明无记录（30 天全 0 且 gaps 命中）、热力图按 UTC 日期聚合学习/答题且区间外记录不计入、正确率趋势样本 ≥3 才出点（2 次样本跳过并登记缺口）、薄弱项复用 B07 判定（5 错→薄弱、6 对→不薄弱、证据不足不入列）、复习状态未登记 gap 与 enroll 后消失、参数校验（days 0/366、日期非法、out=null、主题不存在 NotFound）、同库双服务实例结果一致；界面：五个原占位页接入后不再含「尚未实现」、D01 后设置页接入 SettingsPage（无占位且未注入备份服务时提示不可用）、计划页真实生成（已排 3 项 + 任务列表 3 行）、今日页开始→完成写入 25 分钟真实耗时、统计页热力图 30 格 + 缺口文案 + 复习「已登记 0」、分析服务缺失时 `statsUnavailable` 明确说明不可用 |
| `kf_integration_phase2` | `kf_integration_phase2_tests` | 8 | B11 阶段二整阶段集成：全链路（去重建议→分类降级→关系 pending→确认前置进图且拓扑序前置在前→估时条数=确认数→复习登记与首次间隔→组卷/服务端判对→3 轮全对后 uncertain=0→重排预览与应用计数一致→分析复习数/答题数一致）、审计（schema 13 + orphan 全 0 + 确实看到阶段二 5 张表有数据）、级联删除（11 张表删除前有数据/删除后归零，关系与流水经知识点关联计数）、多主题隔离、关库重开（行数/掌握度/试卷回看/分析一致）、**B12 收口**（S1–S7 恒定全量输出、评估落库可复查、无建议时只允许「数据不足/正常」且不得改计划、有建议时只降不升、审计仍无孤儿、级联删除纳入 `pacing_assessments`） |
| `kf_pacing` | `kf_pacing_tests` | 22 | B12 学习状态与调量：空数据 `insufficient_data` 且零调整、吃力 factor=0.7（解释含 1.50 倍与 0.45 正确率原始数字）、倦怠 factor=0.6 且超载作为次要状态一并报告、超载按实际/计划中位重算为 0.75、稀薄样本全信号 insufficient、反复错误产出 ≤10 分钟/段的拆分建议且不改每日量、单一信号不判倦怠并写明「证据不足」、信号恒为 S1–S7 且每条带数字解释、调量系数夹在 [0.5,1.0] 且绝不升量；落库：评估可复查/preview 不写库/latest 无记录 NotFound/未知主题与非法参数被拒/`user_settings` 覆盖与脏值回落/跨主题隔离/级联删除；采纳：每日 45→32 分钟、已完成任务不动、plan_revisions 留痕、空建议不得改计划、suggest 只读；界面：今日页状态横幅 + 采纳按钮，点击后计划被改且评估落库 |
| `kf_multi` | `kf_multi_tests` | 13 | C00 多主题与数据隔离：同名知识点跨主题互不影响（题目/复习统计不串）、跨主题引用默认关闭（PermissionDenied 且零痕迹）、空理由/同主题/归属错误/目标不存在分别报错、引用建立与重复 AlreadyExists、双向可见、确认/拒绝、未知引用 NotFound、跨主题合并与父子被拒而主题内父子仍可用、归档后 20+ 写入口全部 PermissionDenied 且读仍可用、暂停可写、resume 恢复可写、当前主题跨实例持久化/非法 id 被拒/删除后失效、删除主题不影响其他主题且引用级联消失、主题页按钮无选中时禁用且点击后当前主题落库 |
| `kf_import` | `kf_import_tests` | 13 | C01 本地文件导入：按扩展名识别 txt/md/html、**魔数优先于扩展名**、伪装成 `.txt` 的 PDF 报 `unsupported_format` 且解释含「按文件头识别」、无 BOM 含 NUL 判二进制拒绝；入队校验（主题不存在/归档/空路径/文件不存在/超 20MB 均报错且不落任务）、queued→running→completed 与 `attempts` 计数、非 queued 执行被拒；queued 可取消 / completed 不可取消 / failed 与 cancelled 可重试且 `attempts` 不清零 / completed 不可重试；失败原因落库可回读（分类 + 人话信息）、非 UTF-8 无 BOM 明确报编码不支持、重复导入标 `duplicate` 且不新增资料、导入产物可被 A07 候选提取直接消费 |
| `kf_import_formats` | `kf_import_formats_tests` | 20 | C02 各格式定位与来源追溯：Markdown 标题层级与 sectionPath（含同级新标题弹出旧栈）、无标题文本不编造章节、HTML h1–h6 与正文段继承章节上下文、段落偏移可切回原文；Deflate 与 `qCompress` 往返一致 / 手工空 stored 块 / 垃圾输入被拒 / 解压上限 `OutOfCapacity`；PDF 未压缩与 Flate 压缩内容流、多页页码 1..3、ToUnicode CMap 映射、**加密 / 无文本层 / 损坏 / 不支持过滤器 / 无 ToUnicode 的复合字体全部明确失败**；导入链路：PDF 片段带页码与书签章节且落库可回读、伪装 `.txt` 的 PDF 走 PDF 路径、导入文本清洗后内容哈希非空且相同内容标重复 |
| `kf_import_docs` | `kf_import_docs_tests` | 19 | C03 DOCX/EPUB 扩展格式：ZIP stored/deflate 条目读取与文件列表、加密/缺条目/垃圾输入拒绝、raw DEFLATE 往返与解压上限；DOCX Heading 层级与锚点偏移、`outlineLvl` 回退、表格文字抽取 + 图片计数、缺 document.xml / 空文档明确失败；EPUB 严格按 spine 顺序、h1–h6 章节锚点、图片计数、缺 container.xml / 无 spine 明确失败；导入链路：DOCX/EPUB 落库后 heading_level/section_path 可回读且内容哈希非空、伪装扩展名按文件头识别并标注、加密 DOCX 失败分类落库、不支持格式由 Unknown/二进制承担 |
| `kf_learningpath` | `kf_learningpath_tests` | 14 | C04 个性化学习路径：目标 + 前置闭包（拓扑序与 reason）、已掌握目标跳过整条上游、关闭前置补齐、环阻断、缺失目标报告、同输入确定性；preview 不落库、apply 落快照可回读（含目标 JSON）、revoke 软删除不改快照、跨主题目标拒绝（零步骤不落库）、归档主题 apply 被拒、主题删除级联清路径 |
| `kf_exam` | `kf_exam_tests` | 14 | C05 限时考试：开考（组卷落记录 + 缺口 none）、题库不足按实际题量、交卷按流水算 100 分、超时只答 1/2 算 50 分且标超时、终态不可重复交卷、成绩按难度/知识点分桶、历史与趋势（3 场全对平均 100）、样本不足提示、参数校验、归档主题拒绝、级联删除；D04 增补 `find`/`paper` 回读考试与按原卷取题 |
| `kf_report` | `kf_report_tests` | 11 | C06 学习报告与导出：周期窗口（1/7/30）、日报告反映真实记录（10 分钟 + 3 题 2 对 = 66.7%）、空报告无假数据（30 行补 0、正确率样本不足）、CSV 转义（逗号/引号/换行）、CSV 与报告数字一致（特殊字符主题名 + UTF-8 BOM）、空数据仍写出、PDF 生成真实文件（%PDF- 头 + %%EOF）、CSV/PDF 行数一致、非法周期与空路径拒绝 |
| `kf_backup` | `kf_backup_tests` | 11 | C07 备份与恢复：备份经完整校验（非仅文件存在）、手动/自动标记、篡改字节检出、缺 sidecar 检出、预览只读且诚实、真实恢复演练（打开恢复库核主题名与行数）、拒绝覆盖已存在目标、篡改备份恢复被拒且回滚不留半成品、空库也可备份 |
| `kf_sync` | `kf_sync_tests` | 10 | C08 同步协议设计（纯计算）：版本向量 dominates/observe、三方合并（单方改/双方相同/字段冲突保留三值/缺基线拒绝/删除vs更新）、合并确定性、离线队列（幂等入队/确定性回放去重/失败 attempts 不清零/成功出队） |
| `kf_perf` | `kf_perf_tests` | 7 | C09 性能护栏：锚点查找前后数据对比（naive O(n×m) 7ms vs 游标 O(n+m) 0ms，结果一致）、3000 段大文档解析、建库+v19 迁移上界、1500 节点树加载上界、3000 答题 30 天统计上界 |
| `kf_import_ui` | `kf_import_ui_tests` | 9 | D02 资料导入界面：导航 13 项含「资料导入」且真实 ImportPage、主题下拉含真实主题、服务缺失提示不可用且无按钮、导入 Markdown 成功并落库（状态「成功 1，失败 0」+ 列表行「已完成」+ resourceId>0）、空正文文件失败并显示落库原因且重试仍失败（attempts=2）、重复导入标注「重复内容」、选中 queued 任务取消后状态 Cancelled、归档主题标注「已归档」且导入被拒 |
| `kf_settings` | `kf_settings_tests` | 14 | D01 设置页与备份/恢复界面：真实 SettingsPage（无占位、显示数据库路径、声明明文不加密）、服务缺失时诚实提示不可用且无备份按钮与自动备份控件、立即备份产出 `.db` + `.kfbak.json` 且结果含校验摘要/SHA-256、空目录可视失败、校验区分有效/篡改/缺失、恢复预览只读（目录无新增文件 + 按钮启用）、恢复到新文件成功且恢复库真实可打开并提示退出后替换、目标已存在拒绝且原文件不被改动；E01 自动备份：开关/间隔/目录校验与持久化（`isDue` 边界：从未尝试/47h59m/正好 48h/未启用）、未启用不跑、到期产出可校验且 sidecar `kind=auto` 的备份并在到期前不再备份、失败如实记录 `lastError` 且按间隔退避、修复后成功清空失败原因 |
| `kf_learning_path_ui` | `kf_learning_path_ui_tests` | 10 | D03 学习路径界面：导航 13 项含「学习路径」且真实 LearningPathPage、服务缺失提示不可用且无按钮、目标列表仅已确认知识点（候选不列出）、预览按拓扑序显示 A→B→C 且 A 标「补齐前置」/C 标「[目标]」+ 摘要含「补齐前置 2」且未落库、保存后已保存列表出现「[进行中] 冲刺目标 · 3 步」且库内 Active 3 步、已掌握 A/B 标「已掌握（跳过）」且摘要「需学 1 步/跳过已掌握 2」、撤销后行标「[已撤销]」且历史保留（Revoked + revokedAt 非空 + 步骤仍在）、归档主题标注「已归档」可预览但保存被拒且零路径、查看所选快照在知识点改名后仍显示旧名（不漂移） |
| `kf_exam_ui` | `kf_exam_ui_tests` | 9 | D04 限时考试界面：导航 15 项含「限时考试」且真实 ExamPage、控件齐全、归档主题标注「已归档」、服务缺失提示不可用且无按钮、请求 5 题实际 2 题时状态含「题库不足/按实际 2 题开考」+ 试卷 2 行 + 计时 + 历史 `[进行中] … 0/2`、作答期间不泄露单题对错且标 `[已答]`、交卷 1/2 对得 50 分 + 难度/知识点分桶（知识点名翻译）+ 历史 `[已交卷]` + 趋势「少于 3 场仅供参考」+ 终态不可重复交卷、`started_at` 改到 2 小时前后 `checkTimeout()` → `[已超时] 得分 0` 且库内 Expired、历史已交卷只读看成绩 `得分 100`、进行中考试答 1 题后换窗口恢复「已答 1/2」并可继续、归档主题开考失败状态含 `archived` 且历史 0 行 |
| `kf_report_ui` | `kf_report_ui_tests` | 7 | D04 学习报告界面：导航 15 项含「学习报告」且真实 ReportPage、三周期下拉、导出按钮预览前禁用且摘要「尚未生成预览」、服务缺失提示不可用且无按钮、真实记录日报 1 行且 `正确率 66.7%` 与明细一致、切周期立即失效并禁用导出、周报 7 行、空主题「样本不足」且不含 `0.0%`、归档主题标注「已归档」仍可生成报告、未预览导出被拒且不产生文件、CSV 带 UTF-8 BOM 且数字一致（主题/学习 10 分钟/答题 3/正确率 66.7%）、PDF `%PDF-` + `%%EOF`、不可写路径与空路径如实失败且不覆盖上次成功路径 |
| **合计** | **41 套件** | **580** | **41/41 passed，0 failed，0 warning**（E01 后实测，2026-12-15） |

口径：按 Qt Test `Totals:` 原始输出统计（含每个套件的 init/cleanupTestCase）；数字随批次滚动更新，历史口径不再复述。

> B09 同口径复查时修正了三处历史少记：`kf_review` 18→20、`kf_mastery` 15→17、`kf_adaptive` 14→16（此前表格按槽位数记，漏了 init/cleanup）。因此 327 → 355 的差额为：新增 `kf_quizengine` 20 + `kf_ui` 2 + 复查修正 6。

> E01 之后：576 → **580**（`kf_settings` 10 → 14，新增 4 项自动备份调度用例），**无 schema 变更**（配置存 `user_settings` 的 `backup.auto.*`，不新增表/列）。

> D04 之后：559 → **576**（`kf_exam` 13 → 14 增补 `find`/`paper` 测试，新增 `kf_exam_ui` 9 项与 `kf_report_ui` 7 项，套件 39 → 41），**无 schema 变更**（两页只调用 C05/C06 服务与既有 `QuizService`；`ExamService` 仅增只读接口）。

> D03 之后：549 → **559**（新增 `kf_learning_path_ui` 10 项，套件 38 → 39），**无 schema 变更**（学习路径界面只调用 C04 `LearningPathService` 与既有知识点/主题服务）。

> D02 之后：540 → **549**（新增 `kf_import_ui` 9 项，套件 37 → 38），**无 schema 变更**（导入界面只调用 C01–C03 `ImportService`）。

> D01 之后：530 → **540**（新增 `kf_settings` 10 项，套件 36 → 37），**无 schema 变更**（设置页只调用 C07 `BackupService`，`PlaceholderPage` 已删除）。

> C09 之后：523 → **530**（新增 `kf_perf` 7 项，套件 35 → 36），**无 schema 变更**（性能优化：锚点查找 O(n×m)→O(n+m)）。

> C08 之后：513 → **523**（新增 `kf_sync` 10 项，套件 34 → 35），**无 schema 变更/无服务端**（同步只做设计 + 纯计算协议）。

> C07 之后：502 → **513**（新增 `kf_backup` 11 项，套件 33 → 34），**无 schema 变更**（备份是外部文件快照 + sidecar）。

> C06 之后：491 → **502**（新增 `kf_report` 11 项，套件 32 → 33），**无 schema 变更**（报告即时生成不落库）。

> C05 之后：478 → **491**（新增 `kf_exam` 13 项，套件 31 → 32），schema v18 → v19（`exams` 限时考试表 + 两索引）。

> C04 之后：464 → **478**（新增 `kf_learningpath` 14 项，套件 30 → 31），schema v17 → v18（`learning_paths` 路径快照表 + 两索引）。

> C03 之后：445 → **464**（新增 `kf_import_docs` 19 项，套件 29 → 30），**无 schema 变更**（复用 v17 的 `heading_level` / `section_path`；DOCX/EPUB 无页码概念，`page_number` 保持 NULL 不写 0 冒充）。

> C02 之后：425 → **445**（新增 `kf_import_formats` 20 项，套件 28 → 29），schema v16 → v17（`resource_segments` 补 `heading_level` / `section_path`；页码复用既有 `page_number` 列）。

> C01 之后：412 → **425**（新增 `kf_import` 13 项，套件 27 → 28），schema v15 → v16（`import_jobs`）。

> C00 之后：399 → **412**（新增 `kf_multi` 13 项，套件 26 → 27），schema v14 → v15（`cross_subject_refs`）。

> B12 之后：376 → **398**（新增 `kf_pacing` 22 项，套件 25 → 26），schema v13 → v14（`pacing_assessments`）；随后把 B12 接入阶段二集成（`kf_integration_phase2` 7 → 8），**398 → 399**。

> B11 之后：369 → **376**（新增 `kf_integration_phase2` 7 项，套件 24 → 25），无 schema 变更。

> B10 之后：355 → **369**，全部来自新增 `kf_analysis` 14 项（服务 7 + 界面 5 + 恢复/边界 2）；`kf_ui` 的占位页断言同步收窄为「仅设置页仍占位」，用例数不变。

## 3. 怎么跑

```bash
# 本地（macOS）
bash scripts/run_tests.sh

# 指定 Qt / 构建目录（BUILD_DIR 必须在仓库根目录下）
QT_DIR=/path/to/Qt/6.9.3/macos BUILD_DIR=build-release bash scripts/run_tests.sh

# 只看结果 / 单独跑 B00 评估
cat build/test-results/summary.md
ctest --test-dir build -R '^kf_evaluation$' --output-on-failure
```

脚本行为：

1. 校验 `BUILD_DIR` 位于仓库根目录下，仓库外目录直接拒绝（G-ENG-04 契约）；用显式 `CMAKE_PREFIX_PATH` 配置，规避 R1「双 Qt 版本共存」风险。
2. 构建输出到日志；出现任何 `warning:` / `warning Cxxxx:` 立即失败（对应 `ENGINEERING_RULES.md` §1）。
3. `ctest --output-junit` 生成机器可读报告，失败时打印完整输出。
4. 报告落在 `BUILD_DIR/test-results/`：`summary.md`、`build.log`、`ctest.log`、`ctest.xml`、`warnings.txt`。

## 4. 触发节奏（强制）

- **每次 push（任意分支）**：CI 运行全量门禁，不通过不得合入。
- **每个 PR**：CI 运行全量门禁，结果与 push 一致。
- **每次大修改完成后**：先本地全量门禁，再 push 让 CI 在 macOS Intel(x64) / macOS arm64 / Windows(x64) 三车道复验；未完成不得宣称完成。
- **打 `v*` tag 发版**：门禁必须全绿，才允许 release job 产出资产。
- **手动触发**：Actions 页面 `workflow_dispatch`，用于补证据。

> **Windows 本地注意**：`run_tests.sh` 会把 `$QT_DIR/bin` 强制置顶 `PATH`。手工单独跑用例时同样要让 MSYS2 UCRT64 的 bin 排在 PortableGit 的 `mingw64/bin` 之前，否则 GUI 套件会以 `0xc0000139`（STATUS_ENTRYPOINT_NOT_FOUND）退出——那是旧 `libstdc++-6.dll` 被先加载造成的假失败，见 `错误与优化建议.md` F-44。

失败处理：修复 → 全量重跑（不是只跑失败套件）→ 在 `PROJECT_PLAN.md` 记录原因/影响/验证结果。禁止用 `--rerun-failed` 或跳过门禁掩盖问题。CI 报告上传为 `test-results-<os>-<arch>` artifact；macOS arm64 按 D30 为不阻断车道，Intel x64 与 Windows x64 是阻断门禁。

## 5. 覆盖缺口与不做的事

缺口登记唯一版本在 `docs/FINAL_ACCEPTANCE_TEST_PLAN.md` §9。阶段三 C01–C09 中具备界面入口的能力已在 D01–D04 接入界面（备份/恢复、导入、学习路径、限时考试、报告导出）；C08 同步仅有协议设计、无服务端，不计入通过率；Windows 真机 UI 按 D1 归后续验收；覆盖率与静态分析未接入；外网真实站点只做人工冒烟，不进 CI。

## 6. 门禁与批次纪律的关系

`PROJECT_PLAN.md` §6 定义批次状态；只有「构建成功 + 全量门禁通过 + 无未解释新增告警 + 文档更新」才允许标记验收通过。任何批次（包括纯文档/流程改动）完成后都要至少跑一次 §3 的脚本，并把结果写回项目计划。

## 7. 执行记录

- **2026-12-15（E02 发布 v1.1.0）**：无代码 / 测试变更，沿用 E01 基线 **41 套件 / 580 项用例**；版本 `1.0.0 → 1.1.0`（`CMakeLists.txt` / README / `docs/USER_GUIDE.md` / tag）；本地 `bash scripts/package_mac.sh` Release 构建 + ctest **41/41 通过**并产出 `KnowledgeFlow-1.1.0-macOS-arm64.dmg`（28 MB，bundle 1.1.0）；tag run `49499852142` 三车道（Windows x64 / macOS Intel x64 / macOS arm64）+ `release` job 全 success，[Release v1.1.0](https://github.com/GT-l/KnowledgeFlow/releases/tag/v1.1.0) 三平台资产齐全（arm64/x64 DMG + Windows x64 zip + 测试报告）。口径见 `PROJECT_PLAN.md` D76 与 `docs/E02_RELEASE_V1_1_0.md`。

- **2026-12-15（E01 自动备份定时触发）**：`kf_settings` 10 → 14——`autoBackupSettingsPersistAndValidate`（默认关闭/24 小时；启用缺目录、间隔 0/169 被拒且不留半套设置；界面保存 48 小时 + 目录后服务层读回一致；`isDue` 边界：从未尝试/2 小时/47h59m/正好 48 小时/未启用）、`autoBackupDisabledNeverRuns`（未启用不建目录、状态保持未启用）、`autoBackupRunsWhenDueAndNotBefore`（页面恢复勾选/间隔/目录；到期产出可校验备份且 sidecar `kind=auto`；1 小时后未到期不再备份，正好 2 小时再备份）、`autoBackupFailureIsRecordedAndBackedOff`（真实文件系统失败 → 已尝试、`lastError` 落库、`lastSuccessAt` 仍空、半小时不重试、修复后 1 小时成功并清空失败原因）；`settingsWithoutServiceStatesUnavailable` 增补无自动备份控件断言。实现侧 `Domain/Backup.h` 增 `BackupSchedule`，`BackupService` 增 `loadSchedule`/`saveSchedule`/`isDue`/`runScheduledBackup` 且 `backup()` 同毫秒重名追加序号；`SettingsPage` 增自动备份区与 60 秒 `QTimer`。**无 schema 变更**。套件口径 **576 → 580**，本地门禁 **41/41、0 warning**（`build-e01`），`-Wshadow` 探测通过；CI run `49485121151` 三车道（Windows x64 / macOS Intel x64 / macOS arm64）全 success（release skipped，非 tag 不发版）。口径见 `PROJECT_PLAN.md` D75 与 `docs/E01_AUTO_BACKUP_SCHEDULE.md`。

- **2026-12-15（D04 限时考试与学习报告界面）**：`kf_exam` 13 → 14（`find`/`paper` 回读考试与按原卷取题）；新增 `kf_exam_ui` 9 项——导航 15 项、服务缺失诚实提示、题库不足与 shortfall、作答不泄露对错、交卷 50 分与难度/知识点分桶、趋势仅供参考、终态不可重复交卷、超时自动 `expire()`、历史已交卷只读与进行中恢复已答、归档主题拒绝开考；新增 `kf_report_ui` 7 项——导航 15 项、服务缺失诚实提示、真实统计预览（66.7%）、切周期失效、空数据「样本不足」不写 0%、归档主题只读可生成、先预览后导出且 CSV（UTF-8 BOM）/PDF（`%PDF-`+`%%EOF`）与预览一致、失败不覆盖上次成功路径。实现侧新增 `Presentation/pages/ExamPage.{h,cpp}`、`ReportPage.{h,cpp}`，`MainWindow` 增 `PageExam`/`PageReport` 并注入 `exam`/`report`，`main.cpp` 装配，`test_ui`/`test_import_ui`/`test_learning_path_ui` 导航数 13→15；`ExamService` 增 `find`/`paper`。**无 schema 变更**。套件口径 **559 → 576**，本地门禁 **41/41、0 warning**（`build-d04`），`-Wshadow` 探测通过；CI run `49476795071` 三车道（Windows x64 / macOS Intel x64 / macOS arm64）全 success（release skipped，非 tag 不发版）。口径见 `PROJECT_PLAN.md` D73；阶段四验收汇总见 `docs/D05_PHASE4_ACCEPTANCE.md`。

- **2026-12-15（D03 学习路径界面）**：新增 `kf_learning_path_ui` 套件（10 项）——导航 13 项含「学习路径」且真实 `LearningPathPage`、控件齐全、目标列表仅 3 个已确认知识点（候选不出现）；服务缺失诚实提示不可用且无预览按钮；选目标 C 预览 3 步按拓扑序 A→B→C（A 补齐前置、C 目标），摘要含「补齐前置 2」且状态含「尚未保存」，`list()` 为空；路径名「冲刺目标」保存后列表新行含「[进行中]」「3 步」，库内 Active/3 步；A/B 已掌握时目标在前、两条标「已掌握（跳过）」且摘要「需学 1 步/跳过已掌握 2」；撤销后行保留并标「[已撤销]」，库内 Revoked + revokedAt 非空 + 步骤仍 3 条；归档主题标「已归档」，可预览但保存被拒（状态含「保存路径失败」「archived」）且零落库；查看所选快照在知识点改名后仍显示旧名（快照不漂移）。实现侧新增 `Presentation/pages/LearningPathPage.{h,cpp}`，`MainWindow` 新增 `PageLearningPath` 并注入 `learningPath`，`test_ui`/`test_import_ui` 导航数 12→13。同时精简 README 主页，详细限制迁至 `docs/KNOWN_LIMITATIONS.md`。**无 schema 变更**。套件口径 **549 → 559**，本地门禁 **39/39、0 warning**（`build-d03`），`-Wshadow` 探测通过；CI run `49472621058` 三车道（Windows x64 / macOS Intel x64 / macOS arm64）全 success（release skipped，非 tag 不发版）。口径见 `PROJECT_PLAN.md` D72。

- **2026-12-15（D02 资料导入界面）**：新增 `kf_import_ui` 套件（9 项）——导航 12 项含「资料导入」、真实 `ImportPage` 与控件齐全、服务缺失诚实提示不可用；导入 Markdown 成功 1 件（状态「成功 1，失败 0」+ 列表行「已完成」+ 资料 id + 落库 Completed）；空正文文件失败显示落库原因并与服务层一致、重试后仍失败且 `attempts`=2；重复导入标注「重复内容」；选中 queued 任务取消后状态 Cancelled；归档主题标注「已归档」且导入如实失败。实现侧新增 `Presentation/pages/ImportPage.{h,cpp}`，`MainWindow` 新增 `PageImport` 并注入 `import`，`test_ui` 导航数 11→12。**无 schema 变更**。套件口径 **540 → 549**，本地门禁 **38/38、0 warning**（`build-d02`），`-Wshadow` 探测通过；CI 首轮 run `49465551871` Windows/arm64 全 success，Intel 车道回归门禁通过但「Upload test reports」artifact 服务瞬时超时（基础设施抖动），按 D71 重新 push 触发复验 run `49466678479` 三车道全 success。口径见 `PROJECT_PLAN.md` D70/D71。

- **2026-12-15（D01 设置与备份恢复界面）**：新增 `kf_settings` 套件（10 项）——真实 `SettingsPage` 接入主窗口、无占位文案、显示数据库路径、说明备份明文不加密；服务缺失时诚实提示「不可用」且不创建备份按钮；点击「立即备份」生成 `.db` + `.kfbak.json` 并通过校验（结果含摘要/路径/SHA-256）、空目录可视失败；校验区分有效/篡改/缺失；恢复预览只读且启用恢复按钮；恢复到新文件成功、恢复库真实可打开且提示退出应用后替换；目标已存在拒绝且原文件字节不变。实现侧新增 `Presentation/pages/SettingsPage.{h,cpp}`，`MainWindow` 注入 `backup`/`databasePath` 并删除 `PlaceholderPage`，`kf_ui`/`kf_analysis` 占位断言改为「无占位 + 不可用提示」。**无 schema 变更**。套件口径 **530 → 540**，本地门禁 **37/37、0 warning**（`build-d01`），`-Wshadow` 探测通过；CI run `49462674202` 三车道（Windows x64 / macOS Intel x64 / macOS arm64）全 success（release skipped，非 tag 不发版）。口径见 `PROJECT_PLAN.md` D69。

- **2026-12-15（C09 体验与性能优化）**：新增 `kf_perf` 套件（7 项）——锚点查找前后数据对比（naive O(n×m) 实测 7ms vs 游标 O(n+m) 0ms，结果一致）、3000 段大文档解析 6ms、建库+v19 迁移 23ms、1500 节点树加载 12ms、3000 答题 30 天统计 5ms。实现侧改 `MarkupDocumentParser`/`PdfDocumentParser` 的 `anchorAt` 为单调游标推进。**无 schema 变更**。口径：先量后改、前后同数据同进程对比，毫秒级场景不做无依据优化，上界断言宽松只拦数量级退化。套件口径 **523 → 530**，本地门禁 **36/36、0 warning**（`build-c09`）；该 commit 的独立 CI run `49451568444` 被后续连续 push 取消，最终由 C10 tag run（含全部代码）统一验收。口径见 `PROJECT_PLAN.md` D66。

- **2026-12-15（C08 同步扩展设计）**：新增 `kf_sync` 套件（10 项）——版本向量 dominates/observe、三方合并（单方改/双方改相同/字段冲突保留 base-local-remote 三值/缺基线拒绝/删除vs更新冲突）、合并确定性、离线队列（幂等入队/确定性回放去重/失败 attempts 不清零/成功出队）。实现侧新增 `Domain/Sync.h`、`Infrastructure/{SyncConflictResolver,SyncQueue}.{h,cpp}`；**无 schema 变更、无服务端、无网络、无持久化**。按批次提示词只做设计；是否实现服务端需用户单独确认。套件口径 **513 → 523**，本地门禁 **35/35、0 warning**（`build-c08`）；该 commit 的独立 CI run 被后续连续 push 取消，最终由 C10 tag run（含全部代码）统一验收。口径见 `PROJECT_PLAN.md` D65。

- **2026-12-15（C07 备份与恢复）**：新增 `kf_backup` 套件（11 项）——备份经完整校验（非仅文件存在）、手动/自动标记落 sidecar、篡改字节检出、缺 sidecar 检出、预览只读且诚实、真实恢复演练（打开恢复库核对主题名与行数）、拒绝覆盖已存在目标、篡改备份恢复被拒且回滚不留半成品、空库也可备份。实现侧新增 `Domain/Backup.h`、`Application/BackupService.{h,cpp}`；schema 无变更。口径：VACUUM INTO + integrity_check + 14 表行数 + SHA-256 + sidecar 全通过才 Valid；恢复复制到临时→真实打开核对→原子落位，失败回滚不覆盖。套件口径 **502 → 513**，本地门禁 **34/34、0 warning**（`build-c07`）；该 commit 的独立 CI run 被后续连续 push 取消，最终由 C10 tag run（含全部代码）统一验收。口径见 `PROJECT_PLAN.md` D64。

- **2026-12-15（C06 学习报告与导出）**：新增 `kf_report` 套件（11 项）——周期窗口（1/7/30）、日报告反映真实记录（10 分钟 + 3 题 2 对 = 66.7%）、空报告无假数据（30 行补 0、正确率样本不足）、CSV 转义（普通/逗号/引号/换行）、CSV 与报告数字一致（特殊字符主题名 + UTF-8 BOM）、空数据仍写出、PDF 生成真实文件（%PDF- 头 + %%EOF）、CSV/PDF 行数一致、非法周期与空路径拒绝。实现侧新增 `Domain/Report.h`、`Application/ReportService.{h,cpp}`、`Infrastructure/ReportExporter.{h,cpp}`，`kf_core` 增链 `Qt6::Gui`（QPdfWriter）。口径：统计复用 B10 不重算、导出与库一致、无答题正确率 -1 写样本不足、CSV BOM+RFC4180、PDF 零依赖系统字体；**无 schema 变更**。套件口径 **491 → 502**，本地门禁 **33/33、0 warning**（`build-c06`）；该 commit 的独立 CI run 被后续连续 push 取消，最终由 C10 tag run（含全部代码）统一验收。口径见 `PROJECT_PLAN.md` D63。

- **2026-12-15（C05 限时考试与组卷）**：新增 `kf_exam` 套件（13 项）——开考（B09 组卷落记录 + 缺口 none）、题库不足按实际题量且如实标注 shortfall、交卷按真实答题流水算 100 分、超时只答 1/2 算 50 分且标 expired、终态不可重复交卷、成绩按难度/知识点分桶、历史与趋势（3 场全对平均 100）、样本不足提示、参数校验、归档主题拒绝、级联删除。实现侧新增 `Domain/Exam.h`、`Infrastructure/ExamRepository.{h,cpp}`、`Application/ExamService.{h,cpp}`；schema **v18 → v19**（`exams` + 两索引）。口径：复用 B09 组卷与 A11 判分不重造、三态终局防重复篡改、得分=正确数/实际题量×100（未作答算错）、趋势 <3 场标仅供参考、限时由 UI 判断超时。套件口径 **478 → 491**，本地门禁 **32/32、0 warning**（`build-c05`）；CI run `49445934409` 三车道全 success。口径见 `PROJECT_PLAN.md` D62。

- **2026-12-15（C04 个性化学习路径）**：新增 `kf_learningpath` 套件（14 项）——纯 Builder（目标 + 前置闭包拓扑序、已掌握目标跳过整条上游、关闭前置补齐、环阻断、缺失目标报告、同输入确定性）、Service（preview 不落库、apply 落快照可回读含目标 JSON、revoke 软删除不改快照、跨主题目标拒绝即零步骤不落库、归档主题 apply 被拒、主题删除级联清路径）。实现侧新增 `Domain/LearningPath.h`、`Infrastructure/{LearningPathBuilder,LearningPathRepository}.{h,cpp}`、`Application/LearningPathService.{h,cpp}`；schema **v17 → v18**（`learning_paths` + `idx_path_subject` + `idx_path_status`）。口径：已掌握节点连上游一起跳过（掌握即意味前置已学）、跳过项仍列出解释、依赖边复用 B04 准入不重实现、Kahn 同层 id 升序确定性、环阻断不硬排、路径快照 JSON 不随改名漂移、revoke 软撤销不改历史。同批修正 schema 升级测试同步遗漏：`test_integration_phase2` 的 `report.schemaVersion` 硬编码 17 改为 `latestSchemaVersion()`（此前批量替换只覆盖 `schemaVersion(), 17` 形式）。套件口径 **464 → 478**，本地门禁 **31/31、0 warning**（Qt 6.9.3/macOS arm64，`build-c04`）；CI run `49444466316` 三车道（Windows x64 / macOS Intel x64 / macOS arm64）全 success。口径见 `PROJECT_PLAN.md` D61。

- **2026-12-15（C03 DOCX/EPUB 扩展格式导入）**：新增 `kf_import_docs` 套件（19 项）——ZIP 层（stored/deflate 条目读取、文件列表、加密/缺条目/垃圾输入拒绝、`inflateRaw` 往返与解压上限）、DOCX（Heading 层级与锚点偏移、`outlineLvl` 回退、表格单元格文字抽取 + 图片计数、缺 document.xml / 空文档明确失败）、EPUB（严格按 spine 顺序、h1–h6 章节锚点、图片计数、缺 container.xml / 无 spine 明确失败）、导入链路（DOCX/EPUB 落库后 heading_level/section_path 可回读且内容哈希非空、伪装扩展名按文件头识别并标注、加密 DOCX 失败分类落库）。实现侧新增 `Infrastructure/{ZipArchive,MarkupDocumentParser,DocxTextExtractor,EpubTextExtractor}.{h,cpp}`，`DeflateDecoder` 抽出 `inflateCore` 并新增 `inflateRaw`（裸 RFC1951），`ImportService` 加 DOCX/EPUB 分支 + 失败分类 + 抽取局限标注，`FileTypeDetector` 放行 DOCX/EPUB。**依赖评估结论**：不引入 zlib/libzip/ICU/iconv，用 Qt Core 的 `QXmlStreamReader` + 自研 ZIP（见 `docs/C03_DOCX_EPUB_IMPORT.md` §1）；**无 schema 变更**（复用 v17 章节列，页码保持 NULL）。同批修两处遗留/回归：① C01 的 `不支持的格式（%1）：%2%s` 的 `%s` 笔误改为 `%3`（消除运行时缺参 QWARN）；② C01 用例 `isSupportedForImport` 断言同步——DOCX/EPUB 放行后「不支持格式」验收改由 Unknown/二进制承担。套件口径 **445 → 464**，本地门禁 **30/30、0 warning**（Qt 6.9.3/macOS arm64，`build-c03`）；CI run `49440138368` 三车道（Windows x64 / macOS Intel x64 / macOS arm64）Build + CTest + 打包 + 产物上传全 **success**。口径见 `PROJECT_PLAN.md` D60。

- **2026-12-14（C02 PDF/TXT/Markdown/HTML 导入）**：新增 `kf_import_formats` 套件（20 项）——章节（Markdown `#` 层级与 `sectionPath`、无标题不编造、HTML h1–h6 与正文段继承上下文、偏移可切回原文）、Deflate（与 `qCompress` 往返、手工空 stored 块、垃圾输入被拒、解压上限 `OutOfCapacity`）、PDF 抽取（未压缩/Flate 内容流、多页页码、ToUnicode CMap、加密/无文本层/损坏/不支持过滤器/无 ToUnicode 复合字体全部明确失败）、导入链路（片段带页码与书签章节且落库可回读、伪装 `.txt` 走 PDF 路径、导入文本内容哈希非空且相同内容标重复）。实现侧新增 `Domain` 字段（`headingLevel` / `sectionPath` / `pageNo`）、`ImportError::{Encrypted,NoTextLayer}`、`Infrastructure/{DeflateDecoder,PdfTextExtractor,PdfDocumentParser}`、`PlainTextParser` v2 / `HtmlContentParser` v2、`ResourceRepository` 读写三列、`FileTypeDetector` 放行 PDF；schema **v16 → v17**（`resource_segments` 补两列，页码复用 v1 就存在的 `page_number`——此前一直写 NULL、从不读取），`test_database` 两条降级-升级路径同步 `DROP COLUMN` 并断言三列存在、20 处 `schemaVersion` 断言升到 17。同批修掉 C01 遗留缺口：文本解析器原先不写 `contentHash`，导入资料清洗后 `content_hash` 被清空、内容去重失效，现由解析器统一给出。口径要点见 `docs/C02_PDF_TEXT_MARKDOWN_HTML_IMPORT.md` 与 `PROJECT_PLAN.md` D58。套件口径 **425 → 445**，本地门禁 **29/29、0 warning**（Qt 6.9.1/MSYS2，`K:/KnowledgeFlow/build-c02`）。

- **2026-12-15（C02 的 CI 与跨平台告警）**：run `49326659534`——macOS arm64 / Intel 两车道 **success**；Windows 车道在 0-warning 门禁失败，根因 `ImportService.cpp(262) warning C4456: declaration of 'found' hides previous local declaration`（MSVC `/W4` 报局部遮蔽，本地 GCC 门禁 `-Wall -Wextra -Wpedantic` 不含 `-Wshadow` 拦不住）。改名 `titleOffset` 后本地门禁复跑 29/29、0 warning。曾试给本地门禁加 `-Wshadow` 提前对齐 MSVC，探测出存量 2 处（`test_integration_phase2.cpp:526` lambda 形参）均不在 MSVC 报错范围，为避免给 Apple clang 引入新告警面（D56 同类风险）**未扩门禁标志**。口径见 `PROJECT_PLAN.md` D59。

- **2026-12-14（C01 本地文件导入框架）**：新增 `kf_import` 套件（13 项）——识别（扩展名 txt/md/html、魔数优先、伪装 PDF 报不支持且解释写明「按文件头识别」、无 BOM 含 NUL 判二进制）、入队校验（主题不存在/归档/空路径/文件不存在/超上限均报错且**不落任务**）、状态机（queued→running→completed、`attempts` 计数、非 queued 执行被拒）、取消与重试边界（queued 可取消、completed 不可取消、failed/cancelled 可重试且 `attempts` 不清零、completed 不可重试）、诚实性（失败原因分类 + 人话信息落库可回读、非 UTF-8 无 BOM 报编码不支持、重复导入标 `duplicate` 且不新增资料）、复用（导入产物经 A06 清洗后被 A07 候选提取直接消费）。实现侧新增 `Domain/Import.h`、`Infrastructure/{FileTypeDetector,PlainTextParser,ImportRepository}.{h,cpp}`、`Application/ImportService.{h,cpp}`；schema **v15 → v16**（`import_jobs` + `idx_import_subject` + `idx_import_state`），`kf_database` 的两条降级-升级路径同步删建新表并断言存在、20 处 `schemaVersion` 断言升到 16。口径要点：① 识别顺序固定为**魔数 → 二进制 → 扩展名**，把二进制当文本导入会污染知识库且失败发生在更晚更难排查的环节；② 编码**不猜**，只接受 UTF-8 与带 BOM 的 UTF-16，GBK 等一律明确失败（猜错会静默产出乱码知识）；③ 导入**不另写解析管线**，落 `resources` 后交给 A06 的 `ParseResourcesUseCase::parseOne`，因此产物与网络采集资料同构；④ `resource_id` 用 `ON DELETE SET NULL`，资料被删后任务历史仍如实保留。缺口：无 UI（留 C02/C09）、不支持非 UTF-8 编码、PDF/DOCX/EPUB 明确不支持（C02/C03）、章节与页码定位未做（C02）。套件口径 **412 → 425**，本地门禁 **28/28、0 warning**（Qt 6.9.1/MSYS2，`K:/KnowledgeFlow/build-c01`）。CI run `49315427213`：**三车道回归门禁全过**（Windows success / arm64 success / Intel 门禁步骤通过），仅 Intel 车道在 macOS DMG 打包步骤因 `hdiutil: create failed - Resource busy`（runner 偶发，FIX-05 期间亦出现过）失败；已把 DMG 步骤加固为「清理残留挂载 + 结束 `diskimages-help` + 最多重试 3 次，连续失败仍如实失败」，见 `PROJECT_PLAN.md` D57。加固后 run `49318207818`（`a3c225a`）**三车道全 success**（windows-latest x64 / macos-15-intel x64 / macos-latest arm64：Build + CTest + 打包 + 产物上传），C01 至此完成 CI 验收。

- **2026-12-14（C00 多主题与数据隔离）**：新增 `kf_multi` 套件（13 项）——同名知识点跨主题互不影响；跨主题引用默认关闭（`PermissionDenied` 且零痕迹）、必须写理由、必须核对知识点归属、重复 `AlreadyExists`、双向可见、确认/拒绝；跨主题合并与父子被拒而同主题父子仍可用；**归档主题只读**（20+ 写入口统一 `PermissionDenied`，读路径不受影响；暂停不拦；resume 恢复）；当前主题持久化到 `user_settings` 并在主题删除后失效；删除主题不影响其他主题且引用级联消失；主题页「设为当前主题」按钮无选中时禁用、点击后落库并更新标记。实现侧新增 `Domain/CrossSubject.h`、`Infrastructure/SubjectAccess.{h,cpp}`、`Application/SubjectGuard.h`（归档只读的唯一判定点）、`Application/CrossSubjectService.{h,cpp}`、`SubjectService::{currentSubject,setCurrentSubject}`、`SubjectsPage` 当前主题按钮与标记；schema **v14 → v15**（`cross_subject_refs` + `idx_xref_triple` + `idx_xref_to`）。同批记录两处实现要点：① 空 `QString` 会被 Qt 绑成 NULL，`reviewed_at` 是 NOT NULL，必须显式绑空串；② 六个服务新增 `m_db` 成员**仅用于门禁判定**，不参与 SQL（`RelationService` 原「刻意不持有 Database&」的注释同步更新）。套件口径 **399 → 412**，本地门禁 **27/27、0 warning**（Qt 6.9.1/MSYS2，`K:/KnowledgeFlow/build-c00`）。
- **2026-12-14（B12 学习状态识别与动态调量）**：新增 `kf_pacing` 套件（22 项）——纯函数 T1–T8（空数据 `insufficient_data` 且零调整、吃力 factor=0.7 且解释含 1.50 倍与 0.45 正确率原始数字、倦怠 factor=0.6 且超载作为**次要状态**一并报告、超载按实际/计划中位重算为 0.75、稀薄样本全信号 insufficient、反复错误产出 ≤10 分钟/段拆分建议且不改每日量、单一信号不判倦怠并写明「证据不足」、异常记录剔除后与无它时逐项一致）、边界（信号恒为 S1–S7 且每条带数字解释、调量系数夹在 [0.5,1.0] 且绝不升量）、落库（评估可复查/preview 不写库/latest 无记录 NotFound/未知主题与非法参数被拒/`user_settings` 覆盖与脏值回落/跨主题隔离/级联删除）、采纳（每日 45→32 分钟、已完成任务不动、`plan_revisions` 留痕、空建议不得改计划、suggest 只读）、界面（今日页状态横幅 + 采纳按钮，点击后计划被改且评估落库）。实现侧新增 `Domain/Pacing.h`、`Infrastructure/{PacingSignalCollector,PacingEvaluator,PacingRepository}.{h,cpp}`、`Application/PacingService.{h,cpp}`、`PlanRepository::updateDailyMinutes`、`TodayPage` 状态横幅与采纳按钮；schema **v13 → v14**（`pacing_assessments` + `idx_pacing_subject_time`），`kf_database` 的两条降级-升级路径同步删建新表并断言表与索引存在、17 处 `schemaVersion()==13` 断言升到 14。同批记录三处实现取舍：S7 的「可用时间」用当日真实学习分钟代理；`overloaded` 重算 = 实际中位 ÷ 计划中位（只降不升）；异常记录改由单独一条 SQL 统一计数（否则任务查询与会话查询会把同一条记录数两次）。另修一处**测试自身**缺陷：查询用完不 `finish()` 会让该连接停在旧快照上，导致「采纳后读回来还是 45 分钟」的假失败。套件口径 **376 → 398**，本地门禁 **26/26、0 warning**（Qt 6.9.1/MSYS2，`K:/KnowledgeFlow/build-b12`）；随后把 B12 接入阶段二整阶段集成（`kf_integration_phase2` 7 → 8，级联探测纳入 `pacing_assessments`），**398 → 399**，同一构建目录复跑仍 26/26、0 warning。
- **2026-12-12（QA 门禁建设）**：修复合并环、`LanguageDetector` 恒假比较、MSVC C4003；CI run `48954485543` 抓出 C4003 并阻断，修复后 `48955020537` 三车道全 success。
- **2026-12-13（A13 基线）**：阶段一 13/13 套件通过；发现 `StatsService::markResolved` 无调用点空实现导致 `-Wunused-parameter`，删除死桩后 13/13 全绿。
- **2026-12-14（FIX-01 整改）**：修复 P0 语义类缺陷 7 项（F-01/F-02/F-03/F-04/F-05/F-06/F-43），schema 升到 **v5**（计划用户设置 + 人工审核痕迹）；新增 23 项回归用例，套件口径 **163 → 186**；本地全量门禁 **15/15、0 warning**（Total Test time 12.34s，Qt 6.9.1/MSYS2，ASCII 路径 `K:\KnowledgeFlow`）；CI run `49198847336` 三车道（Windows x64 / macOS Intel x64 / macOS arm64）Build + CTest + 打包全 success。
- **2026-12-14（FIX-02 整改）**：修复 F-07（归一保留 `+ # . /` + 符号签名不一致 ×0.5）、F-08（连接实例 ID + close 释放线程连接）、F-09（合并保留关系置信度与来源）、F-10（CI arm64 编译失败不再放行发版）、F-12（混合评分改归一化子分并归一到 [0,1]）；新增 6 项回归用例，套件口径 **186 → 192**；本地门禁 **15/15、0 warning**（12.15s）；CI run `49202455431` 三车道全 success（首次跑改造后的 ci.yml，含新增 `Verify arm64 lane outcome` 步骤）。
- **2026-12-14（FIX-03 整改）**：修复事务边界与错误处理 8 项（F-11/13/14/15/16/17/18/19），schema 升到 **v6**（resources 唯一索引 + 历史重复清理）；`DbTransaction` 保留 BEGIN/COMMIT 原始错误，`DuplicateService::accept` 四步纳入单事务，`StatsService` 子查询失败返回 DatabaseError，四个仓储改线程私有连接（abandonTask 事务同连接保持 F-03 语义），`DataQualityAudit` 的 ok 累积 + 纳入 knowledge_duplicates，QuestionRepository 空串归一 + 业务层校验，resources 唯一索引去重 + 冲突映射 AlreadyExists；新增 4 项回归用例，套件口径 **192 → 196**；本地门禁 **15/15、0 warning**（11.86s，Qt 6.9.1/MSYS2，`K:\KnowledgeFlow\build-f03`）；CI run `49208104114` 三车道全 success。
- **2026-12-14（FIX-04 整改）**：修复功能正确性与 UI 一致性 12 项（F-20~F-31）：去重限流改 source/target 双向计数（算法版本 `b01-dedup-v3`）；组卷改确定序 + 固定种子洗牌并把种子编入 sessionId；查询执行失败不再伪装 NotFound；三条 PRAGMA 检查 exec 结果并回读 `foreign_keys=1`；候选知识点与证据同事务（杜绝零证据候选）；分词器按码点保留 CJK 扩展 B 代理对；数据库不可用时主窗口常驻错误横幅 + 禁用数据页面 + 重试；首页区分「读不到数据」与「没有数据」；主题列表项携带 id（不再按行号映射）；知识树搜索保留祖先；新建知识点落库难度/时长/重要性/父节点并在成功后清空表单；采集 Job 用 shared_ptr + 线程安全邮箱，析构带超时等待。新增 12 项回归用例，套件口径 **196 → 208**；本地门禁 **15/15、0 warning**（20.04s，Qt 6.9.1/MSYS2，`K:\KnowledgeFlow\build-fix04`）；；CI run `49216821367` 三车道（windows-latest x64 / macos-15-intel x64 / macos-latest arm64）Build + CTest + 打包全 success。
- **2026-12-14（FIX-05 整改）**：性能与分层改造 11 项（F-32~F-42）：候选构建改单条 JOIN 取片段 + 关键词共现倒排索引（消除 N+1 与平方级遍历）；TextRank 预计算出度与入边邻接表；`TermCorpusBuilder` 复合词两趟扫描 + 跨度键去重；`HttpFetcher` readyRead 边读边累计、超限立即 abort 并报 `OutOfCapacity`；`listCandidates` 证据批量 IN 查询；`StatsService`/`SubjectService` 的统计全部下沉到 Repository（Application 层不再手写 SQL）；计划创建与任务写入、未完成任务替换各归入单事务（`createPlanWithTasks` / `replaceIncompleteTasks`，不留「active 但无任务」的空计划）；超载回执口径修正（`dailyMinutesNeeded` 覆盖已排+未排，`extendedDays` 向上取整）；知识树搜索 180ms 防抖 + 复用已加载节点；数据质量审计补 `knowledge_duplicates` 状态分布与四个孤儿检查；去重测试恒真断言改为具体数值 + 人工标注正反例。新增 6 项回归用例，套件口径 **208 → 214**；本地门禁 **15/15、0 warning**（7.47s，Qt 6.9.1/MSYS2，`K:/KnowledgeFlow/build-fix05`）。同批修复门禁脚本 PATH 顺序问题（F-44），否则 Windows 本地 4 个 GUI 套件会假失败。CI run `49225730108` 首轮在两条 macOS 车道被 0-warning 门禁拦下（`SubjectService::m_db` 未使用，F-37 下沉统计后的遗留字段）；删除后 run `49226634612` 三车道（windows-latest x64 / macos-15-intel x64 / macos-latest arm64）Build + CTest + 打包全 success。
- **2026-12-14（B09 组卷测试引擎）**：新增 `kf_quizengine` 套件（20 项）——覆盖优先铺满 4 个知识点、同 seed 复现与异 seed 换序、章节递归子树不外溢（行外题目不得出现）、综合难度蓝图（易/中/难 4/4/2，最大余数法）、错题强化只含错题、已掌握（非不确定 0.95）跳过且可显式关闭、错得多的先排前面、题池不足给出「可用 X/请求 Y」、未审核默认不进卷（练习模式可放开）、难度区间空与题型过滤空分开报、覆盖率不可达给出「需至少 N 道」、覆盖率达成、落库后按卷面原顺序还原、历史新→旧、preview 不落库、参数非法九种、`questionOptions` 边界。界面另加 2 项（`kf_ui`）：服务缺失时明说不可用且无组卷按钮；真实组卷→判断题作答→服务端判对→交卷「已答 1/1」。实现侧新增 `Domain/QuizComposition.h`、`Infrastructure/QuizComposer.{h,cpp}`、`QuizPaperRepository.{h,cpp}`、`Application/QuizCompositionService.{h,cpp}`、`Presentation/pages/QuizPage.{h,cpp}`；schema **v13** 新增 `quiz_papers`（卷面题目 JSON + 覆盖 JSON + 缺口 + 种子 + 算法版本）；导航项 10→11。套件口径 **327 → 355**（+20 新套件 +2 界面 +6 复查修正），本地门禁 **23/23、0 warning**（Qt 6.9.1/MSYS2，`K:/KnowledgeFlow/build`）。
- **2026-12-14（B08 自适应计划 V2）**：新增 `kf_adaptive` 套件（14 项）——completed/locked 原日期保留并占预算、前置强制更早日期、已掌握（12 次全对计算出的非不确定高分）跳过、到期复习只排一次且不重复新学、复习预算不足硬排并标记超载、差异计数与 changes 自洽、apply 单事务写任务+`plan_revisions`、preview 完全不改库、循环依赖两节点阻塞、10 知识点/2 天/20 分钟 → 2 排 8 未排、每日上限、锁定 30 分钟后剩余 10 分钟排不下第二个、非 active 拒绝、二次 apply 幂等且 revision 累加。实现侧新增 `Domain/AdaptivePlan.h`、`Infrastructure/AdaptivePlanBuilder.{h,cpp}`、`Application/AdaptivePlanService.{h,cpp}`、`PlanRepository::{applyAdaptive,listRevisions}`；schema **v12** 新增 `plan_revisions`；README 主页同步精简。套件口径 **313 → 327**，本地门禁 **22/22、0 warning**（Qt 6.9.1/MSYS2，`K:/KnowledgeFlow/build-fix05`）。
- **2026-12-14（B07 掌握度模型）**：新增 `kf_mastery` 套件（15 项）——无证据先验/证据不足、全对收缩、2 次全对仍不确定、近期连错拉低、只复习不测验仍不确定（并断言解释含「不能替代答题证据」）、高质量复习加分、120 天衰减回先验、置信度随样本增长、等级阈值、重算幂等且只一行、候选/归档排除、跨主题隔离、NotFound/参数错误、薄弱项升序与 limit、重启持久化。实现侧新增 `Domain/Mastery.h`、`Infrastructure/MasteryCalculator.{h,cpp}`、`MasteryRepository.{h,cpp}`、`Application/MasteryService.{h,cpp}`；schema **v11** 新增 `knowledge_mastery`（结论 + 证据计数 + 分量 JSON）；4 条 SQL 内存聚合避免 N+1。套件口径 **298 → 313**，本地门禁 **21/21、0 warning**（Qt 6.9.1/MSYS2，`K:/KnowledgeFlow/build-fix05`）。
- **2026-12-14（B06 SM-2 复习引擎）**：新增 `kf_review` 套件（18 项）——间隔三段式（1/6/×EF）、EF 上调与下调、失败归零+lapses、EF 下限、间隔上限、闰日与跨月日历加法、非法评分/日期、preview 不落库、grade 同事务写流水与状态、未登记直接评分、候选/归档拒绝、到期队列过滤与逾期排序与 limit、enroll 幂等、空统计不编造均值、重启后状态持久化。实现侧新增 `Domain/Review.h`、`Infrastructure/Sm2Scheduler.{h,cpp}`、`ReviewRepository.{h,cpp}`、`Application/ReviewService.{h,cpp}`；schema **v10** 新增 `review_states`（UNIQUE(knowledge_id)）。套件口径 **280 → 298**，本地门禁 **20/20、0 warning**（Qt 6.9.1/MSYS2，`K:/KnowledgeFlow/build-fix05`）。
- **2026-12-14（B05 难度与工作量评估）**：新增 `kf_effort` 套件（16 项）——SQL 特征计数（含候选子节点计入广度、draft 题目不计）、文本量对数压缩后长文分数与估时更高、逐级增加特征的单调性、数据缺口（正文<80 字/无证据/无关键词）→ uncertainty=0.75 + 3 条缺口、权重全 1 归一化与全 0 回退默认、人工覆盖（4 级 45 分钟）不改算法值/置信度、重跑评估保留覆盖、撤销覆盖恢复算法值、覆盖参数越界与未评估 NotFound、排课经 COALESCE 取人工估时、archived/candidate 与跨主题排除、空主题明确说明、重开服务后持久化。实现侧新增 `Domain/Effort.h`、`Infrastructure/EffortEstimator.{h,cpp}`、`EffortRepository.{h,cpp}`、`Application/EffortService.{h,cpp}`；schema **v9** 新增 `knowledge_effort_estimates`（算法列与 user_* 分列、UNIQUE(knowledge_id)）；`PlanRepository::listConfirmedKnowledge` 改 LEFT JOIN 有效值。套件口径 **264 → 280**，本地门禁 **19/19、0 warning**（Qt 6.9.1/MSYS2，`K:/KnowledgeFlow/build-fix05`）。
- **2026-12-14（B04 知识依赖图与 DAG）**：新增 `kf_dependency` 套件（21 项）——准入（confirmed 前置入图、pending 自动关系不入图、规则型包含免确认、低置信规则被拒、相似/对比/应用即使确认也忽略、已排除不回图、归档端点排除）、方向归一（follow_up 取反）、拓扑顺序与层号（链式四节点、两次构建完全一致）、环（环被报出且建议排除「未确认规则边」而非用户已确认边；环下游节点 `blockedByCycle` 与环上 `onCycle` 区分）、修复（`excludeRelation` 先取消确认再排除并回报 `withdrawnFirst`）、结构统计（孤立/多前置）、空主题诚实说明、分层布局（层号小的在左、同层不重叠、孤立不入画布）、页面级（顺序列表与层号、无环时禁用排除按钮、有环时一键修复后环消失）、错误路径（NotFound / InvalidArgument）。实现侧新增 `Domain/DependencyGraph.h`、`Infrastructure/DependencyGraphBuilder.{h,cpp}`、`Application/DependencyService.{h,cpp}`、`Presentation/pages/DependencyGraphView.{h,cpp}`、`Presentation/pages/DependencyPage.{h,cpp}`；`RelationRepository` 新增 `resetToPending`（B04 修复入口），`RelationService` 新增 `withdraw`（confirmed → pending，保护语义下的「取消确认」）；`MainWindow` 新增 `PageDependency` 导航页（导航项 9 → 10，`kf_ui` 同步断言）。**无 schema 变更**（仍为 v8：依赖图是既有关系的只读视图，不新增表）。套件口径 **243 → 264**，本地门禁 **18/18、0 warning**（Qt 6.9.1/MSYS2，`K:/KnowledgeFlow/build-fix05`）；CI run `49244304664` 首轮三车道（windows-latest x64 / macos-15-intel x64 / macos-latest arm64）Build + CTest 全 success。
- **2026-12-14（B03 知识关系抽取）**：新增 `kf_relation` 套件（15 项）——六类关系各自的正例（名称包含、前置线索「基础」、后续线索「后续」、对比线索「相比」、应用线索「应用于」、同片段共现 + 名称相似）；**仅共现不构成依赖**的反例（断言前置/后续为 0、`droppedNoDependencyCue ≥ 1`、notes 有说明）；每条关系必须有证据且非 contains 证据指向真实资料/片段（resourceId/segmentId 偏移有效、cue 非空）；确认后重跑不改写、排除后不再重提、已排除不能确认；跨主题不产生关系；`maxPerSource` 限额；缺失关系返回 NotFound。schema v7 → v8（`knowledge_relations` 补 5 列 + `relation_evidence` 表），`kf_database` 的 v1→最新 / v4→最新 降级-升级路径同步删建 v7/v8 新表新列并断言重建；数据质量审计纳入 `relation_evidence` 行数 + `relationEvidence.relation/resource/segment` 三个孤儿检查。套件口径 **228 → 243**，本地门禁 **17/17、0 warning**（Qt 6.9.1/MSYS2，`K:/KnowledgeFlow/build-fix05`）。CI run `49238254792` 首轮 **两条 macOS 车道失败**：`RelationService.h` 的私有成员 `m_db` 只在初始化列表出现，被 Apple clang `-Wunused-private-field` 拦下（Windows/MSVC 不报此警告）；删除该死成员后 run `49239761705` 三车道（windows-latest x64 / macos-15-intel x64 / macos-latest arm64）Build + CTest 全 success。同批加固门禁脚本：`QT_DIR/bin` 不存在时**快速失败**——此前会复用 CMake 缓存的 `Qt6_DIR` 编译成功、PATH 前置落空，导致 `kf_smoke`/`kf_ui`/`kf_subjects`/`kf_knowledge` 以 `0xc0000139` 退出、看起来像 4 个套件回归（本轮排查即卡在此处）。
- **2026-12-14（B02 自动分类与聚类）**：新增 `kf_classification` 套件（13 项）——TF-IDF 文档向量（L2 归一、同族余弦高于跨族）、贪心 leader 聚类（两族各 3 成员且不混族、两次运行完全一致）、建议持久化（置信度区间/reason/evidence/名称回填、重复检测 `newCount=0`）、确认保护（改父节点 + confirmed、重跑不改写、重复确认幂等）、排除保护（不动树、不再重提、不能确认）、降级（2 个知识点→「样本不足」、停用词名称→`skippedSparse=3`）、人工归类节点跳过、成环确认事务回滚、缺失建议返回 NotFound。schema v6 → v7（`knowledge_classifications`），`kf_database` 同步验证 v1→v7/v4→v7 升级与新表存在；数据质量审计纳入新表行数 + `classifications.knowledge/parent` 孤儿检查。套件口径 **215 → 228**，本地门禁 **16/16、0 warning**（Qt 6.9.1/MSYS2，`K:/KnowledgeFlow/build-fix05`）；CI run `49235592199` 三车道（windows-latest x64 / macos-15-intel x64 / macos-latest arm64）Build + CTest + 打包全 success。
- **2026-12-14（F-45 收尾，FIX-05 补充项）**：跨线程 `QSqlDatabase` 告警归零——连接归属登记 + `releaseAllThreadConnections` 只回收本线程 + `AcquisitionJob` 工作线程任务收尾调用 `releaseCurrentThreadConnections`（F-45）。新增 `test_database::foreignThreadConnectionIsNotTouchedOnClose`，套件口径 **214 → 215**；本地门禁 15/15、0 warning（`kf_dedup` 连续 6 次单跑稳定，此前一次 1/3 概率的退出段错误由 thread_local 析构兜底引起，已改为显式回收）；CI run `49228464129` 三车道全 success（macOS Intel 的 DMG 步骤首轮 `hdiutil: Resource busy` 属 runner 偶发，重跑通过）。
- **2026-12-13（B00）**：新增 `kf_evaluation` 7 项；基线 `tp=5 fp=19 fn=8 P=0.2083 R=0.3846 F1=0.2703`。本地全量门禁跑出 `kf_plan` 偶发 SIGSEGV（重启用例未重建服务引用），CI run `49061136323` 的 Intel 车道又抓出 `SubjectRepository::create` 两次取时间导致 `created_at`/`updated_at` 相差 1ms 的随机失败。两处均已修复，`kf_plan`/`kf_database` 各连续 5 次单跑稳定；最终 CI run `49061655460` 三车道全 success；详见 `docs/B00_DATA_ALGORITHM_EVALUATION.md`。
- **2026-12-14（B10 学习分析可视化）**：新增 `kf_analysis` 套件（14 项）——空区间（30 天全 0 + 「没有已完成的学习记录」gap）、热力图聚合（600s+120s=12 分钟、区间外 300s 不计、当日答题 3 对 2）、趋势样本门（3 次出 66.67%，2 次跳过并登记缺口）、薄弱项复用 B07（5 错入列 <0.55、6 对不入列、uncertain 排除）、复习 gap（未登记→提示；enroll 后 stateCount=1 dueCount=1 且提示消失）、参数校验（days 0/366、非法日期、out=null、主题 999999→NotFound）、同库两个 AnalysisService 实例结果一致；界面 5 项（五页接入后不含「尚未实现」且设置页仍占位、计划页真实生成「已排 3 项」+3 行任务、今日页开始→完成写 25 分钟、统计页热力图 30 格 + 缺口文案、分析服务缺失→`statsUnavailable`）。实现侧新增 `Domain/Analysis.h`、`Infrastructure/AnalysisRepository.{h,cpp}`、`Application/AnalysisService.{h,cpp}`、`Presentation/pages/{ActivityHeatmap,MyLearningPage,PlanPage,TodayPage,WrongPage,StatsPage}.{h,cpp}`；`MainWindow` 改为 `AppServices` 聚合注入（旧签名保留给既有测试），**5 个占位页清零，仅设置页留待 C07**；`test_ui::placeholderPagesAreExplicit` 收窄为仅设置页。**无 schema 变更**（v13 不变）。套件口径 **355 → 369**，本地门禁 **24/24、0 warning**（Qt 6.9.1/MSYS2，`K:/KnowledgeFlow/build-b10`）。
- **2026-12-14（B11 阶段二集成验收）**：新增 `kf_integration_phase2` 套件（7 项）——全链路（去重只产 suggested → 分类小样本降级 → 关系只 pending → 用户确认前置进图且拓扑序「前置在前」→ 估时条数=已确认数 → 复习登记=知识点数且首次间隔 ≥1 → 组卷题量=请求题量且服务端判对 → 3 轮全对 uncertain=0/均分>0.6 → 重排预览与应用计数一致且留 revision → 分析复习数=知识点数、答题 ≥18、未完成任务=0）、审计（schema 13、orphan 全 0、阶段二 5 张表确有数据）、级联删除（11 张表删除前有数据、删除后归零）、多主题隔离、关库重开（行数/掌握度/试卷回看/分析一致）。同批修正三处**测试自身**缺陷并记录：`resources(subject_id,url)` 唯一导致 fixture 插入失败、人工创建知识点本身即 confirmed（重复 confirm 返回 NotFound 属保护语义）、`knowledge_relations`/`relation_evidence`/`review_records` 无 subject_id 列必须经知识点关联计数（写成 `>=0` 会让级联缺陷永远测不出来）。**无 schema 变更**（v13）。套件口径 **369 → 376**，本地门禁 **25/25、0 warning**（Qt 6.9.1/MSYS2，`K:/KnowledgeFlow/build-b11`）。
