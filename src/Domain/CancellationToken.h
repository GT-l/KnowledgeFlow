#pragma once

#include <atomic>
#include <memory>

namespace kf
{
namespace domain
{

/**
 * @brief 可跨线程复制的取消令牌（A05）。
 *
 * 值语义：所有副本共享同一原子状态。不是 QObject，可在任意线程检查/取消；
 * 网络层通过定时轮询把取消事件接入 Qt 事件循环。
 */
class CancellationToken
{
public:
    CancellationToken() : m_state(std::make_shared<std::atomic_bool>(false)) {}

    bool isCancelled() const
    {
        return m_state->load(std::memory_order_acquire);
    }

    void cancel() const
    {
        m_state->store(true, std::memory_order_release);
    }

private:
    std::shared_ptr<std::atomic_bool> m_state;
};

} // namespace domain
} // namespace kf
