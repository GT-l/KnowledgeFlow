#include <QtTest/QtTest>

#include "Domain/Sync.h"
#include "Infrastructure/SyncConflictResolver.h"
#include "Infrastructure/SyncQueue.h"

using namespace kf;

/**
 * @brief C08 同步协议设计验证（纯计算，不碰网络/数据库/服务端）。
 */
class TestSync : public QObject
{
    Q_OBJECT

private slots:
    void versionVectorDominance();
    void mergeSingleSideChange();
    void mergeBothChangedToSameValue();
    void mergeFieldConflictKeepsThreeValues();
    void mergeMissingBaseIsRejected();
    void mergeDeleteVsUpdateIsConflict();
    void mergeIsDeterministic();
    void offlineQueueReplayAndRetry();

private:
    domain::SyncChange change(const QString &id, const QString &device, qint64 counter);
};

domain::SyncChange TestSync::change(const QString &id, const QString &device, qint64 counter)
{
    domain::SyncChange c;
    c.id = id;
    c.deviceId = device;
    c.counter = counter;
    c.entity = domain::SyncEntity::KnowledgePoint;
    c.entityId = counter;
    return c;
}

void TestSync::versionVectorDominance()
{
    domain::VersionVector a;
    a.observe(QStringLiteral("dev1"), 3);
    a.observe(QStringLiteral("dev2"), 1);
    QCOMPARE(a.get(QStringLiteral("dev1")), qlonglong(3));
    QCOMPARE(a.get(QStringLiteral("dev3")), qlonglong(0));

    domain::VersionVector b;
    b.observe(QStringLiteral("dev1"), 2);
    b.observe(QStringLiteral("dev2"), 1);
    QVERIFY(a.dominates(b));   // a 每个设备都不小于 b
    QVERIFY(!b.dominates(a));  // 反向不成立

    a.observe(QStringLiteral("dev1"), 1); // observe 不回退
    QCOMPARE(a.get(QStringLiteral("dev1")), qlonglong(3));
}

void TestSync::mergeSingleSideChange()
{
    QHash<QString, QString> base{{QStringLiteral("name"), QStringLiteral("旧名")},
                                 {QStringLiteral("desc"), QStringLiteral("说明")}};
    QHash<QString, QString> local = base;
    local[QStringLiteral("name")] = QStringLiteral("新名"); // 只有本地改
    const domain::MergeResult result =
        infra::SyncConflictResolver::merge(base, local, base);
    QVERIFY(!result.hasConflict);
    QCOMPARE(result.kind, domain::ConflictKind::None);
    QCOMPARE(result.merged.value(QStringLiteral("name")), QStringLiteral("新名"));
    QCOMPARE(result.merged.value(QStringLiteral("desc")), QStringLiteral("说明"));
}

void TestSync::mergeBothChangedToSameValue()
{
    QHash<QString, QString> base{{QStringLiteral("name"), QStringLiteral("旧")}};
    QHash<QString, QString> local{{QStringLiteral("name"), QStringLiteral("新")}};
    QHash<QString, QString> remote = local;
    const domain::MergeResult result =
        infra::SyncConflictResolver::merge(base, local, remote);
    QVERIFY(!result.hasConflict);
    QCOMPARE(result.merged.value(QStringLiteral("name")), QStringLiteral("新"));
}

void TestSync::mergeFieldConflictKeepsThreeValues()
{
    QHash<QString, QString> base{{QStringLiteral("name"), QStringLiteral("旧")},
                                 {QStringLiteral("desc"), QStringLiteral("同")}};
    QHash<QString, QString> local{{QStringLiteral("name"), QStringLiteral("本地")},
                                  {QStringLiteral("desc"), QStringLiteral("同")}};
    QHash<QString, QString> remote{{QStringLiteral("name"), QStringLiteral("远端")},
                                   {QStringLiteral("desc"), QStringLiteral("同")}};
    const domain::MergeResult result =
        infra::SyncConflictResolver::merge(base, local, remote);
    QVERIFY(result.hasConflict);
    QCOMPARE(result.kind, domain::ConflictKind::FieldBothChanged);
    QCOMPARE(result.conflicts.size(), 1);
    QCOMPARE(result.conflicts.first().field, QStringLiteral("name"));
    QCOMPARE(result.conflicts.first().base, QStringLiteral("旧"));
    QCOMPARE(result.conflicts.first().local, QStringLiteral("本地"));
    QCOMPARE(result.conflicts.first().remote, QStringLiteral("远端"));
    QVERIFY(result.summary.contains(QStringLiteral("需用户裁决")));
}

void TestSync::mergeMissingBaseIsRejected()
{
    QHash<QString, QString> local{{QStringLiteral("name"), QStringLiteral("本地")}};
    QHash<QString, QString> remote{{QStringLiteral("name"), QStringLiteral("远端")}};
    const domain::MergeResult result = infra::SyncConflictResolver::merge({}, local, remote);
    QVERIFY(result.hasConflict);
    QCOMPARE(result.kind, domain::ConflictKind::MissingBase);
    QVERIFY(result.merged.isEmpty()); // 不猜、不给半合并结果
}

void TestSync::mergeDeleteVsUpdateIsConflict()
{
    QHash<QString, QString> base{{QStringLiteral("name"), QStringLiteral("旧")}};
    QHash<QString, QString> remote{{QStringLiteral("name"), QStringLiteral("新")}};
    const domain::MergeResult result =
        infra::SyncConflictResolver::merge(base, base, remote, true, false);
    QVERIFY(result.hasConflict);
    QCOMPARE(result.kind, domain::ConflictKind::DeleteVsUpdate);
    QVERIFY(result.summary.contains(QStringLiteral("需确认")));
}

void TestSync::mergeIsDeterministic()
{
    QHash<QString, QString> base{{QStringLiteral("a"), QStringLiteral("0")},
                                 {QStringLiteral("b"), QStringLiteral("0")}};
    QHash<QString, QString> local{{QStringLiteral("a"), QStringLiteral("1")},
                                  {QStringLiteral("b"), QStringLiteral("0")}};
    QHash<QString, QString> remote{{QStringLiteral("a"), QStringLiteral("0")},
                                   {QStringLiteral("b"), QStringLiteral("2")}};
    const domain::MergeResult one = infra::SyncConflictResolver::merge(base, local, remote);
    const domain::MergeResult two = infra::SyncConflictResolver::merge(base, local, remote);
    QCOMPARE(one.summary, two.summary);
    QCOMPARE(one.merged, two.merged);
    QCOMPARE(one.conflicts.size(), two.conflicts.size());
}

void TestSync::offlineQueueReplayAndRetry()
{
    infra::SyncQueue queue;
    // 乱序入队：counter 3 / 1 / 2，期望回放按 1,2,3。
    QVERIFY(queue.enqueue(change(QStringLiteral("c3"), QStringLiteral("devA"), 3),
                          QStringLiteral("t3")));
    QVERIFY(queue.enqueue(change(QStringLiteral("c1"), QStringLiteral("devA"), 1),
                          QStringLiteral("t1")));
    QVERIFY(queue.enqueue(change(QStringLiteral("c2"), QStringLiteral("devA"), 2),
                          QStringLiteral("t2")));
    QVERIFY(!queue.enqueue(change(QStringLiteral("c2"), QStringLiteral("devA"), 2),
                           QStringLiteral("t2b"))); // 幂等
    QCOMPARE(queue.size(), 3);

    const domain::ReplayPlan plan = queue.plan();
    QCOMPARE(plan.total, 3);
    QCOMPARE(plan.ordered.at(0).id, QStringLiteral("c1"));
    QCOMPARE(plan.ordered.at(1).id, QStringLiteral("c2"));
    QCOMPARE(plan.ordered.at(2).id, QStringLiteral("c3"));
    QVERIFY(plan.summary.contains(QStringLiteral("回放 3")));
    QCOMPARE(queue.size(), 3); // plan 只读

    QVERIFY(queue.markFailed(QStringLiteral("c1"), QStringLiteral("network timeout")));
    QCOMPARE(queue.items().at(1).attempts, 1); // c1 排在索引 1
    QVERIFY(queue.markFailed(QStringLiteral("c1"), QStringLiteral("network timeout")));
    QCOMPARE(queue.items().at(1).attempts, 2); // 不清零
    QCOMPARE(queue.items().at(1).lastError, QStringLiteral("network timeout"));

    QVERIFY(queue.acknowledge(QStringLiteral("c1")));
    QCOMPARE(queue.size(), 2);
    QVERIFY(!queue.acknowledge(QStringLiteral("c1"))); // 已出队
}

QTEST_GUILESS_MAIN(TestSync)
#include "test_sync.moc"
