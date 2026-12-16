#include <QtTest/QtTest>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QTemporaryDir>
#include <QThread>

#include <atomic>
#include <memory>

#include "Application/DiscoveryControl.h"
#include "Application/KnowledgeCandidateExtractor.h"
#include "Application/KnowledgeDiscoveryEngine.h"
#include "Application/KnowledgeDiscoveryJob.h"
#include "Domain/Discovery.h"
#include "Domain/Knowledge.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/DiscoveryRepository.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "TestSupport.h"

using namespace kf;
using namespace kf::domain;
using namespace kf::infra;
using namespace kf::application;

namespace
{

QString pageUrl(const QString &slug)
{
    return QStringLiteral("https://docs.test/") + slug;
}

/// 归一关键词 → fixture 页面 slug（与 test_discovery_engine 一致）。
QString slugFor(const QString &keyword)
{
    const QString norm = KnowledgeCandidateExtractor::normalizeKeyword(keyword);
    if (norm == QStringLiteral("c++"))
        return QStringLiteral("cpp");
    if (norm == QStringLiteral("内存管理"))
        return QStringLiteral("memory");
    if (norm == QStringLiteral("智能指针"))
        return QStringLiteral("smart");
    if (norm == KnowledgeCandidateExtractor::normalizeKeyword(QStringLiteral("shared_ptr")))
        return QStringLiteral("shared");
    if (norm == QStringLiteral("引用计数"))
        return QStringLiteral("refcount");
    return QString();
}

DiscoverySourceCallbacks makeCallbacks(const QHash<QString, QString> &pages)
{
    DiscoverySourceCallbacks cb;
    cb.search = [pages](const QString &keyword, const QString &language, int maxResults,
                        const QStringList &providers, domain::CancellationToken token,
                        QList<domain::SearchResultItem> *out) -> domain::AppError {
        Q_UNUSED(language);
        Q_UNUSED(providers);
        Q_UNUSED(token);
        Q_UNUSED(maxResults);
        if (!out)
            return domain::AppError(domain::ErrorCode::InvalidArgument,
                                    QStringLiteral("null search output"));
        out->clear();
        const QString slug = slugFor(keyword);
        if (slug.isEmpty() || !pages.contains(slug))
            return domain::AppError::ok();
        domain::SearchResultItem item;
        item.providerId = QStringLiteral("fixture");
        item.sourceName = QStringLiteral("Fixture Docs");
        item.sourceType = QStringLiteral("official_docs");
        item.title = keyword;
        item.url = QUrl(pageUrl(slug));
        item.snippet = QStringLiteral("fixture page for %1").arg(keyword);
        item.credibility = 0.9;
        out->append(item);
        return domain::AppError::ok();
    };
    cb.fetch = [pages](const QString &url, domain::CancellationToken token, QString *content,
                       QString *title, QString *effectiveUrl) -> domain::AppError {
        Q_UNUSED(token);
        if (!content)
            return domain::AppError(domain::ErrorCode::InvalidArgument,
                                    QStringLiteral("null fetch content"));
        const QString prefix = QStringLiteral("https://docs.test/");
        const QString key = url.startsWith(prefix) ? url.mid(prefix.size()) : QString();
        if (key.isEmpty() || !pages.contains(key))
            return domain::AppError(domain::ErrorCode::NotFound,
                                    QStringLiteral("fixture url not found: %1").arg(url));
        *content = pages.value(key);
        if (title)
            *title = key;
        if (effectiveUrl)
            *effectiveUrl = url;
        return domain::AppError::ok();
    };
    return cb;
}

QHash<QString, QString> fixturePages()
{
    QHash<QString, QString> pages;
    pages.insert(QStringLiteral("cpp"),
                 QStringLiteral("<html><body><h1>C++</h1><h2>历史</h2><h2>概述</h2>"
                                "<h2>内存管理</h2><h2>参见</h2></body></html>"));
    pages.insert(QStringLiteral("memory"),
                 QStringLiteral("<html><body><h1>内存管理</h1><h2>智能指针</h2>"
                                "<h2>参考文献</h2></body></html>"));
    pages.insert(QStringLiteral("smart"),
                 QStringLiteral("<html><body><h1>智能指针</h1><h2>shared_ptr</h2>"
                                "</body></html>"));
    pages.insert(QStringLiteral("shared"),
                 QStringLiteral("<html><body><h1>shared_ptr</h1><h2>引用计数</h2>"
                                "</body></html>"));
    pages.insert(QStringLiteral("refcount"),
                 QStringLiteral("<html><body><h1>引用计数</h1><p>引用计数是一种内存管理技术。</p>"
                                "</body></html>"));
    return pages;
}

QString configJson(int maxDepth, int maxNodes = 50, int maxPages = 20, int maxTotalQueries = 50,
                   int staleRounds = 5)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("maxDepth"), maxDepth);
    obj.insert(QStringLiteral("maxNodes"), maxNodes);
    obj.insert(QStringLiteral("maxPages"), maxPages);
    obj.insert(QStringLiteral("maxResultsPerQuery"), 5);
    obj.insert(QStringLiteral("maxTotalQueries"), maxTotalQueries);
    obj.insert(QStringLiteral("staleRoundsToStop"), staleRounds);
    return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
}

DiscoveryNodeRecord findNodeByKeyword(DiscoveryRepository &repo, qint64 taskId,
                                      const QString &keyword)
{
    QList<DiscoveryNodeRecord> nodes;
    repo.listNodes(taskId, -1, 200, &nodes);
    const QString norm = KnowledgeCandidateExtractor::normalizeKeyword(keyword);
    for (const DiscoveryNodeRecord &n : nodes)
    {
        if (n.normalizedKeyword == norm)
            return n;
    }
    return DiscoveryNodeRecord();
}

QStringList sortedConnectionNames(const Database &db)
{
    QStringList names = db.threadConnectionNames();
    names.sort();
    return names;
}

/// 给搜索/抓取回调加上固定延时，模拟真实网络耗时，让主线程事件循环有可观察的窗口。
DiscoverySourceCallbacks withDelays(const DiscoverySourceCallbacks &base, int searchDelayMs,
                                    int fetchDelayMs)
{
    DiscoverySourceCallbacks cb = base;
    const DiscoverySourceCallbacks::SearchFn baseSearch = base.search;
    const DiscoverySourceCallbacks::FetchFn baseFetch = base.fetch;
    cb.search = [baseSearch, searchDelayMs](const QString &keyword, const QString &language,
                                            int maxResults, const QStringList &providers,
                                            domain::CancellationToken token,
                                            QList<domain::SearchResultItem> *out) {
        if (searchDelayMs > 0)
            QThread::msleep(static_cast<unsigned long>(searchDelayMs));
        return baseSearch(keyword, language, maxResults, providers, token, out);
    };
    cb.fetch = [baseFetch, fetchDelayMs](const QString &url, domain::CancellationToken token,
                                         QString *content, QString *title, QString *effectiveUrl) {
        if (fetchDelayMs > 0)
            QThread::msleep(static_cast<unsigned long>(fetchDelayMs));
        return baseFetch(url, token, content, title, effectiveUrl);
    };
    return cb;
}

} // namespace

class TestDiscoveryAsync : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void asyncJobEmitsProgressOnMainThreadBeforeFinished();
    void asyncJobDoesNotBlockEventLoop();
    void asyncJobPauseStopsNewQueriesAndResumeContinues();
    void asyncJobCancelKeepsResultsAndCancelledState();
    void asyncJobResumesFromDatabaseCheckpointWithNewJob();
    void asyncJobDestructorBoundedWaitAndReleasesThreadConnections();
    void asyncJobInvalidTaskIdFinishesWithError();
    void asyncJobIgnoresDoubleStartAndNoOpControlBeforeStart();

private:
    QString dbPath() const { return m_dir->path() + QStringLiteral("/async.db"); }
    qint64 seedSubject(const QString &name);
    qint64 seedTask(qint64 subjectId, const QString &topic, const QString &config);

    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<Database> m_db;
    qint64 m_subjectId = 0;
};

void TestDiscoveryAsync::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    QVERIFY(m_dir->isValid());
    m_db = std::make_unique<Database>(QStringLiteral("kf-async-test"));
    QVERIFY2(m_db->open(dbPath()).isOk(), "open async db");
    m_subjectId = seedSubject(QStringLiteral("C++ 学习"));
    QVERIFY(m_subjectId > 0);
}

void TestDiscoveryAsync::cleanup()
{
    if (m_db)
        m_db->close();
    m_db.reset();
    m_dir.reset();
}

qint64 TestDiscoveryAsync::seedSubject(const QString &name)
{
    return testsupport::insertSubjectRaw(m_db->connection(), name);
}

qint64 TestDiscoveryAsync::seedTask(qint64 subjectId, const QString &topic, const QString &config)
{
    DiscoveryRepository repo(*m_db);
    DiscoveryTaskRecord task;
    task.subjectId = subjectId;
    task.rootTopic = topic;
    task.language = QStringLiteral("zh");
    task.configJson = config;
    qint64 id = 0;
    const AppError err = repo.createTask(task, &id);
    Q_ASSERT(err.isOk());
    return id;
}

void TestDiscoveryAsync::asyncJobEmitsProgressOnMainThreadBeforeFinished()
{
    const qint64 taskId = seedTask(m_subjectId, QStringLiteral("C++"), configJson(4));
    const QStringList connectionsBefore = sortedConnectionNames(*m_db);
    KnowledgeDiscoveryJob job(*m_db, makeCallbacks(fixturePages()));
    QThread *const mainThread = QCoreApplication::instance()->thread();

    QStringList order;
    QStringList stages;
    bool progressOffMainThread = false;
    bool finishedOffMainThread = false;
    int progressCount = 0;
    int finishedCount = 0;
    int finishedError = -1;
    QString finishedMessage;
    QString finishedStopReason;
    int finishedNodesAdded = -1;
    int finishedNodesDuplicate = -1;
    int finishedPagesFetched = -1;
    int finishedPagesFailed = -1;
    int finishedQueries = -1;
    int finishedCandidates = -1;

    connect(
        &job, &KnowledgeDiscoveryJob::progress,
        &job,
        [&](qint64 emittedTaskId, const QString &stage, const QString &, int, int, int, int, int,
            int, int, int, int) {
            if (QThread::currentThread() != mainThread)
                progressOffMainThread = true;
            Q_UNUSED(emittedTaskId);
            ++progressCount;
            stages.append(stage);
            order.append(QStringLiteral("progress"));
        },
        Qt::DirectConnection);
    connect(
        &job, &KnowledgeDiscoveryJob::finished,
        &job,
        [&](int errorCode, const QString &errorMessage, const QString &stopReason, int nodesAdded,
            int nodesDuplicate, int pagesFetched, int pagesFailed, int queriesExecuted,
            int candidatesCreated) {
            if (QThread::currentThread() != mainThread)
                finishedOffMainThread = true;
            ++finishedCount;
            finishedError = errorCode;
            finishedMessage = errorMessage;
            finishedStopReason = stopReason;
            finishedNodesAdded = nodesAdded;
            finishedNodesDuplicate = nodesDuplicate;
            finishedPagesFetched = pagesFetched;
            finishedPagesFailed = pagesFailed;
            finishedQueries = queriesExecuted;
            finishedCandidates = candidatesCreated;
            order.append(QStringLiteral("finished"));
        },
        Qt::DirectConnection);

    QVERIFY(!job.isRunning());
    QVERIFY(!job.isPaused());
    QCOMPARE(job.taskId(), 0);

    job.start(taskId);
    QVERIFY(job.isRunning());
    QCOMPARE(job.taskId(), taskId);

    QTRY_VERIFY_WITH_TIMEOUT(finishedCount == 1, 5000);
    QVERIFY(!progressOffMainThread);
    QVERIFY(!finishedOffMainThread);
    QVERIFY(order.size() >= 2);
    QCOMPARE(order.last(), QStringLiteral("finished"));
    for (int i = 0; i < order.size() - 1; ++i)
        QCOMPARE(order.at(i), QStringLiteral("progress"));
    QCOMPARE(order.count(QStringLiteral("progress")), progressCount);
    QVERIFY(progressCount >= 5);
    QCOMPARE(stages.first(), QStringLiteral("understanding"));
    QVERIFY(stages.contains(QStringLiteral("searching")));
    QVERIFY(stages.contains(QStringLiteral("fetching")));
    QVERIFY(stages.contains(QStringLiteral("extracting")));
    QCOMPARE(stages.last(), QStringLiteral("done"));

    QCOMPARE(finishedError, 0);
    QVERIFY(finishedMessage.isEmpty());
    QCOMPARE(finishedStopReason, QStringLiteral("completed"));
    QCOMPARE(finishedNodesAdded, 4);
    QCOMPARE(finishedNodesDuplicate, 0);
    QCOMPARE(finishedPagesFetched, 5);
    QCOMPARE(finishedPagesFailed, 0);
    QCOMPARE(finishedQueries, 5);
    QCOMPARE(finishedCandidates, 5);
    QVERIFY(!job.isRunning());
    QVERIFY(!job.isPaused());

    // 任务收尾后工作线程的数据库连接已回收，连接集合回到启动前状态。
    QCOMPARE(sortedConnectionNames(*m_db), connectionsBefore);

    // 结果与同步引擎一致：5 个节点全部展开、任务完成。
    DiscoveryRepository repo(*m_db);
    DiscoveryTaskRecord task;
    QVERIFY(repo.findTask(taskId, &task).isOk());
    QCOMPARE(task.status, DiscoveryTaskStatus::Completed);
    QList<DiscoveryNodeRecord> nodes;
    QVERIFY(repo.listNodes(taskId, -1, 200, &nodes).isOk());
    QCOMPARE(nodes.size(), 5);
    for (const DiscoveryNodeRecord &n : nodes)
        QCOMPARE(n.status, DiscoveryNodeStatus::Expanded);
}

void TestDiscoveryAsync::asyncJobDoesNotBlockEventLoop()
{
    const qint64 taskId = seedTask(m_subjectId, QStringLiteral("C++"), configJson(4));
    // 每查询 15ms + 每页 25ms，共约 200ms，期间主线程必须能处理事件。
    const DiscoverySourceCallbacks cb =
        withDelays(makeCallbacks(fixturePages()), 15, 25);
    KnowledgeDiscoveryJob job(*m_db, cb);

    int ticks = 0;
    int ticksWhileRunning = 0;
    bool progressSeenWhileRunning = false;
    int finishedCount = 0;
    int finishedError = -1;
    QElapsedTimer timer;
    QStringList order;

    QTimer ticker;
    ticker.setInterval(5);
    connect(&ticker, &QTimer::timeout, [&]() {
        ++ticks;
        if (job.isRunning())
            ++ticksWhileRunning;
    });
    connect(
        &job, &KnowledgeDiscoveryJob::progress,
        &job,
        [&](qint64, const QString &, const QString &, int, int, int, int, int, int, int, int,
            int) {
            order.append(QStringLiteral("progress"));
            if (job.isRunning())
                progressSeenWhileRunning = true;
        },
        Qt::DirectConnection);
    connect(
        &job, &KnowledgeDiscoveryJob::finished,
        &job,
        [&](int errorCode, const QString &, const QString &, int, int, int, int, int, int) {
            ++finishedCount;
            finishedError = errorCode;
            order.append(QStringLiteral("finished"));
        },
        Qt::DirectConnection);

    ticker.start();
    timer.start();
    job.start(taskId);
    QTRY_VERIFY_WITH_TIMEOUT(finishedCount == 1, 5000);
    const qint64 elapsed = timer.elapsed();
    ticker.stop();

    // 后台执行期间主线程定时器持续触发（事件循环未被阻塞）。
    QVERIFY2(ticksWhileRunning >= 2, qPrintable(QString::number(ticksWhileRunning)));
    QVERIFY(ticks > 0);
    QVERIFY(elapsed >= 150);
    QVERIFY(progressSeenWhileRunning);
    QCOMPARE(finishedError, 0);
    QVERIFY(order.size() >= 2);
    QCOMPARE(order.last(), QStringLiteral("finished"));
}

void TestDiscoveryAsync::asyncJobPauseStopsNewQueriesAndResumeContinues()
{
    const qint64 taskId = seedTask(m_subjectId, QStringLiteral("C++"), configJson(4));
    std::atomic_int searches{0};
    const DiscoverySourceCallbacks base = makeCallbacks(fixturePages());
    DiscoverySourceCallbacks cb = withDelays(base, 25, 25);
    const DiscoverySourceCallbacks::SearchFn delayedSearch = cb.search;
    cb.search = [delayedSearch, &searches](const QString &keyword, const QString &language,
                                           int maxResults, const QStringList &providers,
                                           domain::CancellationToken token,
                                           QList<domain::SearchResultItem> *out) {
        searches.fetch_add(1);
        return delayedSearch(keyword, language, maxResults, providers, token, out);
    };

    KnowledgeDiscoveryJob job(*m_db, cb);
    int pausedCount = 0;
    int resumedCount = 0;
    int finishedCount = 0;
    QString stopReason;
    int nodesAdded = -1;
    connect(&job, &KnowledgeDiscoveryJob::paused, [&]() { ++pausedCount; });
    connect(&job, &KnowledgeDiscoveryJob::resumed, [&]() { ++resumedCount; });
    connect(&job, &KnowledgeDiscoveryJob::finished,
            [&](int, const QString &, const QString &reason, int added, int, int, int, int, int) {
                ++finishedCount;
                stopReason = reason;
                nodesAdded = added;
            });

    job.start(taskId);
    job.pause();
    QVERIFY(job.isPaused());
    QCOMPARE(pausedCount, 1);

    // 暂停后等待若干轮询周期：不再发起新查询，也不结束。
    QTest::qWait(150);
    const int frozen = searches.load();
    QVERIFY(frozen <= 1);
    QCOMPARE(finishedCount, 0);
    QVERIFY(job.isRunning());

    QTest::qWait(150);
    QCOMPARE(searches.load(), frozen);
    QCOMPARE(finishedCount, 0);

    // 重复暂停不重复发信号。
    job.pause();
    QCOMPARE(pausedCount, 1);

    job.resume();
    QVERIFY(!job.isPaused());
    QCOMPARE(resumedCount, 1);

    QTRY_VERIFY_WITH_TIMEOUT(finishedCount == 1, 5000);
    QCOMPARE(stopReason, QStringLiteral("completed"));
    QCOMPARE(nodesAdded, 4);
    QCOMPARE(searches.load(), 5);
    QVERIFY(!job.isRunning());
}

void TestDiscoveryAsync::asyncJobCancelKeepsResultsAndCancelledState()
{
    const qint64 taskId = seedTask(m_subjectId, QStringLiteral("C++"), configJson(4));
    const QStringList connectionsBefore = sortedConnectionNames(*m_db);
    // 抓取慢一些，保证任务仍在运行时从主线程发出取消。
    // 取消在第一次抓取回调里向主线程排队：确保取消发生在首个搜索结果已落库、任务仍在抓取时，
    // 不依赖固定 30ms 定时与工作线程启动速度的相对快慢（慢跑者上会竞态为「取消早于搜索」）。
    std::atomic_bool cancelRequested{false};
    KnowledgeDiscoveryJob *jobPtr = nullptr;
    DiscoverySourceCallbacks base = withDelays(makeCallbacks(fixturePages()), 0, 120);
    const DiscoverySourceCallbacks::FetchFn delayedFetch = base.fetch;
    base.fetch = [delayedFetch, &cancelRequested, &jobPtr](
                     const QString &url, domain::CancellationToken token, QString *content,
                     QString *title, QString *effectiveUrl) -> domain::AppError {
        if (!cancelRequested.exchange(true) && jobPtr)
            QMetaObject::invokeMethod(
                jobPtr, [jobPtr]() { jobPtr->cancel(); }, Qt::QueuedConnection);
        return delayedFetch(url, token, content, title, effectiveUrl);
    };
    KnowledgeDiscoveryJob job(*m_db, base);
    jobPtr = &job;

    int finishedCount = 0;
    int finishedError = -1;
    QString stopReason;
    connect(&job, &KnowledgeDiscoveryJob::finished,
            [&](int errorCode, const QString &, const QString &reason, int, int, int, int, int,
                int) {
                ++finishedCount;
                finishedError = errorCode;
                stopReason = reason;
            });

    job.start(taskId);
    QTRY_VERIFY_WITH_TIMEOUT(finishedCount == 1, 8000);

    QCOMPARE(finishedError, 0);
    QCOMPARE(stopReason, QStringLiteral("cancelled"));
    QVERIFY(!job.isRunning());
    // 已取消收尾：工作线程连接已回收（主线程连接不受影响）。
    QCOMPARE(sortedConnectionNames(*m_db), connectionsBefore);

    DiscoveryRepository repo(*m_db);
    DiscoveryTaskRecord task;
    QVERIFY(repo.findTask(taskId, &task).isOk());
    QCOMPARE(task.status, DiscoveryTaskStatus::Cancelled);
    QCOMPARE(task.stopReason, QStringLiteral("cancelled"));

    // 已落库的结果与节点保留，供断点续跑。
    QList<DiscoveryResultRecord> results;
    QVERIFY(repo.listResults(taskId, &results).isOk());
    QVERIFY(!results.isEmpty());
    QList<DiscoveryNodeRecord> nodes;
    QVERIFY(repo.listNodes(taskId, -1, 200, &nodes).isOk());
    QVERIFY(!nodes.isEmpty());
    QList<DiscoveryRunRecord> runs;
    QVERIFY(repo.listRuns(taskId, &runs).isOk());
    QCOMPARE(runs.size(), 1);
    QCOMPARE(runs.first().status, DiscoveryRunStatus::Cancelled);
}

void TestDiscoveryAsync::asyncJobResumesFromDatabaseCheckpointWithNewJob()
{
    // 先用同步引擎在「内存管理」页抓取时取消，制造落库检查点（根已展开，内存管理 pending）。
    const qint64 taskId = seedTask(m_subjectId, QStringLiteral("C++"), configJson(4));
    auto control = std::make_shared<DiscoveryControl>();
    DiscoverySourceCallbacks cancelCb = makeCallbacks(fixturePages());
    const DiscoverySourceCallbacks::FetchFn baseFetch = cancelCb.fetch;
    cancelCb.fetch = [baseFetch, control](const QString &url, domain::CancellationToken token,
                                          QString *content, QString *title,
                                          QString *effectiveUrl) -> domain::AppError {
        if (url.endsWith(QStringLiteral("/memory")))
            control->cancel();
        return baseFetch(url, token, content, title, effectiveUrl);
    };
    KnowledgeDiscoveryEngine engine(*m_db, cancelCb);
    DiscoveryRunSummary cancelled;
    QVERIFY(engine.run(taskId, control, nullptr, &cancelled).isOk());
    QCOMPARE(cancelled.stopReason, DiscoveryStopReason::Cancelled);
    QCOMPARE(cancelled.nodesAdded, 1);

    DiscoveryRepository repo(*m_db);
    const DiscoveryNodeRecord memoryNode =
        findNodeByKeyword(repo, taskId, QStringLiteral("内存管理"));
    QVERIFY(memoryNode.id > 0);
    QCOMPARE(memoryNode.status, DiscoveryNodeStatus::Pending);

    // 应用重启（新 Job 实例）后对同一 taskId 启动：从 pending 节点续跑。
    KnowledgeDiscoveryJob job(*m_db, makeCallbacks(fixturePages()));
    int finishedCount = 0;
    int finishedError = -1;
    QString stopReason;
    int nodesAdded = -1;
    int queries = -1;
    QStringList stages;
    connect(&job, &KnowledgeDiscoveryJob::progress,
            [&](qint64, const QString &stage, const QString &, int, int, int, int, int, int, int,
                int, int) { stages.append(stage); });
    connect(&job, &KnowledgeDiscoveryJob::finished,
            [&](int errorCode, const QString &, const QString &reason, int added, int, int, int,
                int queriesExecuted, int) {
                ++finishedCount;
                finishedError = errorCode;
                stopReason = reason;
                nodesAdded = added;
                queries = queriesExecuted;
            });

    job.start(taskId);
    QTRY_VERIFY_WITH_TIMEOUT(finishedCount == 1, 5000);
    QCOMPARE(finishedError, 0);
    QCOMPARE(stopReason, QStringLiteral("completed"));
    QCOMPARE(nodesAdded, 3);
    QCOMPARE(queries, 4); // memory / smart / shared / refcount
    QVERIFY(!stages.isEmpty());
    QCOMPARE(stages.first(), QStringLiteral("understanding"));
    QCOMPARE(stages.last(), QStringLiteral("done"));

    QList<DiscoveryNodeRecord> nodes;
    QVERIFY(repo.listNodes(taskId, -1, 200, &nodes).isOk());
    QCOMPARE(nodes.size(), 5);
    for (const DiscoveryNodeRecord &n : nodes)
        QCOMPARE(n.status, DiscoveryNodeStatus::Expanded);

    // 恢复创建新的运行记录：第一次 Cancelled，第二次 Completed。
    QList<DiscoveryRunRecord> runs;
    QVERIFY(repo.listRuns(taskId, &runs).isOk());
    QCOMPARE(runs.size(), 2);
    QCOMPARE(runs.at(0).status, DiscoveryRunStatus::Cancelled);
    QCOMPARE(runs.at(0).runIndex, 1);
    QCOMPARE(runs.at(1).status, DiscoveryRunStatus::Completed);
    QCOMPARE(runs.at(1).runIndex, 2);

    DiscoveryTaskRecord task;
    QVERIFY(repo.findTask(taskId, &task).isOk());
    QCOMPARE(task.status, DiscoveryTaskStatus::Completed);
}

void TestDiscoveryAsync::asyncJobDestructorBoundedWaitAndReleasesThreadConnections()
{
    const qint64 taskId = seedTask(m_subjectId, QStringLiteral("C++"), configJson(4));
    const QStringList connectionsBefore = sortedConnectionNames(*m_db);
    // 抓取回调故意不理会取消令牌、耗时 250ms：析构的等待必须有界而不是无限阻塞。
    const DiscoverySourceCallbacks cb = withDelays(makeCallbacks(fixturePages()), 0, 250);

    auto *job = new KnowledgeDiscoveryJob(*m_db, cb);
    job->start(taskId);
    // 等后台线程真正建立线程私有连接后再析构，确保测试的是「运行中销毁」。
    QTRY_VERIFY_WITH_TIMEOUT(sortedConnectionNames(*m_db).size() > connectionsBefore.size(),
                             8000);
    QVERIFY(job->isRunning());

    QElapsedTimer timer;
    timer.start();
    delete job;
    const qint64 elapsed = timer.elapsed();

    // 有界等待（上限 3 秒）；正常应在当前抓取返回后很快结束。
    QVERIFY2(elapsed < 3000, qPrintable(QString::number(elapsed)));
    // 工作线程收尾时已回收线程私有连接，连接集合回到启动前状态。
    QCOMPARE(sortedConnectionNames(*m_db), connectionsBefore);

    DiscoveryRepository repo(*m_db);
    DiscoveryTaskRecord task;
    QVERIFY(repo.findTask(taskId, &task).isOk());
    QCOMPARE(task.status, DiscoveryTaskStatus::Cancelled);
    QList<DiscoveryRunRecord> runs;
    QVERIFY(repo.listRuns(taskId, &runs).isOk());
    QCOMPARE(runs.size(), 1);
    QCOMPARE(runs.first().status, DiscoveryRunStatus::Cancelled);
}

void TestDiscoveryAsync::asyncJobInvalidTaskIdFinishesWithError()
{
    // 不存在的任务：引擎返回 NotFound，Job 以 finished(errorCode) 收尾而不是卡住。
    {
        KnowledgeDiscoveryJob job(*m_db, makeCallbacks(fixturePages()));
        int finishedCount = 0;
        int finishedError = 0;
        QString message;
        QString stopReason;
        connect(&job, &KnowledgeDiscoveryJob::finished,
                [&](int errorCode, const QString &errorMessage, const QString &reason, int, int,
                    int, int, int, int) {
                    ++finishedCount;
                    finishedError = errorCode;
                    message = errorMessage;
                    stopReason = reason;
                });
        job.start(999999);
        QTRY_VERIFY_WITH_TIMEOUT(finishedCount == 1, 5000);
        QCOMPARE(finishedError, static_cast<int>(ErrorCode::NotFound));
        QVERIFY(!message.isEmpty());
        QVERIFY(stopReason.isEmpty()); // 早于运行摘要初始化即失败
        QVERIFY(!job.isRunning());
    }
    // 非法 taskId：InvalidArgument。
    {
        KnowledgeDiscoveryJob job(*m_db, makeCallbacks(fixturePages()));
        int finishedCount = 0;
        int finishedError = 0;
        connect(&job, &KnowledgeDiscoveryJob::finished,
                [&](int errorCode, const QString &, const QString &, int, int, int, int, int,
                    int) {
                    ++finishedCount;
                    finishedError = errorCode;
                });
        job.start(0);
        QTRY_VERIFY_WITH_TIMEOUT(finishedCount == 1, 5000);
        QCOMPARE(finishedError, static_cast<int>(ErrorCode::InvalidArgument));
        QVERIFY(!job.isRunning());
    }
}

void TestDiscoveryAsync::asyncJobIgnoresDoubleStartAndNoOpControlBeforeStart()
{
    const qint64 taskId = seedTask(m_subjectId, QStringLiteral("C++"), configJson(4));
    KnowledgeDiscoveryJob job(*m_db, makeCallbacks(fixturePages()));

    int pausedCount = 0;
    int resumedCount = 0;
    int finishedCount = 0;
    int finishedError = -1;
    QString stopReason;
    int nodesAdded = -1;
    connect(&job, &KnowledgeDiscoveryJob::paused, [&]() { ++pausedCount; });
    connect(&job, &KnowledgeDiscoveryJob::resumed, [&]() { ++resumedCount; });
    connect(&job, &KnowledgeDiscoveryJob::finished,
            [&](int errorCode, const QString &, const QString &reason, int added, int, int, int,
                int, int) {
                ++finishedCount;
                finishedError = errorCode;
                stopReason = reason;
                nodesAdded = added;
            });

    // 未启动前的控制调用是安全 no-op，不产生信号。
    job.pause();
    job.resume();
    job.cancel();
    QCOMPARE(pausedCount, 0);
    QCOMPARE(resumedCount, 0);
    QVERIFY(!job.isRunning());
    QVERIFY(!job.isPaused());
    QCOMPARE(job.taskId(), 0);

    job.start(taskId);
    QVERIFY(job.isRunning());
    // 重复 start 被忽略：不会切到非法任务，也不会产生第二次完成。
    job.start(999999);
    QCOMPARE(job.taskId(), taskId);

    QTRY_VERIFY_WITH_TIMEOUT(finishedCount == 1, 5000);
    QCOMPARE(finishedError, 0);
    QCOMPARE(stopReason, QStringLiteral("completed"));
    QCOMPARE(nodesAdded, 4);
    QCOMPARE(job.taskId(), taskId);
    QCOMPARE(finishedCount, 1);

    // 完成后控制调用不再生效，也不发信号。
    job.pause();
    job.resume();
    QCOMPARE(pausedCount, 0);
    QCOMPARE(resumedCount, 0);
    QVERIFY(!job.isPaused());
}

QTEST_GUILESS_MAIN(TestDiscoveryAsync)
#include "test_discovery_async.moc"
