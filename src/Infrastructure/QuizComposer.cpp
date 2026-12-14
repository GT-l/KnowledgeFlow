#include "QuizComposer.h"

#include <QHash>
#include <QSet>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <random>

namespace kf
{
namespace infra
{

namespace
{

/// 固定种子洗牌：std::mt19937 + 取模 + swapItemsAt。
///
/// 刻意**不用** `std::shuffle`，也不用 `std::uniform_int_distribution`：
/// 标准只保证引擎（mt19937）的序列可复现，**分布适配器**与 shuffle 的具体算法
/// 由标准库实现决定（libstdc++ 与 libc++ 结果不同）。用同一份试卷 seed 在
/// Windows / macOS 上应当得到同一份卷面，因此这里只依赖引擎输出与取模。
template <typename T>
void shuffleWithSeed(QList<T> &items, int seed)
{
    std::mt19937 rng(static_cast<std::mt19937::result_type>(static_cast<quint32>(seed)));
    for (int i = items.size() - 1; i > 0; --i)
    {
        const quint32 raw = static_cast<quint32>(rng());
        const int j = static_cast<int>(raw % static_cast<quint32>(i + 1));
        if (i != j)
            items.swapItemsAt(i, j);
    }
}

/// 一个知识点下的候选题目（用于「先铺知识点再补题」的轮转取题）。
struct KnowledgeGroup
{
    qint64 knowledgeId = 0; ///< 0 = 未归类题目（单独成组，不参与覆盖率分子）
    QList<domain::Question> items;
    int picked = 0;
};

QString percentText(double ratio)
{
    return QStringLiteral("%1%").arg(QString::number(ratio * 100.0, 'f', 0));
}

/// 题型/难度分布描述（界面与日志共用）。
QString distributionText(const QMap<QString, int> &typeCounts,
                         const QMap<int, int> &difficultyCounts)
{
    QStringList typeParts;
    for (auto it = typeCounts.constBegin(); it != typeCounts.constEnd(); ++it)
        typeParts.append(QStringLiteral("%1 %2").arg(it.key()).arg(it.value()));
    QStringList difficultyParts;
    for (auto it = difficultyCounts.constBegin(); it != difficultyCounts.constEnd(); ++it)
        difficultyParts.append(QStringLiteral("难度%1 ×%2").arg(it.key()).arg(it.value()));
    return QStringLiteral("题型[%1] 难度[%2]")
        .arg(typeParts.isEmpty() ? QStringLiteral("无") : typeParts.join(QStringLiteral("、")),
             difficultyParts.isEmpty() ? QStringLiteral("无")
                                       : difficultyParts.join(QStringLiteral("、")));
}

} // namespace

QList<int> QuizComposer::difficultyTargets(const domain::QuizCompositionOptions &options)
{
    QList<int> targets;
    if (options.difficultyMix.size() != 5 || options.count <= 0)
        return targets;

    double total = 0.0;
    for (const double weight : options.difficultyMix)
        total += weight > 0.0 ? weight : 0.0;
    if (total <= 0.0)
        return targets;

    // 最大余数法：先按比例向下取整，再把余量依次补给余数最大的难度
    // （余数相同取低难度）。这样 targets.size() 恰为 count，占比与蓝图一致。
    QList<int> slotCounts(5, 0);
    QList<double> remainders(5, 0.0);
    int assigned = 0;
    for (int d = 0; d < 5; ++d)
    {
        const double weight = options.difficultyMix.at(d) > 0.0 ? options.difficultyMix.at(d) : 0.0;
        const double exact = weight / total * options.count;
        slotCounts[d] = static_cast<int>(std::floor(exact));
        remainders[d] = exact - slotCounts[d];
        assigned += slotCounts[d];
    }
    while (assigned < options.count)
    {
        int best = 0;
        for (int d = 1; d < 5; ++d)
        {
            if (remainders.at(d) > remainders.at(best) + 1e-12)
                best = d;
        }
        ++slotCounts[best];
        remainders[best] -= 1.0;
        ++assigned;
    }

    for (int d = 0; d < 5; ++d)
    {
        for (int i = 0; i < slotCounts.at(d); ++i)
            targets.append(d + 1);
    }
    // 蓝图的难度顺序也要打散：否则整卷难度单调递增，学生会感到「越做越难」。
    shuffleWithSeed(targets, options.seed ^ 0x9E3779B9);
    return targets;
}

domain::ComposedPaper QuizComposer::compose(QList<domain::Question> pool,
                                            const domain::QuizCompositionOptions &options,
                                            int scopeKnowledge)
{
    domain::ComposedPaper paper;
    paper.mode = options.mode;
    paper.subjectId = options.subjectId;
    paper.knowledgeId = options.knowledgeId;
    paper.seed = options.seed;
    paper.requestedCount = qMax(0, options.count);
    paper.algorithm = options.algorithm;
    paper.algorithmVersion = options.version;
    paper.coverage.scopeKnowledge = qMax(0, scopeKnowledge);

    if (options.count <= 0)
    {
        paper.shortfall = domain::PaperShortfall::PoolTooSmall;
        paper.explanation = QStringLiteral("请求题量为 0，未组卷。");
        return paper;
    }

    // ---- 1. 准入过滤：审核状态是硬门槛 ----
    // 未审核题目进卷，会把「数据没审过」伪装成「学生不会做」，
    // 因此默认只取 verified；includeUnverified 仅供练习模式显式开启。
    int notVerified = 0;
    int outsideBand = 0;
    int typeRejected = 0;
    QList<domain::Question> candidates;
    for (const domain::Question &question : pool)
    {
        if (!options.includeUnverified
            && question.verificationStatus != QStringLiteral("verified"))
        {
            ++notVerified;
            continue;
        }
        if (question.difficulty < options.minDifficulty
            || question.difficulty > options.maxDifficulty)
        {
            ++outsideBand;
            continue;
        }
        if (!options.types.isEmpty() && !options.types.contains(question.questionType))
        {
            ++typeRejected;
            continue;
        }
        candidates.append(question);
    }

    if (candidates.isEmpty())
    {
        if (pool.isEmpty())
        {
            paper.shortfall = options.mode == domain::QuizMode::WrongRetry
                                  ? domain::PaperShortfall::NoWrongQuestions
                                  : domain::PaperShortfall::NoVerifiedQuestions;
            paper.explanation = options.mode == domain::QuizMode::WrongRetry
                                    ? QStringLiteral("该范围内没有可强化的错题（错题需先作答过且答错）。")
                                    : QStringLiteral("该范围内没有可用题目；请先录入题目并标记为「已审核」。");
            return paper;
        }
        if (outsideBand > 0 && typeRejected == 0 && notVerified == 0)
        {
            paper.shortfall = domain::PaperShortfall::DifficultyBandEmpty;
            paper.explanation = QStringLiteral("范围内有 %1 道题，但都不是难度 %2–%3，请放宽难度区间。")
                                    .arg(outsideBand)
                                    .arg(options.minDifficulty)
                                    .arg(options.maxDifficulty);
            return paper;
        }
        if (typeRejected > 0 && outsideBand == 0 && notVerified == 0)
        {
            paper.shortfall = domain::PaperShortfall::TypeFilterEmpty;
            paper.explanation = QStringLiteral("范围内有 %1 道题，但都不是所选题型，请放宽题型限制。")
                                    .arg(typeRejected);
            return paper;
        }
        if (notVerified > 0 && outsideBand == 0 && typeRejected == 0)
        {
            paper.shortfall = domain::PaperShortfall::NoVerifiedQuestions;
            paper.explanation =
                QStringLiteral("范围内有 %1 道题，但全部未审核；请先审核题目（或显式开启「含未审核」练习模式）。")
                    .arg(notVerified);
            return paper;
        }
        paper.shortfall = domain::PaperShortfall::TypeFilterEmpty;
        paper.explanation = QStringLiteral("范围内有 %1 道题，但都被过滤掉了（未审核 %2 道、"
                                           "难度不符 %3 道、题型不符 %4 道）。")
                                .arg(pool.size())
                                .arg(notVerified)
                                .arg(outsideBand)
                                .arg(typeRejected);
        return paper;
    }

    // ---- 2. 规范化顺序 + 种子洗牌 ----
    // 错题强化例外：题池顺序本身就是语义（错次↓、最后错↓、id↑），
    // 洗牌会把这个优先级打散。此时按题池顺序取前 N，seed 只做记录不做排序。
    const bool preservePoolOrder = options.mode == domain::QuizMode::WrongRetry;
    if (!preservePoolOrder)
    {
        // 先按 id 排序，使输入顺序（SQL/内存）不影响结果：同 seed + 同题池 → 同卷。
        std::sort(candidates.begin(), candidates.end(),
                  [](const domain::Question &a, const domain::Question &b) { return a.id < b.id; });
        shuffleWithSeed(candidates, options.seed);
    }

    QList<domain::Question> selected;
    if (preservePoolOrder)
    {
        const int take = qMin(options.count, candidates.size());
        for (int i = 0; i < take; ++i)
            selected.append(candidates.at(i));
    }
    else if (!options.coverageFirst)
    {
        const int take = qMin(options.count, candidates.size());
        for (int i = 0; i < take; ++i)
            selected.append(candidates.at(i));
    }
    else
    {
        // ---- 3. 覆盖优先：知识点轮转取题 ----
        QList<KnowledgeGroup> groups;
        QHash<qint64, int> groupIndex;
        for (const domain::Question &question : candidates)
        {
            const qint64 key = question.knowledgeId > 0 ? question.knowledgeId : 0;
            const auto found = groupIndex.constFind(key);
            int index = 0;
            if (found != groupIndex.constEnd())
            {
                index = found.value();
            }
            else
            {
                index = groups.size();
                KnowledgeGroup group;
                group.knowledgeId = key;
                groups.append(group);
                groupIndex.insert(key, index);
            }
            groups[index].items.append(question);
        }

        const QList<int> targets = difficultyTargets(options);
        while (selected.size() < options.count)
        {
            int bestGroup = -1;
            for (int i = 0; i < groups.size(); ++i)
            {
                if (groups.at(i).items.isEmpty())
                    continue;
                if (bestGroup < 0 || groups.at(i).picked < groups.at(bestGroup).picked)
                    bestGroup = i;
            }
            if (bestGroup < 0)
                break;

            KnowledgeGroup &group = groups[bestGroup];
            int chosen = 0;
            if (targets.size() > selected.size())
            {
                // 有难度蓝图：在本知识点里挑最接近目标难度的题（同距离取靠前者）。
                const int target = targets.at(selected.size());
                int bestDistance = -1;
                for (int i = 0; i < group.items.size(); ++i)
                {
                    const int distance = qAbs(group.items.at(i).difficulty - target);
                    if (bestDistance < 0 || distance < bestDistance)
                    {
                        bestDistance = distance;
                        chosen = i;
                    }
                }
            }
            selected.append(group.items.at(chosen));
            group.items.removeAt(chosen);
            ++group.picked;
        }
    }

    paper.questions = selected;
    paper.actualCount = selected.size();

    // ---- 4. 覆盖率与分布 ----
    QSet<qint64> coveredKnowledge;
    for (const domain::Question &question : selected)
    {
        if (question.knowledgeId > 0)
            coveredKnowledge.insert(question.knowledgeId);
        ++paper.coverage.typeCounts[domain::questionTypeToString(question.questionType)];
        ++paper.coverage.difficultyCounts[question.difficulty];
    }
    paper.coverage.coveredKnowledge = coveredKnowledge.size();
    if (paper.coverage.scopeKnowledge > 0)
    {
        paper.coverage.coverageRatio =
            qMin(1.0, static_cast<double>(coveredKnowledge.size())
                          / static_cast<double>(paper.coverage.scopeKnowledge));
    }

    const int requiredForTarget = options.coverageTarget > 0.0
                                      ? static_cast<int>(
                                            std::ceil(options.coverageTarget
                                                      * paper.coverage.scopeKnowledge))
                                      : 0;
    paper.coverage.targetMet =
        requiredForTarget <= 0 || coveredKnowledge.size() >= requiredForTarget;

    // ---- 5. 缺口如实报告（优先级：题池不足 > 覆盖率未达标）----
    if (selected.size() < options.count)
    {
        paper.shortfall = domain::PaperShortfall::PoolTooSmall;
        paper.explanation =
            QStringLiteral("题池只有 %1 道可用题，少于请求的 %2 道；已全部取用，"
                           "覆盖 %3/%4 个知识点（%5）。未审核 %6 道、难度不符 %7 道、题型不符 %8 道。")
                .arg(selected.size())
                .arg(options.count)
                .arg(paper.coverage.coveredKnowledge)
                .arg(paper.coverage.scopeKnowledge)
                .arg(percentText(paper.coverage.coverageRatio))
                .arg(notVerified)
                .arg(outsideBand)
                .arg(typeRejected);
        if (!paper.coverage.targetMet)
        {
            paper.explanation += QStringLiteral(" 覆盖率目标 %1 未达成（需至少 %2 道题覆盖对应知识点，当前仅 %3 道）。")
                                     .arg(percentText(options.coverageTarget))
                                     .arg(requiredForTarget)
                                     .arg(selected.size());
        }
        return paper;
    }

    if (!paper.coverage.targetMet)
    {
        paper.shortfall = domain::PaperShortfall::CoverageUnreachable;
        paper.explanation =
            QStringLiteral("已按请求组卷 %1 道，但只覆盖 %2/%3 个知识点（%4），"
                           "低于目标 %5；需要至少 %6 道题才能达标。")
                .arg(selected.size())
                .arg(paper.coverage.coveredKnowledge)
                .arg(paper.coverage.scopeKnowledge)
                .arg(percentText(paper.coverage.coverageRatio))
                .arg(percentText(options.coverageTarget))
                .arg(requiredForTarget);
        return paper;
    }

    paper.shortfall = domain::PaperShortfall::None;
    paper.explanation =
        QStringLiteral("已组卷 %1 道，覆盖 %2/%3 个知识点（%4）。%5")
            .arg(selected.size())
            .arg(paper.coverage.coveredKnowledge)
            .arg(paper.coverage.scopeKnowledge)
            .arg(percentText(paper.coverage.coverageRatio),
                 distributionText(paper.coverage.typeCounts, paper.coverage.difficultyCounts));
    return paper;
}

} // namespace infra
} // namespace kf
