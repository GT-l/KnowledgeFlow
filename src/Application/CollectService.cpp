#include "CollectService.h"

#include <QCryptographicHash>
#include <QFutureWatcher>
#include <QSet>
#include <QtConcurrent/QtConcurrentRun>

#include "Infrastructure/Database.h"
#include "Infrastructure/HttpFetcher.h"
#include "Infrastructure/ResourceRepository.h"

namespace kf
{
namespace application
{

using domain::AppError;
using domain::CancelFlag;
using domain::ErrorCode;
using domain::Resource;

CollectService::CollectService(infra::HttpFetcher &fetcher, domain::ISearchProvider &provider,
                               infra::Database &db, infra::ResourceRepository &repo,
                               QObject *parent)
    : QObject(parent), m_fetcher(fetcher), m_provider(provider), m_db(db), m_repo(repo),
      m_watcher(new QFutureWatcher<QVector<Resource>>(this))
{
    // AppError 跨线程信号需要注册元类型
    qRegisterMetaType<domain::AppError>("domain::AppError");

    connect(m_watcher, &QFutureWatcher<QVector<Resource>>::finished, this, [this] {
        m_running = false;
        const QVector<Resource> items = m_watcher->result();

        int saved = 0, failedCount = 0;
        const AppError saveErr = saveAll(items, &saved, &failedCount);

        if (m_cancel.isCancelled())
        {
            emit cancelled(saveErr.isOk() ? saved : 0);
            return;
        }
        if (!saveErr.isOk())
        {
            emit failed(saveErr);
            return;
        }
        emit finished(saved, failedCount);
    });
}

CollectService::~CollectService() = default;

void CollectService::start(const CollectRequest &request)
{
    if (m_running)
        return;

    if (request.subjectId <= 0 || request.keyword.trimmed().isEmpty())
    {
        emit failed(AppError(ErrorCode::InvalidArgument,
                             QStringLiteral("采集参数无效：主题或关键词为空")));
        return;
    }

    m_cancel = CancelFlag{}; // 重置取消标志
    m_running = true;

    // 去重预检（主线程；单连接不跨线程）
    QList<domain::Resource> existing;
    const AppError listErr = m_repo.listBySubject(request.subjectId, &existing);
    if (!listErr.isOk())
    {
        m_running = false;
        emit failed(listErr);
        return;
    }
    QSet<QString> knownUrls;
    for (const Resource &r : existing)
        knownUrls.insert(r.url);

    m_fetcher.setMinIntervalMs(request.minIntervalMs);

    const CollectRequest req = request;
    const CancelFlag cancel = m_cancel;
    const QSet<QString> skipUrls = knownUrls;

    QFuture<QVector<Resource>> future = QtConcurrent::run(
        [this, req, cancel, skipUrls]() -> QVector<Resource> {
            QVector<Resource> out;

            const domain::SearchResult searchResult =
                m_provider.search({req.keyword, req.language, req.maxResults}, cancel);
            if (!searchResult.error.isOk())
            {
                // 搜索整体失败：经 finished 分支统一处理（用单条 failed 资源承载？不行——
                // 整体失败直接发 failed 信号，见下方 result 包装）
                Resource errItem;
                errItem.subjectId = req.subjectId;
                errItem.status = domain::ResourceStatus::Failed;
                errItem.errorMessage = searchResult.error.message();
                errItem.title = QStringLiteral("__SEARCH_FAILED__"); // 内部哨兵，落库前剔除
                out.append(errItem);
                return out;
            }

            int done = 0;
            const int total = searchResult.items.size();
            for (const domain::SearchResultItem &item : searchResult.items)
            {
                if (cancel.isCancelled())
                    break;
                emit progress(done, total, item.title);
                ++done;

                if (skipUrls.contains(item.url))
                    continue; // 同主题下 URL 已存在（0005 去重）

                Resource r;
                r.subjectId = req.subjectId;
                r.title = item.title;
                r.url = item.url;
                r.sourceName = QStringLiteral("Wikipedia");
                r.language = req.language;
                r.fetchedAt = infra::Database::nowIsoUtc();

                const QUrl pageUrl(item.url);
                const infra::HttpFetcher::Response resp =
                    m_fetcher.fetch(pageUrl, req.fetchTimeoutMs, cancel,
                                    req.maxRetries, req.retryBackoffMs);
                if (cancel.isCancelled() && resp.error.code() == ErrorCode::Cancelled)
                {
                    // 用户取消：本条不入库（未完成的内容），保持与"部分落库"一致
                    break;
                }
                if (!resp.error.isOk())
                {
                    r.status = domain::ResourceStatus::Failed;
                    r.errorMessage = resp.error.message();
                }
                else
                {
                    r.status = domain::ResourceStatus::Raw;
                    r.content = QString::fromUtf8(resp.body);
                    r.contentHash = QString::fromLatin1(
                        QCryptographicHash::hash(resp.body, QCryptographicHash::Sha256).toHex());
                }
                out.append(r);
            }
            emit progress(done, total, QString());
            return out;
        });

    m_watcher->setFuture(future);
}

void CollectService::cancel()
{
    m_cancel.cancel();
}

AppError CollectService::saveAll(const QVector<Resource> &items, int *savedCount,
                                 int *failedCount)
{
    *savedCount = 0;
    *failedCount = 0;

    QVector<Resource> persistable;
    bool searchFailed = false;
    QString searchError;
    for (const Resource &r : items)
    {
        if (r.title == QStringLiteral("__SEARCH_FAILED__"))
        {
            searchFailed = true;
            searchError = r.errorMessage;
            continue;
        }
        persistable.append(r);
    }
    if (searchFailed)
        return AppError(ErrorCode::NetworkError,
                        QStringLiteral("搜索失败：%1").arg(searchError));

    infra::DbTransaction tx(m_db.connection());
    for (const Resource &r : persistable)
    {
        qint64 id = 0;
        const AppError err = m_repo.insert(r, &id);
        if (!err.isOk())
        {
            // 单条失败：整体回滚并上报，不静默丢数据
            return err;
        }
        ++*savedCount;
        if (r.status == domain::ResourceStatus::Failed)
            ++*failedCount;
    }
    if (!tx.commit())
        return AppError(ErrorCode::DatabaseError, QStringLiteral("采集结果提交失败"));
    return AppError::ok();
}

} // namespace application
} // namespace kf
