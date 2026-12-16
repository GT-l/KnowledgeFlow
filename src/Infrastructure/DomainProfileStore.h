#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include "Domain/AppError.h"
#include "Domain/Discovery.h"

namespace kf
{
namespace infra
{

/**
 * @brief E11-B 领域包存储（数据驱动，不写死任何领域规则）。
 *
 * 数据来源：
 *  1. 内置 Qt 资源 `:/discovery/domain_profiles.json`（通用 12 维度模板 + 8 个测试领域包）；
 *  2. 可选用户文件 `<用户数据目录>/discovery/domain_profiles.json`（同 id 覆盖内置、不同 id 追加；
 *     也可覆盖/扩展 generic 维度）。用户文件损坏只记 warning，不影响内置数据可用。
 *
 * 匹配算法是通用的「名称/别名/英文名 归一边界匹配」，不包含任何具体领域分支。
 */
class DomainProfileStore
{
public:
    /// userProfilesPath 为空 → 使用 AppPaths::dataDir()/discovery/domain_profiles.json。
    explicit DomainProfileStore(const QString &userProfilesPath = QString());

    /// 重新加载内置资源与用户覆盖；内置资源不可用时返回错误（用户文件问题只记 warning）。
    domain::AppError reload();

    const QList<domain::DomainProfile> &profiles() const { return m_profiles; }
    const QList<domain::DiscoveryDimension> &genericDimensions() const { return m_genericDimensions; }

    /// 按主题文本匹配领域包（名称/别名/英文名）；未匹配返回 nullptr（调用方回退通用模板）。
    const domain::DomainProfile *match(const QString &topic) const;

    QStringList warnings() const { return m_warnings; }
    QString version() const { return m_version; }
    QString userProfilesPath() const { return m_userPath; }
    bool userOverrideLoaded() const { return m_userOverrideLoaded; }
    const domain::AppError &loadError() const { return m_loadError; }

    static QString builtInResourcePath();

private:
    QString m_userPath;
    QString m_version;
    QList<domain::DiscoveryDimension> m_genericDimensions;
    QList<domain::DomainProfile> m_profiles;
    QStringList m_warnings;
    bool m_userOverrideLoaded = false;
    domain::AppError m_loadError;
};

} // namespace infra
} // namespace kf
