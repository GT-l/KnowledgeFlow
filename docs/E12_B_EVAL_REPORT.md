# E12-B 真实场景评分报告（修复后）

> 数据来源：`resources/eval/actual_*_degraded.json` 由 `kf_e12b_curriculum` 测试调用真实流水线（领域包框架种子 → CurriculumPlanner → CurriculumRepository）导出，非手写假数据。
> 模式：降级（无 LLM Key）。AI 模式需配置 `KF_LLM_ENABLED` 与 Key 后重跑。
> 修复基线：`main` @ `9f2309e` 的未达标问题清单（docs/E12_B_ISSUES.md）根因 A–F。

# E12-B 评分结果：cpp / degraded

- 通过：是
- 基准/生成/匹配节点：96/97/86
- 召回 R：0.8958（阈值 0.75）
- 精确 P：0.8866（阈值 0.7）
- 分类 C：0.9651（阈值 0.8）
- 父子 H：0.9595（阈值 0.7）
- 证据 E：1.0（阈值 0.8）
- pack_hit：True；legacy_fallback：0
# E12-B 评分结果：python / degraded

- 通过：是
- 基准/生成/匹配节点：72/73/69
- 召回 R：0.9583（阈值 0.7）
- 精确 P：0.9452（阈值 0.7）
- 分类 C：1.0（阈值 0.75）
- 父子 H：1.0（阈值 0.65）
- 证据 E：1.0（阈值 0.8）
- pack_hit：True；legacy_fallback：0
# E12-B 评分结果：machine-learning / degraded

- 通过：是
- 基准/生成/匹配节点：78/74/56
- 召回 R：0.7179（阈值 0.7）
- 精确 P：0.7568（阈值 0.65）
- 分类 C：0.8393（阈值 0.75）
- 父子 H：0.8043（阈值 0.65）
- 证据 E：1.0（阈值 0.8）
- pack_hit：True；legacy_fallback：0
# E12-B 评分结果：signal-processing / degraded

- 通过：否
- 基准/生成/匹配节点：54/24/0
- 召回 R：0.0（阈值 0.6）
- 精确 P：0.0（阈值 0.65）
- 分类 C：0.0（阈值 0.65）
- 父子 H：0.0（阈值 0.6）
- 证据 E：1.0（阈值 0.75）
- pack_hit：False；legacy_fallback：0
