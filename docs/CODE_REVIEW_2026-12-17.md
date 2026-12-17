# 代码评审报告 · 2026-12-17

> 审查对象：`GT-l/KnowledgeFlow`（本地 `KnowledgeFlow_Project_Docs`）
> 拉取基线：`85481e0` → 最新 `661a70d`（tag v0.0.8），离线快进合并成功
> 执行方式：代码评审·变更检查·报告生成 专家三段式流水线
> 结论：**全部流程走通并输出结果**；发现并修复 1 处布局硬缺陷 + 2 处样式不一致；无安全/平台反模式真阳性。

---

## 一、结论摘要（结论在前）

| 审查项 | 结论 | 证据 |
|---|---|---|
| 拉取最新代码 | 完成 | `origin/main` 从 `85481e0` 前进 22 个提交到 `661a70d`；fetch 首轮遇代理 502，重试成功后离线 `git merge --ff-only` 合入 |
| 所有流程可走通并输出 | **通过** | 完整门禁 `run_tests.sh`：`0 warning` + **54/54 套件通过** + 757 项用例；修复后复跑仍 54/54 |
| 布局异常 | **发现 1 处，已修复** | 960×600 最小窗口下侧栏第 16 项「设置」被裁剪不可达；offscreen 实渲染实测确认；加 QScrollArea 后复测 PASS |
| 样式异常 | **发现 2 处，已修复** | 主按钮缺 `:pressed` 态（浅底白字）+ `:disabled` 规则漏 3 个按钮；已补全三态一致 |
| 功能冗余 | 无需删除 | 逐项核对：「网络采集页保留为高级工具」「一步式发现为主路径」均为 D96/D97/D98 明确设计决策，非冗余；未误删任何功能 |
| 安全/日志/性能/平台反模式 | 无真阳性 | 规则扫描 9 条 P2 全部为误报（`\r\n` 是 HTTP 协议头/文本规范化标准写法），逐条核对源码排除 |

---

## 二、阶段1 · 信息采集与调用图谱

### 2.1 项目结构
- C++17 / Qt 6 Widgets / CMake / SQLite，v0.0.8，macOS(arm64/x64) + Windows x64。
- 分层：`Domain`(37) / `Application`(80) / `Infrastructure`(154) / `Presentation`(43) / `tests`(56)。
- CMake 注册 **54 个测试目标**（`add_test`），覆盖 A00–E11 全批次。

### 2.2 核心变更区间调用关系（v0.0.6–v0.0.8 UX 链路）
```
HomePage::onGenerateClicked
  → TopicUnderstandingService（领域识别）
  → QueryPlanner（关键词计划）
  → DiscoveryRuntime → KnowledgeDiscoveryJob（后台多来源发现）
  → KnowledgeTreeBuilder（建树）→ KnowledgeCandidateExtractor → confirm()（自动收录）
  → 结果卡 homeGoPlanButton → PlanPage::generateForSubject(subjectId)  ← v0.0.8 打通的断点
```
- 变更影响面：`MainWindow.cpp`（导航装配）、`Theme.cpp`（全局 QSS）、`HomePage`/`PlanPage`（一步式闭环）、`CMakeLists.txt`/`README.md`（版本与门禁）。

> **降级说明**：`code-review-graph` 技能仅支持 `.py/.js/.ts`，对 C++ 不适用；调用关系由人工按源码梳理，置信度标记为「需人工确认」的部分已在上图明确为源码可追溯的静态调用，非运行时动态推断。

---

## 三、阶段2 · 差异分析与质量扫描

### 3.1 扫描执行
- 输入：`git diff 85481e0..661a70d`（102 文件，+15719/-253）。
- `code-review-report` wrapper 存在双重读取 bug（`--diff` 返回 need_input，`--input` 把文本当文件名），按其内部实现 `scripts/main.py --input full.diff --format markdown --filter P2` 正常产出报告（技能自检 12/12 通过）。

### 3.2 结果：9 条 P2，全部误报
| 规则 | 命中位置 | 判定 | 依据 |
|---|---|---|---|
| PLAT-002 平台换行符 | `SearchFusion.cpp:272` | 误报 | 真实代码 `text.replace("\r\n","\n")` 是把 CRLF 规范化为 LF，跨平台正确做法 |
| PLAT-002 | `test_discovery_llm.cpp:119/146/195/196/197` | 误报 | HTTP/1.1 协议头强制 `\r\n`（`indexOf("\r\n\r\n")`、状态行拼接），非平台依赖 |
| 其余 3 条同类 | 同上文件 | 误报 | 同上 |

- **P0 严重：0；P1 警告：0**。无硬编码密码、无不安全日志、无循环内 `range(len)` 类反模式。

### 3.3 布局 / 样式人工审查
1. **布局硬缺陷（确认）**：`MainWindow::makeSidebar` 用 `QVBoxLayout` 直接承载 16 导航项 + 6 分组标题 + 品牌区，窗口 `setMinimumSize(960,600)`。估算内容最小高度 ≈ 828px > 600px。
   - **实渲染证据**（复刻布局 QSS 约束，offscreen 960×600）：sidebar 高 544px，第 16 项 bottom=560 > 544，`HIDDEN_NAV_COUNT=1`。
   - 真实 `MainWindow` 修复前行为：无滚动容器，底部项被永久裁剪。
2. **样式不一致（确认）**：`Theme.cpp` 主按钮 7 个 id 中，`hover`/基础态齐全，但：
   - `:pressed` 完全缺失 → 按下套用通用 `#CDD8FA` 浅底 + 白字，对比度不足；
   - `:disabled` 只列 4 个，漏 `discStartButton`/`discAnalyzeButton`/`planGenerateButton` → 这 3 个按钮禁用态显示为普通灰，与主按钮体系不一致。

### 3.4 功能冗余评估
- 逐项核对 v0.0.6/0.0.7/0.0.8 决策（PROJECT_PLAN D96–D98）：
  - 「网络采集页降级为高级工具、保留 E04/E08/E10 + E11-J 手动干预」——D97 明确决策，服务需要精细控制的高级用户，**非冗余**；
  - 「首页一步式发现」为主路径，与高级页是主/次入口关系，非重复实现；
  - 16 个导航项与 PageId 一一对应，无死页面（README 全部列为实现）。
- 结论：**无需删除任何功能**。

---

## 四、阶段3 · 校验与交付（运行时实测）

> 项目为本地桌面应用，README/FIX 明确「无服务端、同步仅有协议设计」，无 REST 端点可测，`cli-command-tester` 对业务 API 不适用。按专家规则不空转：以「门禁实测 + offscreen 真实窗口命中测试 + 工具链自检」作为等价运行时校验，并如实标注。

### 4.1 全量门禁（每一步都走通并输出结果）
```
bash scripts/run_tests.sh   # BUILD_DIR=build-review, 干净目录
```
- 修复前：配置 → 编译(368 targets) → 0-warning → CTest **54/54 Passed**，Total 61.04s。
- 修复后（增量）：0-warning → **100% tests passed out of 54**，`[gate] PASS`，GATE2_EXIT=0。

### 4.2 布局修复有效性（真实 MainWindow offscreen 命中测试）
```
win.height=600 navButtons=16 sidebarScroll=true
scrollbarVisible=true range=0..158
（滚动到底部）last=设置 vp=0..504 btn=464..490 fullyVisible=1 hitWidget=QPushButton clickable=1
RESULT=PASS
```
- 结论：960×600 最小窗口下 16 项全部可达，「设置」滚动后完全可见且可点击。

### 4.3 命令行速测工具链
- `cli-command-tester` 自检 8/8 通过（wrapper 8/8、内部实现 8/8），工具链可用；因无业务 HTTP 端点，未对真实接口发请求（标注：不适用）。

---

## 五、修改清单

| 文件 | 改动 | 性质 |
|---|---|---|
| `src/Presentation/MainWindow.cpp` | 新增 `QFrame`/`QScrollArea` include；用无边框 `QScrollArea(sidebarScroll)` 包裹侧栏，垂直滚动按需、水平关闭、`widgetResizable=true` | 布局缺陷修复（+14 行） |
| `src/Presentation/Theme.cpp` | 为主按钮 7 id 补 `:pressed`（#25399E）态；`:disabled` 规则补 3 个遗漏按钮 | 样式一致性修复（+8/-1 行） |

- 合计：`2 files changed, 22 insertions(+), 2 deletions(-)`。
- 未触碰数据库 schema、接口、服务逻辑、任何测试断言。

---

## 六、待确认项 / 遗留

1. **发版**：本次为源码修复，尚未提交/打 tag/发版（按项目纪律 `PROJECT_PLAN` 当前批次需用户明确同意后才推进）。是否提交并作为 v0.0.9 补丁发版，请用户决定。
2. **截图复核**：v0.0.8 审查文档记录了四页截图核对；本次修复在 offscreen 下验证可达性，建议用户在真机 960×600 手动确认侧栏滚动手感（offscreen 无真实 DPI/滚动条样式）。
3. **技能工具链缺陷**：两个内置技能 wrapper 与内部实现参数契约不一致（`code-review-report`、`cli-command-tester`），本次通过直接调用内部实现绕过；建议后续维护技能时修复 wrapper。
4. **P2 误报**：`PLAT-002` 规则对 `\r\n` 的 HTTP 用法误报，建议为该规则加「HTTP 协议/文本规范化上下文」白名单以降低噪声。

---

*本报告由 AI 依据真实门禁输出、git diff 与 offscreen 实测生成；所有数字均可回溯到原文或命令输出。*
