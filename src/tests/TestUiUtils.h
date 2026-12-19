#pragma once

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTest>
#include <QWidget>

namespace kf::testutil {

/**
 * @brief 等待顶层窗口暴露，最多重试到 timeoutMs（默认 30s）。
 *
 * E12-J CI 第二轮（v0.1.0 tag）：macOS arm64 runner 冷启动时，kf_ui 的首个窗口
 * 可能超过 QTest::qWaitForWindowExposed 默认的 5s 才完成 expose，造成与业务无关的
 * 偶发失败并阻断发版。这里分片等待并显式泵事件循环，给冷启动抖动留出余量；
 * 不改变任何业务逻辑，也不放宽其它断言。
 */
inline bool waitForWindowExposed(QWidget *window, int timeoutMs = 30000)
{
    if (window == nullptr)
        return false;
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeoutMs) {
        const qint64 remaining = timeoutMs - timer.elapsed();
        const int slice = int(qMin<qint64>(remaining, 5000));
        if (QTest::qWaitForWindowExposed(window, slice))
            return true;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    }
    return false;
}

} // namespace kf::testutil
