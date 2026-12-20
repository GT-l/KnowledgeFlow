# E12-R-B 数据库 v28 迁移说明（实施前清单）

> 原则（用户决策 3）：只有确实需要的数据结构变更才引入；不修改已有表结构、不删除数据、提供回滚验证。

## 1. 为什么需要 v28

E12-R-B 要求课程生成具备明确状态（Pending / Generating / Completed / Failed / NeedsRetry）、进度、失败原因、重试计数、重启恢复，并防止重复生成。

现有 `curriculum_generation_jobs`（v23）只有 `pending/running/done/failed/skipped` 五种状态，且是**每课时一条**的细粒度任务，没有主题级编排状态、没有进度、没有 NeedsRetry。要加入 `needs_retry` 必须重建该表（SQLite 不能 ALTER CHECK），会触碰已有数据，违反"禁止无必要修改已有数据结构"。

**结论**：不改动任何已有表，只**新增一张编排级任务表** `content_generation_tasks`，把主题级状态机放在这里；课时级状态继续沿用 `curriculum_lessons.status` 与 `curriculum_generation_jobs`。

## 2. 新增表

```sql
CREATE TABLE IF NOT EXISTS content_generation_tasks (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    subject_id INTEGER NOT NULL REFERENCES subjects(id) ON DELETE CASCADE,
    stage TEXT NOT NULL DEFAULT 'all',
    status TEXT NOT NULL DEFAULT 'pending'
        CHECK (status IN ('pending','generating','completed','failed','needs_retry')),
    progress_pct INTEGER NOT NULL DEFAULT 0,
    retry_count INTEGER NOT NULL DEFAULT 0,
    max_retries INTEGER NOT NULL DEFAULT 2,
    error_message TEXT NOT NULL DEFAULT '',
    payload_json TEXT NOT NULL DEFAULT '{}',
    created_at TEXT NOT NULL,
    updated_at TEXT NOT NULL,
    finished_at TEXT NOT NULL DEFAULT '',
    UNIQUE(subject_id, stage)
);
```

| 字段 | 原因 |
|---|---|
| `subject_id` + `stage` UNIQUE | 一个主题一个编排任务，天然幂等；重复触发只 UPDATE，不新增行（防重复生成） |
| `status` 五态 | 直接对应任务书要求的 Pending/Generating/Completed/Failed/NeedsRetry |
| `progress_pct` | 学习页/首页显示真实生成进度（不是空白页） |
| `retry_count` / `max_retries` | 失败重试上限，超限转 Failed |
| `error_message` | 失败时给用户的具体原因 + 重试入口 |
| `payload_json` | 保存本次生成选项/报告摘要，供恢复续跑 |
| `created_at/updated_at/finished_at` | 断点续跑与审计 |

## 3. 新增索引

```sql
CREATE INDEX IF NOT EXISTS idx_gentasks_subject ON content_generation_tasks(subject_id, stage);
CREATE INDEX IF NOT EXISTS idx_gentasks_status ON content_generation_tasks(status, subject_id);
```

原因：`UNIQUE(subject_id, stage)` 已带索引；`idx_gentasks_status` 服务于**重启恢复**——启动时按 `status IN ('pending','generating','needs_retry')` 扫描未完成任务的主题。

## 4. 未改动项

- 不修改 `curriculum_lessons` / `lesson_sections` / `curriculum_generation_jobs` / `daily_tasks` 等任何已有表。
- 不删除、不覆盖任何已有数据；v27 库直接打开即升级到 v28。
- 备份表清单加入 `content_generation_tasks`（保证恢复可用）。

## 5. 兼容与回滚验证

- 迁移采用与原项目一致的 `runMigration`：事务内建表 + 索引 → `PRAGMA user_version = 28`，任一步失败整体回滚。
- `latestSchemaVersion()` 从 27 提升到 28；高于自身的库仍按原有逻辑拒绝打开。
- 回滚验证（测试覆盖）：
  1. 旧库（v27）打开后升级到 v28，既有课程/章节/进度/任务行数不变。
  2. 迁移失败注入：重建表语句失败时 `user_version` 保持 27、新表不存在。
  3. 备份/恢复：v28 库备份后恢复，`content_generation_tasks` 数据完整。
- 逻辑回滚：不执行编排器即可回到"旧链路"行为；旧 `LessonGenerationJob` 仍保留给旧主题补微课。
