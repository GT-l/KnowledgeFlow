# KnowledgeFlow 代码审查报告（2026-12-12）

审查依据：`docs/PRODUCT_REQUIREMENTS.md`、`docs/ARCHITECTURE.md`、`docs/ENGINEERING_RULES.md`、`docs/ACCEPTANCE_TESTS.md`、`PROJECT_PLAN.md`（A00–A08 已验收）。
审查对象：`origin/main` 合并后工作树（提交 `32168fc` 起），覆盖 Domain / Application / Infrastructure / Presentation / tests / CMake / CI。
方法：逐条对照文档约束读代码 + 本地真实构建 + 全量 CTest + 针对可疑路径补回归用例。

## 1. 结论

当前实现与 A00–A08 的文档边界基本一致，**但发现 3 个真实缺陷和 4 项工程缺口**；均已在本批次处理，除明确记录的遗留风险外不带病推进。第 3 个缺陷由新门禁首次 CI 在 Windows 车道抓出。

| 级别 | 问题 | 证据 | 处理 |
|---|---|---|---|
| P0 | 把祖先知识点合并进后代会形成父子环 | `KnowledgeRepository::merge()` 无条件把 `source` 的子节点改挂到 `target`；当 `target` 是 `source` 的后代时，`target.parent_id` 被改成自己。新增回归用例合并前失败：`Actual merge(parent, child).code() == 0`，期望 `InvalidArgument` | `KnowledgeService::merge()` 增加目标祖先链遍历：发现 `source` 是 `target` 的祖先即拒绝；已存在环也拒绝。回归用例修复后通过，反方向（后代合并进祖先）不误伤 |
| P1 | 编译告警 2 条，违反「CI 门禁 0 warning」 | `LanguageDetector.cpp:19`：`QChar::unicode()` 是 16 位 `ushort`，与 `0x20000` 比较恒假/恒真，clang 报 2 条 `-Wtautological-constant-out-of-range-compare` | 改为按完整 Unicode 码点判断；`cjkCount()` 正确处理 UTF-16 代理对；新增扩展 B 汉字（`U+20000`）回归用例。同时新脚本把 warning 变成硬门禁 |
| P1 | CI 未覆盖「任何大修改」 | 原 `ci.yml` 只在 `main` push 和 PR 触发，特性分支 push 不跑；无手动触发；测试报告不落盘 | 改为所有分支 push + PR + `workflow_dispatch`，增加 `concurrency` 去重；统一走 `scripts/run_tests.sh`，上传 JUnit/日志；详见 `docs/TEST_AUTOMATION.md` |
| P1 | Windows/MSVC 下 `QStringLiteral()` 空参触发 C4003（每个翻译单元多条） | 新门禁首次 CI run `48954485543`：macOS 双车道 success，Windows `Full regression gate` 失败，日志显示 `src/Domain/AppError.h(72): warning C4003: not enough arguments for function-like macro invocation 'QStringLiteral'`。clang 不报，属隐藏的平台差异 | `AppError::userMessage()` 的 `LlmUnavailable` 分支改用 `QString()`，语义仍是空的用户提示；重建后重跑全量门禁 |
| P1 | README 与代码状态严重脱节 | 主页仍写「v0.2.0 仅 A05 采集管线，A06/A07/A08 未实现」，但仓库已有解析、NLP、知识树真实实现和 8 个测试套件 | 重写主页：如实列出已交付/未交付、测试门禁、运行方式、已知限制 |
| P2 | 文档层写「端到端测试」但阶段一尚未具备完整闭环 | `ACCEPTANCE_TESTS.md` §1 要求从主题到学习/测试/复习的 E2E；代码里 A09–A12 未实现（首页为诚实占位页） | 在测试文档中把 E2E 标为 **阶段一集成验收（A13）待办**，不以单元/集成测试冒充 E2E；不写虚假通过 |
| P3 | `main.cpp` 用函数内 `static Database` | `src/Presentation/main.cpp:28`：数据库对象生命周期跨过 `QApplication` 析构；当前未观察到故障，但不符合「静态全局对象不承担复杂生命周期」的规范倾向 | 记录为观察项，本批次不改（无证据表明故障，避免在 QA 批次引入无关变更） |

## 2. 修复验证链

1. 先写失败用例：`kf_knowledge::mergeIntoDescendantRejected` 修复前实测失败（见上表证据）。
2. 修改 `KnowledgeService::merge()` 后重跑：`kf_knowledge` 16/16 通过（原 15 用例 + 新用例）。
3. `LanguageDetector` 修复后重建：生产代码 0 warning；补测试时引入的 Qt 6 弃用告警也已改为 `char32_t` 重载消除。
4. 全量门禁：`bash scripts/run_tests.sh` → 8/8 套件、98 项 Qt Test 用例通过、0 warning，报告落盘 `build/test-results/`。
5. 新门禁首次 CI（run `48954485543`）在 Windows 车道抓出隐藏的 C4003 告警并正确阻断打包；修复 `AppError.h` 后 CI run `48955020537` 三车道全 success，作为「0-warning 门禁有效」的实证。

## 3. 未修改的既有风险（沿用项目文档）

- Windows 真机 UI（DPI / 文件对话框 / 退出清理）仍按 D1 归 A13 人工验收；CI 双平台编译与 CTest 不能替代。
- macOS 包 ad-hoc 签名、未公证；Gatekeeper 处理见 README。
- 规则式 HTML 解析与自研分词在冷门领域的边界精度有限，属已记录的算法边界，不是本批次缺陷。
