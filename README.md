# KnowledgeFlow

**不依赖生成式 AI 的本地知识学习软件。** 输入学习主题，软件通过网络资料采集、传统 NLP、规则引擎和可解释算法整理知识体系，生成学习计划、学习内容与测试，并根据学习表现安排复习。核心判定全部由可追溯、可离线复现的算法完成——生成式模型仅作为**默认关闭**的可选增强，拔掉也能用。

- 技术栈：C++17 / Qt 6.9.3 / Qt Widgets / CMake / SQLite
- 已发布版本：**v0.3.0**（与 `CMakeLists.txt` 的 `project(KnowledgeFlow VERSION ...)` 一致）
- 当前 `main`：阶段一 A01–A13 全部完成；阶段二 B00（评估基线）、B01（去重与相似度）、B02（自动分类与聚类）、B03（知识关系抽取）、B04（知识依赖图与 DAG）已完成；2026-12-14 全量代码审查的 **43 项发现已全部整改完**（FIX-01~FIX-05 含整改期间新发现的门禁与线程安全两项），B03/B04 均已 CI 三车道验收（B04 run `49244304664`），本地 18/18 套件、0 warning、264 项用例，接下来连续推进 B05–B12 与阶段三 C00–C10（B/C 系列尚未发版）
- 下载：[Releases 最新版本](https://github.com/GT-l/KnowledgeFlow/releases/latest)
- 给 AI 开发者看的仓库说明：[`README_FIRST.md`](README_FIRST.md)（本项目开发流程与批次纪律）
- 测试：[`docs/TEST_AUTOMATION.md`](docs/TEST_AUTOMATION.md)（门禁执行）、[`docs/FINAL_ACCEPTANCE_TEST_PLAN.md`](docs/FINAL_ACCEPTANCE_TEST_PLAN.md)（验收计划与缺口）、[`docs/FINAL_ACCEPTANCE_TEST_CASES.md`](docs/FINAL_ACCEPTANCE_TEST_CASES.md)（用例库）；代码审查：[`docs/CODE_REVIEW_2026-12-12.md`](docs/CODE_REVIEW_2026-12-12.md)

---

## 1. 下载与安装

每次发版在 **[Releases](https://github.com/GT-l/KnowledgeFlow/releases/latest)** 同时产出以下资产：

| 平台 | 资产 | 系统要求 |
|---|---|---|
| macOS | `KnowledgeFlow-<版本>-macOS-arm64.dmg` | macOS 14.0+，Apple Silicon |
| Windows | `KnowledgeFlow-<版本>-Windows-x64.zip`（便携版，免安装） | Windows 10 x64（首次真机验证安排在阶段一 A13 批次） |

### 1.1 macOS

1. 打开 DMG，把 **KnowledgeFlow 拖入「应用程序」**，再从启动台打开。
2. **不要直接从 DMG 里运行**：从只读 DMG 直接运行会触发 Gatekeeper 的 App Translocation（路径随机化），系统可能反复询问文件访问权限。
3. 构建目前**未做 Apple 签名与公证**（ad-hoc 签名）。首次打开若提示「无法验证开发者」：**右键 → 打开** 即可。重新安装新构建后，macOS 可能再要求确认一次权限。

### 1.2 Windows

1. 解压 zip 到任意可写目录，运行其中的 `KnowledgeFlow.exe`。
2. 当前版本为便携 zip，**无需管理员权限**；正式安装器（Inno Setup）计划在 C10 发版批次提供。
3. 如杀毒软件拦截未签名 exe，请选择「保留」——本应用为开源本地软件，不联网上传任何数据。

---

## 2. 当前交付状态

**已发布的 v0.3.0**：阶段一完整学习闭环——主题管理、资料采集与解析底层管线、NLP 候选知识点、知识树人工整理、学习计划（A09）、每日学习与记录（A10）、题库与随堂测试（A11）、错题本与统计（A12）、按天滚动日志、SQLite 版本化迁移（v0.3.0 为 schema v3；当前 main 已到 v7）。

**`main` 分支新增但尚未发版（仅 push，未发包）：**

- A13 端到端集成测试：完整闭环 + 重启恢复 + 并发防重，5 用例
- B00 数据与算法评估：只读数据质量审计器、固定评估样本与指标基线（A07 算法未改动），详见 [`docs/B00_DATA_ALGORITHM_EVALUATION.md`](docs/B00_DATA_ALGORITHM_EVALUATION.md)
- B01 知识点去重与相似度：术语归一、相似度、重复候选与人工合并历史，详见 [`docs/B01_DEDUP_SIMILARITY.md`](docs/B01_DEDUP_SIMILARITY.md)
- B02 自动分类与聚类：TF-IDF 文档向量（`b02-vec-v1`）+ 贪心 leader 聚类（`b02-cluster-v1`），输出「把知识点挂到簇代表之下」的类别建议、置信度构成与共有术语证据；用户确认走单事务改父节点，确认/排除与手工归类受保护，小样本与稀疏文本显式降级；**不含分类准确率数字**（缺人工分类金标准）与 UI 审核入口，详见 [`docs/B02_CLASSIFICATION_CLUSTERING.md`](docs/B02_CLASSIFICATION_CLUSTERING.md)
- B03 知识关系抽取：前置/后续/包含/相似/对比/应用六类候选，**前置/后续必须有显式线索词，纯共现一律不生成依赖**；每条自动关系带资料片段证据（原文 + 片段内偏移 + 命中线索词）与审核状态，未确认的关系不进入严格学习依赖；不含关系抽取准确率数字，详见 [`docs/B03_RELATION_EXTRACTION.md`](docs/B03_RELATION_EXTRACTION.md)
- B06 SM-2 复习引擎：0–5 评分、首次 1 天/第二次 6 天/之后按 EF 增长、EF 下限 1.3、失败归零间隔并累计遗忘、间隔上限 365、日历日期（闰日/跨月）；流水与当前状态同事务（schema v10）；到期队列只含真到期项并给出逾期天数；**只做记忆调度，不等于掌握**，详见 [`docs/B06_SM2_REVIEW.md`](docs/B06_SM2_REVIEW.md)
- B05 难度与工作量评估：6 个可数特征加权评分（文本量对数压缩、关键词、证据、前置、子节点、题目），难度 1–5 + 估时单调可解释；数据缺口直接压低置信度并列出原因；人工覆盖与算法值分列保存（重跑只刷算法列）；排课消费「人工 > 算法 > 原值」；**未做估时准确率评估**（无真实时长金标准），详见 [`docs/B05_EFFORT_ESTIMATION.md`](docs/B05_EFFORT_ESTIMATION.md)
- B04 知识依赖图与 DAG：只把**用户确认或确定性规则（≥0.60）**的前置/后续/包含关系当作学习顺序，自动抽取的 pending 关系一律不算依赖；Kahn 拓扑排序 + 最长路径分层（顺序与输入无关）、环检测与可执行解释（节点顺序 + 边 + 建议排除边，优先未确认的规则边）、环下游与环上节点分开标注、孤立与多前置统计；修复入口「先取消确认再排除」；界面新增「知识依赖图」页（分层只读图 + 学习顺序 + 冲突解释 + 一键排除），**无 schema 变更**（依赖图是关系的只读视图），详见 [`docs/B04_DEPENDENCY_GRAPH.md`](docs/B04_DEPENDENCY_GRAPH.md)
- 自动化门禁：20 个 CTest 套件 / **298 项用例**、0 编译告警硬门禁、JUnit 报告；任何 push / PR 强制全量回归（见 [`docs/TEST_AUTOMATION.md`](docs/TEST_AUTOMATION.md)）
- **整改批 FIX-01~FIX-05**：针对 [`错误与优化建议.md`](错误与优化建议.md) 的 43 项审查发现（10 项 P0 / 23 项 P1 / 10 项 P2）分批整改，每批配套回归用例；进度见 [`PROJECT_PLAN.md`](PROJECT_PLAN.md) §4 与 §7
  - FIX-01 已验收：题目审核状态词表统一、答案改按 JSON 契约评分、放弃任务不再回退已完成任务、重排不再重复排课且保留用户工作日配置、归档知识点不可被编辑撤销、人工确认不再伪装成「算法置信度 1.00」；schema 升到 v5
  - FIX-02 已验收：术语归一不再把 `C++`/`C` 折叠成同键（保留 `+ # . /` 并对符号不一致降权）、数据库换库不再复用旧线程连接、知识点合并保留关系置信度与来源、CI 的 arm64 编译失败不再放行发版、混合评分改用归一化分并归一到 [0,1]
  - FIX-03 已验收：事务 BEGIN/COMMIT 失败保留原始错误、重复合并四步纳入单事务（失败可回滚重试）、统计查询失败不再显示成真实的 0、四个仓储改用线程私有连接、审计 ok 累积、空题干/答案在业务层拦截、resources 唯一索引兜底并发去重；schema 升到 v6
  - FIX-04 已验收：去重建议限流按 source/target 双向计数（`b01-dedup-v3`）、组卷改确定序 + 固定种子并写入 sessionId、查询执行失败不再伪装 NotFound、PRAGMA 结果检查并回读外键、候选知识点与证据同事务、分词器保留 CJK 扩展 B 代理对、数据库不可用时常驻错误横幅 + 禁用数据页 + 重试（错误态与空状态可区分）、主题列表项携带 id、知识树搜索保留祖先、新建知识点落库难度/时长/重要性/父节点、采集 Job 用 shared_ptr + 线程安全邮箱且有界析构
  - FIX-05 已验收：候选知识点构建改单条 JOIN 取片段 + 关键词共现倒排索引（消除 N+1 与平方级遍历）、TextRank 预计算入度、复合词两趟扫描、HTTP 响应边读边限流（超限立即中止并报 `OutOfCapacity`）、候选证据批量查询；统计全部下沉到 Repository（Application 层不再手写 SQL）；计划创建与任务写入、未完成任务替换各归入单事务（不留「active 但无任务」的空计划）；容量提示改为可执行口径（所需每日时长覆盖已排+未排、延长天数向上取整）；知识树搜索 180ms 防抖 + 复用已加载节点；数据质量审计补重复审核表状态分布与孤儿检查；去重测试恒真断言改为具体数值 + 人工标注正反例
  - 线程安全收尾：数据库连接登记归属线程，主线程关闭数据库不再跨线程触碰工作线程连接；采集任务收尾由工作线程自行回收连接（消除 `QSqlDatabase ... does not belong to the calling thread` 告警与 `-wal/-shm` 长期占用）
  - 门禁可靠性：`scripts/run_tests.sh` 把 Qt 运行时目录强制置顶 `PATH`，避免 Windows 本地 GUI 套件因旧 `libstdc++` 先加载而 `0xc0000139` 假失败（详见 [`错误与优化建议.md`](错误与优化建议.md) §8）


**仍未实现（阶段二剩余）：** 掌握度模型、自适应计划、测试引擎增强、学习分析可视化、学习状态识别。
**阶段三（多主题、本地文件导入、个性化路径、高级考试、报告导出、备份恢复、同步设计）尚未开始。**

> 说明：学习计划、每日学习、题库、错题统计的业务逻辑已在服务层与仓储层实现并有自动化测试，但**界面仍是占位页**——界面接入属后续批次，本文档不把占位页写成已交付。

---

## 3. 数据与隐私

- **全部数据只存本机**，无账号、无遥测、无任何后台上传：

  | 平台 | 数据目录 |
  |---|---|
  | macOS | `~/Library/Application Support/KnowledgeFlow/`（`data/knowledgeflow.db` + `log/`） |
  | Windows | `%APPDATA%\KnowledgeFlow\` |

- **默认不调用任何大语言模型**。网络资料搜索/采集/解析/提取目前是库级管线（公开 Wikipedia/Wikimedia API，合规 User-Agent，不上传本机数据，不绕过登录/付费墙），尚未接入界面，由 API/测试驱动；A08 知识树页面只展示已落库的真实数据。将来接入的可选 LLM 增强同样默认关闭，且仅做表达增强、不参与知识判定；未配置或调用失败时自动回落纯算法路径。
- **备份**：直接复制上面的数据目录即可完成全量备份。数据库 schema 版本随版本升级自动迁移，请勿手动修改 `.db` 文件。正式的备份/恢复功能属批次 C07。

---

## 4. 已知限制（如实标注）

- 采集、解析、提取仍是库级管线，未接入「一键采集」界面；用户可通过 API/测试驱动，知识树页面展示已落库的真实数据。
- 采集目前只覆盖 Wikipedia 公开搜索 API 与文本类页面；非 UTF-8、403/404/429/5xx、空正文会明确失败，不绕过登录墙或访问限制。
- 规则式 HTML 解析与自研分词在冷门领域边界不准；B00 实测基线 F1=0.2703（见评估文档），算法输出一律标记为候选，用户确认后才转为已确认。
- Windows 包由 CI 产出，**尚未真机验证**；DPI、文件对话框、退出清理仍需人工验收，不能用 CI 编译通过代替。
- macOS 包未签名未公证（见 §1.1 的 Gatekeeper 处理方式）。
- 卸载：删除应用本体 + 删除 §3 数据目录即完全清除。
- **审查发现已整改完毕**：2026-12-14 的全量审查 43 项发现已按 FIX-01~FIX-05 全部分批修复并配套回归（清单与逐项状态见 [`错误与优化建议.md`](错误与优化建议.md)，批次记录见 [`PROJECT_PLAN.md`](PROJECT_PLAN.md) §7）；整改期间新发现的门禁 PATH 顺序（F-44）与跨线程数据库连接（F-45）也已修复。
- **B02 分类能力边界**：类别建议只是「挂到簇代表之下」，不创建类别节点、不保证符合教学逻辑；没有分类准确率评估（缺人工分类金标准），也没有 UI 审核入口（当前经服务层 API 使用）。
- **B06 复习能力边界**：只做记忆调度，不判断理解能力；未做复习效果评估（无真实遗忘曲线数据）；候选点必须先确认才能复习；日期粒度为「天」；未接入复习页界面。
- **B05 估时能力边界**：没有真实学习时长金标准，**未做估时准确率评估**；特征只覆盖结构化数据，不理解语义难度；权重是全局默认，尚未按主题/用户自适应；人工覆盖只影响排课，`knowledge_points` 原表不被改写（以有效值为准）。
- **B04 依赖图能力边界**：只把确认或确定性规则关系当学习顺序，自动抽取的 pending 关系不参与排序；相似/对比/应用不表达先后（即使确认也不进图）；没有依赖顺序准确率评估（缺「正确学习顺序」金标准）；环修复只提供逐条排除（不做自动最小反馈集、不自动删边）；跨主题前置未建模；学习计划尚未消费该图（B08 接入）。
- **B03 关系能力边界**：线索词是封闭词表，表达不覆盖就漏检；只处理同一片段内的共现，跨段落关系不产生；`applies_to` 方向可能相反（置信度 0.48 且必须用户确认）；没有关系抽取准确率评估（缺关系三元组金标准），也没有关系图界面。

---

## 5. 路线图

按 `PROJECT_PLAN.md` 批次推进：

- **阶段一**（A05–A13）：网络资料采集、网页解析、中文/英文知识点提取（可追溯证据）、知识树、学习计划生成、每日学习、题库测试、错题统计、双平台集成验收。
- **阶段二**（B00–B12）：知识点去重聚类、知识关系与依赖图（DAG）、SM-2 复习引擎、掌握度模型、自适应计划、**学习状态识别与动态调量**（识别倦怠/学习吃力后自动调整每日任务量并给出知识点简化建议，算法文档见 [`docs/ALGO_ADAPTIVE_PACING_V1.md`](docs/ALGO_ADAPTIVE_PACING_V1.md)）。
- **阶段三**（C00–C10）：多主题、本地文件导入（PDF/TXT/Markdown/DOCX/EPUB）、考试组卷、学习报告导出、备份恢复、正式安装器与发布验收。

> 批次纪律：先完成 FIX-01~FIX-05 整改（§8「不得带着已知严重缺陷推进」），再按 B05→B12、C00→C10 顺序推进（B02–B04 已完成）；每个小批次都要本地全量门禁通过 → push 触发 CI 三车道 → 回填进度与本文件，才允许进入下一批。

---

## 6. 从源码构建

依赖：CMake ≥ 3.21、Ninja、Qt 6.9.3（官方安装器）。

```bash
# macOS 开发构建（自动跑全部测试；R1 风险：必须显式 CMAKE_PREFIX_PATH，脚本已内置）
bash scripts/build.sh

# 发版打包（Release 构建 → 测试门禁 → macdeployqt → DMG）
bash scripts/package_mac.sh

# 完整回归门禁（配置 → 构建 → 0 warning → CTest → 报告）
bash scripts/run_tests.sh
```

- Qt 安装在非默认位置时：`QT_DIR=/path/to/Qt/6.9.3/macos bash scripts/build.sh`
- Windows：`cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH=<Qt/msvc 目录>` 后 `cmake --build build --parallel`。
- 测试报告：`build/test-results/summary.md`、`ctest.xml`；测试层级、触发节奏和覆盖缺口见 [`docs/TEST_AUTOMATION.md`](docs/TEST_AUTOMATION.md)。
- **每次大修改完成后必须跑 `bash scripts/run_tests.sh`**，再由 CI 在 macOS x64 / macOS arm64 / Windows x64 三车道复验；门禁不过不打包、不发版。

---

## 7. 发版流程（维护者）

1. **改版本号两处并保持一致**（不一致会导致应用内更新检查失效——参考少花点儿的历史教训）：
   - `CMakeLists.txt` → `project(KnowledgeFlow VERSION x.y.z)`（DMG 文件名、Bundle 版本均由此单源生成）
   - 本 README → 顶部「当前版本」行与 §2 版本说明
2. 更新 §2「本版本包含什么」与 §4「已知限制」——**只写真实交付内容**。
3. 提交后打 tag：`git tag vX.Y.Z && git push origin main --tags`。**tag 必须与版本号一致**。
4. CI（`.github/workflows/ci.yml`）自动执行：任意分支 push / PR / 手动触发 → 三车道全量门禁（构建 + 0 warning + 全部测试 + 报告上传）→ 打包（macOS DMG / Windows zip）→ tag 时创建 GitHub Release 附资产。
5. 发布后把 CI run id / Release 链接回写 `PROJECT_PLAN.md`（D5 机制）。
6. 发版前本地快速自检：`bash scripts/package_mac.sh`（测试门禁失败会直接终止打包）。
