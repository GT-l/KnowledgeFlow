#include "Config.h"

#include <QCoreApplication>
#include <QSettings>

namespace kf
{
namespace infra
{

namespace
{
QString g_explicitPath; // 空 = 未显式指定，走 QSettings 原生位置

QSettings makeSettings()
{
    if (!g_explicitPath.isEmpty())
        return QSettings(g_explicitPath, QSettings::IniFormat);
    return QSettings(QCoreApplication::organizationName(),
                     QCoreApplication::applicationName());
}
} // namespace

void Config::init(const QString &explicitFilePath)
{
    g_explicitPath = explicitFilePath;
}

void Config::reset()
{
    g_explicitPath.clear();
}

QString Config::value(const QString &key, const QString &defaultValue)
{
    const QSettings s = makeSettings();
    return s.value(key, defaultValue).toString();
}

void Config::setValue(const QString &key, const QString &value)
{
    QSettings s = makeSettings();
    s.setValue(key, value);
}

bool Config::contains(const QString &key)
{
    const QSettings s = makeSettings();
    return s.contains(key);
}

void Config::remove(const QString &key)
{
    QSettings s = makeSettings();
    s.remove(key);
}

void Config::sync()
{
    QSettings s = makeSettings();
    s.sync();
}

QString Config::location()
{
    return g_explicitPath;
}

} // namespace infra
} // namespace kf
