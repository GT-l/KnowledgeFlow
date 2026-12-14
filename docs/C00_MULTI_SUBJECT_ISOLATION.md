# C00 多主题与数据隔离 · 交付说明

> 批次：C00（阶段三第一批）。门禁：本地 **27/27 套件、0 warning、412 项用例**（399 → 412，新增 `kf_multi` 13 项）；schema v14 → **v15**（`cross_subject_refs`）。
> 未验证：真实用户多主题数据规模、真机、跨主题引用的实际使用效果。

## 1. 交付内容

| 层 | 文件 | 说明 |
|---|---|---|
| Domain | `src/Domain/CrossSubject.h` | 跨主题引用实体与状态（pending/confirmed/rejected） |
| Infrastructure | `SubjectAccess.{h,cpp}` | ①对象→主题反查（知识点/计划/任务/题目/去重候选/关系/分类建议）；②`cross_subject_refs` 读写；③`user_settings` 键值读写 |
| Application | `SubjectGuard.h` | **归档只读的唯一判定点**：`requireWritableSubject/…Knowledge/…Plan/…Task/…Question/…Duplicate/…Relation/…Suggestion` |
| Application | `CrossSubjectService.{h,cpp}` | 受控跨主题引用（默认关闭、必须写理由、必须核对归属） |
| Application | `SubjectService` | `currentSubject()` / `setCurrentSubject()`（`app.current_subject_id`，跨会话持久化） |
| Presentation | `SubjectsPage` | 「设为当前主题」按钮 + 当前主题标记（★）+ 状态行；无选中时按钮禁用 |
| 测试 | `src/tests/test_multi.cpp` | `kf_multi` 13 项 |

## 2. 隔离策略

1. **主题隔离是硬约束**：所有业务查询按 `subject_id` 过滤；跨主题**合并**与**父子**一律 `InvalidArgument`（既有保护，本批补验收用例）。
2. **跨主题引用是受控例外**，必须同时满足四条：
   - 开关已开（`app.cross_subject_refs_enabled`，**默认关闭**，关闭时调用返回 `PermissionDenied` 且不落任何痕迹）；
   - 引用方主题不是归档态；
   - 必须写理由（空理由 `InvalidArgument`）；
   - 被引用知识点确实属于目标主题（按 id 猜归属是隔离漏洞，显式核对）。
   引用**只记录关系**，不复制、不混合数据；同一对引用重复建立返回 `AlreadyExists`。
3. **归档主题只读**：写入口统一 `PermissionDenied`，读路径完全不受影响；暂停（paused）不拦；`resume` 后恢复可写。
   覆盖：知识点新建/编辑/归档/移动/父子/合并、计划生成/取消、任务开始/完成/放弃、题目新建/改/删、答题提交、复习登记与评分、估时覆盖、去重/关系/分类的检测与审核、自适应重排应用、状态评估落库与调量采纳、跨主题引用确认/拒绝。
4. **当前主题**存 `user_settings`，新服务实例（模拟重启）可读；主题被删除后旧 id 自动失效（返回 0，不报「读不到」）。
5. **删除级联**：删除主题清空其全部子数据与引用记录，不影响其他主题。

## 3. 迁移与接口变化

- schema **v15**：`cross_subject_refs`（`CHECK (from_subject_id <> to_subject_id)`、`UNIQUE(from,to,knowledge)`、`idx_xref_to`）。
  `kf_database` 的两条降级-升级路径同步删建新表并断言表与索引存在；20 处 `schemaVersion` 断言升到 15。
- 六个服务（计划/题库/复习/关系/估时/自适应）新增 `m_db` 成员，**仅用于门禁判定**，不参与任何 SQL。
- `RelationService` 原注释「刻意不持有 `Database&`」已更新（现在持有，但只服务门禁）。

## 4. 测试（`kf_multi` 13 项）

同名知识点跨主题互不影响（题目/复习统计不串）；引用默认关闭（`PermissionDenied` 且零痕迹）；空理由/同主题/归属错误/目标不存在分别报错；引用建立、重复 `AlreadyExists`、双向可见、确认与拒绝、未知引用 `NotFound`；跨主题合并与父子被拒而同主题父子仍可用；归档后 20+ 写入口全部 `PermissionDenied` 且读仍可用；暂停可写；resume 恢复可写；当前主题跨实例持久化、非法 id 被拒、删除后失效；删除主题不影响其他主题且引用级联消失；主题页按钮在无选中时禁用、点击后当前主题落库且界面标记更新。

## 5. 已知缺口与取舍

1. **门禁在 Application 层**：直接绕过服务写库（脚本/外部工具）不会被拦——这是「用例层权限」的边界，已在架构约定内。
2. **各页面仍各自选主题**：当前主题是「默认值与标记」，尚未强制所有页面跟随；强制跟随需要改页面状态机，留到 C09 体验优化。
3. **跨主题引用没有 UI**：目前只能通过服务层建立（开关同样没有界面），设置界面在 C07。
4. 引用不参与任何算法（不参与依赖图/掌握度/估时），避免「引用即污染」。
