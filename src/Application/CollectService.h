#pragma once

#include <QObject>
#include <QVector>
#include <QFutureWatcher>

#include "Domain/AppError.h"
#include "Domain/Resource.h"
#include "Domain/SearchTypes.h"

namespace kf
{
namespace infra
{
class Database;
class HttpFetcher;
class ResourceRepository;
}

namespace application
{

struct CollectRequest
{
    qint64 subjectId = 0;
    QString keyword;
    QString language = QStringLiteral("zh");
    int maxResults = 5;
    int fetchTimeoutMs = 15000;
    int maxRetries = 1;       ///< 默认礼貌重试（0005 §3）
    int retryBackoffMs = 1000;
    int minIntervalMs = 1000; ///< 限流间隔；测试可调小
};

/**
 * @brief 采集编排（A05）：搜索 → 逐条抓取 → 批量落库。
 *
 * 线程与所有权（docs/decisions/0005 §2）：
 *  - start() 在主线程做去重预检，QtConcurrent 在 worker 线程跑网络；
 *    DB 读写全部回主线程（单连接不跨线程，ENGINEERING_RULES §2）。
 *  - 取消后已完成抓取的条目仍然落库（含 failed 记录，不伪造成功）。
 *  - 状态信号（ARCHITECTURE §10）：progress / finished / failed / cancelled。
 */
class CollectService : public QObject
{
    Q_OBJECT

public:
    /// Database 用于用例层事务边界（ARCHITECTURE §7：事务边界由用例层控制）。
    CollectService(infra::HttpFetcher &fetcher, domain::ISearchProvider &provider,
                   infra::Database &db, infra::ResourceRepository &repo,
                   QObject *parent = nullptr);
    ~CollectService() override;

    bool isRunning() const { return m_running; }

public slots:
    void start(const application::CollectRequest &request);
    void cancel();

signals:
    void progress(int done, int total, const QString &currentTitle);
    void finished(int saved, int failed);   ///< 全部处理完成（saved 含 failed 记录条数外的正常条数）
    void failed(const domain::AppError &error); ///< 整体失败（如搜索失败）
    void cancelled(int saved);

private:
    domain::AppError saveAll(const QVector<domain::Resource> &items,
                             int *savedCount, int *failedCount);

    infra::HttpFetcher &m_fetcher;
    domain::ISearchProvider &m_provider;
    infra::Database &m_db;
    infra::ResourceRepository &m_repo;
    QFutureWatcher<QVector<domain::Resource>> *m_watcher = nullptr;
    domain::CancelFlag m_cancel;
    bool m_running = false;
};

} // namespace application
} // namespace kf
