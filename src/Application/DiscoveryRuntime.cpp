#include "Application/DiscoveryRuntime.h"

#include <QUrl>

#include "Infrastructure/HttpFetcher.h"

namespace kf
{
namespace application
{

DiscoverySourceCallbacks makeDiscoverySourceCallbacks(const ProviderRegistry &registry,
                                                      const QStringList &providerIds,
                                                      const domain::HttpFetchOptions &http)
{
    DiscoverySourceCallbacks cb;
    cb.search = [&registry, providerIds](const QString &keyword, const QString &language,
                                         int maxResults, const QStringList &providers,
                                         domain::CancellationToken token,
                                         QList<domain::SearchResultItem> *out) -> domain::AppError {
        if (out)
            out->clear();
        if (!out)
            return domain::AppError(domain::ErrorCode::InvalidArgument,
                                    QStringLiteral("null discovery search output"));
        const QString trimmed = keyword.trimmed();
        if (trimmed.isEmpty())
            return domain::AppError::ok();

        QList<std::shared_ptr<domain::ISearchProvider>> targets;
        if (!providerIds.isEmpty())
        {
            for (const QString &id : providerIds)
            {
                const std::shared_ptr<domain::ISearchProvider> provider = registry.find(id);
                if (provider)
                    targets.append(provider);
            }
        }
        else if (!providers.isEmpty())
        {
            for (const std::shared_ptr<domain::ISearchProvider> &provider : registry.all())
            {
                if (!provider)
                    continue;
                const domain::ProviderInfo info = provider->providerInfo();
                if (providers.contains(info.id) || providers.contains(provider->name()))
                    targets.append(provider);
            }
        }
        else
        {
            targets = registry.keywordSearchProviders(language);
        }

        for (const std::shared_ptr<domain::ISearchProvider> &provider : targets)
        {
            if (!provider)
                continue;
            domain::SearchRequest request;
            request.subjectId = 0;
            request.keyword = trimmed;
            request.language = language;
            request.maxResults = qBound(1, maxResults, 50);
            QList<domain::SearchResultItem> items;
            const domain::AppError err = provider->search(request, token, &items);
            if (!err.isOk())
                continue; // 单源失败隔离：继续其他来源
            const domain::ProviderInfo info = provider->providerInfo();
            for (domain::SearchResultItem item : items)
            {
                if (item.providerId.isEmpty())
                    item.providerId = info.id.isEmpty() ? provider->name() : info.id;
                if (item.sourceName.isEmpty())
                    item.sourceName = info.displayName.isEmpty() ? info.id : info.displayName;
                if (item.sourceType.isEmpty())
                    item.sourceType = info.sourceType;
                if (item.credibility <= 0.0)
                    item.credibility = info.credibility;
                out->append(item);
            }
        }
        return domain::AppError::ok();
    };

    cb.fetch = [http](const QString &url, domain::CancellationToken token, QString *content,
                      QString *title, QString *effectiveUrl) -> domain::AppError {
        if (!content)
            return domain::AppError(domain::ErrorCode::InvalidArgument,
                                    QStringLiteral("null discovery fetch content"));
        const QUrl target(url);
        if (!target.isValid() || target.scheme().isEmpty())
            return domain::AppError(domain::ErrorCode::InvalidArgument,
                                    QStringLiteral("invalid discovery fetch url: %1").arg(url));
        infra::HttpFetcher fetcher(http);
        infra::FetchedContent fetched;
        const domain::AppError err = fetcher.fetch(target, token, &fetched);
        if (!err.isOk())
            return err;
        *content = fetched.text;
        if (title)
            *title = QString();
        if (effectiveUrl)
            *effectiveUrl = fetched.effectiveUrl.isEmpty() ? url : fetched.effectiveUrl;
        return domain::AppError::ok();
    };
    return cb;
}

} // namespace application
} // namespace kf
