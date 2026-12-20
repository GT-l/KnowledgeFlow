# E12-R-C 完成报告：教学内容引擎

> 本批次范围：六类教学策略注册机制、策略驱动的动态教学模块、新内容 Schema 与分阶段生成、教学质量验证、C++ / Python / 机器学习内容质量测试。
> **按批次纪律：本批完成后停止，未进入 E12-R-D（课程组织与每日计划）。**

## 1. 本批完成内容

### 1.1 六类教学策略 + 可扩展注册机制
- 新增 `src/Domain/TeachingStrategy.h/.cpp`：
  - `TeachingModuleSpec{type,label,required,minChars}` 描述一个教学模块；
  - `TeachingStrategyProfile{id,key,label,topicKeywords,llmGuidance,modules,requireCodeExample,minTotalChars}` 描述一个领域策略；
  - `TeachingStrategyRegistry` 进程级单例：`registerStrategy()`（按 id 覆盖/追加，可扩展）、`profile()`、`resolve()`、`allStrategies()` / `allProfiles()`。
- 内置六类：编程与软件工程、数学与计算、自然科学、理论与人文知识、工程技术、实践技能。
- 领域判断收敛到注册表：`ContentGenerationService::detectTemplate()` 与 `TeachingStrategyRegistry::resolve()` 查表完成；核心生成代码不含领域分支。
- `Domain/Llm.h` 新增 `StructuredLesson`（`summary` / `moduleContents` 按键 / `knowledgeType`）；`ISemanticEnhancer::generateStructuredLesson()` 默认实现桥接旧 `generateLesson()`，既有 Mock / 集成保持兼容。

### 1.2 动态教学模块（取消固定 16 项）
- 每个策略定义自己的模块集合与顺序（不同数量、不同成员、不同强调点）：

| 策略 | 模块数 | 结构要点 |
|---|---|---|
| 编程与软件工程 `programming` | 12 | 概念→目标→为什么→原理→示例→逐段解释→步骤→误区→动手→自测→小结→来源（要求示例含可运行代码） |
| 数学与计算 `math` | 12 | 概念→目标→为什么→原理→**公式**→步骤→示例→误区→动手→自测→小结→来源 |
| 自然科学 `natural_science` | 12 | 概念→目标→为什么→原理→步骤→示例→**对比**→误区→动手→自测→小结→来源 |
| 理论与人文知识 `theory` | 12 | 概念→目标→为什么→原理→**对比**→示例→误区→**关联**→动手→自测→小结→来源 |
| 工程技术 `engineering` | 13 | 概念→目标→为什么→原理→步骤→示例→逐段解释→**对比**→误区→动手→自测→小结→来源 |
| 实践技能 `practice_skill` | 10 | 目标→为什么→原理→步骤→示例→**动手**→误区→自测→小结→来源（无概念卡） |

- `composeSectionsFor()` 按 `profile.modules` 顺序输出；`generateOne()` 的缓存完整性判断改用 `profile.modules.size()`。
- `DomainTemplate` 追加 `NaturalScience` / `PracticeSkill`，旧值 `programming/math/theory/engineering` 与枚举序号保持不变；旧 16 项课程数据照常读取（UI 章节列表按 `session.sections` 动态渲染，无迁移）。
- 旧 `allSectionTypes()` 保留为 16 种章节类型词汇表，供旧数据/旧夹具/测试兼容。

### 1.3 分阶段生成与新 Schema / Prompt
- 生成流程明确分阶段：
  1. **分析**：资料组装（知识点正文/证据/前置/后继/同主题概念）；
  2. **规划**：解析策略 → 得到 `profile.modules` 作为本节教学计划；
  3. **内容生成**：LLM 路径调用 `generateStructuredLesson(parentTopic, title, strategyKey, moduleKeys, hints, &StructuredLesson)`；无 Key/失败时规则+资料降级；
  4. **示例/练习/自测**：`composeSectionsFor()` 逐模块生成，LLM 返回的模块按类型覆盖并标记 `ModelGenerated`；
  5. **质量验证**：`TeachingQualityValidator::evaluate()`；
  6. **持久化**：`saveSections` + 状态（ready/draft）+ 任务状态。
- Prompt 重构（`OpenAiCompatibleEnhancer::generateStructuredLesson`）：
  - 策略说明 `profile.llmGuidance` 来自注册表；
  - 模块清单来自 `moduleKeys`，每个模块附 `moduleDirective(type)`；
  - 新 JSON Schema：`{summary, modules:{<moduleKey>: "<content>"}, knowledgeType}`；
  - 输出校验：只接受请求的模块键、拒绝未提供的 URL、空结果回退 `LlmUnavailable`。

### 1.4 教学质量验证
- 新增 `src/Application/TeachingQualityValidator.h/.cpp`：
  - 必备模块完整性（按策略）与每模块最小字数；
  - 编程策略要求示例含可运行代码；
  - 自测必须含「答案/参考」；
  - 反占位：拒绝 `TODO`/`TBD`/`占位`/`lorem ipsum`/`{{`/`}}`/`待补充；
  - 反重复：不同模块不得复制粘贴同一段内容；
  - 总量门槛 `minTotalChars` 与围绕本节标题。
- 只有通过验证的课时才 `ready`；不通过保持 `draft`，失败原因写入生成任务 `error_message`。

## 2. 测试与构建

- 构建：`cmake --build build-e12rb --clean-first` 全量 clean rebuild **0 error / 0 warning**（顺手修复了 `MainWindow` 构造函数初始化顺序的 `-Wreorder` 警告）。
- 全量回归：`ctest` **69/69 通过，0 失败**（约 127s）。
  - 新增 `kf_e12rc_teaching_engine`（7 个用例）：
    1. `sixStrategiesRegisteredWithDistinctStructures` — 六类策略注册、主题解析、实例结构不同；
    2. `registryIsExtensible` — 运行时注册自定义策略生效并还原；
    3. `dynamicModulesDifferPerStrategy` — 各策略模块集合差异（公式/对比/关联/动手/无概念卡等）；
    4. `qualityValidatorRejectsFakeContent` — 占位、缺必备模块、缺代码示例均被拒；真实资料内容通过；
    5. `structuredLlmFeedsDynamicModules` — Mock 新协议收到 strategyKey + 模块键清单，模型内容进入对应模块且标记 `model_generated`；
    6. `structuredLlmPlaceholderFailsQualityGate` — 模型返回占位内容时课时保持 `draft`，不伪装完整课程；
    7. `contentQualityForCppPythonMachineLearning` — C++ / Python / 机器学习 三主题无 Key 降级均产出 `ready` 课时：策略结构正确、无空模块、无占位、示例含代码块、自测含答案、核心原理≥80 字、内容围绕标题。
  - 更新既有测试中「固定 16 项」的断言为策略动态模块数（e12d / e12f 夹具 / e12j / e12rb）；
  - 旧 16 项课程/夹具仍全部通过（e12f 手工夹具按 `allSectionTypes().size()` 断言）。
- 真实 AI 集成：**未实测**。本机无 Key，真实大模型结构化输出未验证；新协议仅通过 Mock 增强器与既有 `FakeLlmServer` 协议测试覆盖。无 Key 降级路径已实测。

## 3. 核心改动文件

新增：
- `src/Domain/TeachingStrategy.h/.cpp`
- `src/Application/TeachingQualityValidator.h/.cpp`
- `src/tests/test_e12r_c_teaching_engine.cpp`

修改：
- `src/Domain/Curriculum.h` — `DomainTemplate` 扩展为六类；`TeachingQualityReport`
- `src/Domain/Llm.h` — `StructuredLesson` + `generateStructuredLesson` 默认桥接
- `src/Application/ContentGenerationService.h/.cpp` — 策略驱动动态模块、分阶段、质量验证、缓存按策略模块数
- `src/Infrastructure/OpenAiCompatibleEnhancer.h/.cpp` — 策略化 Prompt / 新 Schema / 输出校验
- `src/tests/test_e12d_content_generation.cpp`、`test_e12f_study_session.cpp`、`test_e12j_acceptance.cpp`、`test_e12r_b_production_chain.cpp`、`test_e12r_b_ui_e2e.cpp` — 动态模块数断言
- `CMakeLists.txt` — 新源文件与 `kf_e12rc_teaching_engine` 测试目标

## 4. 未做 / 边界
- 未进入 E12-R-D（课程组织与每日计划）、E12-R-E（学习界面重构）、E12-R-F（掌握度闭环）、E12-R-G（最终真实验收）。
- 三主题质量测试为**离线无 Key 规则的自动化结构/实质校验**，不代表真实大模型教学质量；真实模型质量验收需在 E12-R-G 有 Key 环境下执行，当前标记未实测。
- 未提交、未推送代码。
