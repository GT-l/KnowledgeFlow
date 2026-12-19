#pragma once

#include <QList>
#include <QString>
#include <QStringList>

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

} // namespace domain
} // namespace kf
