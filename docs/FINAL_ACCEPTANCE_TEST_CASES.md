# KnowledgeFlow 最终验收测试用例库

- 基线：`be503e5`（2026-12-14，B01 验收）+ FIX-01 整改（schema v5）
- 用例编号规则：`<模块前缀>-<三位序号>`；E2E 用 `E2E-00x`
- 状态：`已覆盖` / `部分` / `待补测` / `待实现` / `N/A`。**「待实现」不写预期结果通过，不进入通过率统计。**
- 现有套件映射（15 套件）：`kf_smoke` / `kf_database` / `kf_ui` / `kf_subjects` / `kf_acquisition` / `kf_parsing` / `kf_nlp` / `kf_knowledge` / `kf_plan` / `kf_learning` / `kf_quiz` / `kf_stats` / `kf_integration` / `kf_evaluation` / `kf_dedup`
- 用例库与批次状态解耦：产品批次交付前只登记，不执行

## 1. 应用启动、关闭与基础环境（BOOT）

| 编号 | 用例 | 优先级 | 层 | 关键预期 | 状态 | 现有映射 |
|---|---|---|---|---|---|---|
| BOOT-001 | 首次启动（全新数据目录） | P1 | L2 | 创建数据/日志目录与 v3 DB；无崩溃；日志可定位 | 部分 | kf_smoke 路径断言 |
| BOOT-002 | 正常启动（已有库） | P1 | L2 | 加载现有主题，不重置数据 | 部分 | kf_subjects 重启 |
| BOOT-003 | 连续启动关闭 3 次 | P1 | L2 | 无锁残留，DB 可重复打开 | 待补测 | — |
| BOOT-004 | 重复启动（双实例） | P2 | L2 | 明确拒绝或共享策略可解释，不损坏 DB | 待补测 | — |
| BOOT-005 | 异常退出后再次启动 | P1 | L2 | WAL 恢复，已确认数据不丢 | 待补测 | — |
| BOOT-006 | 数据目录不存在 | P1 | L2 | 自动创建；失败返回 FileSystemError | 部分 | Database::open mkpath |
| BOOT-007 | 数据目录无读写权限 | P1 | L2 | 明确错误 + 日志，不崩溃 | 待补测 | — |
| BOOT-008 | 配置文件缺失 | P2 | L2 | 用默认值启动 | 已覆盖 | kf_smoke configMissingKey |
| BOOT-009 | 配置文件损坏 | P1 | L2 | 不崩溃，降级默认值并记录 | 待补测 | — |
| BOOT-010 | 日志目录创建失败 | P2 | L2 | 退化 stderr，不阻断启动 | 待补测 | — |
| BOOT-011 | DB 文件被占用 | P1 | L2 | 明确 DatabaseError，不静默 | 待补测 | — |
| BOOT-012 | DB 文件损坏 | P0 | L2 | 明确失败与恢复策略，不伪造空库成功 | 待补测 | — |
| BOOT-013 | 退出时有后台网络任务 | P1 | L2 | 任务取消并等待有界，不悬挂 | 待补测 | — |
| BOOT-014 | 退出时正在写数据库 | P1 | L2 | 事务完成或回滚，无半成品 | 待补测 | — |
| BOOT-015 | 退出时有未保存内容 | P2 | L3 | 提示用户，未确认数据不丢 | 待实现 | A10 未实现 |
| BOOT-016 | 快速连续点击退出 | P2 | L3 | 幂等退出，无重复释放/崩溃 | 待补测 | — |

## 2. 数据库与数据一致性（DB）

| 编号 | 用例 | 优先级 | 层 | 关键预期 | 状态 | 现有映射 |
|---|---|---|---|---|---|---|
| DB-001 | 全新库初始化 14 张表 | P0 | L2 | schemaVersion=5，表/索引齐全 | 已覆盖 | kf_database::migrationCreatesAllTables |
| DB-002 | v1→v2 迁移（算法元数据列） | P0 | L2 | keywords/algorithm 等列与默认值正确 | 已覆盖 | v2ColumnsCarryAlgorithmMetadata |
| DB-003 | v2→v3 迁移（树元数据） | P0 | L2 | sort_order / merged_into_id / idx_kp_order 正确 | 已覆盖 | v3ColumnsCarryTreeMetadata |
| DB-004 | 连续升级 v1→v5 | P0 | L2 | 逐级执行，user_version=5，旧数据可用 | 已覆盖 | v1DatabaseIsUpgradedToV5 |
| DB-005 | 迁移中断（中途杀进程） | P0 | L2 | 重启后续跑或回滚，无半迁移状态 | 待补测 | — |
| DB-006 | 迁移失败回滚 | P0 | L2 | 单级事务回滚，user_version 不变 | 待补测 | — |
| DB-007 | 外键约束强制 | P0 | L2 | 非法引用插入失败 | 已覆盖 | foreignKeysEnforced |
| DB-008 | 唯一索引 | P1 | L2 | 重名被拒，无重复业务记录 | 已覆盖 | duplicateNameRejected |
| DB-009 | 事务回滚不留半成品 | P0 | L2 | 丢弃事务后计数为 0 | 已覆盖 | transactionRollbackOnDiscard |
| DB-010 | 并发读 | P1 | L2 | 多线程读不报错 | 待补测 | — |
| DB-011 | 写入冲突 | P1 | L2 | busy_timeout 生效，错误可处理 | 待补测 | — |
| DB-012 | 重复写入幂等 | P1 | L2 | 不产生重复业务记录 | 部分 | kf_nlp::rerunIsIdempotent |
| DB-013 | 重启持久化 | P0 | L2 | 关闭重开数据一致 | 已覆盖 | restartPersistsData |
| DB-014 | 空数据库打开 | P2 | L2 | 正常初始化 v3 | 待补测 | — |
| DB-015 | 大数据量（≥10000 行） | P1 | L2 | 查询正确、耗时有记录 | 待补测 | — |
| DB-016 | 异常字符串 / Unicode / 长文本 | P1 | L2 | 参数绑定下原样存取，无 SQL 注入 | 待补测 | — |
| DB-017 | DB 损坏恢复策略 | P0 | L2 | 明确错误而非静默清空 | 待补测 | — |
| DB-018 | 删除主题后全部关联表 | P0 | L2 | resources/segments/kp/sources/relations 无孤儿 | 部分 | kf_database 仅 resources |
| DB-019 | 归档主题数据保护 | P1 | L2 | 归档不得删除关联数据 | 待补测 | — |
| DB-020 | 历史学习记录保护 | P0 | L2 | 重排/迁移不覆盖历史 | 部分 | kf_integration::planRegenerateKeepsCompletedAcrossRestart；kf_learning::abandonCompletedTaskRejectedKeepsRecord |
| DB-021 | 升级后旧数据完整性 | P0 | L2 | v1→v5 后旧字段值不变 | 部分 | v1DatabaseIsUpgradedToV5 |
| DB-022 | v4→v5 迁移（计划用户设置 + 人工审核痕迹） | P0 | L2 | 旧数据保留，新列有默认值 | 已覆盖 | v4DatabaseIsUpgradedToV5 |
| DB-023 | v5 新列语义（allowed_weekdays / allow_weekend / max_new_per_day / reviewed_at / reviewed_by） | P0 | L2 | 列存在且默认值正确 | 已覆盖 | v5ColumnsCarryPlanSettingsAndReviewMarks |

## 2. 主题管理（SUBJ）

| 编号 | 用例 | 优先级 | 层 | 关键预期 | 状态 | 现有映射 |
|---|---|---|---|---|---|---|
| SUBJ-001 | 新建（合法名称、去空白） | P1 | L1/L3 | 名称规范化，状态 active | 已覆盖 | kf_subjects::createValidatesInput |
| SUBJ-002 | 空名称 / 超长名称拒绝 | P1 | L1 | InvalidArgument | 已覆盖 | 同上 |
| SUBJ-003 | 重名拒绝 | P1 | L1 | AlreadyExists，用户可读文案 | 已覆盖 | duplicateNameRejected |
| SUBJ-004 | 特殊字符名称 | P2 | L1 | 合法字符保留，SQL 参数绑定 | 待补测 | — |
| SUBJ-005 | 编辑保留状态 | P1 | L1 | 编辑不改 status | 已覆盖 | editRenamesAndKeepsData |
| SUBJ-006 | 暂停 / 恢复 / 归档 / 再恢复 | P1 | L1 | 状态机正确且持久化 | 部分 | statusTransitionsPersist（未测归档后再恢复） |
| SUBJ-007 | 删除前影响数量计算 | P1 | L2/L3 | 资料/知识点计数为真实值 | 已覆盖 | deletionImpactCountsRealData |
| SUBJ-008 | 删除确认与取消 | P2 | L3 | 取消不删数据 | 待补测 | — |
| SUBJ-009 | 有资料/知识点时删除 | P0 | L2 | 级联清理，无孤儿 | 部分 | deleteCascadesChildren（仅 resources） |
| SUBJ-010 | 有学习计划/历史时删除 | P1 | L2 | 按产品约定处理，不产生孤儿 | 待实现 | A09/A10 未交付 |
| SUBJ-011 | 连续重复点击新建/删除 | P2 | L3 | 幂等，不产生重复记录 | 待补测 | — |
| SUBJ-012 | 多主题数据隔离 | P1 | L2 | 资料/知识点不串主题 | 部分 | 各套件按 subject 隔离 |
| SUBJ-013 | 重启后状态恢复 | P1 | L2 | 状态与编辑内容一致 | 已覆盖 | survivesRestart |

> 说明：`kf_subjects` 现有用例存在顺序依赖（G-ENG-01），修复前上述「已覆盖」只代表当前提交实测通过，不代表用例可独立执行。

## 3. 网络资料搜索与采集（ACQ）

| 编号 | 用例 | 优先级 | 层 | 关键预期 | 状态 | 现有映射 |
|---|---|---|---|---|---|---|
| ACQ-001 | HTTP 200 正常采集 | P1 | L2 | 来源/时间/哈希/内容真实落库 | 已覆盖 | fetch200SavesRealSource |
| ACQ-002 | 搜索结果为空 | P2 | L2 | 明确空结果，不写假资料 | 待补测 | — |
| ACQ-003 | 403 / 404 / 429 / 500 | P1 | L2 | 状态明确 + failed 记录 + 原因 | 已覆盖 | httpStatusesAreExplicitAndPersisted |
| ACQ-004 | 301/302/400/401/408/502/503/504 | P1 | L2 | 各自分类正确，不改判成功 | 待补测 | — |
| ACQ-005 | DNS 失败 / 连接拒绝 | P1 | L2 | NetworkError，可重试判定 | 待补测 | — |
| ACQ-006 | 连接超时 / 响应超时 | P1 | L2 | 与用户取消可区分 | 已覆盖 | timeoutAndCancelAreDistinguished |
| ACQ-007 | 响应体为空 | P1 | L2 | 不保存为空成功 | 已覆盖 | emptyBodyIsNotSuccess |
| ACQ-008 | 错误 JSON / 非 UTF-8 | P1 | L2 | 明确 ParseError | 部分 | nonUtf8FailsExplicitly |
| ACQ-009 | 超大响应 | P1 | L2 | OutOfCapacity，不截断入库 | 待补测（代码已有 maxBytes 检查） | — |
| ACQ-010 | 非法 URL / 重定向循环 | P1 | L2 | InvalidArgument / 明确失败 | 待补测 | — |
| ACQ-011 | TLS 证书错误 | P1 | L2 | 明确网络错误，不绕过 | 待补测 | — |
| ACQ-012 | 用户取消 / 应用退出取消 | P1 | L2 | UserCancelled，部分结果按约定落库 | 部分 | 用户取消已测；退出取消未测 |
| ACQ-013 | 重试上限 | P1 | L2 | 首次+2 次，不多不少 | 已覆盖 | retryHasUpperBound |
| ACQ-014 | 多任务并发 + 限流 | P1 | L2 | 无竞态，频率符合配置 | 待补测 | — |
| ACQ-015 | 重复 URL / 相同内容不同 URL | P1 | L2 | 去重，不重复下载/入库 | 已覆盖 | duplicateUrlAndContentAreSkipped |
| ACQ-016 | 采集中断网、恢复后重试 | P1 | L2 | 失败可追踪，恢复不重复 | 待补测 | — |
| ACQ-017 | robots.txt / UA / 频率 / 版权边界 | P1 | L2 | 遵守规则，不绕过付费墙/验证码 | 待补测 | — |
| ACQ-018 | 异步任务进度事件 | P2 | L2 | queued→running→completed | 已覆盖 | asyncJobEmitsProgressAndFinish |
| ACQ-019 | 真实外网冒烟（可选，非 CI） | P3 | L5 | 仅人工执行，不阻断 CI | 待补测 | — |

## 4. 网页解析与内容清洗（PARSE）

| 编号 | 用例 | 优先级 | 层 | 关键预期 | 状态 | 现有映射 |
|---|---|---|---|---|---|---|
| PARSE-001 | 标准 HTML 正文与偏移 | P1 | L2 | 段落/标题/偏移可回原文 | 已覆盖 | parsesStandardArticleAndKeepsOffsets |
| PARSE-002 | 仅标题 / 仅正文 | P2 | L1 | 不误判为空正文 | 待补测 | — |
| PARSE-003 | 导航/页脚/广告/脚本样式去噪 | P1 | L1 | 噪声不进入 fullText | 已覆盖 | 同上（部分） |
| PARSE-004 | 多级标题 / 嵌套列表 / 表格 | P2 | L1 | 结构保留，顺序正确 | 部分 | extractsListsAndPreBlocks |
| PARSE-005 | 代码块 / 引用块 | P2 | L1 | 内容保留 | 已覆盖 | extractsListsAndPreBlocks |
| PARSE-006 | 空段落 / 重复段落 | P2 | L1 | 不产生空段，重复按规则处理 | 待补测 | — |
| PARSE-007 | HTML 实体 / 空白规范化 | P1 | L1 | 精确解码结果 | 已覆盖 | decodesEntitiesAndNormalizesWhitespace |
| PARSE-008 | 中英混合 / Emoji | P2 | L1 | 不丢字符，偏移按 UTF-16 正确 | 待补测 | — |
| PARSE-009 | 非法标签嵌套 / 极深嵌套 | P2 | L1 | 不崩溃、不无限递归 | 待补测 | — |
| PARSE-010 | 极长正文 | P2 | L1 | 有界处理，耗时有记录 | 待补测 | — |
| PARSE-011 | 无法识别正文 | P1 | L1/L2 | ParseError，status=failed | 已覆盖 | emptyBodyFailsAndKeepsRawStatus |
| PARSE-012 | 内容哈希稳定性 / 去重 | P1 | L2 | 同内容哈希一致，镜像标记 deprecated | 已覆盖 | duplicateCleanedContentIsDeprecated |
| PARSE-013 | 段落位置与字符偏移准确性 | P0 | L2 | mid(start,length) 精确回切 | 已覆盖 | 偏移断言 |
| PARSE-014 | 解析失败原因保留 | P1 | L2 | error_message 含真实原因 | 已覆盖 | no readable content |
| PARSE-015 | 已清洗/已确认内容不被覆盖 | P0 | L2 | 跳过且状态不变 | 已覆盖 | doesNotOverwriteCleanedResource |

## 5. NLP 与知识点提取（NLP）

| 编号 | 用例 | 优先级 | 层 | 关键预期 | 状态 | 现有映射 |
|---|---|---|---|---|---|---|
| NLP-001 | 中文分词与词典词边界 | P1 | L1 | 固定词序断言 | 已覆盖 | chineseTokensAreCorrect |
| NLP-002 | 英文分词与技术记号 | P1 | L1 | std::vector / C++ 保留 | 已覆盖 | englishTokensAreCorrect |
| NLP-003 | 中英混合 / 标点 / 数字缩写 | P2 | L1 | 边界正确 | 待补测 | — |
| NLP-004 | 停用词过滤 | P1 | L1 | 停用词标记且内容词保留 | 已覆盖 | stopWordsAreFiltered |
| NLP-005 | 语言识别（含扩展 B 汉字代理对） | P1 | L1 | Chinese/English/Mixed/Unknown | 已覆盖 | languageDetectionWorks |
| NLP-006 | 词频 / TF-IDF 排名可重复 | P1 | L1 | 同输入同结果，最高分归一化 | 已覆盖 | tfidfRankingIsReproducible |
| NLP-007 | TextRank 排名可重复 | P1 | L1 | 同输入同结果 | 已覆盖 | textRankRankingIsReproducible |
| NLP-008 | 混合提取可重复 | P1 | L1 | 算法名一致，核心术语入选 | 已覆盖 | hybridRankingIsReproducible |
| NLP-009 | 组合词发现（词典外术语） | P1 | L1 | 跨文档术语与跨度可定位 | 已覆盖 | compoundDiscoveryFindsDomainTerm |
| NLP-010 | 短语垃圾拒绝 | P2 | L1 | 普通短语不成术语 | 已覆盖 | phraseGarbageIsRejected |
| NLP-011 | 置信度计算边界 | P1 | L1/L2 | 样本不足低置信，不虚高 | 部分 | sparseEvidenceYieldsLowConfidence |
| NLP-012 | 空文本 / 超短文本 | P2 | L1 | 无候选或明确低置信 | 待补测 | — |
| NLP-013 | 超长文本 / 极端输入 | P2 | L1 | 有界处理，不崩溃 | 待补测 | — |
| NLP-014 | 候选状态为 candidate、来源 auto | P0 | L2 | 不冒充已确认 | 已覆盖 | candidatesArePersistedAsCandidateStatus |
| NLP-015 | 证据片段定位准确 | P0 | L2 | 偏移可回切原文 | 已覆盖 | everyCandidateHasTraceableEvidence |
| NLP-016 | 用户已确认结果不被覆盖 | P0 | L2 | Protected，内容不变 | 已覆盖 | confirmedKnowledgeIsNotOverwritten |
| NLP-017 | 重跑幂等 | P1 | L2 | 不新增重复，只更新自动候选 | 已覆盖 | rerunIsIdempotent |
| NLP-018 | 取消执行无落库 | P1 | L2 | UserCancelled，0 新增 | 已覆盖 | cancelledRunProducesNothing |
| NLP-019 | 重启后候选与证据保留 | P1 | L2 | 数据持久化 | 已覆盖 | candidatesSurviveRestart |
| NLP-020 | 真实语料评估集 P/R/F1 | P1 | L2 | 指标实测记录；不达标如实报告 | 待补测 | — |
| NLP-021 | 跨进程确定性（同配置同版本） | P1 | L1 | 多次进程运行结果一致 | 待补测 | — |
| NLP-022 | 噪声网页 / 专业领域文本 | P2 | L2 | 结果可解释，低置信明确 | 待补测 | — |

## 6. 知识点管理与知识树（KP）

| 编号 | 用例 | 优先级 | 层 | 关键预期 | 状态 | 现有映射 |
|---|---|---|---|---|---|---|
| KP-001 | 自动候选显示为 candidate | P0 | L2 | 状态/来源正确 | 已覆盖 | autoCandidatesAppearAsCandidates |
| KP-002 | 用户确认后算法重跑不覆盖 | P0 | L2 | confirmed + user 保留 | 已覆盖 | confirmProtectsFromAlgorithmRerun |
| KP-003 | 编辑持久化并受保护 | P0 | L2 | 手工内容不被覆盖 | 已覆盖 | editPersistsAndProtectsUserResult |
| KP-004 | 拒绝候选 | P2 | L2 | 状态明确，不误入树 | 待补测 | — |
| KP-005 | 合并保留双方证据/关键词 | P0 | L2 | 来源标记 merged，证据齐全 | 已覆盖 | mergeCombinesEvidenceAndMarksSource |
| KP-006 | 祖先合并进后代被拒绝 | P0 | L2 | InvalidArgument，结构不变 | 已覆盖 | mergeIntoDescendantRejected |
| KP-007 | 合并自身 / 跨主题合并 | P1 | L2 | 拒绝 | 待补测 | — |
| KP-008 | 归档后隐藏且不被覆盖 | P1 | L2 | archived 保护 | 已覆盖 | archiveIsProtectedAndHiddenFromTree |
| KP-009 | 归档后恢复 | P2 | L2 | 状态与树位置正确 | 待补测 | — |
| KP-010 | 父子节点创建/修改/持久化 | P1 | L2 | parent_id 正确 | 已覆盖 | parentChildClassificationPersists |
| KP-011 | 自环与多节点环拒绝 | P0 | L2 | InvalidArgument，原结构不变 | 已覆盖 | selfAndCycleParentRejected |
| KP-012 | 跨主题父子拒绝 | P1 | L2 | InvalidArgument | 已覆盖 | crossSubjectParentRejected |
| KP-013 | 同级排序持久化 | P2 | L2 | sort_order 正确 | 已覆盖 | siblingReorderPersists |
| KP-014 | 删除节点与关系清理 | P1 | L2 | 无悬空 parent/证据 | 待补测 | — |
| KP-015 | 多来源证据 / 证据失效 | P1 | L2 | 全部引用保留，失效可识别 | 待补测 | — |
| KP-016 | 合并后历史引用完整性 | P0 | L2 | 旧引用指向 merged 目标 | 待补测 | — |
| KP-017 | 大量节点（≥1000）树操作 | P1 | L2 | 正确且不超时 | 待补测 | — |
| KP-018 | 重名 / 空名拒绝 | P1 | L2 | AlreadyExists / InvalidArgument | 部分 | duplicateNameRejected |
| KP-019 | 证据定位 UI 展示 | P1 | L3 | 资源/URL/段落标题可查 | 已覆盖 | evidenceCarriesResourceAndOffsets |
| KP-020 | 重启后树结构保留 | P1 | L2 | parent/status 不变 | 已覆盖 | treeSurvivesRestart |
| KP-021 | 归档后编辑被拒绝（FIX-01 F-05） | P0 | L2 | InvalidArgument，状态仍 archived，字段未被改写 | 已覆盖 | kf_knowledge::editArchivedRejectedKeepsArchivedStatus |
| KP-022 | 人工确认不得改写算法分数（FIX-01 F-06） | P0 | L2 | score/confidence 不变，reviewed_at 非空 | 已覆盖 | kf_knowledge::confirmKeepsAlgorithmScoreAndConfidence |
| KP-023 | 界面区分算法置信度与人工确认（FIX-01 F-06） | P1 | L3 | 两行分别显示，不出现「置信度 1.00」 | 已覆盖 | kf_knowledge::knowledgePageSeparatesConfidenceFromManualConfirmation |

## 7. 去重、分类与关系图（DEDUP）— B01–B04 已实现

| 编号 | 用例 | 优先级 | 层 | 关键预期 | 状态 | 现有映射 |
|---|---|---|---|---|---|---|
| DEDUP-001 完全相同知识点 | P1 | L2 | 判为重复候选 | 已覆盖 | kf_dedup::detectorFindsExactAndNearDuplicates |
| DEDUP-002 仅大小写不同 | P2 | L2 | 归一后等价 | 已覆盖 | kf_dedup::normalizationFoldsCaseWidthAndAliases / symbolBearingTermsAreNotCollapsed |
| DEDUP-003 中英文术语差异 / 同义词 | P2 | L2 | 归一折叠别名 | 已覆盖 | kf_dedup::normalizationFoldsCaseWidthAndAliases / symbolAliasPairIsStillSimilar（并发→多线程） |
| DEDUP-004 近似表达与相似度阈值边界 | P1 | L2 | 阈值与上限生效 | 已覆盖 | kf_dedup::detectorRespectsThresholdAndCaps / similarityIsSymmetricAndBounded / symbolBearingTermsAreNotCollapsed |
| DEDUP-005 不同含义但关键词相同 | P1 | L2 | 不得判为重复 | 已覆盖 | kf_dedup::symbolBearingTermsAreNotCollapsed（C++/C、C#/C、F#/F、.NET/NET、互斥锁/数据竞争 均低于阈值） |
| DEDUP-006 多候选冲突 | P1 | L2 | 限流生效 | 部分 | kf_dedup::detectorRespectsThresholdAndCaps（双向限流待 FIX-04 F-20） |
| DEDUP-007 自动分类置信度 / 用户纠正 | P1 | L2 | — | 待实现 | B02 |
| DEDUP-008 包含 / 前置 / 后续 / 对比 / 应用关系 | P1 | L2 | — | 待实现 | B03 |
| DEDUP-009 关系证据与错误关系 | P1 | L2 | — | 待实现 | B03 |
| DEDUP-010 自环与多节点环检测 | P0 | L2 | 拒绝 | 已覆盖 | kf_knowledge::selfAndCycleParentRejected（知识树层级；关系图环检测属 B04） |
| DEDUP-011 DAG 拓扑排序 | P0 | L2 | — | 已覆盖 | kf_dependency::topologicalOrderAndLevelsAreDeterministic、cycleIsReportedWithRepairSuggestion |
| DEDUP-012 孤立节点 / 多依赖路径 | P2 | L2 | — | 已覆盖 | kf_dependency::isolatedAndMultiPrerequisiteAreReported |
| DEDUP-013 节点删除后关系清理 | P1 | L2 | 无悬空引用 | 部分 | kf_knowledge::mergeCombinesEvidenceAndMarksSource |
| DEDUP-014 真实知识数据中的关系正确性 | P0 | L2 | 与 B00 基线对照 | 已覆盖 | kf_dedup::b00SampleReportsBaselineComparison（FIX-02 后：基线 F1=0.2703 未变；去重对照 4/18/9 → F1=0.2286） |

## 8. 学习计划生成（PLAN）— A09 已实现（UI 仍为占位页）；FIX-01 补用户配置持久化

| 编号 | 用例 | 优先级 | 层 | 关键预期 | 状态 | 现有映射 |
|---|---|---|---|---|---|---|
| PLAN-001 不同周期/每日时长/任务上限 | P1 | L2 | 配置生效，非法输入被拒 | 已覆盖 | kf_plan::invalidInputRejected / dailyBudgetRespectedOrOverloadMarked |
| PLAN-002 知识点数 0 / 1 / 极大 | P1 | L2 | 0 个给提示 | 部分 | kf_plan::noConfirmedKnowledgeReturnsHint |
| PLAN-003 任务估时与难度差异 | P1 | L2 | 按重要性排序 | 已覆盖 | kf_plan::generateBasicPlanSortsByImportance |
| PLAN-004 前置知识顺序约束 | P0 | L2 | 前置优先 | 已覆盖 | kf_adaptive::dependencyOrdersNewKnowledge（B08） |
| PLAN-005 容量不足明确告知，不静默丢弃 | P0 | L2 | 给出延长天数与每日时长 | 已覆盖 | kf_plan::dailyBudgetRespectedOrOverloadMarked |
| PLAN-006 最后一天超载 / 每日时间不足 | P1 | L2 | 标记超载 | 已覆盖 | kf_plan::dailyBudgetRespectedOrOverloadMarked |
| PLAN-007 重新生成保留已完成与锁定任务 | P0 | L2 | 不重复排课、计数非负 | 已覆盖 | kf_plan::regenerateKeepsCompletedTasks / regenerateDoesNotDuplicateCompletedKnowledge / regenerateCountsNeverNegative；kf_integration::planRegenerateKeepsCompletedAcrossRestart |
| PLAN-008 用户手动修改计划 | P1 | L2 | — | 待补测 | — |
| PLAN-009 暂停 / 恢复计划 | P1 | L2 | 取消态正确 | 部分 | kf_plan::cancelPlanMarksCancelled |
| PLAN-010 跨月 / 闰年 | P1 | L2 | — | 待补测 | — |
| PLAN-011 时区变化 / 夏令时 | P1 | L2 | — | 待补测 | — |
| PLAN-012 历史计划数据恢复 | P1 | L2 | 重启后保留 | 已覆盖 | kf_plan::planSurvivesRestart |
| PLAN-013 复习任务纳入容量 | P1 | L2 | — | 已覆盖 | kf_adaptive::dueReviewIsScheduledAndNotDuplicated / reviewOverloadIsReported（B08） |
| PLAN-014 非学习日不排普通新知识 | P2 | L2 | 周末过滤 | 已覆盖 | kf_plan::weekdayFilteringDefaultWeekdaysOnly / allowWeekendIncludesSatSun |
| PLAN-015 无知识点明确提示 | P1 | L2 | 提示而非空计划 | 已覆盖 | kf_plan::noConfirmedKnowledgeReturnsHint |
| PLAN-016 每日新知识点上限 | P2 | L2 | 生效 | 已覆盖 | kf_plan::maxNewPerDayRespected |
| PLAN-017 用户工作日配置持久化（FIX-01 F-04） | P0 | L2 | 创建时落库，重生成读回，不被硬编码覆盖 | 已覆盖 | kf_plan::planPersistsUserSettings / regenerateKeepsUserWeekdayConfig |

## 9. 每日学习与学习记录（LEARN）— A10 已实现（UI 仍为占位页）；FIX-01 补放弃任务状态机

| 编号 | 用例 | 优先级 | 层 | 关键预期 | 状态 | 现有映射 |
|---|---|---|---|---|---|---|
| LEARN-001 开始/暂停/恢复/完成 | P0 | L2 | 状态流转正确 | 已覆盖 | kf_learning::startCreatesRecordAndSetsInProgress / completeSetsCompletedAndDuration |
| LEARN-002 跳过 / 重复打开 | P1 | L2 | 重复开始被拒 | 已覆盖 | kf_learning::doubleStartRejected |
| LEARN-003 中途退出 / 程序崩溃后恢复 | P0 | L2 | 记录可恢复 | 部分 | kf_learning::recordsPersistAcrossRestart |
| LEARN-004 重复完成不重复生成记录 | P0 | L2 | 幂等 | 已覆盖 | kf_learning::completedTaskCannotStart |
| LEARN-005 有效学习时间非墙钟时间 | P0 | L2 | 负值被拒 | 已覆盖 | kf_learning::negativeDurationRejected |
| LEARN-006 非活跃时间处理 | P1 | L2 | — | 待补测 | — |
| LEARN-007 记录持久化与历史查询 | P1 | L2 | 重启保留、汇总正确 | 已覆盖 | kf_learning::recordsPersistAcrossRestart / summaryAggregatesCorrectly |
| LEARN-008 完成任务重新打开 | P2 | L2 | 拒绝 | 已覆盖 | kf_learning::completedTaskCannotStart |
| LEARN-009 跨日学习 | P1 | L2 | 按日期过滤 | 已覆盖 | kf_learning::planTodayTasksFilteredByDate |
| LEARN-010 计划变更后历史保护 | P0 | L2 | 已完成不被回退 | 已覆盖 | kf_learning::abandonCompletedTaskRejectedKeepsRecord；kf_integration::planRegenerateKeepsCompletedAcrossRestart |
| LEARN-011 时长无负值/无重复累加 | P1 | L2 | — | 部分 | kf_learning::negativeDurationRejected |
| LEARN-012 放弃任务状态机（FIX-01 F-03） | P0 | L2 | 已完成任务被拒且记录保留；pending 幂等 | 已覆盖 | kf_learning::abandonCompletedTaskRejectedKeepsRecord / abandonPendingTaskIsIdempotentNoOp / abandonDeletesPendingRecord |

## 10. 题库与测试系统（QUIZ）— A11 已实现；B09 已接入组卷答题界面（专项/章节/综合/错题强化）；FIX-01 改为 JSON 评分契约

| 编号 | 用例 | 优先级 | 层 | 关键预期 | 状态 | 现有映射 |
|---|---|---|---|---|---|---|
| QUIZ-001 单选唯一正确答案 | P0 | L2 | JSON 单选判定正确 | 已覆盖 | kf_quiz::singleChoiceJsonGrading / submitCorrectAnswer |
| QUIZ-002 多选答案集合比较 | P0 | L2 | 多选集合判定 | 已覆盖 | kf_quiz::multipleChoiceGrading |
| QUIZ-003 判断 / 填空评分 | P1 | L2 | 判断别名、填空规范化 | 已覆盖 | kf_quiz::trueFalseJsonGradingAcceptsAliases / fillBlankJsonGradingNormalizesText |
| QUIZ-004 空答案 / 错误答案 | P1 | L2 | 空答案数组报错；错答判错 | 已覆盖 | kf_quiz::emptyAnswerArrayReturnsError / submitWrongAnswer |
| QUIZ-005 大小写、空格、标点标准化 | P1 | L2 | 折叠空白、忽略大小写 | 已覆盖 | kf_quiz::fillBlankJsonGradingNormalizesText |
| QUIZ-006 缺答案 / 缺解析 / 缺知识点映射 | P1 | L2 | — | 待补测 | — |
| QUIZ-007 证据缺失不得发布正式题 | P0 | L2 | 未审核题不进正式卷 | 已覆盖 | kf_quiz::emptyVerificationStatusDefaultsToDraft / draftQuestionExcludedFromVerifiedPool |
| QUIZ-008 重复题目识别 | P2 | L2 | — | 待补测 | — |
| QUIZ-009 随机组卷固定种子 | P1 | L2 | 确定性组卷 | 已覆盖 | kf_quiz::composeQuizRandomSelection（FIX-04 改确定性）；B09 kf_quizengine::sameSeedReproducesPaper / composePersistsPaperAndReloadsQuestions |
| QUIZ-010 难度分布 / 知识点覆盖率 | P1 | L2 | 蓝图占比精确、覆盖优先、不可达如实报 | 已覆盖 | B09 kf_quizengine::comprehensiveRespectsDifficultyMix / topicModeSpreadsOverKnowledge / coverageUnreachableIsReported / coverageTargetMetWhenEnough |
| QUIZ-011 题目数量不足明确提示 | P1 | L2 | 给提示 | 已覆盖 | kf_quiz::noVerifiedQuestionsReturnsHint；B09 kf_quizengine::poolTooSmallIsReported（可用 X/请求 Y）/ unverifiedQuestionsExcluded / difficultyBandEmptyIsReported / typeFilterEmptyIsReported |
| QUIZ-012 重复提交幂等 | P1 | L2 | 幂等 | 已覆盖 | kf_quiz::sessionIdempotentPerQuestion |
| QUIZ-013 中途退出与恢复 | P1 | L2 | — | 待补测 | — |
| QUIZ-014 成绩计算 | P1 | L2 | 会话汇总 | 已覆盖 | kf_quiz::sessionAggregation |
| QUIZ-015 历史测试记录 | P2 | L2 | 重启保留 | 已覆盖 | kf_integration::quizStatsAfterRestart |
| QUIZ-016 题目数据损坏必须报错而非判错（FIX-01 F-02） | P0 | L2 | ParseError | 已覆盖 | kf_quiz::invalidJsonReturnsParseError |
| QUIZ-017 作答下标越界 / 格式非法报错（FIX-01 F-02） | P0 | L2 | InvalidArgument | 已覆盖 | kf_quiz::answerIndexOutOfRangeReturnsError / userAnswerOutOfRangeReturnsError / userAnswerMalformedReturnsError |
| QUIZ-018 专项 / 章节 / 综合 / 错题强化四种取池（B09） | P0 | L2 | 范围各自独立 | 已覆盖 | kf_quizengine::chapterScopeOnlyIncludesSubtree / wrongRetryOnlyIncludesWrongQuestions / wrongRetryOrdersByWrongCount |
| QUIZ-019 组卷缺口如实报告（B09） | P0 | L2 | 七态 + 数字说明 | 已覆盖 | kf_quizengine::poolTooSmallIsReported / difficultyBandEmptyIsReported / typeFilterEmptyIsReported / coverageUnreachableIsReported |
| QUIZ-020 试卷留痕与卷面还原（B09） | P1 | L2 | 原序还原、历史新→旧 | 已覆盖 | kf_quizengine::composePersistsPaperAndReloadsQuestions / historyOrdersNewestFirst / previewDoesNotPersist |
| QUIZ-021 组卷答题界面端到端（B09） | P1 | L3 | 组卷→作答→判分→交卷 | 已覆盖 | kf_ui::quizPageComposesAndGradesAnswers / quizPageStatesServiceUnavailable |
| QUIZ-018 审核状态词表与默认值（FIX-01 F-01/F-43） | P0 | L2 | 空→draft；非法→拒绝 | 已覆盖 | kf_quiz::emptyVerificationStatusDefaultsToDraft / invalidVerificationStatusRejected / explicitVerifiedStatusKept |

## 11. 错题、复习和掌握度（REVIEW）— A12 错题本、B06 SM-2、B07 掌握度已实现

| 编号 | 用例 | 优先级 | 层 | 关键预期 | 状态 | 现有映射 |
|---|---|---|---|---|---|---|
| REVIEW-001 错题自动记录 / 重复错误 | P1 | L2 | 错题聚合正确 | 已覆盖 | kf_stats::wrongQuestionsAggregated |
| REVIEW-002 答对后状态更新 / 再次答错 | P1 | L2 | 状态可更新 | 部分 | kf_stats::wrongQuestionsAggregated |
| REVIEW-003 重复练习不覆盖历史 | P0 | L2 | 历史不被覆盖 | 部分 | kf_stats::wrongQuestionsAggregated / kf_integration::quizStatsAfterRestart |
| REVIEW-004 SM-2 评分边界与 EF 下限 | P1 | L2 | — | 已覆盖 | kf_review::invalidQualityAndDateAreRejected / easeFactorHasFloor |
| REVIEW-005 复习间隔与到期计算 | P1 | L2 | — | 已覆盖 | kf_review::first/second/thirdSuccess* + leapDayAndMonthBoundary + dueQueueFiltersAndOrders |
| REVIEW-006 时区变化 | P2 | L2 | — | 待实现 | — |
| REVIEW-007 学习记录缺失 | P1 | L2 | 空数据不报错 | 部分 | kf_stats::emptySubjectReturnsZero |
| REVIEW-008 历史题目删除后的引用 | P1 | L2 | 级联清理 | 已覆盖 | kf_quiz::deleteCascades |
| REVIEW-009 掌握度变化 | P1 | L2 | — | 已覆盖 | kf_mastery::perfectQuizIsHighButShrunk / recentFailuresPullScoreDown / stateSurvivesReload |
| REVIEW-010 复习历史保护 | P0 | L2 | — | 已覆盖 | review_records 只增不改（kf_review::gradeWritesRecordAndState）；kf_adaptive 保留 completed/locked 且 plan_revisions 只增 |
| REVIEW-011 算法版本升级可追溯 | P1 | L2 | — | 已覆盖 | review_records.algorithm_version + review_states.algorithm_version（`b06-sm2-v1`）；kf_mastery 断言 `b07-mastery` |
| REVIEW-012 固定输入验证（禁随机结果） | P1 | L2 | 相同输入→相同输出 | 已覆盖 | kf_stats::summaryAggregates |

## 12. LEDA / Adaptive Pacing（PACING）— 待实现（B12，算法文档先行）

| 编号 | 用例 | 优先级 | 状态 |
|---|---|---|---|
| PACING-001 T1 空数据 → insufficient_data | P0 | 待实现 |
| PACING-002 T2 吃力 → struggle / factor 0.7 | P0 | 待实现 |
| PACING-003 T3 倦怠 → burnout_risk / factor 0.6 | P0 | 待实现 |
| PACING-004 T4 超载 → overloaded 按实际重算 | P0 | 待实现 |
| PACING-005 T5 样本不足 → insufficient 信号 | P0 | 待实现 |
| PACING-006 T6 反复错误 → split_suggestions ≤10min | P1 | 待实现 |
| PACING-007 T7 冲突信号不误判 | P0 | 待实现 |
| PACING-008 T8 异常数据剔除 | P1 | 待实现 |
| PACING-009 单次耗时过长不得判倦怠 | P0 | 待实现 |
| PACING-010 缺失数据不得当零 | P0 | 待实现 |
| PACING-011 建议含触发信号/数值/阈值 | P0 | 待实现 |
| PACING-012 自动调整不破坏已完成任务 | P0 | 待实现 |
| PACING-013 用户拒绝/关闭/恢复自适应 | P1 | 待实现 |
| PACING-014 连续调整防抖与上限 | P1 | 待实现 |
| PACING-015 调整历史可撤销 | P1 | 待实现 |
| PACING-016 算法版本变更可追溯 | P1 | 待实现 |
| PACING-017 正确率下降/完成率下降信号 | P1 | 待实现 |
| PACING-018 模型解释文案不影响判定 | P1 | 待实现 |

## 13. LLM 可选增强模块（LLM）— N/A

全仓无实现：仅 `ErrorCode::LlmUnavailable` 与 `userMessage()` 空文案（`test_smoke.cpp:81-83` 已覆盖该错误码语义）。**不为测试引入新功能**。若后续批次实现 LLM，按需求清单补齐 18 项（默认关闭、无凭据、凭据错误、网络不可用、超时、429、500、空内容、非法 JSON、Schema 不符、无/错证据锚点、超长、模型不可用、取消、重试、降级、不改变知识存在性、不覆盖用户数据），编号预留 `LLM-001`～`LLM-018`。

## 14. 统计和报告（STAT）— A12 基础统计已实现；B10 可视化 / C06 导出待实现

| 编号 | 用例 | 优先级 | 层 | 关键预期 | 状态 | 现有映射 |
|---|---|---|---|---|---|---|
| STAT-001 日/周/月统计与边界日期 | P1 | L2 | — | 部分 | kf_stats::summaryAggregates（仅日维度） |
| STAT-002 学习时长 / 完成率 / 正确率 | P1 | L2 | 汇总正确 | 已覆盖 | kf_stats::summaryAggregates |
| STAT-003 掌握度 / 错题变化 | P1 | L2 | 错题聚合 | 部分 | kf_stats::wrongQuestionsAggregated（掌握度属 B07） |
| STAT-004 无数据状态 | P1 | L2 | 返回零值而非报错 | 已覆盖 | kf_stats::emptySubjectReturnsZero |
| STAT-005 大数据量汇总 | P2 | L2 | — | 待补测 | — |
| STAT-006 与底层学习记录可核对 | P0 | L2 | 与记录表一致 | 已覆盖 | kf_stats::summaryAggregates / kf_integration::quizStatsAfterRestart |
| STAT-007 PDF / CSV 导出 | P2 | L2 | — | 待实现 | C06 |
| STAT-008 中文字体与特殊字符 | P2 | L2 | — | 待实现 | C06 |
| STAT-009 导出文件损坏 / 中断 | P2 | L2 | — | 待实现 | C06 |

## 15. 文件导入（IMPORT）— 待实现（C01–C03）

| 编号 | 用例 | 优先级 | 状态 |
|---|---|---|---|
| IMPORT-001 PDF | P1 | 待实现 |
| IMPORT-002 TXT / Markdown / HTML | P1 | 待实现 |
| IMPORT-003 DOCX / EPUB | P2 | 待实现 |
| IMPORT-004 空文件 / 超大文件 / 损坏文件 | P1 | 待实现 |
| IMPORT-005 加密 PDF / 扫描 PDF 提示 | P1 | 待实现 |
| IMPORT-006 中文文件名 / 特殊字符路径 | P1 | 待实现 |
| IMPORT-007 格式伪装 | P2 | 待实现 |
| IMPORT-008 重复导入 / 取消 / 解析失败报告 | P1 | 待实现 |
| IMPORT-009 页码 / 段落定位与来源引用 | P0 | 待实现 |
| IMPORT-010 导入后删除原文件 | P2 | 待实现 |
| IMPORT-011 文件权限不足 | P1 | 待实现 |

## 16. 多主题和数据隔离（MULTI）

| 编号 | 用例 | 优先级 | 状态 | 现有映射 |
|---|---|---|---|---|
| MULTI-001 创建同名主题被拒 | P1 | 已覆盖 | kf_subjects / kf_database |
| MULTI-002 不同主题相同知识点可共存 | P1 | 部分 | KP 用例按 subject 隔离 |
| MULTI-003 跨主题引用 / 合并 | P1 | 待实现 | — |
| MULTI-004 跨主题删除 | P1 | 待补测 | — |
| MULTI-005 切换 / 同时打开多主题 | P1 | 待补测 | — |
| MULTI-006 主题归档 / 恢复后数据完整 | P1 | 待补测 | — |
| MULTI-007 数据关联完整性 | P0 | 待补测 | — |

## 17. 备份、恢复和升级（BACKUP）— 待实现（C07）

| 编号 | 用例 | 优先级 | 状态 |
|---|---|---|---|
| BACKUP-001 完整备份 / 增量备份（若实现） | P1 | 待实现 |
| BACKUP-002 备份中断 / 备份文件损坏 | P1 | 待实现 |
| BACKUP-003 恢复到空目录 / 已有数据目录 | P0 | 待实现 |
| BACKUP-004 恢复版本不匹配 / 失败回滚 | P0 | 待实现 |
| BACKUP-005 重复恢复 | P1 | 待实现 |
| BACKUP-006 恢复后完整性校验 | P0 | 待实现 |
| BACKUP-007 跨平台备份恢复 | P1 | 待实现 |
| BACKUP-008 升级前后数据一致 / 旧版本迁移 | P0 | 待实现 |
| BACKUP-009 升级失败与回滚 | P0 | 待实现 |

## 18. 跨平台（PLAT）

| 编号 | 用例 | 优先级 | 平台 | 状态 |
|---|---|---|---|---|
| PLAT-001 Windows 10/11 x64 MSVC 构建 | P0 | Win | 部分（CI 编译） |
| PLAT-002 Qt DLL 部署与任意目录运行 | P0 | Win | 待补测 |
| PLAT-003 无管理员权限运行 | P1 | Win | 待补测 |
| PLAT-004 中文路径 / 空格 / 特殊字符 | P1 | Win | 待补测 |
| PLAT-005 文件对话框 | P1 | Win | 待补测（D1 归 A13） |
| PLAT-006 DPI 100/125/150/200% 与多显示器 | P1 | Win | 待补测（D1 归 A13） |
| PLAT-007 深色模式 / 正常卸载与数据保留 | P2 | Win | 待补测 |
| PLAT-008 macOS 14.0 最低版本运行 | P1 | mac | 待补测 |
| PLAT-009 Apple Silicon / Intel（若声明支持） | P1 | mac | 部分（arm64 CI 非阻断） |
| PLAT-010 DMG 安装 / Gatekeeper / 应用目录运行 | P1 | mac | 待补测 |
| PLAT-011 文件访问权限 / Retina / 深色模式 | P1 | mac | 待补测 |
| PLAT-012 退出清理 / 应用升级 / 数据目录权限 | P1 | mac | 待补测 |
| PLAT-013 三车道 CI 编译 + CTest | P0 | 全部 | 部分（FIX-02 验收 run 49202455431 三车道全 success；FIX-01 49198847336、B01 49188063642 亦全 success；arm64 车道已改为编译失败即阻断） |

## 19. 性能与稳定性（PERF）

| 编号 | 用例 | 优先级 | 状态 |
|---|---|---|---|
| PERF-001 冷启动 / 热启动 | P1 | 待补测 |
| PERF-002 DB 初始化耗时 | P1 | 待补测 |
| PERF-003 大量主题 / 资料 / 知识点 / 树 | P1 | 待补测 |
| PERF-004 大量学习记录 / 题目 / 错题 | P2 | 待实现（依赖 A10–A12） |
| PERF-005 网络任务并发 | P1 | 待补测 |
| PERF-006 NLP 长文本 | P1 | 待补测 |
| PERF-007 长时间运行 / 内存增长 / CPU | P1 | 待补测 |
| PERF-008 UI 卡顿 / UI 线程阻塞 | P1 | 待补测 |
| PERF-009 DB 锁竞争 | P1 | 待补测 |
| PERF-010 退出清理 | P1 | 待补测 |
| PERF-011 可重复性能数据集 | P1 | 待补测 |
| PERF-012 记录数据规模/硬件/OS/耗时/峰值内存/CPU/失败次数/UI 响应 | P1 | 待补测 |

## 20. 安全与隐私（SEC）

| 编号 | 用例 | 优先级 | 状态 |
|---|---|---|---|
| SEC-001 不上传本地学习数据 / 无未授权遥测 | P0 | 待补测 |
| SEC-002 日志不泄露 API Key | P0 | 待补测 |
| SEC-003 配置不明文保存敏感凭据 | P1 | 待补测（代码约定已有） |
| SEC-004 HTML 内容不执行为应用代码 | P0 | 待补测 |
| SEC-005 外部链接安全打开 | P1 | 待补测 |
| SEC-006 路径穿越 / 非法文件名 | P1 | 待补测 |
| SEC-007 超大响应（同 ACQ-009） | P1 | 待补测 |
| SEC-008 恶意 HTML | P1 | 待补测 |
| SEC-009 SQL 注入输入 | P1 | 待补测（参数绑定已实现） |
| SEC-010 本地数据权限 / 临时文件清理 | P1 | 待补测 |
| SEC-011 异常日志脱敏 | P1 | 待补测 |
| SEC-012 LLM 发送前用户授权 | P1 | N/A（无 LLM） |

## 21. 端到端用户旅程（E2E）

每条必须记录：前置条件、测试数据、操作步骤、预期结果、数据库验证、日志验证、失败判定、自动化方式、执行平台。

| 编号 | 旅程 | 前置 | 数据 | 关键预期 | DB / 日志验证 | 自动化 | 平台 | 状态 |
|---|---|---|---|---|---|---|---|---|
| E2E-001 | 首次启动→建主题→搜索→采集→解析→提取→确认→建树 | 空数据目录 | 本地 HTTP fixture + 固定语料 | 候选均可追溯，树结构合法 | resources/status、knowledge_points/source、采集任务日志 | 部分自动化 | mac/win | 部分：采集/解析/提取底层已实现（kf_acquisition / kf_parsing / kf_nlp），UI 无采集入口 |
| E2E-002 | 生成计划→今日任务→开始→暂停→恢复→完成→重启验证 | 已确认知识库 | 固定知识点集 | 任务不丢，时长正确，重启后状态一致 | daily_tasks/status、study_records | 已自动化（部分） | mac/win | 部分：kf_integration::planRegenerateKeepsCompletedAcrossRestart + kf_plan / kf_learning 覆盖；UI 仍为占位页 |
| E2E-003 | 学习→测试→答错→错题本→再练→掌握度变化 | 题库可用 | 固定题目集 | 错题记录准确，历史不覆盖 | question_records、review_records | 已自动化（部分） | mac/win | 部分：kf_integration::happyPath_quizAfterLearning / quizStatsAfterRestart + kf_quiz / kf_stats 覆盖；掌握度变化属 B07 |
| E2E-004 | 连续多日→LEDA 分析→建议→用户确认→调计划 | ≥14 天行为数据 | 固定 Clock 数据 | 建议可解释，已完成任务不动 | 评估记录、daily_tasks | 待建 | mac/win | 待实现（B12） |
| E2E-005 | 采集中断网→失败/暂停→恢复重试→不重复 | 本地 fixture 可控断网 | 同一 URL | 失败有因，恢复后不重复入库 | resources/status、error_message | 已自动化（部分） | mac/win | 部分：kf_acquisition 覆盖状态码/超时/取消/重试/去重 |
| E2E-006 | 多主题→分别导入→建树→切换→隔离 | 多主题 | 每主题独立资料 | 数据不串主题 | 按 subject_id 核对 | 待建 | mac/win | 待实现（C01） |
| E2E-007 | 升级旧库→迁移→历史数据→正常学习 | v1/v2 真实旧库文件 | 含历史记录 | 数据一致，学习可用 | user_version、逐表比对 | 已自动化（部分） | mac/win | 部分：kf_database::v1DatabaseIsUpgradedToV5 / v4DatabaseIsUpgradedToV5 覆盖迁移路径；真机升级演练与回滚未做 |
| E2E-008 | 完整备份→删数据→恢复→全量核对 | 有完整知识库 | 备份文件 | 资料/树/计划/记录全部恢复 | 逐表 checksum | 待建 | mac/win | 待实现（C07） |
| E2E-009 | LLM 不可用→核心流程继续 | — | — | 传统算法降级 | — | N/A | — | N/A（无 LLM 实现） |
| E2E-010 | 双平台安装→启动→主要流程→退出→重启 | 安装包 | 固定主题 | 数据持久化，无崩溃 | DB + 日志 | 人工+脚本 | mac/win | 待实现（真机未执行） |

## 22. 用例统计（当前口径）

| 状态 | 数量 | 说明 |
|---|---:|---|
| 已覆盖 | 109 | 有真实断言，且在 FIX-02 整改后的当前提交实测通过 |
| 部分 | 36 | 功能已实现但验收子项不全（如组卷确定性、B06/B07 未交付） |
| 待补测 | 95 | 功能已实现、无自动化测试（含带括号说明的行） |
| 待实现 | 63 | 对应批次未交付（B02–B12、C00–C10 及 E2E 剩余旅程） |
| N/A | 2 | LLM 模块、E2E-009 等当前无实现且不引入 |
| 合计登记 | 305 | 唯一编号，含 E2E 10 条；随 T3 补测与各批次交付滚动更新 |

统计口径：按本文档表格中唯一编号行计数；`LLM-001`～`LLM-018` 为预留编号，未计入。

> **注意（2026-12-14 B09 后）**：上表数字仍为 FIX-02 时点口径，B02–B09 交付后未逐行重算（各节「状态」列已按批次更新）。对外汇报请引用 `docs/TEST_AUTOMATION.md` §2 的实测套件/用例数，不要引用上表合计。
