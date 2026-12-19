# E12-B 当前问题清单（未修复，待决策）

> 状态基线：`main` @ `2bcaa57`（已推送 GitHub），工作区干净，本轮未再改业务代码。
> 数据来源：`docs/E12_B_EVAL_REPORT.md`（降级模式实测，非手写）、`resources/eval/baseline_*.json`、`resources/eval/actual_*_degraded.json`。

## 1. 验收结论：降级模式四项主题全部未达标

| 主题 | 基准 / 生成 / 匹配节点 | R 召回（阈值） | P 精确（阈值） | C 分类（阈值） | H 父子（阈值） | E 证据（阈值） | 结果 |
|---|---|---|---|---|---|---|---|
| cpp | 96 / 48 / 35 | 0.3646（0.75） | 0.7292（0.70） | 0.4000（0.80） | 0.4242（0.70） | 1.0000（0.80） | 未通过 |
| python | 72 / 48 / 23 | 0.3194（0.70） | 0.4792（0.70） | 0.2174（0.75） | 0.2632（0.65） | 1.0000（0.80） | 未通过 |
| machine-learning | 78 / 48 / 24 | 0.3077（0.70） | 0.5581（0.65） | 0.4583（0.75） | 0.4583（0.65） | 1.0000（0.80） | 未通过 |
| signal-processing（域外） | 54 / 12 / 0 | 0.0000（0.60） | 0.0000（0.65） | 0.0000（0.65） | 0.0000（0.60） | 1.0000（0.75） | 未通过 |

- `pack_hit` 均为 `False`，`legacy_fallback` 均为 `0`（但见问题 2.F：`pack_hit` 为硬编码值，断言无实际验证力）。
- **AI 模式尚未实测**：当前环境未配置 LLM（无 `KF_LLM_ENABLED` / API Key / `llm.json`），只有降级模式数字；AI 阈值（如 cpp R≥0.85）无法给出实测结论。

## 2. 根因定位（代码级）

### A. 导出树缺少模块（分类）节点
- 位置：`src/Infrastructure/CurriculumRepository.cpp:370` `exportForEvaluation()`。
- 现象：只把课时导出为节点，一级分类节点（cpp 12 个、python 12 个、ML 10 个、信号 7 个）完全没有导出。
- 影响：基准树中的分类节点永远无法匹配，直接压低 R / C / H。基准节点数包含分类节点（96 = 12 + 84，72 = 12 + 60，78 = 10 + 68，54 = 7 + 47）。

### B. 导出节点的 `parent_id` 语义与评分器不一致
- 位置：同上，`node.insert("parent_id", QJsonValue(category))`。
- 现象：写入的是分类名称字符串，而 `scripts/eval_curriculum.py` 的父子准确率按节点 `id` 查父节点，查不到才退化成按名称匹配。
- 影响：父节点匹配逻辑依赖名称巧合，结构关系无法被严格验证。

### C. 测试种子粒度错误 + 规划器 48 条截断
- 位置：`src/tests/test_e12b_curriculum.cpp:167-173` 为每个关键词生成一条 `category|keyword` 种子；`src/Application/CurriculumPlanner.cpp:133` `moduleTitles = seedTexts.mid(0, 48);`。
- 现象：每个种子只含 1 个课时，且超过 48 条的种子被截断；cpp/python/ML 生成树均恰好 48 节点，远少于基准的 84 / 60 / 68 个叶子。
- 附加问题：同一分类被拆成多条同名模块反复插入，模块与课时层级被摊平，是 C 只有 0.22–0.46 的直接原因之一。

### D. pack 种子混入大量别名，制造冗余课时
- 位置：`scripts/expand_packs.py:106-118` `align_with_baselines()`。
- 现象：把每个基准节点的 `name` + 全部 `aliases` 都塞进 `keywords`（上限 16 条），别名被规划器当成独立课时标题。
- 影响：生成节点远多于基准概念（对比 "仅用节点名" 的模拟：cpp 生成 96 条时 P=1.0；现 pack 关键词生成 129 条时 P≈0.744；python 118 条时 P≈0.610 已低于 0.70；ML 92 条时 P≈0.848）。**这是 P 偏低、python 即使修完结构也仍不达标的主因。**

### E. 旧维度与对齐维度重叠，额外模块拉低精确率
- 数据：`resources/discovery/domain_profiles.json` 中 cpp 16 个维度（基准 12 类，多 4 个：模板与泛型、标准模板库、并发编程、现代 C++ 与对齐维度重复），python 18 个（多 6 个），ML 12 个（多 2 个）。
- 影响：即使关键词干净，额外模块节点也会增加分母、降低 P；同时造成分类体系重复。

### F. `pack_hit` 硬编码，域外约束无实际校验力
- 位置：`src/Infrastructure/CurriculumRepository.cpp:427` `out->insert("pack_hit", false);`。
- 现象：没有真实判定"该主题是否命中 pack"，`eval_curriculum.py:121` 的 `if pack_hit and topic == signal-processing: passed=False` 目前形同虚设。

### G. 域外主题（signal-processing）降级模式无领域知识来源
- 现象：域外主题只能用 `generic` 12 个通用维度框架（且无 keywords，只有维度描述），生成的 12 个节点与基准 54 个节点无一匹配。
- 性质：这不是调参问题；降级模式没有 LLM、没有真实搜索/证据链，无法从"信号处理"这个主题凭空得到"傅里叶、采样、滤波"等领域术语。按计划**禁止**把信号处理硬编码进算法或 pack，因此只能通过 AI 模式或真实证据链解决。

## 3. 未完成 / 缺失的验证项

1. **基准树尚未经确认冻结**：4 棵树（96 / 72 / 78 / 54）已生成并提交，但计划要求"提交用户确认后冻结"，目前仍按未确认状态使用。
2. **AI 模式未运行**：无 LLM 凭据，所有数字均为降级模式。
3. **pack 专项测试缺失**（计划验收清单）：
   - 删掉 cpp pack 的 STL 种子后由证据/LLM 补回 —— 未见测试；
   - 给 pack 注入错误父级后 Validator 报告 —— 未见测试；
   - 域外主题 `pack_hit=0` 真实断言 —— 当前由硬编码保证，非真实校验。
4. **`content_origin` 空值率全表扫描断言**未见独立测试。
5. **全量门禁未跑完**：E12-B 三个测试套件（curriculum / query_planner / perf）此前在 K: 盘映射下单独通过，但全量 `ctest` 与 0 warning 门禁未在本批收尾时完整执行。
6. **性能预算数字未实测**：`test_e12b_perf` 存在，但计划中的 150 主题 / 5 万课时夹具、首页 ≤200ms p95 等指标未见实测报告。
7. **E12-H 闭环集成测试、E12-F/I 真实服务**属于后续批次硬约束，本批未触及，尚待后续批次落实。

## 4. 构建与流程环境问题

1. **中文路径导致 moc 失败**：项目路径含中文（`WorkBuddy/开干吧`），全新 build 目录在 Automatic MOC 阶段报 `Cannot create .../moc_*.cpp: No such file or directory`；当前通过 `subst K:` 映射到 ASCII 盘符后编译正常，复现须沿用或先修复路径映射。
2. **`domain_profiles.json` 由脚本追加生成**：现有 `align_with_baselines` 会重复追加（按维度名存在才跳过），且旧维度未归并，导致维度数量膨胀与重复语义（见 2.D / 2.E）。

## 5. 建议的处理顺序（仅建议，本轮不执行）

1. 修 `exportForEvaluation`：补模块节点、`parent_id` 改为模块节点 id、`pack_hit` 改为真实判定。
2. 修测试种子构造 + `CurriculumPlanner` 截断：按 `模块|概念列表` 聚合成组，去掉对总数的硬截断。
3. 清理三个对齐 pack：旧维度归并到统一分类、`keywords` 只保留概念名（去掉别名），重跑降级评分。
4. 配置 LLM 凭据后补跑 AI 模式，并补 pack 专项测试与全量门禁。
5. 域外 signal-processing 按计划用 gap 清单驱动补缺，需 AI/证据链支持，禁止硬编码。
