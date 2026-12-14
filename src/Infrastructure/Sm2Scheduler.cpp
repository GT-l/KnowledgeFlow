#include "Infrastructure/Sm2Scheduler.h"

#include <algorithm>
#include <cmath>

namespace kf
{
namespace infra
{

namespace
{

QString qualityLabel(int quality)
{
    switch (quality)
    {
    case 0: return QStringLiteral("完全空白");
    case 1: return QStringLiteral("错误，想不起来");
    case 2: return QStringLiteral("错误，但看到答案能想起");
    case 3: return QStringLiteral("勉强正确");
    case 4: return QStringLiteral("犹豫后正确");
    case 5: return QStringLiteral("完全记得");
    }
    return QString();
}

} // namespace

domain::AppError Sm2Scheduler::next(const domain::ReviewState &state, int quality,
                                    const QDate &reviewDate,
                                    const domain::Sm2Options &options,
                                    domain::Sm2Outcome *out)
{
    if (quality < 0 || quality > 5)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("quality must be within 0..5"));
    }
    if (!reviewDate.isValid())
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("review date is invalid"));
    }
    if (!(options.initialEase > 0.0) || !(options.minEase >= 1.0)
        || options.maxIntervalDays < 1)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("invalid SM-2 options"));
    }

    domain::Sm2Outcome outcome;
    outcome.intervalBefore = std::max(0, state.intervalDays);
    outcome.easeBefore = state.easeFactor > 0.0 ? state.easeFactor : options.initialEase;

    const double delta = 0.1 - static_cast<double>(5 - quality)
                                   * (0.08 + static_cast<double>(5 - quality) * 0.02);
    double ease = outcome.easeBefore + delta;
    ease = std::max(ease, options.minEase);
    outcome.easeAfter = ease;

    domain::ReviewState next = state;
    next.algorithm = options.algorithm;
    next.algorithmVersion = options.version;

    if (quality < 3)
    {
        next.repetition = 0;
        next.intervalDays = std::max(1, options.firstIntervalDays);
        next.lapses = state.lapses + 1;
        outcome.reset = true;
        outcome.explanation = QStringLiteral("评分 %1（%2）< 3：间隔归零为 %3 天，EF %4 → %5")
                                  .arg(quality)
                                  .arg(qualityLabel(quality))
                                  .arg(next.intervalDays)
                                  .arg(outcome.easeBefore, 0, 'f', 2)
                                  .arg(outcome.easeAfter, 0, 'f', 2);
    }
    else
    {
        const int repetition = state.repetition + 1;
        int interval = options.firstIntervalDays;
        if (repetition == 1)
            interval = options.firstIntervalDays;
        else if (repetition == 2)
            interval = options.secondIntervalDays;
        else
            interval = static_cast<int>(std::lround(
                static_cast<double>(std::max(1, state.intervalDays)) * ease));
        interval = std::max(1, interval);
        const int capped = std::min(interval, options.maxIntervalDays);
        next.repetition = repetition;
        next.intervalDays = capped;
        outcome.explanation = QStringLiteral("评分 %1（%2）≥ 3：连续 %3 次，间隔 %4 → %5 天，EF %6 → %7")
                                  .arg(quality)
                                  .arg(qualityLabel(quality))
                                  .arg(repetition)
                                  .arg(outcome.intervalBefore)
                                  .arg(capped)
                                  .arg(outcome.easeBefore, 0, 'f', 2)
                                  .arg(outcome.easeAfter, 0, 'f', 2);
    }

    next.easeFactor = outcome.easeAfter;
    next.dueDate = reviewDate.addDays(next.intervalDays).toString(Qt::ISODate);
    outcome.state = next;
    outcome.intervalAfter = next.intervalDays;
    if (out) *out = outcome;
    return domain::AppError::ok();
}

} // namespace infra
} // namespace kf
