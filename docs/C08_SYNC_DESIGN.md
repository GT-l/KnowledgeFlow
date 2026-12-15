# C08 同步扩展设计 · 交付说明

> 批次：C08（阶段三第九批）。依赖 C00（主题隔离）、C07（备份恢复）。
> 门禁：本地 **35/35 套件、0 warning、521 项用例**（513 → 521，新增 `kf_sync` 10 项）；无 schema 变更、无网络、无服务端。

## 0. 边界声明（批次提示词硬性要求）

**本批次只做设计，不开发服务端，不接入任何云服务，不引入云服务成本。** 是否实现服务端需用户**单独确认**。交付的是：协议模型、纯计算冲突解析、离线队列协议、单元测试与设计文档。未来实现同步功能时可直接复用这些已验证的协议代码。

## 1. 设计目标与原则

- **本地优先**：离线时全部功能可用；同步是可选增强，失败不影响本地学习。
- **确定性**：同输入必得同输出；版本不用墙钟，用 Lamport 逻辑时钟（counter + deviceId）。
- **不猜、不静默覆盖**：冲突保留三方值交用户裁决；缺基线不做三方合并。
- **用户数据优先**：用户确认的字段与算法建议字段分开，算法字段可被覆盖但留痕。

## 2. 同步模型（`Domain/Sync.h`）

| 概念 | 设计 |
|---|---|
| 同步实体 | subject / knowledge_point / study_plan / daily_task / question / review_state（只列可合并的用户数据；resources 大正文不走字段级同步） |
| 变更日志 | `SyncChange{id, deviceId, counter, entity, entityId, op, fields}`；id = deviceId + counter 全局唯一 |
| 版本向量 | `VersionVector` = deviceId → 已见最大 counter；`dominates()` 判断是否完全领先，用于「是否需要同步」 |
| 操作类型 | upsert / delete |
| 冲突类型 | none / field_both_changed / delete_vs_update / missing_base（全带字符串词表） |
| 离线队列 | `SyncQueueItem{change, attempts, lastError, enqueuedAt}`；attempts 不清零（排查线索） |

## 3. 冲突解析算法（`SyncConflictResolver`，纯计算）

三方比较 base / local / remote：

1. 一端删除、另一端更新 → `DeleteVsUpdate`，按删除处理但标冲突，需用户确认；
2. 缺共同基线 → `MissingBase`，不猜、不做合并；
3. 字段级：
   - 双方未改 → 取基线值；
   - 只有一方改 → 取改后值；
   - 双方改成相同值 → 取该值；
   - 双方都改且不同 → `FieldBothChanged`，保留 base/local/remote 三值供裁决，**不自动选边**。
4. 字段按 key 升序处理，输出逐字节可复现。

## 4. 离线队列协议（`SyncQueue`，纯内存值对象）

- 入队：同 id 幂等（重复不入队）；
- 回放计划 `plan()`：按 `(counter, deviceId, id)` 确定性排序，统计去重跳过数；**只读，不改队列**；
- 失败 `markFailed()`：attempts+1、保留 lastError、不清序号；
- 成功 `acknowledge()`：从队列移除。

未来实现时，队列应持久化到磁盘（建议 C10 前由用户确认服务端后再定），重连后按 `plan()` 顺序回放。

## 5. 冲突处理策略（产品口径）

| 场景 | 策略 |
|---|---|
| 用户确认字段冲突 | 必须用户裁决，不自动选边 |
| 算法字段冲突 | 保留双方值 + 基线，默认取本地（本地优先），仍提示用户 |
| 删除 vs 更新 | 默认删除（数据最小化），需用户确认 |
| 缺基线 | 拒绝自动合并，进入人工裁决 |
| 同步失败 | 留在离线队列重试，attempts 累加；不回滚本地已完成的学习记录 |

## 6. 测试（`kf_sync` 10 项）

版本向量（dominates / observe）、三方合并（单方改 / 双方相同 / 双方冲突 / 缺基线 / 删除vs更新）、字段确定性、离线队列（入队幂等 / 回放排序与去重 / 失败 attempts 不清零 / 成功出队）。

## 7. 未做 / 待用户决策

1. **无服务端、无网络传输、无认证**：本批不含任何 HTTP/WebSocket/云 SDK；是否做服务端需单独确认。
2. **无持久化**：SyncQueue 是内存值对象；真实落盘格式待服务端方案确定。
3. **无端到端同步演练**：只验证协议纯计算部分。
4. **大正文不同步**：resources 正文（可能几十 MB）不走字段级同步，未来若需同步应走文件级增量（C07 备份机制可复用）。
