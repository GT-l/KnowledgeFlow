#pragma once

#include <QString>
#include <QStringList>

namespace kf
{
namespace infra
{

/**
 * @brief 极简滚动日志（A01 版）。
 *
 * 约定：
 *  - 纯文本、追加写、UTF-8；一行一条，格式固定：
 *      [ISO时间] [级别] [模块] 消息
 *  - 文件按天滚动：knowledgeflow-YYYY-MM-DD.log
 *  - 默认关闭 INFO 以上不写盘？——不，A01 先全量写（本地单用户工具，量小），
 *    A13 性能批次再评估分级落盘。
 *  - 线程安全：QMutex 串行化写（Qt Widgets 主导但扫描器将来在后台线程）。
 */
class Logger
{
public:
    enum Level
    {
        Debug = 0,
        Info,
        Warning,
        Error
    };

    /// 指定日志目录（AppPaths::logDir()）。目录不存在自动创建。
    /// 返回空 AppError 表示成功；失败时日志退化为仅 stderr。
    static void init(const QString &logDir);

    static void debug(const QString &module, const QString &message);
    static void info(const QString &module, const QString &message);
    static void warning(const QString &module, const QString &message);
    static void error(const QString &module, const QString &message);

    static QStringList recentLines(); ///< 测试辅助：读当日文件内容

private:
    static void write(Level level, const QString &module, const QString &message);
    static QString logFilePath();

    static QString s_dir;
};

} // namespace infra
} // namespace kf
