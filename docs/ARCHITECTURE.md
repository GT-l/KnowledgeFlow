# KnowledgeFlow 技术架构设计

## 1. 架构原则

- 分层、模块化、可测试。
- UI 不直接访问数据库或网络。
- 算法服务不依赖 QWidget。
- 业务规则不散落在页面回调中。
- 外部搜索源通过 Provider 抽象。
- NLP 算法可替换，输出保留证据和置信度。
- 所有长任务异步执行，可取消、可报告进度。
- 数据库访问遵循 Qt SQL 连接线程归属规则。

## 2. 建议分层

### Presentation
Widgets、ViewModels/Presenters、导航和页面状态。

### Application
用例编排，例如 CreateSubject、CollectResources、BuildKnowledgeCandidates、GenerateStudyPlan、SubmitQuiz。

### Domain
实体、值对象、领域服务、业务规则和 Repository 接口。

### Infrastructure
SQLite Repository、HTTP Client、Search Provider、HTML Parser、文件解析、日志和配置。

依赖方向：Presentation → Application → Domain；Infrastructure 实现 Domain/Application 所需接口。Domain 不依赖 Qt UI 或具体数据库实现。

## 3. 核心模块

### Subject
主题生命周期和主题级配置。

### Acquisition
搜索 Provider、请求队列、限流、重试、取消、来源元数据。

### Parsing
HTML 正文提取、文本清洗、段落结构和定位信息。

### NLP
语言识别、分词、停用词、术语候选、TF-IDF、TextRank、相似度。

### Knowledge
知识点候选、人工审核、分类、关系、知识树和证据引用。

### Planning
时间预算、任务估时、DAG 顺序、容量分配、重排。

### Learning
学习会话、学习耗时、任务完成状态。

### Quiz
题目模板、题库、组卷、作答、答案校验和解析。

### Review
SM-2、复习队列、掌握度模型。

### Statistics
学习时长、完成率、正确率、掌握趋势。

## 4. 关键接口建议

接口以职责为准，命名可按项目代码风格调整。

```cpp
class ISearchProvider {
public:
    virtual ~ISearchProvider() = default;
    virtual SearchResult search(const SearchRequest& request,
                                CancellationToken token) = 0;
};

class IResourceRepository {
public:
    virtual ~IResourceRepository() = default;
    virtual Result<ResourceId> save(const Resource& resource) = 0;
    virtual Result<Resource> findById(ResourceId id) = 0;
};

class IKeywordExtractor {
public:
    virtual ~IKeywordExtractor() = default;
    virtual KeywordExtractionResult extract(const Document& document) = 0;
};

class IKnowledgeCandidateService {
public:
    virtual ~IKnowledgeCandidateService() = default;
    virtual CandidateResult buildCandidates(SubjectId subjectId) = 0;
};

class IStudyPlanGenerator {
public:
    virtual ~IStudyPlanGenerator() = default;
    virtual PlanGenerationResult generate(const PlanRequest& request) = 0;
};
```

注意：以上是接口方向示例。真正落地时需结合项目的错误类型、异步模型、所有权和取消机制统一设计，不要机械复制造成接口不适配。

## 5. 数据流

### 资料采集
SearchRequest → SearchProvider → ResourceMetadata → HTTP Fetch → Parser → CleanDocument → ResourceRepository。

### 知识提取
CleanDocument → Language/Tokenizer → KeywordExtractor → CandidateGenerator → Evidence Mapping → Candidate Review UI → KnowledgeRepository。

### 学习计划
ConfirmedKnowledge + DependencyGraph + UserConstraints → Topological Ordering → Duration Estimation → Capacity Allocation → DailyTaskRepository。

### 测试
VerifiedQuestionBank → Quiz Blueprint → Quiz Session → Answer Validation → QuestionRecord → Mastery/Review Update。

## 6. 数据库核心表建议

### subjects
id、name、keyword、description、status、created_at、updated_at。

### resources
id、subject_id、title、url、source_name、author、published_at、fetched_at、content、content_hash、language、status、error_message。

### resource_segments
id、resource_id、segment_index、heading、content、start_offset、end_offset、page_number。

### knowledge_points
id、subject_id、parent_id、name、description、content、difficulty、estimated_minutes、importance、review_status、created_at、updated_at。

### knowledge_sources
id、knowledge_id、resource_id、segment_id、evidence_text、evidence_start、evidence_end、relation_type。

### knowledge_relations
id、source_knowledge_id、target_knowledge_id、relation_type、confidence、source_type、review_status。

### study_plans
id、subject_id、start_date、end_date、daily_minutes、review_ratio、status、created_at。

### daily_tasks
id、plan_id、date、task_type、knowledge_id、estimated_minutes、status、sort_order、locked_by_user。

### questions
id、subject_id、knowledge_id、question_type、content、answer_data、explanation、difficulty、source_id、verification_status。

### question_records
id、question_id、session_id、user_answer、is_correct、duration_seconds、answered_at。

### study_records
id、knowledge_id、task_id、started_at、completed_at、duration_seconds、result。

### review_records
id、knowledge_id、quality、previous_interval、next_interval、ease_factor、reviewed_at、algorithm_version。

后续表可按阶段扩展。字段类型、约束、索引和迁移脚本必须由实现阶段具体化。

## 7. 数据库规范

- 所有结构变更必须使用版本化迁移。
- 外键约束应启用并测试。
- 日期时间统一存储 UTC 或明确统一的 ISO 8601 格式，界面按本地时区展示。
- 需要唯一性的内容哈希建立合理索引，但不能错误地将同一 URL 的不同版本永久视为相同。
- 搜索全文索引与原始数据保持一致。
- Repository 不返回裸 SQL 连接给 UI。
- 多线程数据库访问使用独立连接或明确串行化策略。
- 事务边界由用例层明确控制。

## 8. 网络采集可靠性

- 搜索 Provider 可插拔，不将某一家搜索 API 写死在业务逻辑中。
- API Key 不写入源码和仓库。
- 设置超时、限流、重试上限和取消。
- 处理 HTTP 状态码、重定向、编码和内容类型。
- 限制单页大小和总采集量。
- 尊重网站条款、robots.txt 和访问频率。
- 对登录墙、付费墙、验证码和访问拒绝不尝试绕过。
- 采集失败应保留原因，不伪造成功内容。

## 9. 算法边界

TF-IDF/TextRank 能发现关键词，但不能保证关键词就是完整知识点。
聚类能按文本相似性分组，但不能保证分组符合教学逻辑。
共现不能直接证明前置依赖。
SM-2 是复习调度算法，不是完整的知识理解测量模型。
自动题目生成必须基于可验证模板和答案校验，不允许随机替换词语后直接发布。

所有算法输出至少记录：算法名称、版本、参数、输入范围、输出分数/置信度、证据和人工确认状态。

## 10. 可观测性

日志应包含任务 ID、主题 ID、阶段、耗时和错误类型，不记录 API Key、私人内容或不必要的完整网页正文。

长任务需要进度事件：queued、running、progress、completed、failed、cancelled。
