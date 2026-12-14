# B04 知识依赖图与 DAG

> 本批目标：把 B03 抽出来的「关系候选」变成**可用于学习顺序的严格依赖图**，
> 并且把「为什么这条边能进图」「为什么排不出顺序」讲清楚。
>
> 算法标识：`b04-dependency-dag` / `b04-dependency-v1`
>
> 核心纪律一句话：**自动抽取的 pending 关系永远不算依赖；相似/对比/应用永远不进 DAG。**

---

## 1. 为什么需要这一批

B03 已经能产出六类关系，但关系 ≠ 学习顺序：

| 关系 | 直觉含义 | 能否当学习顺序 |
|---|---|---|
| `prerequisite` 前置 | A 是 B 的基础 | **能**（A 先学） |
| `follow_up` 后续 | A 是 B 的后续 | **能**（B 先学，方向要反过来） |
| `contains` 包含 | A 整体包含 B 细分 | **能但较弱**（先框架后细节），单独标记 |
| `similar` 相似 | A 与 B 讲的是同一件事 | **不能**，把相似当先后会凭空造顺序 |
| `contrast` 对比 | A 与 B 容易混淆 | **不能** |
| `applies_to` 应用 | A 是方法、B 是场景 | **不能**，方法不一定先学 |

所以 B04 做的第一件事不是画图，而是**准入**：只有「用户确认」或「确定性规则且置信度达标」
的关系才允许进入 DAG。

---

## 2. 准入规则（D45）

一条关系要成为依赖边，必须同时满足：

1. 类型属于 `prerequisite` / `follow_up` / `contains`；
2. 审核状态是 `confirmed`，**或** `source_type='rule'` 且 `confidence ≥ ruleConfidenceFloor`（默认 0.60）；
3. 两端知识点都属于该主题且未被归档（`archived`）/合并（`merged`）；
4. 审核状态不是 `rejected`（用户排除过的一律不进）。

不满足的关系不会被静默丢弃，而是进入计数与说明：

| 计数 | 含义 |
|---|---|
| `skippedPending` | 自动抽取但仍 `pending`：等你确认 |
| `skippedLowConfidence` | 规则型但置信度低于下限 |
| `ignoredSimilar` / `ignoredContrast` / `ignoredAppliesTo` | 不表达学习先后，已忽略 |
| `ignoredContains` | 关闭 `includeContains` 后被跳过的包含边 |
| `skippedUnknownNode` | 端点不在本主题节点集内（含端点已归档） |
| `mergedDuplicateEdges` | 同向重复边，保留置信度最高者 |
| `archivedNodeCount` | 已归档知识点数量 |

> 为什么 `contains` 可以免确认：它是**字符串包含**这种可验证的确定性判定
> （`数据库索引原理 ⊃ 数据库索引`），不依赖语言模型猜测；而 `prerequisite`
> 依赖线索词，误判代价更高，所以必须人工确认。

---

## 3. 方向归一

DAG 里的每条边统一为「`from` 先学 → `to` 后学」：

- `prerequisite(A→B)`：A 是 B 的前置 → `A → B`
- `follow_up(A→B)`：B03 语义是「A 是 B 的后续」，即 B 先学 → **`B → A`**
- `contains(A→B)`：A 包含 B → `A → B`（先整体后细分）

原始类型保留在 `DependencyEdge::rawType` 里，界面据此解释方向。

---

## 4. 拓扑排序与分层

- 用 Kahn 算法按入度推进，就绪集合用**最小 id 优先**的优先队列，
  因此同一份数据任意顺序输入都得到同一份顺序（`topologicalOrderAndLevelsAreDeterministic` 用例做了两次构建比对）。
- `level(node) = max(level(前置)) + 1`，源点为 0。分层既用于界面布局（层号 = 列号），
  也用于解释「第几轮该学什么」。
- 有环时 `topologicalOrder` 只包含可排序部分，**不假装排序成功**。

---

## 5. 环检测与冲突解释

环检测分两步：

1. Kahn 跑完后仍有入度 > 0 的节点 → 图里一定存在环；
2. 在这些节点上做带颜色的 DFS，遇到回边即取出「栈上从该节点到当前节点」的环，
   用「以最小 id 起点的旋转」做规范键去重（同一个环只报一次），最多报 `maxCycles`（默认 10）个。

`DependencyCycle` 给出：

- `nodeIds`：环上节点（按环顺序）；
- `edgeRelationIds[i]`：`nodeIds[i] → nodeIds[i+1]` 的那条关系；
- `suggestedRelationId`：**建议排除的边**；
- `explanation`：人类可读，例如
  `循环依赖：环甲 → 环乙 → 环甲（2 条边成环，无法排出学习顺序）；建议排除 环乙 → 环甲（置信度 0.60，确定性规则，未确认）`

**建议排除的优先级**：先挑「未确认的规则边」，再挑置信度最低的。原因是用户确认过的
关系受 B03 保护语义约束，算法不能用一句「我觉得是环」就否定用户决定。

节点状态区分三档（不混为一谈）：

| 状态 | 含义 |
|---|---|
| `onCycle` | 自己在环上 |
| `blockedByCycle` | 自己不在环上，但上游有环，同样排不出来 |
| 正常 | 可排序 |

---

## 6. 孤立节点与多前置

- **孤立节点**：入度 0 且出度 0，即不参与任何已确认依赖。它们**不画进画布**
  （没有边可画，只会把图撑散），由页面文字列出并说明
  「未纳入学习顺序（不等于不需要学）」。
- **多前置节点**：入度 ≥ 2。多路径本身不是错误，但它是学习顺序最容易排错的地方，
  所以显式列出（含前置名称列表），并在说明区提示「顺序敏感，建议人工复核」。

---

## 7. 修复入口

`DependencyService::excludeRelation(relationId, bool *withdrawnFirst)`

- 若该关系是 `confirmed`：先 `RelationService::withdraw`（confirmed → pending，取消确认），
  再 `reject`（→ rejected），并把 `withdrawnFirst=true` 回报给界面显示
  「已取消确认并排除关系 #N」；
- 否则直接 `reject`；
- 已 `rejected` 的关系 `withdraw` 会报 `InvalidArgument`（不允许「排除 → 又变回待审」来回洗状态）；
- 界面按钮「排除建议关系」只在确实存在环时可用，避免误点删关系。

---

## 8. 可视化（`DependencyGraphView`）

- 只做**分层 + 箭头**的只读图：层号决定列（层号小的在左），层内按 id 升序纵向排列；
- 边用三次贝塞尔曲线，箭头指向「后学」节点；`contains` 用虚线、规则入图用灰色，
  用户确认用强调色，方便一眼区分「结构边」和「人工确认的顺序边」；
- 环上节点琥珀色填充，环下游节点琥珀色边框；
- 空图不画白板，直接写清楚「没有任何已确认的前置/后续关系」；
- 布局算法抽成静态函数 `layoutNodes(graph, canvas)`，测试可在无 GUI 情况下断言
  「层号小的在左、同层不重叠、孤立节点不参与布局」，不依赖像素比对。

---

## 9. 验证与已知限制

回归用例（`kf_dependency`，19 项）：

| 用例 | 验证 |
|---|---|
| `confirmedPrerequisiteBecomesEdge` | 确认过的前置入图，方向与层号正确 |
| `pendingAutoRelationIsNotDependency` | pending 自动关系不入图且计入 `skippedPending` |
| `ruleContainsEntersWithoutReview` | 规则型包含免确认入图，方向为整体 → 细分 |
| `lowConfidenceRuleIsSkipped` | 低于置信度下限的规则边被拒 |
| `similarContrastAppliesAreIgnored` | 三类非顺序关系即使确认也不入图 |
| `rejectedRelationIsNotDependency` | 已排除关系不回图 |
| `archivedNodeIsExcluded` | 归档端点排除，边计入 `skippedUnknownNode` |
| `followUpDirectionIsNormalized` | 后续关系方向取反 |
| `topologicalOrderAndLevelsAreDeterministic` | 链式依赖顺序与层号正确、两次构建一致 |
| `cycleIsReportedWithRepairSuggestion` | 环被报出，建议排除的是未确认规则边而非已确认边 |
| `blockedNodesAreDistinguishedFromCycleNodes` | 环下游与环上节点区分 |
| `excludeRelationWithdrawsConfirmationFirst` | 修复先取消确认再排除，并如实回报 |
| `isolatedAndMultiPrerequisiteAreReported` | 孤立与多前置统计正确 |
| `emptySubjectHasHonestNote` | 空主题给「还没有知识点」而不是假装成功 |
| `layoutPutsLevelsInColumnsWithoutOverlap` | 分层布局不重叠、孤立不入画布 |
| `pageListsTopologicalOrder` | 页面列出顺序与层号；无环时禁用排除按钮 |
| `pageShowsCycleAndRepairsIt` | 页面显示环解释，点一次修复后环消失 |
| `missingSubjectReturnsNotFound` | 主题不存在返回 `NotFound` |
| `nullOutputIsRejected` | 空输出与非法 id 返回 `InvalidArgument` |

已知限制（诚实声明）：

1. **没有依赖图准确率评估**：缺「正确学习顺序」的人工标注，任何 P/R 都是自造口径；
2. 依赖关系本身受 B03 线索词表限制，漏检会直接表现为「孤立节点」或「不存在该边」；
3. 只有 3 类关系参与排序，`applies_to` 这类「方法—场景」关系不会影响顺序；
4. 环的修复只提供「排除一条边」，不做自动最小反馈集（feedback arc set）求解——
   自动删边风险太高，且用户需要知道删了什么；
5. 图规模按知识点量级设计（每主题几十到上百节点），未做上千节点的性能优化；
6. 学习计划尚未使用这张图（B08 自适应计划 V2 才接前置约束）。
