#include "Application/ProviderRegistry.h"

#include "Infrastructure/ArxivSearchProvider.h"
#include "Infrastructure/BraveSearchProvider.h"
#include "Infrastructure/CrossrefSearchProvider.h"
#include "Infrastructure/GitHubSearchProvider.h"
#include "Infrastructure/OfficialDocsSearchProvider.h"
#include "Infrastructure/StackExchangeSearchProvider.h"
#include "Infrastructure/WikipediaSearchProvider.h"

namespace kf
{
namespace application
{

namespace
{

QString providerIdOf(const domain::ISearchProvider &provider)
{
    QString id = provider.providerInfo().id.trimmed();
    if (id.isEmpty())
        id = provider.name().trimmed();
    return id;
}

} // namespace

domain::AppError ProviderRegistry::addProvider(
    const std::shared_ptr<domain::ISearchProvider> &provider)
{
    if (!provider)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("null search provider"));
    }
    const QString id = providerIdOf(*provider);
    if (id.isEmpty())
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("search provider has no id"));
    }
    if (contains(id))
    {
        return domain::AppError(domain::ErrorCode::AlreadyExists,
                                QStringLiteral("search provider already registered: %1").arg(id));
    }
    m_providers.append(provider);
    return domain::AppError::ok();
}

bool ProviderRegistry::removeProvider(const QString &id)
{
    for (int i = 0; i < m_providers.size(); ++i)
    {
        if (providerIdOf(*m_providers.at(i)) == id)
        {
            m_providers.removeAt(i);
            return true;
        }
    }
    return false;
}

bool ProviderRegistry::contains(const QString &id) const
{
    return find(id).get() != nullptr;
}

std::shared_ptr<domain::ISearchProvider> ProviderRegistry::find(const QString &id) const
{
    for (const auto &provider : m_providers)
    {
        if (providerIdOf(*provider) == id)
            return provider;
    }
    return std::shared_ptr<domain::ISearchProvider>();
}

QList<std::shared_ptr<domain::ISearchProvider>> ProviderRegistry::all() const
{
    return m_providers;
}

QList<std::shared_ptr<domain::ISearchProvider>> ProviderRegistry::keywordSearchProviders(
    const QString &language) const
{
    QList<std::shared_ptr<domain::ISearchProvider>> result;
    const QString wanted = language.trimmed().toLower();
    for (const auto &provider : m_providers)
    {
        const domain::ProviderCapabilities caps = provider->capabilities();
        if (!caps.keywordSearch)
            continue;
        if (!wanted.isEmpty() && !caps.languages.isEmpty())
        {
            bool matches = false;
            for (const QString &lang : caps.languages)
            {
                if (lang.trimmed().toLower() == wanted)
                {
                    matches = true;
                    break;
                }
            }
            if (!matches)
                continue;
        }
        result.append(provider);
    }
    return result;
}

QList<domain::ProviderInfo> ProviderRegistry::infos() const
{
    QList<domain::ProviderInfo> result;
    result.reserve(m_providers.size());
    for (const auto &provider : m_providers)
        result.append(provider->providerInfo());
    return result;
}

QList<ProviderHealth> ProviderRegistry::healthCheck(domain::CancellationToken token) const
{
    QList<ProviderHealth> result;
    result.reserve(m_providers.size());
    for (const auto &provider : m_providers)
    {
        const domain::ProviderInfo info = provider->providerInfo();
        ProviderHealth health;
        health.providerId = providerIdOf(*provider);
        health.displayName = info.displayName;
        health.error = provider->healthCheck(token, &health.detail);
        result.append(health);
    }
    return result;
}

void ProviderRegistry::addNote(const QString &note)
{
    const QString clean = note.trimmed();
    if (!clean.isEmpty() && !m_notes.contains(clean))
        m_notes.append(clean);
}

domain::AppError registerDefaultProviders(ProviderRegistry *registry,
                                          const DefaultProviderOptions &options)
{
    if (!registry)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("null provider registry"));
    }
    const domain::AcquisitionOptions &acq = options.acquisition;
    auto add = [registry](const std::shared_ptr<domain::ISearchProvider> &provider) {
        return registry->addProvider(provider);
    };

    // 保持既有应用默认：中文维基百科（E04/E08/E10 默认端点行为不变）。
    domain::AppError err = add(std::make_shared<infra::WikipediaSearchProvider>(
        acq, QStringLiteral("https://zh.wikipedia.org/w/api.php"),
        QStringLiteral("https://zh.wikipedia.org/wiki")));
    if (!err.isOk())
        return err;
    err = add(std::make_shared<infra::StackExchangeSearchProvider>(acq));
    if (!err.isOk())
        return err;
    err = add(std::make_shared<infra::ArxivSearchProvider>(acq));
    if (!err.isOk())
        return err;
    err = add(std::make_shared<infra::CrossrefSearchProvider>(
        acq, QStringLiteral("https://api.crossref.org/works"), options.crossrefMailto));
    if (!err.isOk())
        return err;
    err = add(std::make_shared<infra::GitHubSearchProvider>(
        acq, QStringLiteral("https://api.github.com"), options.githubToken));
    if (!err.isOk())
        return err;
    err = add(std::make_shared<infra::OfficialDocsSearchProvider>(acq));
    if (!err.isOk())
        return err;

    if (options.braveApiKey.trimmed().isEmpty())
    {
        registry->addNote(QStringLiteral(
            "通用网页搜索未配置（需环境变量 KF_BRAVE_API_KEY），未注册 Brave 来源"));
    }
    else
    {
        err = add(std::make_shared<infra::BraveSearchProvider>(
            acq, QStringLiteral("https://api.search.brave.com/res/v1/web/search"),
            options.braveApiKey));
        if (!err.isOk())
            return err;
    }
    return domain::AppError::ok();
}

} // namespace application
} // namespace kf
