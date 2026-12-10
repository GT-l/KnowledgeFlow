#pragma once

#include <QByteArray>
#include <QElapsedTimer>
#include <QUrl>
#include "Domain/AppError.h"
#include "Domain/SearchTypes.h"

namespace kf
{
namespace infra
{

/**
 * @brief 阻塞式 HTTP 抓取（仅在 worker 线程使用；内部 QEventLoop 等待完成）。
 *
 * 行为（docs/decisions/0005 §3）：
 *  - 超时（毫秒）与取消标志任一命中即 abort；区分 超时 / 用户取消。
 *  - 重试：网络错误、HTTP 5xx/429、超时 → 最多 maxRetries 次，退避 retryBackoffMs。
 *  - HTTP >= 400：HttpStateError 语义的 NetworkError，消息含状态码（A05 验收：
 *    404/403/429/500 必须有明确处理）。
 *  - User-Agent 固定真实身份（0005：不伪装浏览器）。
 */
class HttpFetcher
{
public:
    struct Response
    {
        domain::AppError error;
        int statusCode = 0;
        QByteArray body;
        QUrl finalUrl;
    };

    explicit HttpFetcher(QString userAgent);
    ~HttpFetcher();

    Response fetch(const QUrl &url, int timeoutMs, const domain::CancelFlag &cancel,
                   int maxRetries = 2, int retryBackoffMs = 500);

    /// 请求间隔下限（限流礼貌间隔，0005：≥1s 生产默认；测试可调小）。
    void setMinIntervalMs(int ms) { m_minIntervalMs = ms; }

private:
    Response fetchOnce(const QUrl &url, int timeoutMs, const domain::CancelFlag &cancel,
                       bool *cancelled, bool *timedOut);

    QString m_userAgent;
    int m_minIntervalMs = 1000;
    QElapsedTimer m_lastRequest; ///< 限流时钟；HttpFetcher 仅限单 worker 线程串行使用
};

} // namespace infra
} // namespace kf
