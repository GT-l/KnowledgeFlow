#pragma once

#include <QList>
#include <QString>

#include <QtGlobal>

namespace kf
{
namespace domain
{

/**
 * @brief E11-G 估计覆盖度评估（纯值对象 + 枚举 + 字符串映射）。
 *
 * 统一口径为「估计覆盖度」：基于当前已采集内容和规则估算，不代表完整覆盖全网或穷尽全部知识。
 * 本文件只依赖 Qt 核心类型；不包含 SQL、网络、界面代码。
 */

/// 覆盖度评估维度（9 项，权重可配置）。
enum class CoverageDimension
{
    Domain = 0,     ///< 领域广度：知识点数量相对目标规模
    Foundation,     ///< 基础覆盖：低难度知识点相对目标
    Advanced,       ///< 进阶覆盖：高难度知识点相对目标
    Core,           ///< 核心覆盖：高重要性知识点相对目标
    Practice,       ///< 实践内容：具备详细正文的知识点占比
    Source,         ///< 来源多样性：证据涉及的不同来源数量相对目标
    Evidence,       ///< 证据完整度：带证据的知识点占比
    Hierarchy,      ///< 父子完整度：有父级的知识点占比（树结构）
    Prerequisite    ///< 前置完整度：具备前置关系关联的知识点占比
};

inline QString coverageDimensionToString(CoverageDimension dim)
{
    switch (dim)
    {
    case CoverageDimension::Domain:       return QStringLiteral("domain");
    case CoverageDimension::Foundation:   return QStringLiteral("foundation");
    case CoverageDimension::Advanced:     return QStringLiteral("advanced");
    case CoverageDimension::Core:         return QStringLiteral("core");
    case CoverageDimension::Practice:     return QStringLiteral("practice");
    case CoverageDimension::Source:       return QStringLiteral("source");
    case CoverageDimension::Evidence:     return QStringLiteral("evidence");
    case CoverageDimension::Hierarchy:    return QStringLiteral("hierarchy");
    case CoverageDimension::Prerequisite: return QStringLiteral("prerequisite");
    }
    return QString();
}

inline QString coverageDimensionLabel(CoverageDimension dim)
{
    switch (dim)
    {
    case CoverageDimension::Domain:       return QStringLiteral("领域覆盖");
    case CoverageDimension::Foundation:   return QStringLiteral("基础覆盖");
    case CoverageDimension::Advanced:     return QStringLiteral("进阶覆盖");
    case CoverageDimension::Core:         return QStringLiteral("核心覆盖");
    case CoverageDimension::Practice:     return QStringLiteral("实践内容");
    case CoverageDimension::Source:       return QStringLiteral("来源多样性");
    case CoverageDimension::Evidence:     return QStringLiteral("证据完整度");
    case CoverageDimension::Hierarchy:    return QStringLiteral("父子完整度");
    case CoverageDimension::Prerequisite: return QStringLiteral("前置完整度");
    }
    return QString();
}

inline CoverageDimension coverageDimensionFromString(const QString &text)
{
    if (text == QStringLiteral("foundation"))   return CoverageDimension::Foundation;
    if (text == QStringLiteral("advanced"))     return CoverageDimension::Advanced;
    if (text == QStringLiteral("core"))         return CoverageDimension::Core;
    if (text == QStringLiteral("practice"))     return CoverageDimension::Practice;
    if (text == QStringLiteral("source"))       return CoverageDimension::Source;
    if (text == QStringLiteral("evidence"))     return CoverageDimension::Evidence;
    if (text == QStringLiteral("hierarchy"))    return CoverageDimension::Hierarchy;
    if (text == QStringLiteral("prerequisite")) return CoverageDimension::Prerequisite;
    return CoverageDimension::Domain;
}

inline QList<CoverageDimension> allCoverageDimensions()
{
    return {CoverageDimension::Domain, CoverageDimension::Foundation,
            CoverageDimension::Advanced, CoverageDimension::Core,
            CoverageDimension::Practice, CoverageDimension::Source,
            CoverageDimension::Evidence, CoverageDimension::Hierarchy,
            CoverageDimension::Prerequisite};
}

/// 缺口类型（字符串化落库）。
namespace CoverageGapType
{
inline constexpr const char *DimensionZero = "dimension_zero";
inline constexpr const char *DimensionLow = "dimension_low";
inline constexpr const char *EmptyContent = "empty_content";
inline constexpr const char *MissingPrerequisite = "missing_prerequisite";
inline constexpr const char *SingleSource = "single_source";
} // namespace CoverageGapType

/// 可配置权重（每项默认 1.0；不可为负，总和必须 > 0）。
struct CoverageWeights
{
    double domain = 1.0;
    double foundation = 1.0;
    double advanced = 1.0;
    double core = 1.0;
    double practice = 1.0;
    double source = 1.0;
    double evidence = 1.0;
    double hierarchy = 1.0;
    double prerequisite = 1.0;

    double weightOf(CoverageDimension dim) const
    {
        switch (dim)
        {
        case CoverageDimension::Domain:       return domain;
        case CoverageDimension::Foundation:   return foundation;
        case CoverageDimension::Advanced:     return advanced;
        case CoverageDimension::Core:         return core;
        case CoverageDimension::Practice:     return practice;
        case CoverageDimension::Source:       return source;
        case CoverageDimension::Evidence:     return evidence;
        case CoverageDimension::Hierarchy:    return hierarchy;
        case CoverageDimension::Prerequisite: return prerequisite;
        }
        return 0.0;
    }
};

/// 评估参数（权重、低覆盖阈值、各维度目标值）。
struct CoverageOptions
{
    CoverageWeights weights;
    double lowThreshold = 0.5;  ///< 维度得分 < 该值（且 >0）记为低覆盖缺口
    int targetNodes = 8;        ///< 领域广度目标知识点数
    int targetFoundation = 3;   ///< 基础覆盖目标节点数
    int targetAdvanced = 2;     ///< 进阶覆盖目标节点数
    int targetCore = 2;         ///< 核心覆盖目标节点数
    int targetSources = 3;      ///< 来源多样性目标来源数
};

/// 评估请求。
struct CoverageRequest
{
    qint64 subjectId = 0;
    qint64 taskId = 0;      ///< 0 = 不关联发现任务
    QString topic;          ///< 空 = 取关联任务 rootTopic 或主题名
    CoverageOptions options;
};

/// 单维度得分明细（score ∈ [0,1]）。
struct CoverageDimensionScore
{
    CoverageDimension dimension = CoverageDimension::Domain;
    double score = 0.0;
    double weight = 0.0;
    QString detail;  ///< 计算依据（可读说明）
};

/// 知识缺口。
struct CoverageGap
{
    QString type;        ///< CoverageGapType 之一
    QString dimension;   ///< 相关维度字符串（可空）
    qint64 nodeId = 0;   ///< 相关知识点 id（0 = 不针对单节点）
    QString keyword;     ///< 建议扩展关键词（可空）
    QString description; ///< 缺口说明
    double severity = 0.0; ///< 严重度 [0,1]
};

/// 评估结果（overallScore 为 0–100 百分制）。
struct CoverageAssessment
{
    qint64 id = 0;
    qint64 subjectId = 0;
    qint64 taskId = 0;
    QString topic;
    double overallScore = 0.0;
    QList<CoverageDimensionScore> dimensions;
    QList<CoverageGap> gaps;
    CoverageWeights weights;
    QString algorithm;
    QString algorithmVersion;
    QString createdAt;
};

/// 落库记录（v22 coverage_assessments 行）。
struct CoverageAssessmentRecord
{
    qint64 id = 0;
    qint64 subjectId = 0;
    qint64 taskId = 0;  ///< 0 = NULL
    QString topic;
    double overallScore = 0.0;
    QString weightsJson;
    QString scoresJson;
    QString gapsJson;
    QString algorithm;
    QString algorithmVersion;
    QString createdAt;
};

} // namespace domain
} // namespace kf
