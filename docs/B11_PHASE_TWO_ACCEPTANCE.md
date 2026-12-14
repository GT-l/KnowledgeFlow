# B11 阶段二集成与验收

- 套件：`kf_integration_phase2`（7 项）
- 覆盖：B01 去重 → B02 分类 → B03 关系 → B04 依赖图 → B05 估时 → B06 复习 → B09 组卷/作答
  → B07 掌握度 → A09+B08 计划/重排 → B10 分析，全部在**同一个真实 SQLite 库**上串联执行
- schema：v13（本批**无迁移**，只验证既有迁移路径在阶段二数据下仍可用）

## 1. 为什么需要整阶段集成测试

各批单元套件证明了「单个算法在自己的输入上正确」，但没有证明：
- 上一步的输出是不是下一步真正消费的输入（例如：关系必须 confirmed 才能进 DAG）；
- 阶段二新增的 10 张表在删除主题时会不会留下孤儿；
- 两个主题并行跑阶段二能力时会不会串数据；
- 关库重开之后，掌握度/复习/试卷/重排历史是否仍然一致。

这四件事任何一件出错，用户在真实使用中就会看到「结论互相矛盾」。B11 只验这些。

## 2. 用例清单

| 用例 | 验什么 | 关键断言 |
|---|---|---|
| `fullPhaseTwoPipelineRunsEndToEnd` | 全链路可跑通且前后衔接 | 去重只产出 `suggested`；自动关系只 `pending`；确认的前置进图且拓扑序「前置在前」；估时条数 = 已确认知识点数；复习登记数 = 知识点数且首次间隔 ≥1 天；组卷题量 = 请求题量、答案由服务端判对；3 轮全对后掌握度 `uncertainCount = 0` 且均分 > 0.6；重排预览与应用的新增/移除计数一致且留下 revision；分析页复习 `stateCount` 与库内一致、`totalAttempts ≥ 18`、未完成任务时 `totalCompletedTasks = 0` |
| `auditIsCleanAfterPipeline` | 数据质量审计 | `schemaVersion = 13`、所有 orphan 计数为 0、无重名；且审计**确实看到**阶段二表（关系 ≥1、估时 = 6、复习状态 = 6、试卷 ≥1、重排历史 ≥1） |
| `cascadeDeleteClearsPhaseTwoTables` | 删除主题的级联完整性 | 11 张阶段二相关表在删除前有数据、删除后全部归零；无 subject_id 列的关系/证据/复习流水经 `knowledge_points` 关联计数（不硬套通用 helper） |
| `subjectsAreIsolatedAcrossPhaseTwo` | 多主题隔离 | A 主题估时/复习/依赖/掌握度落库后，B 主题对应表仍为 0（关系表经知识点关联校验） |
| `reopeningDatabaseKeepsPhaseTwoState` | 重开一致性 | 关库重开后 schema 仍 13、关系/复习/估时行数不变、掌握度逐条 id 与 uncertain 一致、试卷可按 sessionId 原样回看、分析结果仍等于知识点数 |

## 3. 验收结论

| 项 | 结果 | 证据 |
|---|---|---|
| 全链路可运行 | ✅ | 本地 `kf_integration_phase2` 7/7，全量门禁 25/25、0 warning |
| 数据一致性（级联/孤儿） | ✅ | 审计 orphan 全 0；删除主题后 11 张表归零 |
| 多主题隔离 | ✅ | 跨主题计数为 0 |
| 重启后一致 | ✅ | 关库重开后行数、掌握度、试卷一致 |
| 迁移路径 | ✅（沿用 kf_database） | v1→v13、v4→v13 降级重放用例仍在 `kf_database` |
| 真实用户数据 | ❌ 未验证 | 测试数据为构造语料，不是真实采集结果 |
| 真机双平台 UI | ❌ 未验证 | 属 L5，C10 前人工验收 |
| 性能基线 | ❌ 未建立 | 属 C09 |

## 4. 本批发现并修正的问题（都是测试自身，不是产品缺陷，如实记录）

1. `resources` 有 `(subject_id, url)` 唯一索引：同一主题插入多份 fixture 资料必须给不同 URL，
   否则 `exec` 失败。测试已按 `knowledgeId` 生成 URL。
2. `KnowledgeRepository::confirm` 只接受 `candidate → confirmed`：人工创建的知识点本身就是
   `confirmed`，重复确认返回 `NotFound`（保护语义）。集成测试改为**状态核对**，
   不再重复调用 confirm。
3. `knowledge_relations` / `relation_evidence` / `review_records` **没有 subject_id 列**，
   级联与隔离断言必须经 `knowledge_points` 关联，否则查询直接失败（返回 -1 会掩盖成「0 行」）。

> 第 3 条是典型的「测试写错会被当成产品通过」——如果当初写成 `>= 0`，这三张表的级联缺陷就永远测不出来。
> 这与 FIX-05 的「恒真断言」教训同源，记录在此防止复现。

## 5. 进入 B12 的条件

- 本地全量门禁 25/25、0 warning：**已满足**
- 阶段二缺口清单已登记（真实数据/真机/性能三项，均归后续批次）：**已登记**
- CI 三车道结果：待本批 push 后回填
