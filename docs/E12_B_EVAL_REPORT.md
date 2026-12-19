# E12-B 真实场景评分报告

> 数据来源：`resources/eval/actual_*_degraded.json` 由 E12-B 测试用例调用真实流水线（领域包框架种子 → CurriculumPlanner → CurriculumRepository）导出，非手写假数据。
> 模式：降级（无 LLM Key，环境未启用智谱）。AI 模式需配置 `KF_LLM_ENABLED` 与 Key 后重跑。

# E12-B 评分结果：cpp / degraded

- 通过：否
- 基准/生成/匹配节点：96/48/35
- 召回 R：0.3646（阈值 0.75）
- 精确 P：0.7292（阈值 0.7）
- 分类 C：0.4（阈值 0.8）
- 父子 H：0.4242（阈值 0.7）
- 证据 E：1.0（阈值 0.8）
- pack_hit：False；legacy_fallback：0
# E12-B 评分结果：python / degraded

- 通过：否
- 基准/生成/匹配节点：72/48/23
- 召回 R：0.3194（阈值 0.7）
- 精确 P：0.4792（阈值 0.7）
- 分类 C：0.2174（阈值 0.75）
- 父子 H：0.2632（阈值 0.65）
- 证据 E：1.0（阈值 0.8）
- pack_hit：False；legacy_fallback：0
# E12-B 评分结果：machine-learning / degraded

- 通过：否
- 基准/生成/匹配节点：78/43/24
- 召回 R：0.3077（阈值 0.7）
- 精确 P：0.5581（阈值 0.65）
- 分类 C：0.4583（阈值 0.75）
- 父子 H：0.4583（阈值 0.65）
- 证据 E：1.0（阈值 0.8）
- pack_hit：False；legacy_fallback：0
# E12-B 评分结果：signal-processing / degraded

- 通过：否
- 基准/生成/匹配节点：54/12/0
- 召回 R：0.0（阈值 0.6）
- 精确 P：0.0（阈值 0.65）
- 分类 C：0.0（阈值 0.65）
- 父子 H：0.0（阈值 0.6）
- 证据 E：1.0（阈值 0.75）
- pack_hit：False；legacy_fallback：0
