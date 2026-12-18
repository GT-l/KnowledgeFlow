#include "Infrastructure/NetworkProxy.h"

#include <QList>
#include <QNetworkProxy>
#include <QNetworkProxyFactory>
#include <QNetworkProxyQuery>
#include <QString>
#include <QUrl>

namespace kf
{
namespace infra
{

namespace
{

QNetworkProxy proxyFromEnvironment()
{
    const char *names[] = {"HTTPS_PROXY", "https_proxy", "HTTP_PROXY",
                           "http_proxy",  "ALL_PROXY",   "all_proxy"};
    for (const char *name : names)
    {
        QString raw = QString::fromLocal8Bit(qgetenv(name)).trimmed();
        if (raw.isEmpty())
            continue;
        if (!raw.contains(QStringLiteral("://")))
            raw.prepend(QStringLiteral("http://"));
        const QUrl url(raw);
        if (!url.isValid() || url.host().isEmpty())
            continue;
        QNetworkProxy proxy(QNetworkProxy::HttpProxy, url.host(),
                            static_cast<quint16>(url.port(80)));
        if (!url.userName().isEmpty())
            proxy.setUser(url.userName());
        if (!url.password().isEmpty())
            proxy.setPassword(url.password());
        return proxy;
    }
    return QNetworkProxy();
}

bool isLoopbackHost(const QString &host)
{
    const QString h = host.trimmed().toLower();
    return h == QStringLiteral("localhost") || h == QStringLiteral("127.0.0.1")
           || h == QStringLiteral("::1");
}

class EnvironmentProxyFactory : public QNetworkProxyFactory
{
public:
    explicit EnvironmentProxyFactory(const QNetworkProxy &proxy) : m_proxy(proxy) {}

    QList<QNetworkProxy> queryProxy(const QNetworkProxyQuery &query) override
    {
        // 本机回环始终直连，避免本地测试桩/本地服务被绕进代理。
        if (isLoopbackHost(query.peerHostName()))
            return {QNetworkProxy(QNetworkProxy::NoProxy)};
        return {m_proxy};
    }

private:
    QNetworkProxy m_proxy;
};

} // namespace

bool applyEnvironmentProxy()
{
    static bool installed = false;
    if (installed)
        return true;
    const QNetworkProxy proxy = proxyFromEnvironment();
    if (proxy.type() == QNetworkProxy::NoProxy)
        return false;
    QNetworkProxyFactory::setApplicationProxyFactory(new EnvironmentProxyFactory(proxy));
    installed = true;
    return true;
}

} // namespace infra
} // namespace kf
