#include "CollectResourcesUseCase.h"

#include <QUrl>

#include <utility>

#include "Infrastructure/Database.h"
#include "Infrastructure/HttpFetcher.h"

namespace kf
{
namespace application
{

namespace
{

domain::AcquisitionProgress progress(const QString &taskId, qint64 subjectId,
                                     domain::AcquisitionStage stage,
                                     int current, int total,
                                     const QString &url, const QString &message)
{
    domain::AcquisitionProgress p;
    p.taskId = taskId;
    p.subjectId = subjectId;
    p.stage = stage;
    p.current = current;
    p.total = total;
    p.url = url;
    p.message = message;
    return p;
}

} // namespace

CollectResourcesUseCase::CollectResourcesUseCase(const domain::ISearchProvider &provider,
                                                 infra::ResourceRepository &repository,
                                                 domain::AcquisitionOptions options)
    : m_provider(provider), m_repository(repository), m_options(std::move(options))
{
}

domain::AppError CollectResourcesUseCase::collect(const domain::SearchRequest &request,
                                                  domain::CancellationToken token,
                                                  const Progress &onProgress,
                                                  Result *out)
{
    if (out)
        *out = Result();
    if (!out)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("null collection result"));
    }
    if (request.subjectId <= 0 || request.keyword.trimmed().isEmpty())
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("subject and keyword are required"));
    }
    if (request.maxResults < 1 || request.maxResults > 50)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("maxResults must be between 1 and 50"));
    }

    const QString taskId = domain::newAcquisitionTaskId();
    out->taskId = taskId;
    if (onProgress)
    {
        onProgress(progress(taskId, request.subjectId, domain::AcquisitionStage::Queued,
                            0, 0, QString(), QStringLiteral("collection queued")));
    }

    QList<domain::SearchResultItem> hits;
    const domain::AppError searchError = m_provider.search(request, token, &hits);
    if (!searchError.isOk())
    {
        if (onProgress)
        {
            onProgress(progress(taskId, request.subjectId, domain::AcquisitionStage::Failed,
                                0, 0, QString(), searchError.message()));
        }
        out->errors.append(searchError.message());
        return searchError;
    }

    return collectHits(request.subjectId, request.language, taskId, hits, token, onProgress, out);
}

domain::AppError CollectResourcesUseCase::collectItems(qint64 subjectId,
                                                       const QString &language,
                                                       const QList<domain::SearchResultItem> &items,
                                                       domain::CancellationToken token,
                                                       const Progress &onProgress,
                                                       Result *out)
{
    if (out)
        *out = Result();
    if (!out)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("null collection result"));
    }
    if (subjectId <= 0)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("subject must be positive"));
    }
    if (items.isEmpty())
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("no items selected for collection"));
    }
    if (items.size() > 50)
    {
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("too many items selected (max 50)"));
    }

    const QString taskId = domain::newAcquisitionTaskId();
    out->taskId = taskId;
    if (onProgress)
    {
        onProgress(progress(taskId, subjectId, domain::AcquisitionStage::Queued,
                            0, 0, QString(), QStringLiteral("collection queued")));
    }
    return collectHits(subjectId, language, taskId, items, token, onProgress, out);
}

domain::AppError CollectResourcesUseCase::collectHits(
    qint64 subjectId, const QString &language, const QString &taskId,
    const QList<domain::SearchResultItem> &hits, domain::CancellationToken token,
    const Progress &onProgress, Result *out)
{
    // URL 级去重先做，避免重复下载；内容级哈希去重在抓取后做。
    QList<domain::SearchResultItem> pending;
    for (const domain::SearchResultItem &hit : hits)
    {
        if (token.isCancelled())
        {
            if (onProgress)
            {
                onProgress(progress(taskId, subjectId,
                                    domain::AcquisitionStage::Cancelled,
                                    0, hits.size(), QString(),
                                    QStringLiteral("collection cancelled")));
            }
            return domain::AppError(domain::ErrorCode::UserCancelled,
                                    QStringLiteral("collection cancelled"));
        }
        if (hit.url.isEmpty() ||
            (hit.url.scheme() != QStringLiteral("http") &&
             hit.url.scheme() != QStringLiteral("https")))
        {
            ++out->skipped;
            out->errors.append(QStringLiteral("unsupported url: %1").arg(hit.url.toString()));
            continue;
        }

        domain::ResourceRecord existing;
        const domain::AppError findError =
            m_repository.findByUrl(subjectId, hit.url.toString(), &existing);
        if (!findError.isOk())
        {
            out->errors.append(findError.message());
            return findError;
        }
        if (existing.id > 0)
        {
            ++out->skipped;
            continue;
        }
        pending.append(hit);
    }

    int hashSkipped = 0;
    infra::HttpFetcher fetcher(m_options.http);
    infra::AcquisitionQueue queue(m_options.retry);

    const infra::AcquisitionQueue::Task task =
        [&](const domain::SearchResultItem &item, domain::CancellationToken itemToken,
            bool *retryable, QString *detail) -> domain::AppError {
        if (retryable)
            *retryable = false;
        if (detail)
            detail->clear();

        infra::FetchedContent fetched;
        const domain::AppError fetchError = fetcher.fetch(item.url, itemToken, &fetched);
        if (!fetchError.isOk())
        {
            if (retryable)
            {
                *retryable = fetchError.code() == domain::ErrorCode::NetworkError ||
                             (fetchError.code() == domain::ErrorCode::HttpStatusError &&
                              infra::HttpFetcher::isRetryableStatus(fetchError.statusCode()));
            }
            if (detail)
                *detail = fetchError.message();
            return fetchError;
        }

        // A05 只接受文本类页面；HTML 正文提取属于 A06。
        if (fetched.mimeType != QStringLiteral("text/html") &&
            fetched.mimeType != QStringLiteral("application/xhtml+xml") &&
            fetched.mimeType != QStringLiteral("text/plain"))
        {
            const domain::AppError err(domain::ErrorCode::ParseError,
                                       QStringLiteral("unsupported page type: %1")
                                           .arg(fetched.mimeType));
            if (detail)
                *detail = err.message();
            return err;
        }

        const QString hash = infra::ResourceRepository::hashContent(fetched.text);
        bool hashExists = false;
        const domain::AppError hashError =
            m_repository.existsByHash(subjectId, hash, &hashExists);
        if (!hashError.isOk())
        {
            if (detail)
                *detail = hashError.message();
            return hashError;
        }
        if (hashExists)
        {
            ++hashSkipped;
            if (detail)
                *detail = QStringLiteral("duplicate content skipped");
            return domain::AppError::ok();
        }

        domain::ResourceRecord record;
        record.subjectId = subjectId;
        record.title = item.title;
        record.url = item.url.toString();
        record.sourceName = item.sourceName;
        record.author = item.author;
        record.publishedAt = item.publishedAt;
        record.fetchedAt = infra::Database::nowIsoUtc();
        record.content = fetched.text;
        record.contentHash = hash;
        record.language = language;
        record.status = QStringLiteral("raw");

        qint64 resourceId = 0;
        const domain::AppError saveError = m_repository.save(record, &resourceId);
        if (!saveError.isOk())
        {
            if (detail)
                *detail = saveError.message();
            return saveError;
        }
        out->resourceIds.append(resourceId);
        return domain::AppError::ok();
    };

    const infra::AcquisitionQueue::Failure onFailure =
        [&](const domain::SearchResultItem &item, const domain::AppError &error) {
        domain::ResourceRecord failed;
        failed.subjectId = subjectId;
        failed.title = item.title;
        failed.url = item.url.toString();
        failed.sourceName = item.sourceName;
        failed.author = item.author;
        failed.publishedAt = item.publishedAt;
        failed.fetchedAt = infra::Database::nowIsoUtc();
        failed.language = language;
        failed.errorMessage = error.message();

        qint64 failedId = 0;
        const domain::AppError saveError = m_repository.saveFailure(failed, &failedId);
        if (!saveError.isOk())
            out->errors.append(QStringLiteral("failed to persist error: %1").arg(saveError.message()));
        out->errors.append(QStringLiteral("%1: %2").arg(item.url.toString(), error.message()));
    };

    int succeeded = 0;
    int failed = 0;
    const domain::AppError runError = queue.run(taskId, subjectId, pending,
                                                token, task, onProgress, onFailure,
                                                &succeeded, &failed);
    if (!runError.isOk())
    {
        out->errors.append(runError.message());
        return runError;
    }

    out->saved = qMax(0, succeeded - hashSkipped);
    out->skipped += hashSkipped;
    out->failed = failed;
    return domain::AppError::ok();
}

} // namespace application
} // namespace kf
