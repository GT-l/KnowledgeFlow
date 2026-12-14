#include "Infrastructure/AdaptivePlanBuilder.h"

#include <algorithm>

namespace kf
{
namespace infra
{

namespace
{

bool isCompleted(const domain::DailyTask &task)
{
    return task.status == domain::TaskStatus::Completed;
}

int minutesOf(const domain::DailyTask &task)
{
    return task.estimatedMinutes > 0 ? task.estimatedMinutes : 15;
}

bool sortReviews(const domain::ReviewQueueItem &a, const domain::ReviewQueueItem &b)
{
    if (a.dueDate != b.dueDate)
        return a.dueDate < b.dueDate;
    if (a.importance != b.importance)
        return a.importance > b.importance;
    return a.knowledgeId < b.knowledgeId;
}

} // namespace

QString AdaptivePlanBuilder::describeDiff(const domain::PlanDiff &diff)
{
    if (diff.added == 0 && diff.removed == 0 && diff.moved == 0)
    {
        return QStringLiteral("计划已是最新：新增 0、移除 0、改期 0（保留已完成 %1、锁定 %2）")
            .arg(diff.keptCompleted)
            .arg(diff.keptLocked);
    }
    QString text = QStringLiteral("新增 %1（新学 %2 分钟 / 复习 %3 分钟）、移除 %4、改期 %5；保留已完成 %6、锁定 %7")
                       .arg(diff.added)
                       .arg(diff.newMinutes)
                       .arg(diff.reviewMinutes)
                       .arg(diff.removed)
                       .arg(diff.moved)
                       .arg(diff.keptCompleted)
                       .arg(diff.keptLocked);
    if (!diff.overloadedDates.isEmpty())
    {
        QStringList dates;
        QList<QDate> sorted = diff.overloadedDates.values();
        std::sort(sorted.begin(), sorted.end());
        for (const QDate &date : sorted)
            dates.append(date.toString(QStringLiteral("MM-dd")));
        text += QStringLiteral("；复习超载日期：%1").arg(dates.join(QStringLiteral("、")));
    }
    return text;
}

domain::AdaptivePlanResult AdaptivePlanBuilder::build(
    const domain::AdaptivePlanInput &input, const domain::AdaptivePlanOptions &options)
{
    domain::AdaptivePlanResult result;
    const QList<QDate> dates = input.config.resolvedDates();
    if (dates.isEmpty())
    {
        result.summary = QStringLiteral("计划日期无效，未做重排");
        return result;
    }
    const QDate firstDate = dates.first();
    const QDate lastDate = dates.last();

    QHash<qint64, domain::AdaptiveKnowledge> knowledgeById;
    for (const domain::AdaptiveKnowledge &item : input.knowledge)
        knowledgeById.insert(item.id, item);

    QSet<qint64> mastered;
    if (options.skipMastered)
    {
        for (const domain::AdaptiveKnowledge &item : input.knowledge)
        {
            if (!item.masteryUncertain && item.mastery >= options.masteredThreshold)
                mastered.insert(item.id);
        }
    }

    QSet<qint64> completed;
    QSet<qint64> locked;
    QHash<QDate, int> usedNew;
    QHash<QDate, int> usedReview;
    QHash<QDate, int> reviewsPerDay;

    // ---- 1. 固定任务：已完成 + 用户锁定 ----
    for (const domain::DailyTask &task : input.existingTasks)
    {
        if (task.knowledgeId <= 0)
            continue;
        const bool review = task.taskType == domain::TaskType::Review;
        if (isCompleted(task))
        {
            completed.insert(task.knowledgeId);
            if (review)
                usedReview[task.date] += minutesOf(task);
            else
                usedNew[task.date] += minutesOf(task);
            domain::PlanChange change;
            change.kind = domain::PlanChangeKind::KeptCompleted;
            change.taskId = task.id;
            change.knowledgeId = task.knowledgeId;
            change.knowledgeName = knowledgeById.value(task.knowledgeId).name;
            change.fromDate = task.date;
            change.toDate = task.date;
            change.minutes = minutesOf(task);
            result.diff.changes.append(change);
            ++result.diff.keptCompleted;
            continue;
        }
        if (task.lockedByUser)
        {
            locked.insert(task.knowledgeId);
            if (review)
            {
                usedReview[task.date] += minutesOf(task);
                ++reviewsPerDay[task.date];
            }
            else
            {
                usedNew[task.date] += minutesOf(task);
            }
            domain::PlanChange change;
            change.kind = domain::PlanChangeKind::KeptLocked;
            change.taskId = task.id;
            change.knowledgeId = task.knowledgeId;
            change.knowledgeName = knowledgeById.value(task.knowledgeId).name;
            change.fromDate = task.date;
            change.toDate = task.date;
            change.minutes = minutesOf(task);
            result.diff.changes.append(change);
            ++result.diff.keptLocked;
        }
    }

    const int dailyMinutes = std::max(1, input.config.dailyMinutes);
    const int reviewCap = std::max(0, static_cast<int>(dailyMinutes * input.config.reviewRatio));
    const int newCap = std::max(0, dailyMinutes - reviewCap);
    QHash<qint64, QDate> scheduled;

    // ---- 2. 到期复习（时效优先，排不下就硬排并标记超载）----
    if (options.scheduleReviews)
    {
        QList<domain::ReviewQueueItem> reviews = input.dueReviews;
        std::sort(reviews.begin(), reviews.end(), sortReviews);
        for (const domain::ReviewQueueItem &item : reviews)
        {
            const QDate due = QDate::fromString(item.dueDate, Qt::ISODate);
            if (!due.isValid() || due > lastDate)
                continue;
            if (locked.contains(item.knowledgeId))
                continue;
            QDate target = due < firstDate ? firstDate : due;
            QDate chosen;
            for (const QDate &date : dates)
            {
                if (date < target)
                    continue;
                if (options.maxReviewsPerDay > 0
                    && reviewsPerDay.value(date) >= options.maxReviewsPerDay)
                    continue;
                const int remaining = std::max(0, reviewCap - usedReview.value(date));
                if (remaining >= item.estimatedMinutes)
                {
                    chosen = date;
                    break;
                }
            }
            if (!chosen.isValid())
            {
                // 复习不能因为预算不足被丢掉：排到目标日并如实标记超载。
                chosen = target;
                result.diff.overloadedDates.insert(chosen);
            }
            domain::DailyTask task;
            task.planId = 0;
            task.date = chosen;
            task.taskType = domain::TaskType::Review;
            task.knowledgeId = item.knowledgeId;
            task.estimatedMinutes = std::max(5, item.estimatedMinutes);
            task.status = domain::TaskStatus::Pending;
            result.tasks.append(task);
            usedReview[chosen] += task.estimatedMinutes;
            ++reviewsPerDay[chosen];
            scheduled.insert(item.knowledgeId, chosen);
            ++result.scheduledReviews;
        }
    }

    // ---- 3. 新知识（依赖 + 掌握度 + 重要性 + 预算）----
    QList<domain::AdaptiveKnowledge> candidates;
    for (const domain::AdaptiveKnowledge &item : input.knowledge)
    {
        if (completed.contains(item.id) || locked.contains(item.id))
            continue;
        if (input.cycleNodes.contains(item.id))
        {
            ++result.blockedByCycle;
            continue;
        }
        if (mastered.contains(item.id))
        {
            ++result.skippedMastered;
            continue;
        }
        if (scheduled.contains(item.id))
            continue; // 当天已排复习，不重复排新学
        candidates.append(item);
    }

    std::sort(candidates.begin(), candidates.end(),
              [](const domain::AdaptiveKnowledge &a, const domain::AdaptiveKnowledge &b)
              {
                  if (a.importance != b.importance)
                      return a.importance > b.importance;
                  if (a.mastery != b.mastery)
                      return a.mastery < b.mastery;
                  if (a.minutes != b.minutes)
                      return a.minutes < b.minutes;
                  return a.id < b.id;
              });

    auto prerequisitesMet = [&](qint64 knowledgeId, const QDate &date)
    {
        if (!options.respectDependencies)
            return true;
        const QList<qint64> prereqs = input.prerequisites.value(knowledgeId);
        for (const qint64 prereqId : prereqs)
        {
            if (completed.contains(prereqId) || mastered.contains(prereqId))
                continue;
            const auto it = scheduled.constFind(prereqId);
            if (it != scheduled.constEnd() && it.value() < date)
                continue;
            return false;
        }
        return true;
    };

    QList<domain::AdaptiveKnowledge> remaining = candidates;
    for (const QDate &date : dates)
    {
        if (remaining.isEmpty())
            break;
        int budget = std::max(0, newCap - usedNew.value(date));
        int assignedToday = 0;
        const int maxNew = options.maxNewPerDay > 0
                               ? options.maxNewPerDay
                               : input.config.maxNewPerDay;
        QList<domain::AdaptiveKnowledge> keep;
        for (const domain::AdaptiveKnowledge &item : remaining)
        {
            const bool countReached = maxNew > 0 && assignedToday >= maxNew;
            const bool fits = item.minutes <= budget;
            const bool ready = prerequisitesMet(item.id, date);
            if (!countReached && fits && ready)
            {
                domain::DailyTask task;
                task.date = date;
                task.taskType = domain::TaskType::New;
                task.knowledgeId = item.id;
                task.estimatedMinutes = std::max(5, item.minutes);
                task.status = domain::TaskStatus::Pending;
                result.tasks.append(task);
                budget -= item.minutes;
                usedNew[date] += item.minutes;
                ++assignedToday;
                scheduled.insert(item.id, date);
                ++result.scheduledNew;
            }
            else
            {
                keep.append(item);
            }
        }
        remaining = keep;
    }

    // 未排上的新知识必须解释原因，不静默丢弃。
    const QDate afterLast = lastDate.addDays(1);
    for (const domain::AdaptiveKnowledge &item : remaining)
    {
        if (!prerequisitesMet(item.id, afterLast))
            ++result.blockedByDependency;
        else
            ++result.unscheduledNew;
    }

    // ---- 4. 差异（与重排前对比）----
    QHash<qint64, domain::DailyTask> oldPending;
    for (const domain::DailyTask &task : input.existingTasks)
    {
        if (task.knowledgeId <= 0 || isCompleted(task) || task.lockedByUser)
            continue;
        oldPending.insert(task.knowledgeId, task);
    }
    for (const domain::DailyTask &task : result.tasks)
    {
        domain::PlanChange change;
        change.knowledgeId = task.knowledgeId;
        change.knowledgeName = knowledgeById.value(task.knowledgeId).name;
        change.toDate = task.date;
        change.minutes = task.estimatedMinutes;
        change.taskId = task.id;
        const auto old = oldPending.constFind(task.knowledgeId);
        if (old != oldPending.constEnd())
        {
            change.fromDate = old->date;
            if (old->date == task.date)
            {
                change.kind = domain::PlanChangeKind::Unchanged;
                ++result.diff.unchanged;
            }
            else
            {
                change.kind = domain::PlanChangeKind::Moved;
                change.reason = QStringLiteral("%1 → %2")
                                    .arg(old->date.toString(Qt::ISODate),
                                         task.date.toString(Qt::ISODate));
                ++result.diff.moved;
            }
            oldPending.remove(task.knowledgeId);
        }
        else
        {
            change.kind = domain::PlanChangeKind::Added;
            change.reason = task.taskType == domain::TaskType::Review
                                ? QStringLiteral("到期复习")
                                : QStringLiteral("新学");
            ++result.diff.added;
        }
        if (task.taskType == domain::TaskType::Review)
            result.diff.reviewMinutes += task.estimatedMinutes;
        else
            result.diff.newMinutes += task.estimatedMinutes;
        result.diff.changes.append(change);
    }
    for (auto it = oldPending.constBegin(); it != oldPending.constEnd(); ++it)
    {
        domain::PlanChange change;
        change.kind = domain::PlanChangeKind::Removed;
        change.taskId = it->id;
        change.knowledgeId = it->knowledgeId;
        change.knowledgeName = knowledgeById.value(it->knowledgeId).name;
        change.fromDate = it->date;
        change.minutes = minutesOf(*it);
        change.reason = QStringLiteral("重排后未再安排");
        result.diff.changes.append(change);
        ++result.diff.removed;
    }

    int sortOrder = 0;
    for (domain::DailyTask &task : result.tasks)
    {
        task.sortOrder = sortOrder++;
    }

    result.diff.summary = describeDiff(result.diff);
    QStringList parts;
    parts.append(result.diff.summary);
    if (result.unscheduledNew > 0)
        parts.append(QStringLiteral("%1 个新知识点因每日容量不足未安排").arg(result.unscheduledNew));
    if (result.blockedByDependency > 0)
        parts.append(QStringLiteral("%1 个新知识点前置未满足，未安排").arg(result.blockedByDependency));
    if (result.blockedByCycle > 0)
        parts.append(QStringLiteral("%1 个知识点处于循环依赖，需先在依赖图页修复").arg(result.blockedByCycle));
    if (result.skippedMastered > 0)
        parts.append(QStringLiteral("%1 个知识点掌握度已达标，跳过新学").arg(result.skippedMastered));
    result.summary = parts.join(QStringLiteral("；"));
    return result;
}

} // namespace infra
} // namespace kf
