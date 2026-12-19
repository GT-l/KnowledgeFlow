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

/// 结构化教学章节类型；LearnabilityGate 要求 objective/principle/example/self_check 必备。
enum class SectionType
{
    Objective,
    Why,
    Principle,
    Steps,
    Example,
    ExampleWalkthrough,
    Pitfall,
    Relation,
    Practice,
    SelfCheck,
    Summary,
    Further,
    Source
};

inline QString toString(SectionType type)
{
    switch (type)
    {
    case SectionType::Objective: return QStringLiteral("objective");
    case SectionType::Why: return QStringLiteral("why");
    case SectionType::Principle: return QStringLiteral("principle");
    case SectionType::Steps: return QStringLiteral("steps");
    case SectionType::Example: return QStringLiteral("example");
    case SectionType::ExampleWalkthrough: return QStringLiteral("example_walkthrough");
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
    QStringList prerequisiteTitles;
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
    QString algorithmVersion = QStringLiteral("e12c-curriculum-v1");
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
    bool orderFromDag = true;   ///< order_index 是否全部由 DAG 派生（恒 true，供断言）
    QStringList cycleExplanations;
    QStringList notes;
};

} // namespace domain
} // namespace kf
