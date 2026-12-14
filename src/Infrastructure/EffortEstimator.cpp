#include "Infrastructure/EffortEstimator.h"

#include <algorithm>
#include <cmath>

#include "Infrastructure/Database.h"

namespace kf
{
namespace infra
{

namespace
{

double clamp01(double v)
{
    if (v < 0.0) return 0.0;
    if (v > 1.0) return 1.0;
    return v;
}

/// 对数压缩：文本量从 100 字到 4000 字差别很大，线性会让长文直接顶格。
double logScale(double value, double cap)
{
    if (value <= 0.0 || cap <= 1.0) return 0.0;
    return clamp01(std::log1p(value) / std::log1p(cap));
}

double linearScale(double value, double cap)
{
    if (value <= 0.0 || cap <= 0.0) return 0.0;
    return clamp01(value / cap);
}

} // namespace

domain::EffortWeights EffortEstimator::normalizedWeights(const domain::EffortWeights &weights)
{
    domain::EffortWeights w = weights;
    const double total = w.total();
    if (!(total > 0.0))
        return domain::EffortWeights(); // 默认权重
    if (w.length < 0.0) w.length = 0.0;
    if (w.terms < 0.0) w.terms = 0.0;
    if (w.evidence < 0.0) w.evidence = 0.0;
    if (w.prereq < 0.0) w.prereq = 0.0;
    if (w.breadth < 0.0) w.breadth = 0.0;
    if (w.quiz < 0.0) w.quiz = 0.0;
    return w;
}

int EffortEstimator::difficultyForScore(double score)
{
    const double s = clamp01(score);
    if (s < 0.12) return 1;
    if (s < 0.30) return 2;
    if (s < 0.50) return 3;
    if (s < 0.72) return 4;
    return 5;
}

domain::EffortEstimate EffortEstimator::estimate(const domain::EffortFacts &facts,
                                                 const domain::EffortOptions &options)
{
    domain::EffortEstimate out;
    out.knowledgeId = facts.knowledgeId;
    out.subjectId = facts.subjectId;
    out.knowledgeName = facts.name;
    out.textLength = facts.textLength();
    out.keywordCount = facts.keywordCount;
    out.evidenceCount = facts.evidenceCount;
    out.prerequisiteCount = facts.prerequisiteCount;
    out.childCount = facts.childCount;
    out.questionCount = facts.questionCount;
    out.algorithm = options.algorithm;
    out.algorithmVersion = options.version;
    out.updatedAt = Database::nowIsoUtc();

    const domain::EffortWeights raw = options.weights;
    const bool weightsUsable = raw.isValid();
    const domain::EffortWeights w = normalizedWeights(raw);
    const double weightTotal = w.total() > 0.0 ? w.total() : 1.0;

    struct FeatureInput
    {
        const char *key;
        const char *label;
        double rawValue;
        double normalized;
        double weight;
    };

    const FeatureInput inputs[] = {
        {"length", "文本量", static_cast<double>(out.textLength),
         logScale(static_cast<double>(out.textLength), 4000.0), w.length / weightTotal},
        {"terms", "关键词数", static_cast<double>(out.keywordCount),
         linearScale(static_cast<double>(out.keywordCount), 12.0), w.terms / weightTotal},
        {"evidence", "来源证据数", static_cast<double>(out.evidenceCount),
         linearScale(static_cast<double>(out.evidenceCount), 5.0), w.evidence / weightTotal},
        {"prereq", "前置依赖数", static_cast<double>(out.prerequisiteCount),
         linearScale(static_cast<double>(out.prerequisiteCount), 3.0), w.prereq / weightTotal},
        {"breadth", "子知识点数", static_cast<double>(out.childCount),
         linearScale(static_cast<double>(out.childCount), 6.0), w.breadth / weightTotal},
        {"quiz", "关联题目数", static_cast<double>(out.questionCount),
         linearScale(static_cast<double>(out.questionCount), 5.0), w.quiz / weightTotal},
    };

    double score = 0.0;
    for (const FeatureInput &input : inputs)
    {
        domain::EffortFeature feature;
        feature.key = QString::fromLatin1(input.key);
        feature.label = QString::fromUtf8(input.label);
        feature.raw = input.rawValue;
        feature.normalized = input.normalized;
        feature.weight = input.weight;
        feature.contribution = input.normalized * input.weight;
        score += feature.contribution;
        out.features.append(feature);
    }
    out.score = clamp01(score);

    out.algorithmDifficulty = difficultyForScore(out.score);

    const int prereqBonus = std::min(options.prerequisiteBonusCap,
                                     out.prerequisiteCount * options.minutesPerPrerequisite);
    const double rawMinutes = static_cast<double>(options.baseMinutes)
                              + out.score * static_cast<double>(options.minutesPerScore)
                              + static_cast<double>(prereqBonus);
    int minutes = static_cast<int>(std::lround(rawMinutes));
    minutes = std::max(options.minMinutes, std::min(options.maxMinutes, minutes));
    out.algorithmMinutes = minutes;

    // ---- 数据缺口与置信度 ----
    double uncertainty = 0.0;
    if (facts.content.size() < 80)
    {
        uncertainty += options.missingContentPenalty;
        out.dataGaps.append(QStringLiteral("正文不足 80 字，难度可能被低估"));
    }
    if (out.evidenceCount == 0)
    {
        uncertainty += options.noEvidencePenalty;
        out.dataGaps.append(QStringLiteral("没有来源证据，无法核对内容深度"));
    }
    if (out.keywordCount == 0)
    {
        uncertainty += options.noKeywordPenalty;
        out.dataGaps.append(QStringLiteral("没有关键词，术语复杂度按 0 计"));
    }
    if (facts.name.trimmed().isEmpty())
    {
        uncertainty += 0.1;
        out.dataGaps.append(QStringLiteral("知识点名称为空"));
    }
    out.uncertainty = clamp01(uncertainty);
    out.confidence = clamp01(1.0 - out.uncertainty);

    QStringList parts;
    parts.append(QStringLiteral("文本 %1 字、关键词 %2 个、证据 %3 条、前置 %4 个、子节点 %5 个、题目 %6 道")
                     .arg(out.textLength)
                     .arg(out.keywordCount)
                     .arg(out.evidenceCount)
                     .arg(out.prerequisiteCount)
                     .arg(out.childCount)
                     .arg(out.questionCount));
    parts.append(QStringLiteral("特征分 %1 → 难度 %2、预计 %3 分钟（置信度 %4）")
                     .arg(out.score, 0, 'f', 2)
                     .arg(out.algorithmDifficulty)
                     .arg(out.algorithmMinutes)
                     .arg(out.confidence, 0, 'f', 2));
    if (!weightsUsable)
        parts.append(QStringLiteral("自定义权重全为 0，已退回默认权重"));
    if (!out.dataGaps.isEmpty())
        parts.append(QStringLiteral("缺口：%1").arg(out.dataGaps.join(QStringLiteral("；"))));
    out.explanation = parts.join(QStringLiteral("；"));

    return out;
}

} // namespace infra
} // namespace kf
