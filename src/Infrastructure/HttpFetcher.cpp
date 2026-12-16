#include "HttpFetcher.h"

#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QTimer>

#include <utility>

namespace kf
{
namespace infra
{

namespace
{

QString mimeOf(const QByteArray &contentType, QString *charset)
{
    const QString header = QString::fromLatin1(contentType).trimmed();
    const int semi = header.indexOf(QLatin1Char(';'));
    const QString mime = (semi < 0 ? header : header.left(semi)).trimmed().toLower();

    if (charset)
    {
        charset->clear();
        const QRegularExpression re(QStringLiteral("charset\\s*=\\s*([^;\\s]+)"),
                                    QRegularExpression::CaseInsensitiveOption);
        const QRegularExpressionMatch match = re.match(header);
        if (match.hasMatch())
            *charset = match.captured(1).trimmed();
    }
    return mime;
}

} // namespace

HttpFetcher::HttpFetcher(domain::HttpFetchOptions options)
    : m_options(std::move(options))
{
}

bool HttpFetcher::isRetryableStatus(int status)
{
    return status == 429 || (status >= 500 && status <= 599);
}

AppError HttpFetcher::fetch(const QUrl &url, CancellationToken token, FetchedContent *out) const
{
    if (out)
        *out = FetchedContent();
    if (!url.isValid() || (url.scheme() != QStringLiteral("http") &&
                           url.scheme() != QStringLiteral("https")))
    {
        return AppError(domain::ErrorCode::InvalidArgument,
                        QStringLiteral("unsupported url scheme: %1").arg(url.toString()));
    }
    if (token.isCancelled())
        return AppError(domain::ErrorCode::UserCancelled, QStringLiteral("fetch cancelled before start"));

    QNetworkAccessManager manager;
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, m_options.userAgent);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setRawHeader("Accept", "text/html,application/xhtml+xml,text/plain,application/json,application/atom+xml,application/xml;q=0.9,*/*;q=0.1");
    for (auto it = m_options.headers.constBegin(); it != m_options.headers.constEnd(); ++it)
        request.setRawHeader(it.key().toLatin1(), it.value().toUtf8());

    QNetworkReply *reply = manager.get(request);
    QEventLoop loop;
    QTimer timeoutTimer;
    QTimer cancelPoll;
    timeoutTimer.setSingleShot(true);

    bool timedOut = false;
    // FIX-05 F-36：边读边累计字节，超过上限立即 abort——旧实现先 readAll() 把整个
    // 响应读进内存再判断 maxBytes，超大响应会在检查前就吃满内存。
    bool tooLarge = false;
    qint64 receivedBytes = 0;
    QByteArray body;
    QObject::connect(&timeoutTimer, &QTimer::timeout, &loop, [&]() {
        timedOut = true;
        reply->abort();
    });
    QObject::connect(&cancelPoll, &QTimer::timeout, &loop, [&]() {
        if (token.isCancelled())
            reply->abort();
    });
    QObject::connect(reply, &QNetworkReply::readyRead, &loop, [&]() {
        if (tooLarge)
            return;
        const QByteArray chunk = reply->readAll();
        receivedBytes += chunk.size();
        body.append(chunk);
        if (receivedBytes > m_options.maxBytes)
        {
            tooLarge = true;
            reply->abort(); // 立刻停止下载，不再把余量读进内存
        }
    });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);

    cancelPoll.start(50);
    timeoutTimer.start(m_options.timeoutMs);
    loop.exec();
    timeoutTimer.stop();
    cancelPoll.stop();

    const QNetworkReply::NetworkError netError = reply->error();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (!tooLarge)
    {
        const QByteArray trailing = reply->readAll();
        receivedBytes += trailing.size();
        body.append(trailing);
    }
    const QByteArray contentType = reply->rawHeader("Content-Type");
    const QUrl effectiveUrl = reply->url();
    const QString errorText = reply->errorString();
    reply->deleteLater();

    if (token.isCancelled())
        return AppError(domain::ErrorCode::UserCancelled, QStringLiteral("fetch cancelled by user"));

    if (tooLarge)
    {
        return AppError(domain::ErrorCode::OutOfCapacity,
                        QStringLiteral("response exceeded %1 bytes (aborted after %2 bytes) from %3")
                            .arg(m_options.maxBytes).arg(receivedBytes).arg(url.toString()));
    }

    if (timedOut)
    {
        return AppError(domain::ErrorCode::NetworkError,
                        QStringLiteral("fetch timeout after %1 ms: %2")
                            .arg(m_options.timeoutMs).arg(url.toString()));
    }

    if (status >= 400)
    {
        return AppError(domain::ErrorCode::HttpStatusError,
                        QStringLiteral("http %1 from %2").arg(status).arg(url.toString()),
                        status);
    }

    if (netError != QNetworkReply::NoError)
    {
        return AppError(domain::ErrorCode::NetworkError,
                        QStringLiteral("network error %1: %2")
                            .arg(static_cast<int>(netError)).arg(errorText));
    }

    if (body.isEmpty())
        return AppError(domain::ErrorCode::InvalidArgument,
                        QStringLiteral("empty response body: %1").arg(url.toString()));

    if (body.size() > m_options.maxBytes)
    {
        return AppError(domain::ErrorCode::OutOfCapacity,
                        QStringLiteral("response too large: %1 bytes from %2")
                            .arg(body.size()).arg(url.toString()));
    }
    QString charset;
    const QString mime = mimeOf(contentType, &charset);
    if (!m_options.allowedMimeTypes.contains(mime))
    {
        return AppError(domain::ErrorCode::ParseError,
                        QStringLiteral("unsupported content type '%1' from %2")
                            .arg(mime).arg(url.toString()));
    }

    QString text;
    const QString cs = charset.isEmpty() ? QStringLiteral("UTF-8") : charset.trimmed().toUpper();
    if (cs == QStringLiteral("UTF-8") || cs == QStringLiteral("UTF8"))
    {
        QByteArray utf8 = body;
        if (utf8.startsWith("\xEF\xBB\xBF"))
            utf8.remove(0, 3);
        text = QString::fromUtf8(utf8);
        if (text.contains(QChar::ReplacementCharacter))
        {
            return AppError(domain::ErrorCode::ParseError,
                            QStringLiteral("invalid UTF-8 body from %1").arg(url.toString()));
        }
    }
    else if (cs == QStringLiteral("US-ASCII") || cs == QStringLiteral("ISO-8859-1") ||
             cs == QStringLiteral("LATIN1"))
    {
        text = QString::fromLatin1(body);
    }
    else
    {
        // 不做猜测解码，也不把乱码保存成成功内容。
        return AppError(domain::ErrorCode::ParseError,
                        QStringLiteral("unsupported charset '%1' from %2")
                            .arg(charset).arg(url.toString()));
    }

    if (out)
    {
        out->raw = body;
        out->text = text;
        out->mimeType = mime;
        out->charset = cs;
        out->effectiveUrl = effectiveUrl.toString();
        out->status = status;
    }
    return AppError::ok();
}

} // namespace infra
} // namespace kf
