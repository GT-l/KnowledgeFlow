#pragma once

#include <QList>

#include "Domain/Sync.h"

namespace kf
{
namespace infra
{

/**
 * @brief C08 离线同步队列（纯内存值对象，不落库、不发网络）。
 *
 * 真实同步实现（需用户确认服务端后）应把 toJson/fromJson 持久化到磁盘，
 * 本批次只定义可复现的入队/回放协议与单测。
 */
class SyncQueue
{
public:
    /// 入队；同 id 视为重复不重复入队（返回 false）。
    bool enqueue(const domain::SyncChange &change, const QString &enqueuedAt);

    /// 记录一次失败（attempts+1，保留 lastError，不清序号）。
    bool markFailed(const QString &id, const QString &error);

    /// 出队成功项（从队列移除）。
    bool acknowledge(const QString &id);

    /// 回放计划：确定性排序 + 去重统计（只读，不改队列）。
    domain::ReplayPlan plan() const;

    int size() const { return m_items.size(); }
    QList<domain::SyncQueueItem> items() const { return m_items; }

private:
    QList<domain::SyncQueueItem> m_items;
};

} // namespace infra
} // namespace kf
