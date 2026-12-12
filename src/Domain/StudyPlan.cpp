#include "Domain/StudyPlan.h"

namespace kf
{
namespace domain
{

QList<QDate> PlanConfig::resolvedDates() const
{
    QList<int> allowed = allowedWeekdays;
    if (allowed.isEmpty())
    {
        allowed = {1, 2, 3, 4, 5}; // 默认周一至周五
    }
    if (allowWeekend)
    {
        if (!allowed.contains(6)) allowed.append(6);  // 周六 (Qt::Saturday = 6)
        if (!allowed.contains(7)) allowed.append(7);  // 周日 (Qt::Sunday = 7)
    }

    QList<QDate> result;
    QDate start = startDate;
    QDate end = endDate;
    if (!end.isValid() && days > 0 && start.isValid())
    {
        end = start.addDays(days - 1);
    }
    if (!start.isValid() || !end.isValid() || start > end)
    {
        return result;
    }

    for (QDate d = start; d <= end; d = d.addDays(1))
    {
        if (allowed.contains(d.dayOfWeek()))
        {
            result.append(d);
        }
    }
    return result;
}

} // namespace domain
} // namespace kf
