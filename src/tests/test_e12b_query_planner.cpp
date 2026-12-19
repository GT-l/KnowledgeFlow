#include <QtTest/QtTest>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QTemporaryDir>

#include <algorithm>
#include <memory>

#include "Application/DiscoveryControl.h"
#include "Application/DiscoveryPlanService.h"
#include "Application/KnowledgeDiscoveryEngine.h"
#include "Application/ProviderRegistry.h"
#include "Application/SubjectService.h"
#include "Domain/Discovery.h"
#include "Infrastructure/DiscoveryRepository.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/NullSemanticEnhancer.h"

using namespace kf;
using namespace kf::domain;
using namespace kf::application;
using namespace kf::infra;

class TestE12BQueryPlanner : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        m_db = new Database(QStringLiteral("e12b-planner-test"));
        const AppError err = m_db->open(m_dir.path() + QStringLiteral("/planner.db"));
        QVERIFY2(err.isOk(), qPrintable(err.message()));
    }

    void cleanupTestCase()
    {
        delete m_db;
        m_db = nullptr;
    }

    void plannerProducesDeterministicPlan()
    {
        ProviderRegistry registry;
        DiscoveryPlanService service(*m_db, &registry);
        NullSemanticEnhancer nullEnhancer;
        service.setEnhancer(std::make_shared<NullSemanticEnhancer>());
        DiscoveryConfig config;
        config.language = QStringLiteral("zh");
        config.maxQueriesPerNode = 2;
        TopicUnderstandingResult a;
        TopicUnderstandingResult b;
        QList<PlannedQuery> qa;
        QList<PlannedQuery> qb;
        QVERIFY(service.plan(QStringLiteral("C++"), QStringLiteral("zh"), config, &a, &qa).isOk());
        QVERIFY(service.plan(QStringLiteral("C++"), QStringLiteral("zh"), config, &b, &qb).isOk());
        QVERIFY(!qa.isEmpty());
        QCOMPARE(qa.size(), qb.size());
        for (int i = 0; i < qa.size(); ++i)
            QCOMPARE(qa.at(i).queryText, qb.at(i).queryText);
    }

    void engineConsumesPlannedQueriesWithoutFallback()
    {
        SubjectService subjects(*m_db);
        qint64 subjectId = 0;
        QVERIFY(subjects.create(QStringLiteral("计划接线主题"), QStringLiteral("计划接线主题"),
                                QString(), &subjectId).isOk());

        ProviderRegistry registry;
        DiscoveryPlanService service(*m_db, &registry);
        service.setEnhancer(std::make_shared<NullSemanticEnhancer>());
        DiscoveryConfig config;
        config.language = QStringLiteral("zh");
        config.maxQueriesPerNode = 2;
        TopicUnderstandingResult understanding;
        QList<PlannedQuery> planned;
        QVERIFY(service.plan(QStringLiteral("Python"), QStringLiteral("zh"), config,
                             &understanding, &planned).isOk());
        QVERIFY(!planned.isEmpty());

        DiscoveryRepository repo(*m_db);
        QJsonObject taskConfig;
        taskConfig.insert(QStringLiteral("language"), QStringLiteral("zh"));
        taskConfig.insert(QStringLiteral("maxDepth"), 1);
        taskConfig.insert(QStringLiteral("maxNodes"), 200);
        taskConfig.insert(QStringLiteral("maxPages"), 1);
        taskConfig.insert(QStringLiteral("maxTotalQueries"), 8);
        taskConfig.insert(QStringLiteral("maxQueriesPerNode"), 2);
        taskConfig.insert(QStringLiteral("maxRuntimeSeconds"), 20);
        DiscoveryTaskRecord task;
        task.subjectId = subjectId;
        task.rootTopic = QStringLiteral("Python");
        task.language = QStringLiteral("zh");
        task.configJson = QString::fromUtf8(QJsonDocument(taskConfig).toJson(QJsonDocument::Compact));
        qint64 taskId = 0;
        QVERIFY(repo.createTask(task, &taskId).isOk());

        qint64 rootId = 0;
        int fallback = 0;
        const AppError persistErr = service.persist(taskId, subjectId, understanding,
                                                    planned, &rootId, &fallback);
        QVERIFY2(persistErr.isOk(), qPrintable(persistErr.message()));
        QVERIFY(rootId > 0);
        QCOMPARE(fallback, 0);

        QList<DiscoveryQueryRecord> before;
        QVERIFY(repo.listQueries(taskId, &before).isOk());
        const int plannedCount = std::count_if(before.begin(), before.end(), [](const DiscoveryQueryRecord &q) {
            return q.planned && q.status == DiscoveryQueryStatus::Pending;
        });
        QVERIFY(plannedCount > 0);

        QStringList executed;
        DiscoverySourceCallbacks callbacks;
        callbacks.search = [&executed](const QString &keyword, const QString &, int,
                                       const QStringList &, CancellationToken,
                                       QList<SearchResultItem> *out) {
            executed << keyword;
            if (out) out->clear();
            return AppError::ok();
        };
        KnowledgeDiscoveryEngine engine(*m_db, callbacks);
        DiscoveryRunSummary summary;
        QVERIFY(engine.run(taskId, std::make_shared<DiscoveryControl>(), nullptr, &summary).isOk());

        QSet<QString> plannedTexts;
        for (const DiscoveryQueryRecord &q : before)
            if (q.planned && q.status == DiscoveryQueryStatus::Pending)
                plannedTexts.insert(q.queryText);
        QVERIFY(!executed.isEmpty());
        for (const QString &text : executed)
            QVERIFY2(plannedTexts.contains(text), qPrintable(text));

        QList<DiscoveryQueryRecord> after;
        QVERIFY(repo.listQueries(taskId, &after).isOk());
        const int fallbacks = std::count_if(after.begin(), after.end(), [](const DiscoveryQueryRecord &q) {
            return q.intent == QStringLiteral("legacy_fallback");
        });
        QCOMPARE(fallbacks, 0);
    }

private:
    QTemporaryDir m_dir;
    Database *m_db = nullptr;
};

QTEST_MAIN(TestE12BQueryPlanner)
#include "test_e12b_query_planner.moc"
