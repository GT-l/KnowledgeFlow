#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <memory>

#include "Domain/Acquisition.h"
#include "Domain/AppError.h"

namespace kf
{
namespace application
{

/// 单个来源的健康检查结果（detail 为来源给出的可读说明；错误保留原始分类）。
struct ProviderHealth
{
    QString providerId;
    QString displayName;
    domain::AppError error;
    QString detail;
};

/// 默认来源集合的装配参数（密钥/邮箱只由 main 从环境变量读取后传入，不写在代码/配置里）。
struct DefaultProviderOptions
{
    domain::AcquisitionOptions acquisition;
    QString braveApiKey;    ///< 环境变量 KF_BRAVE_API_KEY（可选；为空则不注册 Brave）
    QString githubToken;    ///< 环境变量 KF_GITHUB_TOKEN（可选，仅用于提高 GitHub 匿名配额）
    QString crossrefMailto; ///< 环境变量 KF_CROSSREF_MAILTO（可选，Crossref 礼貌池）
};

/**
 * @brief E11-C 搜索来源注册表：按 id/能力查询、统一健康检查、默认来源装配。
 *
 * 纯内存对象，不访问网络（healthCheck 除外，且由调用方决定何时调用）；
 * 来源通过 ISearchProvider 接口注入，业务层不写死具体来源分支。
 */
class ProviderRegistry
{
public:
    /// 注册来源（id 取 providerInfo().id，空则用 name()）；重复 id → AlreadyExists。
    domain::AppError addProvider(const std::shared_ptr<domain::ISearchProvider> &provider);
    bool removeProvider(const QString &id);
    bool contains(const QString &id) const;
    std::shared_ptr<domain::ISearchProvider> find(const QString &id) const;

    /// 已注册来源（= 当前可用集合；需 Key 未配置的来源不注册，由 notes 说明）。
    QList<std::shared_ptr<domain::ISearchProvider>> all() const;
    QList<std::shared_ptr<domain::ISearchProvider>> available() const { return m_providers; }

    /// 支持关键词搜索的来源；language 非空时只保留声明支持该语言或未声明语言的来源。
    QList<std::shared_ptr<domain::ISearchProvider>> keywordSearchProviders(
        const QString &language = QString()) const;

    QList<domain::ProviderInfo> infos() const;

    /// 逐个调用来源 healthCheck（不因单个失败中断）；返回顺序与注册顺序一致。
    QList<ProviderHealth> healthCheck(domain::CancellationToken token = {}) const;

    /// 未注册/降级说明（例如未配置通用网页搜索 Key），供界面/状态如实展示。
    void addNote(const QString &note);
    QStringList notes() const { return m_notes; }

private:
    QList<std::shared_ptr<domain::ISearchProvider>> m_providers;
    QStringList m_notes;
};

/**
 * @brief 装配默认来源集合：Wikipedia / StackExchange / arXiv / Crossref / GitHub / OfficialDocs
 *        + 可选 Brave（仅当 braveApiKey 非空时注册）。
 *
 * 若 Brave Key 为空：不注册 Brave，并在 registry->notes() 记录「通用网页搜索未配置」。
 */
domain::AppError registerDefaultProviders(ProviderRegistry *registry,
                                          const DefaultProviderOptions &options);

} // namespace application
} // namespace kf
