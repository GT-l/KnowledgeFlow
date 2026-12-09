#include "Logger.h"

#include <QDate>
#include <QDir>
#include <QFile>
#include <QMutex>
#include <QMutexLocker>
#include <QTextStream>
#include <QDateTime>

namespace kf
{
namespace infra
{

namespace
{
QMutex g_mutex;
QString g_dir; // 空表示未初始化：仅写 stderr

const char *levelName(Logger::Level lv)
{
    switch (lv)
    {
    case Logger::Debug:   return "DEBUG";
    case Logger::Info:    return "INFO ";
    case Logger::Warning: return "WARN ";
    case Logger::Error:   return "ERROR";
    }
    return "?????";
}
} // namespace

void Logger::init(const QString &logDir)
{
    QMutexLocker lock(&g_mutex);
    g_dir.clear();
    QDir d(logDir);
    if (!d.exists() && !d.mkpath(QStringLiteral(".")))
    {
        fprintf(stderr, "[kf.Logger] cannot create log dir: %s\n",
                logDir.toUtf8().constData());
        return; // 保持未初始化，仅 stderr
    }
    g_dir = logDir;
}

QString Logger::logFilePath()
{
    const QString day = QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd"));
    return g_dir + QStringLiteral("/knowledgeflow-%1.log").arg(day);
}

void Logger::write(Level level, const QString &module, const QString &message)
{
    const QString line = QStringLiteral("[%1] [%2] [%3] %4")
        .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd hh:mm:ss.zzz")),
             QString::fromLatin1(levelName(level)), module, message);

    // stderr 始终输出（开发期直接看终端）
    fprintf(stderr, "%s\n", line.toUtf8().constData());

    QMutexLocker lock(&g_mutex);
    if (g_dir.isEmpty())
        return;
    QFile f(logFilePath());
    if (!f.open(QIODevice::Append | QIODevice::Text))
        return;
    QTextStream ts(&f);
    ts.setEncoding(QStringConverter::Utf8);
    ts << line << Qt::endl;
}

void Logger::debug(const QString &m, const QString &msg)   { write(Debug, m, msg); }
void Logger::info(const QString &m, const QString &msg)    { write(Info, m, msg); }
void Logger::warning(const QString &m, const QString &msg) { write(Warning, m, msg); }
void Logger::error(const QString &m, const QString &msg)   { write(Error, m, msg); }

QStringList Logger::recentLines()
{
    QMutexLocker lock(&g_mutex);
    if (g_dir.isEmpty())
        return {};
    QFile f(logFilePath());
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    QTextStream ts(&f);
    ts.setEncoding(QStringConverter::Utf8);
    QStringList out;
    while (!ts.atEnd())
        out << ts.readLine();
    return out;
}

} // namespace infra
} // namespace kf
