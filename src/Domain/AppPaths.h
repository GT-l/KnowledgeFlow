#pragma once

#include <QDir>
#include <QString>
#include <QStringList>

namespace kf
{
namespace domain
{

/**
 * @brief 应用标准路径（纯 Domain：无 Qt 常驻对象，仅 QString 组合）。
 *
 * 目录布局（遵循 Apple / Microsoft 桌面惯例）：
 *   macOS:  ~/Library/Application Support/KnowledgeFlow
 *   Win:    %APPDATA%/KnowledgeFlow
 *   Linux:  ~/.local/share/KnowledgeFlow（开发期用）
 *
 * A01 只建根目录与 log 子目录；data/ 等由 A02+ 按需创建。
 * rootPath 可被测试覆盖（AppPaths::setOverrideRoot），避免测试污染真实用户目录。
 */
class AppPaths
{
public:
    static QString organizationName() { return QStringLiteral("ImmerZu"); }
    static QString applicationName()  { return QStringLiteral("KnowledgeFlow"); }

    /// 可被测试覆盖的根目录。
    static QString root()
    {
        if (!s_overrideRoot.isEmpty())
            return s_overrideRoot;
        return defaultRoot();
    }

    static QString logDir()  { return root() + QStringLiteral("/log"); }
    static QString dataDir() { return root() + QStringLiteral("/data"); }

    static void setOverrideRoot(const QString &path) { s_overrideRoot = path; }
    static void clearOverrideRoot() { s_overrideRoot.clear(); }

private:
    static QString defaultRoot()
    {
#ifdef Q_OS_WIN
        const QString base = qEnvironmentVariable("APPDATA");
        if (!base.isEmpty())
            return base + QStringLiteral("/") + applicationName();
#elif defined(Q_OS_MAC)
        return QDir::homePath() + QStringLiteral("/Library/Application Support/") + applicationName();
#endif
        // Linux / 兜底
        return QDir::homePath() + QStringLiteral("/.local/share/") + applicationName();
    }

    static QString s_overrideRoot;
};

} // namespace domain
} // namespace kf
