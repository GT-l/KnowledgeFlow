#pragma once

#include <atomic>
#include <chrono>
#include <thread>

/**
 * @brief E11-E 发现任务控制（线程安全）：暂停 / 继续 / 取消。
 *
 * 引擎在工作线程周期调用 waitWhilePaused() 与 isCancelled() 安全点；
 * UI/Job 线程只调用 pause()/resume()/cancel()。状态语义：
 *  - Running：正常执行；
 *  - Paused：引擎在安全点阻塞等待，不发起新查询/抓取；
 *  - Cancelled：不可恢复（终态）；暂停中取消立即唤醒引擎退出。
 */
class DiscoveryControl
{
public:
    DiscoveryControl() = default;

    void pause()
    {
        int expected = static_cast<int>(State::Running);
        m_state.compare_exchange_strong(expected, static_cast<int>(State::Paused));
    }

    void resume()
    {
        int expected = static_cast<int>(State::Paused);
        m_state.compare_exchange_strong(expected, static_cast<int>(State::Running));
    }

    void cancel() { m_state.store(static_cast<int>(State::Cancelled)); }

    bool isPaused() const { return m_state.load() == static_cast<int>(State::Paused); }
    bool isCancelled() const { return m_state.load() == static_cast<int>(State::Cancelled); }

    /// 引擎安全点：若已暂停则等待继续；返回 false 表示已取消（应立即退出）。
    bool waitWhilePaused() const
    {
        while (true)
        {
            const int state = m_state.load();
            if (state == static_cast<int>(State::Cancelled))
                return false;
            if (state != static_cast<int>(State::Paused))
                return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }

private:
    enum class State
    {
        Running = 0,
        Paused = 1,
        Cancelled = 2
    };
    std::atomic<int> m_state{static_cast<int>(State::Running)};
};
