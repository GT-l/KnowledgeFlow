# E12-B 领域包（pack）扩充清单（待确认）

> 配套 `docs/E12_B_PLAN.md` §3.3。本清单只定义**框架种子**，不是最终知识体系或课程结构。
> 数据来源文件：`resources/discovery/domain_profiles.json`（内置资源，用户可用同名文件覆盖/追加）。

## 1. 规则（先说清楚边界）

1. pack 只提供：专业维度框架（6–10 个）、seed keywords、少量核心术语别名。
2. pack **不得**直接写入最终课程树：`CurriculumPlanner` 必须经大纲/细化/证据校对/审查阶段，`CurriculumValidator` 有权删除、合并、重排 pack 中的任何节点。
3. 每个 pack 必须写明来源类型（框架种子），生成内容的 `content_origin='pack_seed'`；被 LLM 覆盖后为 `hybrid` 或 `model_generated`。
4. 验收必须包含一个**不在任何 pack 内**的主题，见 §3。

## 2. 现有 pack（8 个，保留）

| id | 名称 | 本批处理 |
|---|---|---|
| `cpp` | C++ | 保留；作为种子，须通过"种子可覆盖"测试 |
| `python` | Python | 保留；同上 |
| `data-structures` | 数据结构 | 保留 |
| `operating-system` | 操作系统 | 保留 |
| `machine-learning` | 机器学习 | 保留 |
| `qt` | Qt 框架 | 保留 |
| `neural-network` | 神经网络 | 保留 |
| `database` | 数据库 | 保留 |

## 3. 本批新增 pack（6 个）

| id | 名称 | 框架维度（示例，非最终树） | 扩充理由 |
|---|---|---|---|
| `computer-networks` | 计算机网络 | 分层模型、物理与链路、网络层、传输层、应用层、拥塞与可靠、网络安全、网络编程 | 常见专业学习主题，现无覆盖 |
| `compilers` | 编译原理 | 词法分析、语法分析、语义分析、中间表示、代码优化、目标代码、运行时、工具链 | 工程实践类代表，验证非"语言学习"模板 |
| `software-engineering` | 软件工程 | 需求、设计、版本控制、测试、架构、质量、DevOps、项目管理 | 验证方法/流程类主题的维度设计 |
| `statistics` | 统计学 | 描述统计、概率分布、抽样、估计、假设检验、回归、方差分析、贝叶斯 | 支撑 ML 数学基础，验证 packs 间交叉不重复 |
| `linear-algebra` | 线性代数 | 向量空间、矩阵运算、行列式、特征值、分解、线性变换、最小二乘、应用 | 支撑 ML/图形学，验证先修关系表达 |
| `computer-graphics` | 计算机图形学 | 几何表示、变换、相机、光栅化、着色、渲染管线、纹理、交互 | 验证"理论+实现"混合型主题 |

**域外验收主题：信号处理（signal processing）** —— 刻意**不加入**任何 pack，也不在上述 pack 的别名中出现。E12-B 验收须以它为输入，证明通用发现链在没有 pack 时仍能形成专业体系（阈值见 `E12_B_PLAN.md` §4：AI 模式 R≥0.70 / P≥0.70 / C≥0.70 / H≥0.65 / E≥0.85）。

## 4. 不建议本批加入的主题（避免污染域外验收）

- 信号处理 / 数字信号处理 / 图像处理中的滤波章节
- 任何以"傅里叶""采样定理"为核心别名的 pack

## 5. 验收清单

- [ ] 6 个 pack 的 JSON schema 通过校验，别名不与信号处理冲突。
- [ ] 种子覆盖测试：删掉 `cpp` 的 STL seed 后仍能被补回。
- [ ] 种子纠错测试：给 pack 注入错误父子关系后 Validator 报错。
- [ ] 域外主题运行日志中 `pack_hit=0`，且未走任何 pack 分支。
- [ ] 所有由 pack 产生的行 `content_origin='pack_seed'`；被覆盖后准确改写为 `hybrid`/`model_generated`。
