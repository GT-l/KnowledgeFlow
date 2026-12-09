#pragma once

#include <QString>

namespace kf
{
namespace infra
{

/**
 * @brief 键值配置（A01 版）。
 *
 * 存储策略：
 *  - 默认走 QSettings 原生位置（macOS: ~/Library/Preferences/<org>.<app>.plist；
 *    Windows: 注册表 HKCU\Software\<org>\<app>）。
 *  - 测试或便携模式可用 init(path) 指定显式 INI 文件，实现与用户真实配置隔离。
 *
 * 实现约定：
 *  - 每次调用现场构造 QSettings，不持有静态实例（ENGINEERING_RULES：
 *    不允许静态全局对象承担复杂生命周期管理；QSettings 构造成本对配置读写量可忽略）。
 *  - 只存键值字符串，复杂类型由调用方序列化；A05 起的 API Key 须另行走安全存储，不进明文配置。
 */
class Config
{
public:
    /// 指定显式配置文件（INI）。传空则使用 QSettings 原生默认位置。
    /// 必须在首次调用 value/setValue 前设置；测试结束调用 reset()。
    static void init(const QString &explicitFilePath);
    static void reset();

    static QString value(const QString &key, const QString &defaultValue = QString());
    static void setValue(const QString &key, const QString &value);
    static bool contains(const QString &key);
    static void remove(const QString &key);
    static void sync();

    /// 测试辅助：当前实际使用的存储位置（显式文件路径或 native 标记）。
    static QString location();
};

} // namespace infra
} // namespace kf
