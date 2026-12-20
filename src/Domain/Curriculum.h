#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include "Domain/DependencyGraph.h"

namespace kf
{
namespace domain
{

/// 生成内容来源标记：所有新生成的课程/章节/知识点必须显式落库。
enum class ContentOrigin
{
    SourceQuote,     ///< 公开资料原文摘录
    SystemSummary,   ///< 规则/统计整理
    PackSeed,        ///< 领域包框架种子
    ModelGenerated,  ///< LLM 生成
    Hybrid,          ///< LLM + 资料混合整理
    UserEdited       ///< 用户修改（最高保护级别）
};

inline QString toString(ContentOrigin origin)
{
    switch (origin)
    {
    case ContentOrigin::SourceQuote: return QStringLiteral("source_quote");
    case ContentOrigin::SystemSummary: return QStringLiteral("system_summary");
    case ContentOrigin::PackSeed: return QStringLiteral("pack_seed");
    case ContentOrigin::ModelGenerated: return QStringLiteral("model_generated");
    case ContentOrigin::Hybrid: return QStringLiteral("hybrid");
    case ContentOrigin::UserEdited: return QStringLiteral("user_edited");
    }
    return QStringLiteral("system_summary");
}

inline ContentOrigin contentOriginFrom(const QString &text)
{
    if (text == QStringLiteral("source_quote")) return ContentOrigin::SourceQuote;
    if (text == QStringLiteral("pack_seed")) return ContentOrigin::PackSeed;
    if (text == QStringLiteral("model_generated")) return ContentOrigin::ModelGenerated;
    if (text == QStringLiteral("hybrid")) return ContentOrigin::Hybrid;
    if (text == QStringLiteral("user_edited")) return ContentOrigin::UserEdited;
    return ContentOrigin::SystemSummary;
}

enum class LessonStatus
{
    Draft,
    Generating,
    Ready,
    Failed
};

inline QString toString(LessonStatus status)
{
    switch (status)
    {
    case LessonStatus::Draft: return QStringLiteral("draft");
    case LessonStatus::Generating: return QStringLiteral("generating");
    case LessonStatus::Ready: return QStringLiteral("ready");
    case LessonStatus::Failed: return QStringLiteral("failed");
    }
    return QStringLiteral("draft");
}

/// 结构化教学章节类型（E12-D 起共 16 项）；LearnabilityGate 要求 objective/principle/example/self_check 必备。
enum class SectionType
{
    Concept,
    Objective,
    Why,
    Principle,
    Formula,
    Steps,
    Example,
    ExampleWalkthrough,
    Comparison,
    Pitfall,
    Relation,
    Practice,
    SelfCheck,
    Summary,
    Further,
    Source
};

/// 旧 E12-D 的 16 项全量章节数（仅用于兼容旧课程数据/旧夹具）。
/// E12-R-C 起新课程按教学策略动态生成模块（见 Domain/TeachingStrategy.h），不再固定 16 项。
constexpr int kLessonSectionCount = 16;

inline QString toString(SectionType type)
{
    switch (type)
    {
    case SectionType::Concept: return QStringLiteral("concept");
    case SectionType::Objective: return QStringLiteral("objective");
    case SectionType::Why: return QStringLiteral("why");
    case SectionType::Principle: return QStringLiteral("principle");
    case SectionType::Formula: return QStringLiteral("formula");
    case SectionType::Steps: return QStringLiteral("steps");
    case SectionType::Example: return QStringLiteral("example");
    case SectionType::ExampleWalkthrough: return QStringLiteral("example_walkthrough");
    case SectionType::Comparison: return QStringLiteral("comparison");
    case SectionType::Pitfall: return QStringLiteral("pitfall");
    case SectionType::Relation: return QStringLiteral("relation");
    case SectionType::Practice: return QStringLiteral("practice");
    case SectionType::SelfCheck: return QStringLiteral("self_check");
    case SectionType::Summary: return QStringLiteral("summary");
    case SectionType::Further: return QStringLiteral("further");
    case SectionType::Source: return QStringLiteral("source");
    }
    return QStringLiteral("objective");
}

/// 16 项教学结构的中文标签（章节导航与卡片标题共用）。
inline QString sectionTypeLabel(SectionType type)
{
    switch (type)
    {
    case SectionType::Concept:            return QStringLiteral("概念卡");
    case SectionType::Objective:          return QStringLiteral("学习目标");
    case SectionType::Why:                return QStringLiteral("为什么学");
    case SectionType::Principle:          return QStringLiteral("原理解释");
    case SectionType::Formula:            return QStringLiteral("公式");
    case SectionType::Steps:              return QStringLiteral("步骤");
    case SectionType::Example:            return QStringLiteral("示例");
    case SectionType::ExampleWalkthrough: return QStringLiteral("示例讲解");
    case SectionType::Comparison:         return QStringLiteral("对比表");
    case SectionType::Pitfall:            return QStringLiteral("常见误区");
    case SectionType::Relation:           return QStringLiteral("知识关联");
    case SectionType::Practice:           return QStringLiteral("练习");
    case SectionType::SelfCheck:          return QStringLiteral("自测");
    case SectionType::Summary:            return QStringLiteral("总结");
    case SectionType::Further:            return QStringLiteral("延伸阅读");
    case SectionType::Source:             return QStringLiteral("资料来源");
    }
    return QStringLiteral("章节");
}

inline SectionType sectionTypeFromString(const QString &text)
{
    if (text == QStringLiteral("concept")) return SectionType::Concept;
    if (text == QStringLiteral("why")) return SectionType::Why;
    if (text == QStringLiteral("principle")) return SectionType::Principle;
    if (text == QStringLiteral("formula")) return SectionType::Formula;
    if (text == QStringLiteral("steps")) return SectionType::Steps;
    if (text == QStringLiteral("example")) return SectionType::Example;
    if (text == QStringLiteral("example_walkthrough")) return SectionType::ExampleWalkthrough;
    if (text == QStringLiteral("comparison")) return SectionType::Comparison;
    if (text == QStringLiteral("pitfall")) return SectionType::Pitfall;
    if (text == QStringLiteral("relation")) return SectionType::Relation;
    if (text == QStringLiteral("practice")) return SectionType::Practice;
    if (text == QStringLiteral("self_check")) return SectionType::SelfCheck;
    if (text == QStringLiteral("summary")) return SectionType::Summary;
    if (text == QStringLiteral("further")) return SectionType::Further;
    if (text == QStringLiteral("source")) return SectionType::Source;
    return SectionType::Objective;
}

/// 16 项教学结构的固定展示/落库顺序（概念 → 目标 → 原理 → 示例 → 练习 → 自测 → 总结 → 来源）。
inline QList<SectionType> allSectionTypes()
{
    return { SectionType::Concept, SectionType::Objective, SectionType::Why,
             SectionType::Principle, SectionType::Formula, SectionType::Steps,
             SectionType::Example, SectionType::ExampleWalkthrough,
             SectionType::Comparison, SectionType::Pitfall, SectionType::Relation,
             SectionType::Practice, SectionType::SelfCheck, SectionType::Summary,
             SectionType::Further, SectionType::Source };
}

/// E12-R-C 六类教学策略（原 4 类模板向后兼容，新增自然科学 / 实践技能）。
/// 值顺序保持既有 4 项不变，避免影响已落库/测试中的枚举序号。
enum class DomainTemplate
{
    Programming,    ///< 编程与软件工程：示例必须有可复制代码块
    Math,           ///< 数学与计算：公式与推导优先
    Theory,         ///< 理论与人文知识：概念/关系/对比优先
    Engineering,    ///< 工程技术：步骤/实践/约束优先
    NaturalScience, ///< 自然科学：现象/机制/实例优先
    PracticeSkill   ///< 实践技能：步骤/练习/失误纠正优先
};

inline QString toString(DomainTemplate t)
{
    switch (t)
    {
    case DomainTemplate::Programming: return QStringLiteral("programming");
    case DomainTemplate::Math: return QStringLiteral("math");
    case DomainTemplate::Theory: return QStringLiteral("theory");
    case DomainTemplate::Engineering: return QStringLiteral("engineering");
    case DomainTemplate::NaturalScience: return QStringLiteral("natural_science");
    case DomainTemplate::PracticeSkill: return QStringLiteral("practice_skill");
    }
    return QStringLiteral("theory");
}

inline DomainTemplate domainTemplateFrom(const QString &text)
{
    if (text == QStringLiteral("programming")) return DomainTemplate::Programming;
    if (text == QStringLiteral("math")) return DomainTemplate::Math;
    if (text == QStringLiteral("engineering")) return DomainTemplate::Engineering;
    if (text == QStringLiteral("natural_science") || text == QStringLiteral("science"))
        return DomainTemplate::NaturalScience;
    if (text == QStringLiteral("practice_skill")) return DomainTemplate::PracticeSkill;
    return DomainTemplate::Theory;
}

inline QString domainTemplateLabel(DomainTemplate t)
{
    switch (t)
    {
    case DomainTemplate::Programming: return QStringLiteral("编程与软件工程");
    case DomainTemplate::Math: return QStringLiteral("数学与计算");
    case DomainTemplate::Theory: return QStringLiteral("理论与人文知识");
    case DomainTemplate::Engineering: return QStringLiteral("工程技术");
    case DomainTemplate::NaturalScience: return QStringLiteral("自然科学");
    case DomainTemplate::PracticeSkill: return QStringLiteral("实践技能");
    }
    return QStringLiteral("理论与人文知识");
}

inline bool isMandatorySection(SectionType type)
{
    return type == SectionType::Objective || type == SectionType::Principle
        || type == SectionType::Example || type == SectionType::SelfCheck;
}

struct SectionDraft
{
    SectionType type = SectionType::Objective;
    QString content;
    QString evidenceJson = QStringLiteral("[]");
    ContentOrigin origin = ContentOrigin::SystemSummary;
};

struct LessonDraft
{
    QString title;
    QString moduleTitle;
    QStringList goals;
    int estimatedMinutes = 15;
    int difficulty = 1;
    /// 先修课时标题（展示用）与先修知识点键（落库 prerequisite_lesson_ids_json 用）。
    QStringList prerequisiteTitles;
    QStringList prerequisiteKeys;
    QStringList knowledgeKeys;
    QList<SectionDraft> sections;
    ContentOrigin origin = ContentOrigin::SystemSummary;
};

struct ModuleDraft
{
    QString title;
    QString description;
    QString learningGoal;
    QList<LessonDraft> lessons;
    ContentOrigin origin = ContentOrigin::SystemSummary;
};

struct GapItem
{
    QString id;
    QString severity = QStringLiteral("warning");
    QString category;
    QString detail;
    QString suggestedAction;
};

struct ValidationReport
{
    double qualityScore = 0.0;
    double evidenceCoverage = 0.0;
    QList<GapItem> gaps;
    bool passed() const { return qualityScore >= 0.7 && evidenceCoverage >= 0.6; }
};

struct GateResult
{
    bool passed = false;
    QStringList reasons;
};

/// E12-R-C 教学质量验证结果（结构完整性 + 内容实质 + 领域约束）。
struct TeachingQualityReport
{
    bool passed = false;
    int score = 0; ///< 0-100：通过=100，否则随问题数递减
    QStringList issues;
};

/**
 * @brief E12-C：知识体系→课程组织的构建选项与报告。
 *
 * 顺序纪律（E12-B §1.3 冻结契约）：课程先后只能来自依赖 DAG 的拓扑序；
 * importance/score/pack 顺序一律不得写入 order_index。
 */
struct CurriculumBuildOptions
{
    /// 依赖图准入选项（confirmed 关系 + 规则 contains）。
    DependencyOptions dependency;
    /// 是否把无前置的孤立知识点也生成课时（默认 true，但报告里如实标注）。
    bool includeIsolated = true;
    /// 每个模块的层级上限；<=0 表示不分组（所有课时一个模块）。
    int lessonsPerModule = 0;
    QString algorithm = QStringLiteral("e12c-curriculum-service");
    QString algorithmVersion = QStringLiteral("e12c-curriculum-v2");
};

struct CurriculumBuildReport
{
    int knowledgeNodeCount = 0; ///< 主题知识点总数（含归档）
    int scheduledCount = 0;     ///< 实际生成课时数
    int moduleCount = 0;        ///< 实际生成模块数
    int cycleCount = 0;         ///< 环数量（环内节点无法排序）
    int blockedByCycleCount = 0;
    int isolatedCount = 0;      ///< 孤立知识点数（无前置无后续）
    int missingPrerequisiteCount = 0; ///< 引用了主题外前置的知识点数
    int skippedPendingCount = 0;      ///< 待确认关系数（不进入顺序）
    int orderViolationCount = 0;      ///< 先修顺序未满足的课时数（环等情况如实报告，不静默）
    bool orderFromDag = true;   ///< order_index 是否全部由 DAG 派生（恒 true，供断言）
    QStringList cycleExplanations;
    QStringList notes;
};

/**
 * @brief E12-D：课程内容（16 项教学章节）生成选项。
 *
 * 顺序纪律：消费课时严格按 E12-C 落库的课程顺序（模块 order_index → 课时 order_index），
 * 不重新引入 pack/importance 顺序。
 */
struct ContentGenerationOptions
{
    /// 空 = 按主题名/知识点内容自动判定模板；否则取 programming/math/theory/engineering。
    QString templateOverride;
    /// 预生成最近天数（3–7）；按每日预算 accumulated estimated_minutes 截取课时。
    int days = 3;
    /// 每日学习预算（分钟），用于把 days 换算成课时数。
    int minutesPerDay = 60;
    /// >0 时直接作为本批最多处理的课时数（测试/手动生成用）。
    int maxLessons = 0;
    /// 忽略缓存与已 ready 课时，强制重生成。
    bool force = false;
    /// LLM 可用时是否调用增强端口（默认 true；失败自动回落规则/证据）。
    bool allowLlm = true;
    QString algorithmVersion = QStringLiteral("e12d-content-v1");
};

struct ContentGenerationReport
{
    int lessonTotal = 0;          ///< 主题下课时总数
    int planned = 0;              ///< 本批计划处理课时数（受 days/maxLessons 约束）
    int processed = 0;            ///< 本次实际生成的课时数
    int skippedCached = 0;        ///< 已有 16 项章节且 ready（或有 done job）被缓存跳过
    int skippedUserModified = 0;  ///< 用户修改过的课时不覆盖
    int sectionsWritten = 0;      ///< 写入 lesson_sections 的行数（每课时 16）
    int lessonsReady = 0;         ///< 通过最低可学性门槛（ready）
    int lessonsDraft = 0;         ///< 资料不足/缺代码示例，保持 draft
    int llmUsed = 0;              ///< 实际走 LLM 增强的课时数
    QString domainTemplate;       ///< 命中的领域模板（programming/math/theory/engineering）
    /// E12-R-G：主题未命中领域包/领域策略，使用通用策略与真实资料组织基础内容（专业覆盖不足）。
    bool professionalCoverageLimited = false;
    QStringList notes;
};

} // namespace domain
} // namespace kf
