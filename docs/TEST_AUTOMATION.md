# KnowledgeFlow 自动化测试与质量门禁规范

> 适用范围：A00–A08 已实现功能；A09–A12 尚未实现，相关验收项标为「待实现」，不得以占位页冒充通过。
> 唯一门禁入口：`scripts/run_tests.sh`。CI 与本地执行同一脚本，避免「本地绿、CI 红」。
> 验收计划与缺口登记：`docs/FINAL_ACCEPTANCE_TEST_PLAN.md`；用例库：`docs/FINAL_ACCEPTANCE_TEST_CASES.md`。本文件只写执行事实与套件口径。

## 1. 测试分层

| 层 | 覆盖对象 | 现有实现 | 执行方式 |
|---|---|---|---|
| L1 单元 | 纯算法、领域规则、输入校验 | 分词 / 停用词 / 语言识别 / TF-IDF / TextRank / 混合抽取 / 置信度计算（`kf_nlp`）、主题规则（`kf_subjects`）、基础错误与路径（`kf_smoke`） | CTest + Qt Test |
| L2 集成 | Repository + SQLite + 迁移 + 本地 fixture 网络 | 数据库迁移 v1→v3、外键、事务、重启持久化（`kf_database`）；HTTP 200/403/404/429/500、超时/取消/重试上限/去重（`kf_acquisition`，本地 `QTcpServer`，**不访问外网**）；解析状态与段落（`kf_parsing`）；候选落库/证据/用户结果保护（`kf_nlp`、`kf_knowledge`） | CTest + 临时隔离数据库 |
| L3 UI | 页面导航、真实数据绑定、表单与按钮行为 | 主窗口导航和占位页诚实性（`kf_ui`）、主题页面（`kf_subjects`）、知识树确认与状态展示（`kf_knowledge`） | Qt Test 驱动真实 Widget |
| L4 端到端 | 主题 → 采集 → 解析 → 提取 → 确认 → 计划 → 学习 → 测试 → 复习 | **当前不具备完整条件**：A09–A12 未实现。见 §5 遗留 | A13 阶段集成验收补建 |
| G 门禁 | 配置、编译告警、全量回归、报告 | `scripts/run_tests.sh`：CMake configure → build → **0 warning 硬门禁** → CTest → JUnit/日志落盘 | 每次 push / PR / 手动 |

约束：测试用 `QTemporaryDir` 隔离数据库；网络测试一律用本地 fixture；禁止依赖真实外网、真实用户目录或执行顺序耦合。

## 2. 现有套件（本地实测 2026-12-12）

| CTest 名 | 目标 | QTest 输出项数（含 init/cleanup） | 主要验收映射 |
|---|---|---:|---|
| `kf_smoke` | `kf_tests` | 9 | A01 基础错误 / 路径 / 配置 |
| `kf_database` | `kf_db_tests` | 13 | A02 迁移、外键、事务、级联、重启 |
| `kf_ui` | `kf_ui_tests` | 7 | A03 导航、空状态、占位页诚实性 |
| `kf_subjects` | `kf_subject_tests` | 11 | A04 主题 CRUD、重名、删除影响统计 |
| `kf_acquisition` | `kf_acquisition_tests` | 11 | A05 HTTP 状态、超时、取消、重试、去重 |
| `kf_parsing` | `kf_parsing_tests` | 11 | A06 正文抽取、清洗、哈希、去重 |
| `kf_nlp` | `kf_nlp_tests` | 20 | A07 分词、停用词、可重复抽取、证据与置信度、代理对汉字 |
| `kf_knowledge` | `kf_knowledge_tests` | 16 | A08 确认/编辑/合并/归档、父子与环检测、排序、证据 |
| **合计** | **8 套件** | **98** | **8/8 passed，0 failed，0 warning** |

说明：上表按 Qt Test `Totals:` 原始口径统计；`PROJECT_PLAN.md` 中「83」为当时按业务用例人工计数，口径不同，不代表回归。

## 3. 怎么跑

```bash
# 本地（macOS）
bash scripts/run_tests.sh

# 指定 Qt / 构建目录（BUILD_DIR 必须在仓库根目录下）
QT_DIR=/path/to/Qt/6.9.3/macos BUILD_DIR=build-release bash scripts/run_tests.sh

# 只看结果
cat build/test-results/summary.md
```

脚本行为：

1. 校验 `BUILD_DIR` 位于仓库根目录下，仓库外目录直接拒绝（G-ENG-04 契约）；用显式 `CMAKE_PREFIX_PATH` 配置，规避 R1「双 Qt 版本共存」风险。
2. 构建输出到日志；出现任何 `warning:` / `warning Cxxxx:` 立即失败（对应 `ENGINEERING_RULES.md` §1）。
3. `ctest --output-junit` 生成机器可读报告，失败时打印完整输出。
4. 报告落在 `BUILD_DIR/test-results/`：`summary.md`、`build.log`、`ctest.log`、`ctest.xml`、`warnings.txt`。

## 4. 触发节奏（强制）

- **每次 push（任意分支）**：CI 运行全量门禁，不通过不得合入。
- **每个 PR**：CI 运行全量门禁，结果与 push 一致。
- **每次大修改完成后**：先在局部跑 `bash scripts/run_tests.sh`，再 push 让 CI 在 macOS Intel(x64) / macOS arm64 / Windows(x64) 三车道复验；**未完成不得宣称完成**。
- **打 `v*` tag 发版**：门禁必须全绿，才允许 release job 产出资产。
- **手动触发**：Actions 页面 `workflow_dispatch`，用于修完 runner/环境问题后补证据。

失败处理：修复 → 全量重跑（不是只跑失败套件）→ 在 `PROJECT_PLAN.md` 记录原因/影响/验证结果。禁止用 `--rerun-failed` 或跳过门禁掩盖问题。

CI 报告上传为 `test-results-<os>-<arch>` artifact，保留可追溯证据。macOS arm64 车道因 D30 为不阻断车道；Intel x64 与 Windows x64 是阻断门禁。

## 5. 覆盖缺口与不做的事

缺口登记的唯一版本在 `docs/FINAL_ACCEPTANCE_TEST_PLAN.md` §9（G-ENG / G-FUN / G-COV / G-PLT），本文件不再维护第二份清单。要点：A09–A12 未实现导致 10 条 E2E 中 9 条待实现、1 条 N/A；Windows 真机 UI 按 D1 归 A13；覆盖率与静态分析未接入；外网真实站点只做人工冒烟，不进 CI。

## 6. 门禁与批次纪律的关系

`PROJECT_PLAN.md` §6 定义批次状态；只有「构建成功 + 全量门禁通过 + 无未解释新增告警 + 文档更新」才允许标记验收通过。本规范是 §6 的执行细则，任何批次（包括纯文档/流程改动）完成后都要至少跑一次 §3 的脚本，并把结果写回项目计划。

## 7. 2026-12-12 执行记录

- 基线：`32168fc`（A08 验收通过后）+ 本轮 QA 改动。
- 发现并修复：祖先合并进后代形成父子环（P0）；`LanguageDetector` 16 位码点与 `0x20000` 比较的恒假判断（P1，2 条编译告警）。
- 验证：修复前 `kf_knowledge::mergeIntoDescendantRejected` 实测失败；修复后 `bash scripts/run_tests.sh` → 8/8 套件、98 项 Qt Test 用例全过、0 warning。
- 门禁首次实战：CI run `48954485543` 的 macOS Intel/arm64 车道 success，Windows 车道在 0-warning 步骤失败——`AppError.h:72` 的 `QStringLiteral()` 空参在 MSVC 下触发 C4003（clang 不报）。修复为 `QString()` 后重跑。
- 最终 CI：run `48955020537` **三车道全 success**（macOS Intel x64 / macOS arm64 / Windows x64），JUnit/日志上传为 `test-results-*` artifact。
- 报告：`build/test-results/`（本地）；CI 结果以 Actions run 为准，不把本地结果冒充跨平台结果。
