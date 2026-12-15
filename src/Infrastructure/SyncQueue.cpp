#include "Infrastructure/SyncQueue.h"

#include <algorithm>

namespace kf
{
namespace infra
{

bool SyncQueue::enqueue(const domain::SyncChange &change, const QString &enqueuedAt)
{
    for (const domain::SyncQueueItem &item : m_items)
    {
        if (item.id == change.id)
            return false; // 幂等：同 id 不重复入队
    }
    domain::SyncQueueItem item;
    item.id = change.id;
    item.change = change;
    item.enqueuedAt = enqueuedAt;
    m_items.append(item);
    return true;
}

bool SyncQueue::markFailed(const QString &id, const QString &error)
{
    for (domain::SyncQueueItem &item : m_items)
    {
        if (item.id == id)
        {
            ++item.attempts; // 重试次数不清零（排查线索）
            item.lastError = error;
            return true;
        }
    }
    return false;
}

bool SyncQueue::acknowledge(const QString &id)
{
    for (int i = 0; i < m_items.size(); ++i)
    {
        if (m_items.at(i).id == id)
        {
            m_items.removeAt(i);
            return true;
        }
    }
    return false;
}

domain::ReplayPlan SyncQueue::plan() const
{
    domain::ReplayPlan result;
    QList<domain::SyncQueueItem> ordered = m_items;
    std::sort(ordered.begin(), ordered.end(),
              [](const domain::SyncQueueItem &a, const domain::SyncQueueItem &b) {
                  if (a.change.counter != b.change.counter)
                      return a.change.counter < b.change.counter;
                  if (a.change.deviceId != b.change.deviceId)
                      return a.change.deviceId < b.change.deviceId;
                  return a.id < b.id;
              });

    QList<QString> seen;
    for (const domain::SyncQueueItem &item : ordered)
    {
        if (seen.contains(item.id))
        {
            ++result.skippedDuplicate;
            continue;
        }
        seen.append(item.id);
        result.ordered.append(item);
    }
    result.total = result.ordered.size();
    result.summary = QStringLiteral("回放 %1 项操作（去重跳过 %2 项）")
                         .arg(result.total)
                         .arg(result.skippedDuplicate);
    return result;
}

} // namespace infra
} // namespace kf
