#include "HttpFetcher.h"

#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>

namespace kf
{
namespace infra
{

using domain::AppError;
using domain::CancelFlag;
using domain::ErrorCode;

namespace
{
constexpr int kCancelPollMs = 50;
}

HttpFetcher::HttpFetcher(QString userAgent)
    : m_userAgent(std::move(userAgent))
{
}

HttpFetcher::~HttpFetcher() = default;

HttpFetcher::Response HttpFetcher::fetch(const QUrl &url, int timeoutMs,
                                         const CancelFlag &cancel,
                                         int maxRetries, int retryBackoffMs)
{
    Response out;

    // 限流：距上次请求不足 minIntervalMs 则等待（0005：≥1s 礼貌间隔）；
    // 等待分片轮询取消，避免取消后白等整个间隔
    if (m_lastRequest.isValid() && m_lastRequest.elapsed() < m_minIntervalMs)
    {
        QElapsedTimer waitTimer;
        waitTimer.start();
        while (!cancel.isCancelled()
               && waitTimer.elapsed() < m_minIntervalMs - m_lastRequest.elapsed())
        {
            QEventLoop pause;
            QTimer::singleShot(kCancelPollMs, &pause, &QEventLoop::quit);
            pause.exec();
        }
        if (cancel.isCancelled())
        {
            out.error = AppError(ErrorCode::Cancelled,
                                 QStringLiteral("cancelled during rate-limit wait"));
            return out;
        }
    }

    for (int attempt = 0; attempt <= maxRetries; ++attempt)
    {
        if (cancel.isCancelled())
        {
            out.error = AppError(ErrorCode::Cancelled, QStringLiteral("cancelled before request"));
            return out;
        }

        bool cancelled = false;
        bool timedOut = false;
        out = fetchOnce(url, timeoutMs, cancel, &cancelled, &timedOut);
        m_lastRequest.restart();

        if (cancelled)
        {
            out.error = AppError(ErrorCode::Cancelled, QStringLiteral("cancelled by user"));
            return out;
        }
        if (out.error.isOk())
            return out;

        const bool retryable = timedOut || out.statusCode >= 500 || out.statusCode == 429
                               || out.statusCode == 0; // 网络层错误（无 HTTP 状态）
        if (!retryable || attempt == maxRetries)
            return out;

        QEventLoop backoff;
        QTimer backoffTimer;
        backoffTimer.setSingleShot(true);
        backoffTimer.start(retryBackoffMs);
        QObject::connect(&backoffTimer, &QTimer::timeout, &backoff, &QEventLoop::quit);
        // 退避期间也轮询取消，避免取消后白等
        QTimer cancelPoll;
        QObject::connect(&cancelPoll, &QTimer::timeout, &backoff, [&backoff, &cancel] {
            if (cancel.isCancelled())
                backoff.quit();
        });
        cancelPoll.start(kCancelPollMs);
        backoff.exec();
        cancelPoll.stop();
    }
    return out;
}

HttpFetcher::Response HttpFetcher::fetchOnce(const QUrl &url, int timeoutMs,
                                             const CancelFlag &cancel,
                                             bool *cancelled, bool *timedOut)
{
    *cancelled = false;
    *timedOut = false;

    // 线程亲和性（ENGINEERING_RULES §2）：QNetworkAccessManager 必须在调用它的线程创建。
    // fetch() 只会在 worker 线程被调用，因此 NAM 用栈对象随调用创建，绝不跨线程共享。
    QNetworkAccessManager nam;

    QNetworkRequest request(url);
    request.setTransferTimeout(timeoutMs);
    request.setRawHeader(QByteArrayLiteral("User-Agent"), m_userAgent.toUtf8());
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply *reply = nam.get(request);

    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);

    // 超时兜底定时器：Qt 的 transferTimeout 也会触发 finished，这里兜底确保 loop 退出。
    QTimer timeoutTimer;
    timeoutTimer.setSingleShot(true);
    timeoutTimer.start(timeoutMs + 1000);
    QObject::connect(&timeoutTimer, &QTimer::timeout, &loop, &QEventLoop::quit);

    // 取消轮询：命中取消则 abort，触发 finished。
    QTimer cancelTimer;
    QObject::connect(&cancelTimer, &QTimer::timeout, &nam, [reply, &cancel]() {
        if (cancel.isCancelled())
            reply->abort();
    });
    cancelTimer.start(kCancelPollMs);

    loop.exec();
    cancelTimer.stop();
    timeoutTimer.stop();

    Response out;
    out.finalUrl = reply->url();

    if (reply->error() == QNetworkReply::OperationCanceledError)
    {
        if (cancel.isCancelled())
            *cancelled = true;
        else
        {
            *timedOut = true; // setTransferTimeout 触发
            out.error = AppError(ErrorCode::NetworkError,
                                 QStringLiteral("request timed out after %1 ms").arg(timeoutMs));
        }
        return out;
    }

    if (reply->error() != QNetworkReply::NoError)
    {
        out.error = AppError(ErrorCode::NetworkError,
                             QStringLiteral("network error: %1").arg(reply->errorString()));
        return out;
    }

    const QVariant statusVar = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    out.statusCode = statusVar.isValid() ? statusVar.toInt() : 0;
    out.body = reply->readAll();

    if (out.statusCode >= 400)
    {
        out.error = AppError(ErrorCode::NetworkError,
                             QStringLiteral("HTTP %1 from %2").arg(out.statusCode).arg(url.host()));
    }
    return out;
}

} // namespace infra
} // namespace kf
