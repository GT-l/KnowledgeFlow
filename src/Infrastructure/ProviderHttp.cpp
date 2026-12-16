#include "ProviderHttp.h"

#include <QDateTime>
#include <QJsonParseError>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QThread>
#include <QTimeZone>

#include <utility>

namespace kf
{
namespace infra
{

namespace
{

domain::AppError sleepInterruptible(int delayMs, domain::CancellationToken token)
{
    int remaining = qMax(0, delayMs);
    while (remaining > 0)
    {
        if (token.isCancelled())
        {
            return domain::AppError(domain::ErrorCode::UserCancelled,
                                    QStringLiteral("provider request cancelled while waiting"));
        }
        const int chunk = qMin(20, remaining);
        QThread::msleep(static_cast<unsigned long>(chunk));
        remaining -= chunk;
    }
    return domain::AppError::ok();
}

bool isXmlMime(const QString &mime)
{
    return mime == QStringLiteral("application/atom+xml") ||
           mime == QStringLiteral("application/xml") ||
           mime == QStringLiteral("text/xml");
}

} // namespace

ProviderHttpClient::ProviderHttpClient(domain::AcquisitionOptions options)
    : m_options(std::move(options))
{
}

domain::AppError ProviderHttpClient::waitForSlot(domain::CancellationToken token) const
{
    QMutexLocker locker(&m_throttle);
    const qint64 interval = qMax(0, m_options.retry.minIntervalMs);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (interval > 0 && m_lastRequestMs > 0)
    {
        qint64 remaining = m_lastRequestMs + interval - now;
        while (remaining > 0)
        {
            if (token.isCancelled())
            {
                return domain::AppError(domain::ErrorCode::UserCancelled,
                                        QStringLiteral("provider request cancelled"));
            }
            const int chunk = static_cast<int>(qMin<qint64>(20, remaining));
            QThread::msleep(static_cast<unsigned long>(chunk));
            remaining -= chunk;
        }
    }
    if (token.isCancelled())
    {
        return domain::AppError(domain::ErrorCode::UserCancelled,
                                QStringLiteral("provider request cancelled"));
    }
    m_lastRequestMs = QDateTime::currentMSecsSinceEpoch();
    return domain::AppError::ok();
}

domain::AppError ProviderHttpClient::fetch(const QUrl &url, domain::CancellationToken token,
                                           FetchedContent *out,
                                           const QHash<QString, QString> &extraHeaders) const
{
    if (out)
        *out = FetchedContent();
    if (!url.isValid() || (url.scheme() != QStringLiteral("http") &&
                           url.scheme() != QStringLiteral("https")))
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("invalid provider url: %1").arg(url.toString()));
    }

    const int maxRetries = qMax(0, m_options.retry.maxRetries);
    domain::AppError lastError(domain::ErrorCode::NetworkError,
                               QStringLiteral("provider request failed"));
    for (int attempt = 0; attempt <= maxRetries; ++attempt)
    {
        const domain::AppError slotError = waitForSlot(token);
        if (!slotError.isOk())
            return slotError;

        domain::HttpFetchOptions http = m_options.http;
        for (auto it = extraHeaders.constBegin(); it != extraHeaders.constEnd(); ++it)
            http.headers.insert(it.key(), it.value());

        FetchedContent fetched;
        const domain::AppError fetchError =
            HttpFetcher(http).fetch(url, token, &fetched);
        if (fetchError.isOk())
        {
            if (out)
                *out = fetched;
            return domain::AppError::ok();
        }
        lastError = fetchError;
        if (fetchError.code() == domain::ErrorCode::UserCancelled)
            return fetchError;
        if (attempt >= maxRetries)
            break;
        // 仅 429 / 5xx 重试；4xx 明确拒绝不重试（不绕过访问限制）。
        if (fetchError.code() != domain::ErrorCode::HttpStatusError ||
            !HttpFetcher::isRetryableStatus(fetchError.statusCode()))
            break;
        const domain::AppError sleepError =
            sleepInterruptible(m_options.retry.retryDelayMs, token);
        if (!sleepError.isOk())
            return sleepError;
    }
    return lastError;
}

domain::AppError ProviderHttpClient::fetchJson(const QUrl &url, domain::CancellationToken token,
                                               QJsonDocument *out,
                                               const QHash<QString, QString> &extraHeaders) const
{
    if (out)
        *out = QJsonDocument();
    if (!out)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("null json output"));
    }

    FetchedContent fetched;
    const domain::AppError fetchError = fetch(url, token, &fetched, extraHeaders);
    if (!fetchError.isOk())
        return fetchError;

    if (fetched.mimeType != QStringLiteral("application/json"))
    {
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("endpoint did not return JSON: %1")
                                    .arg(fetched.mimeType));
    }

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(fetched.raw, &parseError);
    if (parseError.error != QJsonParseError::NoError)
    {
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("invalid JSON response: %1")
                                    .arg(parseError.errorString()));
    }
    *out = doc;
    return domain::AppError::ok();
}

domain::AppError ProviderHttpClient::fetchXmlText(const QString &sourceLabel, const QUrl &url,
                                                  domain::CancellationToken token,
                                                  QString *outXml) const
{
    if (outXml)
        outXml->clear();
    if (!outXml)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("null xml output"));
    }

    FetchedContent fetched;
    const domain::AppError fetchError = fetch(url, token, &fetched);
    if (!fetchError.isOk())
        return fetchError;

    if (!isXmlMime(fetched.mimeType))
    {
        return domain::AppError(domain::ErrorCode::ParseError,
                                QStringLiteral("%1 endpoint did not return XML: %2")
                                    .arg(sourceLabel, fetched.mimeType));
    }
    *outXml = fetched.text;
    return domain::AppError::ok();
}

QString cleanProviderText(const QString &raw)
{
    QString text(raw);
    text.remove(QRegularExpression(QStringLiteral("<[^>]*>")));
    text.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    text.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    text.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    text.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
    text.replace(QStringLiteral("&#39;"), QStringLiteral("'"));
    text.replace(QStringLiteral("&#x27;"), QStringLiteral("'"));
    text.replace(QStringLiteral("&apos;"), QStringLiteral("'"));
    text.replace(QStringLiteral("&nbsp;"), QStringLiteral(" "));
    return text.simplified();
}

QString isoFromUnixSeconds(qint64 seconds)
{
    if (seconds <= 0)
        return QString();
    return QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::utc()).toString(Qt::ISODate);
}

} // namespace infra
} // namespace kf
