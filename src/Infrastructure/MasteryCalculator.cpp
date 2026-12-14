#include "Infrastructure/MasteryCalculator.h"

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

} // namespace

QString MasteryCalculator::levelFor(double score, bool uncertain)
{
    if (uncertain)
        return QStringLiteral("证据不足");
    if (score < 0.35) return QStringLiteral("薄弱");
    if (score < 0.55) return QStringLiteral("不稳");
    if (score < 0.75) return QStringLiteral("巩固中");
    if (score < 0.90) return QStringLiteral("熟练");
    return QStringLiteral("稳定");
}

domain::MasteryScore MasteryCalculator::compute(const domain::MasteryEvidence &evidence,
                                                const domain::MasteryOptions &options)
{
    domain::MasteryScore out;
    out.knowledgeId = evidence.knowledgeId;
    out.subjectId = evidence.subjectId;
    out.knowledgeName = evidence.knowledgeName;
    out.quizAttempts = evidence.quizAttempts;
    out.quizCorrect = evidence.quizCorrect;
    out.reviewCount = evidence.reviewCount;
    out.studyCount = evidence.studyCount;
    out.lastActivityAt = evidence.lastActivityAt;
    out.daysSinceLastActivity = evidence.daysSinceLastActivity;
    out.sampleCount = evidence.quizAttempts + evidence.reviewCount + evidence.studyCount;
    out.algorithm = options.algorithm;
    out.algorithmVersion = options.version;
    out.computedAt = Database::nowIsoUtc();

    const double prior = clamp01(options.prior);
    const double priorWeight = std::max(0.0, options.priorWeight);

    const double accuracy = (static_cast<double>(evidence.quizCorrect) + prior * priorWeight)
                            / (static_cast<double>(evidence.quizAttempts) + priorWeight);

    // 近期表现：优先用原始序列按窗口重算（选项可配），否则用调用方给好的聚合值。
    int recentAttempts = evidence.recentAttempts;
    int recentCorrect = evidence.recentCorrect;
    if (!evidence.quizResults.isEmpty())
    {
        const int window = std::max(1, options.recentWindow);
        const int start = std::max(0, static_cast<int>(evidence.quizResults.size()) - window);
        recentAttempts = 0;
        recentCorrect = 0;
        for (int i = start; i < evidence.quizResults.size(); ++i)
        {
            ++recentAttempts;
            if (evidence.quizResults.at(i) != 0)
                ++recentCorrect;
        }
    }
    const double recentAccuracy =
        recentAttempts > 0
            ? (static_cast<double>(recentCorrect) + prior)
                  / (static_cast<double>(recentAttempts) + 1.0)
            : accuracy;
    const double reviewQuality = evidence.reviewCount > 0
                                     ? clamp01(evidence.averageQuality / 5.0)
                                     : prior;

    const double weightTotal = options.quizWeight + options.recentWeight + options.reviewWeight;
    const double quizW = weightTotal > 0.0 ? options.quizWeight / weightTotal : 0.55;
    const double recentW = weightTotal > 0.0 ? options.recentWeight / weightTotal : 0.30;
    const double reviewW = weightTotal > 0.0 ? options.reviewWeight / weightTotal : 0.15;

    const double base = quizW * accuracy + recentW * recentAccuracy + reviewW * reviewQuality;

    double recencyFactor = 1.0;
    if (evidence.daysSinceLastActivity > options.staleDays && options.recencyHalfLifeDays > 0.0)
    {
        const double stale = static_cast<double>(evidence.daysSinceLastActivity - options.staleDays);
        recencyFactor = std::exp(-std::log(2.0) * stale / options.recencyHalfLifeDays);
    }
    out.score = clamp01(prior + (base - prior) * recencyFactor);

    // 置信度：答题证据为主；不足 minSamples 时封顶 0.6，避免「两次全对=很确定」。
    // 答题证据是理解的主证据：3×minSamples 次才认为「样本充分」；
    // 复习与学习记录只补充，不能把置信度单独拉满。
    const double quizPart = std::min(1.0, static_cast<double>(evidence.quizAttempts)
                                             / std::max(1, options.minSamples * 3));
    const double reviewPart = std::min(1.0, static_cast<double>(evidence.reviewCount) / 3.0);
    const double studyPart = std::min(1.0, static_cast<double>(evidence.studyCount) / 2.0);
    double confidence = clamp01(0.80 * quizPart + 0.12 * reviewPart + 0.08 * studyPart);
    out.uncertain = evidence.quizAttempts < options.minSamples;
    if (out.uncertain)
        confidence = std::min(confidence, 0.6);
    out.confidence = confidence;
    out.level = levelFor(out.score, out.uncertain);

    domain::MasteryComponent quiz;
    quiz.key = QStringLiteral("quiz");
    quiz.label = QStringLiteral("累计正确率（贝叶斯收缩）");
    quiz.value = accuracy;
    quiz.weight = quizW;
    quiz.contribution = quizW * accuracy;
    quiz.note = QStringLiteral("%1/%2 次正确，先验 %3×%4")
                    .arg(evidence.quizCorrect)
                    .arg(evidence.quizAttempts)
                    .arg(prior, 0, 'f', 2)
                    .arg(priorWeight, 0, 'f', 1);

    domain::MasteryComponent recent;
    recent.key = QStringLiteral("recent");
    recent.label = QStringLiteral("近期表现");
    recent.value = recentAccuracy;
    recent.weight = recentW;
    recent.contribution = recentW * recentAccuracy;
    recent.note = recentAttempts > 0
                      ? QStringLiteral("最近 %1 次 %2 次正确")
                            .arg(recentAttempts)
                            .arg(recentCorrect)
                      : QStringLiteral("没有答题记录，沿用累计正确率");

    domain::MasteryComponent review;
    review.key = QStringLiteral("review");
    review.label = QStringLiteral("复习质量");
    review.value = reviewQuality;
    review.weight = reviewW;
    review.contribution = reviewW * reviewQuality;
    review.note = evidence.reviewCount > 0
                      ? QStringLiteral("%1 次复习，平均评分 %2")
                            .arg(evidence.reviewCount)
                            .arg(evidence.averageQuality, 0, 'f', 2)
                      : QStringLiteral("没有复习记录，按先验计");

    out.components = {quiz, recent, review};

    QStringList parts;
    parts.append(QStringLiteral("答题 %1/%2、复习 %3 次、学习记录 %4 条")
                     .arg(evidence.quizCorrect)
                     .arg(evidence.quizAttempts)
                     .arg(evidence.reviewCount)
                     .arg(evidence.studyCount));
    parts.append(QStringLiteral("基础分 %1 → 掌握度 %2（%3，置信度 %4）")
                     .arg(base, 0, 'f', 2)
                     .arg(out.score, 0, 'f', 2)
                     .arg(out.level)
                     .arg(out.confidence, 0, 'f', 2));
    if (recencyFactor < 1.0)
    {
        parts.append(QStringLiteral("%1 天未活动，按半衰期 %2 天衰减（系数 %3）")
                         .arg(evidence.daysSinceLastActivity)
                         .arg(options.recencyHalfLifeDays, 0, 'f', 0)
                         .arg(recencyFactor, 0, 'f', 2));
    }
    if (out.uncertain)
    {
        parts.append(QStringLiteral("答题证据不足（%1 < %2），标记为不确定；复习次数不能替代答题证据")
                         .arg(evidence.quizAttempts)
                         .arg(options.minSamples));
    }
    out.explanation = parts.join(QStringLiteral("；"));
    return out;
}

domain::MasteryResult MasteryCalculator::computeAll(
    const QList<domain::MasteryEvidence> &evidence, const domain::MasteryOptions &options,
    qint64 subjectId)
{
    domain::MasteryResult result;
    result.subjectId = subjectId;
    double sum = 0.0;
    int scored = 0;
    for (const domain::MasteryEvidence &item : evidence)
    {
        const domain::MasteryScore score = compute(item, options);
        if (score.uncertain)
            ++result.uncertainCount;
        if (score.isWeak())
            ++result.weakCount;
        if (score.sampleCount > 0)
        {
            sum += score.score;
            ++scored;
        }
        result.scores.append(score);
    }
    result.averageScore = scored > 0 ? sum / static_cast<double>(scored) : 0.0;
    if (result.scores.isEmpty())
    {
        result.summary = QStringLiteral("没有已确认知识点，未计算掌握度");
    }
    else if (scored == 0)
    {
        result.summary = QStringLiteral("%1 个知识点都没有答题/复习/学习记录，全部标记为证据不足")
                             .arg(result.scores.size());
    }
    else
    {
        result.summary = QStringLiteral("%1 个知识点：%2 个证据不足、%3 个薄弱；有样本者平均掌握度 %4")
                             .arg(result.scores.size())
                             .arg(result.uncertainCount)
                             .arg(result.weakCount)
                             .arg(result.averageScore, 0, 'f', 2);
    }
    return result;
}

} // namespace infra
} // namespace kf
