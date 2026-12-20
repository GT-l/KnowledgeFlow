#include <QtTest/QtTest>

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>

#include <memory>
#include <thread>

#include "Domain/Discovery.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/DiscoveryRepository.h"
#include "Infrastructure/SubjectRepository.h"

using namespace kf;
using namespace kf::domain;
using namespace kf::infra;

namespace
{

int g_rawSeq = 0;

/// 独立连接上执行一组 SQL（用于模拟旧库形态 / 读 PRAGMA / 故障注入）。
bool execRaw(const QString &path, const QStringList &statements)
{
    const QString name = QStringLiteral("kf-discovery-raw-%1").arg(++g_rawSeq);
    bool ok = true;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
        db.setDatabaseName(path);
        if (!db.open())
            return false;
        QSqlQuery q(db);
        for (const QString &sql : statements)
        {
            if (!q.exec(sql))
            {
                qWarning() << "raw exec failed:" << sql << q.lastError().text();
                ok = false;
                break;
            }
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(name);
    return ok;
}

/// 读单值（如 PRAGMA user_version）；失败返回 -1。
int rawScalar(const QString &path, const QString &sql)
{
    const QString name = QStringLiteral("kf-discovery-scalar-%1").arg(++g_rawSeq);
    int value = -1;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
        db.setDatabaseName(path);
        if (!db.open())
            return -1;
        QSqlQuery q(db);
        if (q.exec(sql) && q.next())
            value = q.value(0).toInt();
        db.close();
    }
    QSqlDatabase::removeDatabase(name);
    return value;
}

DiscoveryNodeRecord makeNode(qint64 taskId, qint64 subjectId, const QString &keyword,
                             const QString &normalized, int depth, double priority)
{
    DiscoveryNodeRecord node;
    node.taskId = taskId;
    node.subjectId = subjectId;
    node.keyword = keyword;
    node.normalizedKeyword = normalized;
    node.depth = depth;
    node.priority = priority;
    return node;
}

DiscoveryResultRecord makeResult(qint64 taskId, const QString &url)
{
    DiscoveryResultRecord result;
    result.taskId = taskId;
    result.provider = QStringLiteral("wikipedia");
    result.sourceName = QStringLiteral("维基百科");
    result.sourceType = SourceType::Encyclopedia;
    result.credibility = 0.7;
    result.title = QStringLiteral("互斥锁");
    result.normalizedTitle = QStringLiteral("互斥锁");
    result.url = url;
    result.normalizedUrl = url;
    result.snippet = QStringLiteral("摘要");
    result.language = QStringLiteral("zh");
    return result;
}

} // namespace

/**
 * @brief E11-A 知识发现基础设施测试：schema v20 迁移/回滚 + DiscoveryRepository 契约。
 *
 * 全部数据库落在 QTemporaryDir，不访问真实网络。
 */
class TestDiscoveryRepo : public QObject
{
    Q_OBJECT

private slots:
    void v20SchemaCreatesDiscoveryTablesAndConstraints();
    void v19DatabaseUpgradesToV20KeepingExistingData();
    void failedV20MigrationRollsBackWithoutBumpingVersion();
    void taskCreateFindListAndValidation();
    void taskStatusTransitionsSetTimestamps();
    void taskCountersUpdateAndDelete();
    void nodeEnqueueIsIdempotentPerTaskKeyword();
    void pendingNodesOrderedByDepthThenPriority();
    void nodeExpansionStateAndCounts();
    void queryLogPersistsOutcome();
    void resultLogTracksCollection();
    void runLifecycleIncrementsRunIndex();
    void deleteTaskCascadesDiscoveryChildren();
    void deleteSubjectCascadesDiscoveryData();
    void transactionRollbackOnDiscard();
    void foreignKeysRejectMissingParents();
    void repositoryWorksFromWorkerThreadWithOwnConnection();

private:
    QString dbPath() { return m_dir.path() + QStringLiteral("/disc-%1.db").arg(++m_seq); }
    qint64 newSubject(Database &db, const QString &name);

    QTemporaryDir m_dir;
    int m_seq = 0;
};

qint64 TestDiscoveryRepo::newSubject(Database &db, const QString &name)
{
    SubjectRepository subjects(db);
    qint64 id = 0;
    const AppError err = subjects.create(name, QString(), QString(), &id);
    Q_UNUSED(err);
    return id;
}

void TestDiscoveryRepo::v20SchemaCreatesDiscoveryTablesAndConstraints()
{
    Database db;
    QVERIFY2(db.open(dbPath()).isOk(), "open v20 database");
    QCOMPARE(db.schemaVersion(), 29);
    QCOMPARE(Database::latestSchemaVersion(), 29);

    QSqlQuery q(db.connection());
    static const char *const tables[] = {
        "discovery_tasks", "discovery_nodes", "discovery_queries",
        "discovery_results", "discovery_runs"
    };
    for (const char *t : tables)
    {
        QVERIFY(q.exec(QStringLiteral(
            "SELECT count(*) FROM sqlite_master WHERE type='table' AND name='%1'")
                           .arg(QString::fromLatin1(t))));
        QVERIFY(q.next());
        QCOMPARE(q.value(0).toInt(), 1);
    }
    static const char *const indexes[] = {
        "idx_dtask_subject", "idx_dtask_status", "idx_dnode_task_status",
        "idx_dnode_knowledge", "idx_dquery_task_node", "idx_dquery_provider",
        "idx_dres_task_url", "idx_dres_task_hash", "idx_dres_resource", "idx_drun_task"
    };
    for (const char *idx : indexes)
    {
        QVERIFY(q.exec(QStringLiteral(
            "SELECT count(*) FROM sqlite_master WHERE type='index' AND name='%1'")
                           .arg(QString::fromLatin1(idx))));
        QVERIFY(q.next());
        QCOMPARE(q.value(0).toInt(), 1);
    }

    const qint64 subjectId = newSubject(db, QStringLiteral("E11-A 约束主题"));
    QVERIFY(subjectId > 0);

    // CHECK：非法状态/深度必须被数据库拒绝。
    QVERIFY(!q.exec(QStringLiteral(
        "INSERT INTO discovery_tasks(subject_id,root_topic,status,created_at,updated_at) "
        "VALUES (%1,'x','bogus','t','t')").arg(subjectId)));
    QVERIFY(q.exec(QStringLiteral(
        "INSERT INTO discovery_tasks(subject_id,root_topic,status,created_at,updated_at) "
        "VALUES (%1,'x','queued','t','t')").arg(subjectId)));

    qint64 taskId = 0;
    {
        QSqlQuery idq(db.connection());
        QVERIFY(idq.exec(QStringLiteral("SELECT id FROM discovery_tasks LIMIT 1")));
        QVERIFY(idq.next());
        taskId = idq.value(0).toLongLong();
    }
    DiscoveryRepository repo(db);
    QVERIFY(repo.deleteTask(taskId).isOk());

    DiscoveryTaskRecord task;
    task.subjectId = subjectId;
    task.rootTopic = QStringLiteral("C++");
    taskId = 0;
    QVERIFY(repo.createTask(task, &taskId).isOk());
    QVERIFY(taskId > 0);

    QVERIFY(!q.exec(QStringLiteral(
        "INSERT INTO discovery_nodes(task_id,subject_id,keyword,normalized_keyword,depth,"
        "status,created_at,updated_at) VALUES (%1,%2,'x','x',-1,'pending','t','t')")
        .arg(taskId).arg(subjectId)));
    QVERIFY(!q.exec(QStringLiteral(
        "INSERT INTO discovery_nodes(task_id,subject_id,keyword,normalized_keyword,depth,"
        "status,created_at,updated_at) VALUES (%1,%2,'x','x',0,'bogus','t','t')")
        .arg(taskId).arg(subjectId)));
    QVERIFY(!q.exec(QStringLiteral(
        "INSERT INTO discovery_queries(task_id,provider,query_text,status,created_at) "
        "VALUES (%1,'p','q','bogus','t')").arg(taskId)));
    QVERIFY(!q.exec(QStringLiteral(
        "INSERT INTO discovery_runs(task_id,run_index,status,started_at) "
        "VALUES (%1,1,'bogus','t')").arg(taskId)));

    db.close();
}

void TestDiscoveryRepo::v19DatabaseUpgradesToV20KeepingExistingData()
{
    const QString path = dbPath();
    {
        Database db;
        QVERIFY(db.open(path).isOk());
        QCOMPARE(db.schemaVersion(), 29);

        const qint64 subjectId = newSubject(db, QStringLiteral("旧库主题"));
        QVERIFY(subjectId > 0);

        // 预置 v19 已有数据：资料 / 片段 / 知识点 / 证据 / 关系。
        const QString ts = Database::nowIsoUtc();
        QSqlQuery q(db.connection());
        QVERIFY(q.exec(QStringLiteral(
            "INSERT INTO resources(subject_id,title,url,source_name,author,fetched_at,"
            "content,content_hash,language,status,created_at,updated_at) "
            "VALUES (%1,'旧资料','http://example.test/old','Wikipedia','', '%2','旧正文','h1',"
            "'zh','raw','%2','%2')").arg(subjectId).arg(ts)));
        QVERIFY(q.exec(QStringLiteral(
            "INSERT INTO resource_segments(resource_id,segment_index,heading,content,"
            "start_offset,end_offset) VALUES (last_insert_rowid(),0,'旧章节','旧正文',0,3)")));
        QVERIFY(q.exec(QStringLiteral(
            "INSERT INTO knowledge_points(subject_id,name,created_at,updated_at) "
            "VALUES (%1,'旧知识点','%2','%2')").arg(subjectId).arg(ts)));
        QVERIFY(q.exec(QStringLiteral(
            "INSERT INTO knowledge_sources(knowledge_id,resource_id,segment_id,evidence_text) "
            "VALUES ((SELECT max(id) FROM knowledge_points),(SELECT max(id) FROM resources),"
            "(SELECT max(id) FROM resource_segments),'旧证据')")));
        QVERIFY(q.exec(QStringLiteral(
            "INSERT INTO knowledge_relations(source_knowledge_id,target_knowledge_id,"
            "relation_type,confidence) VALUES ("
            "(SELECT max(id) FROM knowledge_points),(SELECT max(id) FROM knowledge_points),"
            "'similar',0.5)")));
        db.close();

        // 降级为 v19 形态：删 5 张发现表并回退 user_version。
        QVERIFY(execRaw(path, QStringList{
            QStringLiteral("DROP TABLE discovery_runs"),
            QStringLiteral("DROP TABLE discovery_results"),
            QStringLiteral("DROP TABLE discovery_queries"),
            QStringLiteral("DROP TABLE discovery_nodes"),
            QStringLiteral("DROP TABLE discovery_tasks"),
            QStringLiteral("DROP TABLE coverage_assessments"),
            QStringLiteral("ALTER TABLE knowledge_sources DROP COLUMN origin_type"),
            QStringLiteral("ALTER TABLE knowledge_points DROP COLUMN content_origin"),
            // 移除 v23 新增对象，避免 open() 触发 v23 迁移时重复列/表（E12-B 收尾）。
            QStringLiteral("DROP TABLE lesson_sections"),
            QStringLiteral("DROP TABLE lesson_knowledge_mapping"),
            QStringLiteral("DROP TABLE curriculum_lessons"),
            QStringLiteral("DROP TABLE curriculum_modules"),
            QStringLiteral("DROP TABLE curriculum_generation_jobs"),
            QStringLiteral("ALTER TABLE knowledge_points DROP COLUMN curriculum_version"),
            QStringLiteral("ALTER TABLE daily_tasks DROP COLUMN lesson_id"),
            // v29（E12-R-E）：降级时移除新增列，避免 v29 迁移重复加列。
            QStringLiteral("ALTER TABLE lesson_progress DROP COLUMN completed_sections_json"),
            QStringLiteral("PRAGMA user_version = 19")}));
        QCOMPARE(rawScalar(path, QStringLiteral("PRAGMA user_version")), 19);
    }

    Database upgraded;
    const AppError err = upgraded.open(path);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(upgraded.schemaVersion(), 29);
    QCOMPARE(rawScalar(path, QStringLiteral("PRAGMA user_version")), 29);

    // 旧数据逐表保留。
    QSqlQuery q(upgraded.connection());
    auto count = [&q](const QString &table) {
        if (!q.exec(QStringLiteral("SELECT count(*) FROM %1").arg(table)) || !q.next())
            return -1;
        return q.value(0).toInt();
    };
    QCOMPARE(count(QStringLiteral("subjects")), 1);
    QCOMPARE(count(QStringLiteral("resources")), 1);
    QCOMPARE(count(QStringLiteral("resource_segments")), 1);
    QCOMPARE(count(QStringLiteral("knowledge_points")), 1);
    QCOMPARE(count(QStringLiteral("knowledge_sources")), 1);
    QCOMPARE(count(QStringLiteral("knowledge_relations")), 1);
    QVERIFY(q.exec(QStringLiteral("SELECT title FROM resources")));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toString(), QStringLiteral("旧资料"));
    QVERIFY(q.exec(QStringLiteral("SELECT evidence_text FROM knowledge_sources")));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toString(), QStringLiteral("旧证据"));

    // 新表可读可写。
    qint64 subjectId = 0;
    QVERIFY(q.exec(QStringLiteral("SELECT id FROM subjects LIMIT 1")));
    QVERIFY(q.next());
    subjectId = q.value(0).toLongLong();
    DiscoveryRepository repo(upgraded);
    DiscoveryTaskRecord task;
    task.subjectId = subjectId;
    task.rootTopic = QStringLiteral("C++");
    qint64 taskId = 0;
    QVERIFY(repo.createTask(task, &taskId).isOk());
    QVERIFY(taskId > 0);
    DiscoveryTaskRecord loaded;
    QVERIFY(repo.findTask(taskId, &loaded).isOk());
    QCOMPARE(loaded.rootTopic, QStringLiteral("C++"));
    upgraded.close();
}

void TestDiscoveryRepo::failedV20MigrationRollsBackWithoutBumpingVersion()
{
    const QString path = dbPath();
    {
        Database db;
        QVERIFY(db.open(path).isOk());
        db.close();
    }
    // 构造 v19 形态 + 冲突对象：同名 discovery_tasks 缺 subject_id 列，使 v20 迁移中途失败。
    QVERIFY(execRaw(path, QStringList{
        QStringLiteral("DROP TABLE discovery_runs"),
        QStringLiteral("DROP TABLE discovery_results"),
        QStringLiteral("DROP TABLE discovery_queries"),
        QStringLiteral("DROP TABLE discovery_nodes"),
        QStringLiteral("DROP TABLE discovery_tasks"),
        QStringLiteral("CREATE TABLE discovery_tasks(x INTEGER)"),
        QStringLiteral("PRAGMA user_version = 19")}));

    Database db;
    const AppError err = db.open(path);
    QVERIFY(!err.isOk());
    QCOMPARE(err.code(), ErrorCode::DatabaseError);
    QVERIFY2(err.message().contains(QStringLiteral("migration v20 failed")),
             qPrintable(err.message()));

    // 版本仍停在 19；同批后续表未残留。
    QCOMPARE(rawScalar(path, QStringLiteral("PRAGMA user_version")), 19);
    QCOMPARE(rawScalar(path, QStringLiteral(
        "SELECT count(*) FROM sqlite_master WHERE type='table' AND name='discovery_nodes'")), 0);
    QCOMPARE(rawScalar(path, QStringLiteral(
        "SELECT count(*) FROM sqlite_master WHERE type='table' AND name='discovery_queries'")), 0);
    QCOMPARE(rawScalar(path, QStringLiteral(
        "SELECT count(*) FROM sqlite_master WHERE type='table' AND name='discovery_results'")), 0);
    QCOMPARE(rawScalar(path, QStringLiteral(
        "SELECT count(*) FROM sqlite_master WHERE type='table' AND name='discovery_runs'")), 0);
    // 冲突的旧表对象保持不变。
    QCOMPARE(rawScalar(path, QStringLiteral(
        "SELECT count(*) FROM sqlite_master WHERE type='table' AND name='discovery_tasks'")), 1);
}

void TestDiscoveryRepo::taskCreateFindListAndValidation()
{
    Database db;
    QVERIFY(db.open(dbPath()).isOk());
    const qint64 subjectId = newSubject(db, QStringLiteral("E11-A 任务主题"));
    QVERIFY(subjectId > 0);
    DiscoveryRepository repo(db);

    // 非法输入
    DiscoveryTaskRecord invalidTask;
    invalidTask.subjectId = 0;
    invalidTask.rootTopic = QStringLiteral("C++");
    QCOMPARE(repo.createTask(invalidTask, nullptr).code(), ErrorCode::InvalidArgument);
    invalidTask.subjectId = subjectId;
    invalidTask.rootTopic = QStringLiteral("   ");
    QCOMPARE(repo.createTask(invalidTask, nullptr).code(), ErrorCode::InvalidArgument);

    DiscoveryTaskRecord task;
    task.subjectId = subjectId;
    task.rootTopic = QStringLiteral("  C++  ");
    task.language = QStringLiteral("zh");
    qint64 id = 0;
    const AppError createErr = repo.createTask(task, &id);
    QVERIFY2(createErr.isOk(), qPrintable(createErr.message()));
    QVERIFY(id > 0);

    DiscoveryTaskRecord loaded;
    QVERIFY(repo.findTask(id, &loaded).isOk());
    QCOMPARE(loaded.id, id);
    QCOMPARE(loaded.subjectId, subjectId);
    QCOMPARE(loaded.rootTopic, QStringLiteral("C++"));
    QCOMPARE(loaded.language, QStringLiteral("zh"));
    QCOMPARE(loaded.status, DiscoveryTaskStatus::Queued);
    QCOMPARE(loaded.stage, QStringLiteral("understanding"));
    QCOMPARE(loaded.profileJson, QStringLiteral("{}"));
    QCOMPARE(loaded.configJson, QStringLiteral("{}"));
    QVERIFY(!loaded.createdAt.isEmpty());
    QVERIFY(!loaded.updatedAt.isEmpty());
    QVERIFY(loaded.startedAt.isEmpty());
    QVERIFY(loaded.finishedAt.isEmpty());
    QCOMPARE(loaded.counters.totalNodes, 0);

    // 列表：新→旧，limit 生效
    qint64 id2 = 0, id3 = 0;
    DiscoveryTaskRecord t2;
    t2.subjectId = subjectId;
    t2.rootTopic = QStringLiteral("Python");
    QVERIFY(repo.createTask(t2, &id2).isOk());
    DiscoveryTaskRecord t3;
    t3.subjectId = subjectId;
    t3.rootTopic = QStringLiteral("Qt");
    QVERIFY(repo.createTask(t3, &id3).isOk());

    QList<DiscoveryTaskRecord> tasks;
    QVERIFY(repo.listTasks(subjectId, 2, &tasks).isOk());
    QCOMPARE(tasks.size(), 2);
    QCOMPARE(tasks.at(0).id, id3);
    QCOMPARE(tasks.at(1).id, id2);
    QVERIFY(repo.listTasks(subjectId, 0, &tasks).isOk());
    QCOMPARE(tasks.size(), 3);
    QCOMPARE(tasks.last().id, id);

    // 参数校验 / NotFound
    QCOMPARE(repo.findTask(id, nullptr).code(), ErrorCode::InvalidArgument);
    QCOMPARE(repo.findTask(0, &loaded).code(), ErrorCode::InvalidArgument);
    QCOMPARE(repo.findTask(999999, &loaded).code(), ErrorCode::NotFound);
    QCOMPARE(repo.listTasks(0, 10, &tasks).code(), ErrorCode::InvalidArgument);
    QCOMPARE(repo.listTasks(subjectId, 10, nullptr).code(), ErrorCode::InvalidArgument);
    QVERIFY(repo.listTasks(subjectId + 1000, 10, &tasks).isOk());
    QVERIFY(tasks.isEmpty());
}

void TestDiscoveryRepo::taskStatusTransitionsSetTimestamps()
{
    Database db;
    QVERIFY(db.open(dbPath()).isOk());
    const qint64 subjectId = newSubject(db, QStringLiteral("E11-A 状态主题"));
    DiscoveryRepository repo(db);
    DiscoveryTaskRecord task;
    task.subjectId = subjectId;
    task.rootTopic = QStringLiteral("C++");
    qint64 id = 0;
    QVERIFY(repo.createTask(task, &id).isOk());

    DiscoveryTaskRecord loaded;
    // queued → running：写 started_at，finished_at 为空
    QVERIFY(repo.updateTaskStatus(id, DiscoveryTaskStatus::Running,
                                  QStringLiteral("expanding"), QString(), QString()).isOk());
    QVERIFY(repo.findTask(id, &loaded).isOk());
    QCOMPARE(loaded.status, DiscoveryTaskStatus::Running);
    QCOMPARE(loaded.stage, QStringLiteral("expanding"));
    QVERIFY(!loaded.startedAt.isEmpty());
    QVERIFY(loaded.finishedAt.isEmpty());
    const QString startedAt = loaded.startedAt;

    // running → paused：finished_at 仍为空，started_at 保留
    QVERIFY(repo.updateTaskStatus(id, DiscoveryTaskStatus::Paused,
                                  QStringLiteral("expanding"), QString(),
                                  QString()).isOk());
    QVERIFY(repo.findTask(id, &loaded).isOk());
    QCOMPARE(loaded.status, DiscoveryTaskStatus::Paused);
    QCOMPARE(loaded.startedAt, startedAt);
    QVERIFY(loaded.finishedAt.isEmpty());

    // paused → running：started_at 不被覆盖
    QVERIFY(repo.updateTaskStatus(id, DiscoveryTaskStatus::Running,
                                  QStringLiteral("analyzing"), QString(), QString()).isOk());
    QVERIFY(repo.findTask(id, &loaded).isOk());
    QCOMPARE(loaded.startedAt, startedAt);
    QVERIFY(loaded.finishedAt.isEmpty());
    QCOMPARE(loaded.stage, QStringLiteral("analyzing"));

    // running → completed：写 finished_at + stop_reason
    QVERIFY(repo.updateTaskStatus(id, DiscoveryTaskStatus::Completed,
                                  QStringLiteral("done"), QStringLiteral("max_depth"),
                                  QString()).isOk());
    QVERIFY(repo.findTask(id, &loaded).isOk());
    QCOMPARE(loaded.status, DiscoveryTaskStatus::Completed);
    QCOMPARE(loaded.stopReason, QStringLiteral("max_depth"));
    QVERIFY(!loaded.finishedAt.isEmpty());
    const QString finishedAt = loaded.finishedAt;

    // 终态回到 running：finished_at 清空（恢复后重新计）
    QVERIFY(repo.updateTaskStatus(id, DiscoveryTaskStatus::Running,
                                  QStringLiteral("expanding"), QString(), QString()).isOk());
    QVERIFY(repo.findTask(id, &loaded).isOk());
    QVERIFY(loaded.finishedAt.isEmpty());
    QVERIFY(loaded.finishedAt != finishedAt);

    // failed / cancelled 也写 finished_at
    qint64 failedId = 0;
    QVERIFY(repo.createTask(task, &failedId).isOk());
    QVERIFY(repo.updateTaskStatus(failedId, DiscoveryTaskStatus::Failed,
                                  QStringLiteral("expanding"), QStringLiteral("failed"),
                                  QStringLiteral("网络超时")).isOk());
    QVERIFY(repo.findTask(failedId, &loaded).isOk());
    QCOMPARE(loaded.status, DiscoveryTaskStatus::Failed);
    QCOMPARE(loaded.errorMessage, QStringLiteral("网络超时"));
    QVERIFY(!loaded.finishedAt.isEmpty());

    qint64 cancelledId = 0;
    QVERIFY(repo.createTask(task, &cancelledId).isOk());
    QVERIFY(repo.updateTaskStatus(cancelledId, DiscoveryTaskStatus::Cancelled,
                                  QStringLiteral("expanding"), QStringLiteral("cancelled"),
                                  QString()).isOk());
    QVERIFY(repo.findTask(cancelledId, &loaded).isOk());
    QCOMPARE(loaded.status, DiscoveryTaskStatus::Cancelled);
    QVERIFY(!loaded.finishedAt.isEmpty());

    // NotFound / InvalidArgument
    QCOMPARE(repo.updateTaskStatus(999999, DiscoveryTaskStatus::Running, QString(), QString(),
                                   QString()).code(), ErrorCode::NotFound);
    QCOMPARE(repo.updateTaskStatus(0, DiscoveryTaskStatus::Running, QString(), QString(),
                                   QString()).code(), ErrorCode::InvalidArgument);
}

void TestDiscoveryRepo::taskCountersUpdateAndDelete()
{
    Database db;
    QVERIFY(db.open(dbPath()).isOk());
    const qint64 subjectId = newSubject(db, QStringLiteral("E11-A 计数主题"));
    DiscoveryRepository repo(db);
    DiscoveryTaskRecord task;
    task.subjectId = subjectId;
    task.rootTopic = QStringLiteral("C++");
    qint64 id = 0;
    QVERIFY(repo.createTask(task, &id).isOk());

    DiscoveryTaskCounters counters;
    counters.totalNodes = 12;
    counters.expandedNodes = 5;
    counters.discoveredNodes = 8;
    counters.duplicateNodes = 3;
    counters.pagesFetched = 7;
    counters.pagesFailed = 1;
    QVERIFY(repo.updateTaskCounters(id, counters).isOk());

    DiscoveryTaskRecord loaded;
    QVERIFY(repo.findTask(id, &loaded).isOk());
    QCOMPARE(loaded.counters.totalNodes, 12);
    QCOMPARE(loaded.counters.expandedNodes, 5);
    QCOMPARE(loaded.counters.discoveredNodes, 8);
    QCOMPARE(loaded.counters.duplicateNodes, 3);
    QCOMPARE(loaded.counters.pagesFetched, 7);
    QCOMPARE(loaded.counters.pagesFailed, 1);

    QCOMPARE(repo.updateTaskCounters(999999, counters).code(), ErrorCode::NotFound);
    QCOMPARE(repo.updateTaskCounters(0, counters).code(), ErrorCode::InvalidArgument);

    QVERIFY(repo.deleteTask(id).isOk());
    QCOMPARE(repo.findTask(id, &loaded).code(), ErrorCode::NotFound);
    QCOMPARE(repo.deleteTask(id).code(), ErrorCode::NotFound);
    QCOMPARE(repo.deleteTask(0).code(), ErrorCode::InvalidArgument);
}

void TestDiscoveryRepo::nodeEnqueueIsIdempotentPerTaskKeyword()
{
    Database db;
    QVERIFY(db.open(dbPath()).isOk());
    const qint64 subjectId = newSubject(db, QStringLiteral("E11-A 节点主题"));
    DiscoveryRepository repo(db);
    DiscoveryTaskRecord task;
    task.subjectId = subjectId;
    task.rootTopic = QStringLiteral("C++");
    qint64 taskId = 0, otherTaskId = 0;
    QVERIFY(repo.createTask(task, &taskId).isOk());
    QVERIFY(repo.createTask(task, &otherTaskId).isOk());

    qint64 firstId = 0;
    bool inserted = false;
    QVERIFY(repo.addNode(makeNode(taskId, subjectId, QStringLiteral("智能指针"),
                                  QStringLiteral("智能指针"), 1, 1.5),
                         &firstId, &inserted).isOk());
    QVERIFY(inserted);
    QVERIFY(firstId > 0);

    // 同任务同归一关键词：幂等返回已有 id
    qint64 repeatId = 0;
    inserted = true;
    QVERIFY(repo.addNode(makeNode(taskId, subjectId, QStringLiteral("智能指针 "),
                                  QStringLiteral("智能指针"), 2, 9.0),
                         &repeatId, &inserted).isOk());
    QVERIFY(!inserted);
    QCOMPARE(repeatId, firstId);

    QList<DiscoveryNodeRecord> nodes;
    QVERIFY(repo.listNodes(taskId, -1, 0, &nodes).isOk());
    QCOMPARE(nodes.size(), 1);
    QCOMPARE(nodes.first().depth, 1); // 幂等冲突不改既有行

    // 同任务不同词 / 不同任务同名：均可新建
    qint64 secondId = 0;
    inserted = false;
    QVERIFY(repo.addNode(makeNode(taskId, subjectId, QStringLiteral("RAII"),
                                  QStringLiteral("raii"), 1, 1.0),
                         &secondId, &inserted).isOk());
    QVERIFY(inserted);
    QVERIFY(secondId != firstId);

    qint64 otherId = 0;
    inserted = false;
    QVERIFY(repo.addNode(makeNode(otherTaskId, subjectId, QStringLiteral("智能指针"),
                                  QStringLiteral("智能指针"), 0, 1.0),
                         &otherId, &inserted).isOk());
    QVERIFY(inserted);
    QVERIFY(otherId != firstId);

    // 回读字段
    DiscoveryNodeRecord loaded;
    QVERIFY(repo.findNode(firstId, &loaded).isOk());
    QCOMPARE(loaded.taskId, taskId);
    QCOMPARE(loaded.subjectId, subjectId);
    QCOMPARE(loaded.keyword, QStringLiteral("智能指针"));
    QCOMPARE(loaded.normalizedKeyword, QStringLiteral("智能指针"));
    QCOMPARE(loaded.depth, 1);
    QCOMPARE(loaded.priority, 1.5);
    QCOMPARE(loaded.status, DiscoveryNodeStatus::Pending);
    QVERIFY(!loaded.createdAt.isEmpty());
    QVERIFY(!loaded.updatedAt.isEmpty());

    QVERIFY(repo.findNodeByKeyword(taskId, QStringLiteral("raii"), &loaded).isOk());
    QCOMPARE(loaded.id, secondId);
    QCOMPARE(repo.findNodeByKeyword(taskId, QStringLiteral("missing"), &loaded).code(),
             ErrorCode::NotFound);
    QCOMPARE(repo.findNode(999999, &loaded).code(), ErrorCode::NotFound);
    QCOMPARE(repo.findNode(0, &loaded).code(), ErrorCode::InvalidArgument);
    QCOMPARE(repo.findNode(firstId, nullptr).code(), ErrorCode::InvalidArgument);

    // 入参校验
    qint64 tmpId = 0;
    bool tmpInserted = false;
    QCOMPARE(repo.addNode(makeNode(0, subjectId, QStringLiteral("a"), QStringLiteral("a"), 0,
                                   0.0), &tmpId, &tmpInserted).code(),
             ErrorCode::InvalidArgument);
    QCOMPARE(repo.addNode(makeNode(taskId, 0, QStringLiteral("a"), QStringLiteral("a"), 0,
                                   0.0), &tmpId, &tmpInserted).code(),
             ErrorCode::InvalidArgument);
    QCOMPARE(repo.addNode(makeNode(taskId, subjectId, QStringLiteral("  "),
                                   QStringLiteral("a"), 0, 0.0), &tmpId, &tmpInserted).code(),
             ErrorCode::InvalidArgument);
    QCOMPARE(repo.addNode(makeNode(taskId, subjectId, QStringLiteral("a"),
                                   QStringLiteral("  "), 0, 0.0), &tmpId, &tmpInserted).code(),
             ErrorCode::InvalidArgument);
    QCOMPARE(repo.addNode(makeNode(taskId, subjectId, QStringLiteral("a"),
                                   QStringLiteral("a"), -1, 0.0), &tmpId, &tmpInserted).code(),
             ErrorCode::InvalidArgument);
}

void TestDiscoveryRepo::pendingNodesOrderedByDepthThenPriority()
{
    Database db;
    QVERIFY(db.open(dbPath()).isOk());
    const qint64 subjectId = newSubject(db, QStringLiteral("E11-A 排序主题"));
    DiscoveryRepository repo(db);
    DiscoveryTaskRecord task;
    task.subjectId = subjectId;
    task.rootTopic = QStringLiteral("C++");
    qint64 taskId = 0;
    QVERIFY(repo.createTask(task, &taskId).isOk());

    // 创建顺序：A(d1,0.5) B(d0,0.2) C(d1,0.9) D(d0,0.2) E(d0,0.9) F(d2,5) G(d0,0.5,expanded)
    qint64 aId = 0, bId = 0, cId = 0, dId = 0, eId = 0, fId = 0, gId = 0;
    QVERIFY(repo.addNode(makeNode(taskId, subjectId, QStringLiteral("A"), QStringLiteral("a"),
                                  1, 0.5), &aId, nullptr).isOk());
    QVERIFY(repo.addNode(makeNode(taskId, subjectId, QStringLiteral("B"), QStringLiteral("b"),
                                  0, 0.2), &bId, nullptr).isOk());
    QVERIFY(repo.addNode(makeNode(taskId, subjectId, QStringLiteral("C"), QStringLiteral("c"),
                                  1, 0.9), &cId, nullptr).isOk());
    QVERIFY(repo.addNode(makeNode(taskId, subjectId, QStringLiteral("D"), QStringLiteral("d"),
                                  0, 0.2), &dId, nullptr).isOk());
    QVERIFY(repo.addNode(makeNode(taskId, subjectId, QStringLiteral("E"), QStringLiteral("e"),
                                  0, 0.9), &eId, nullptr).isOk());
    QVERIFY(repo.addNode(makeNode(taskId, subjectId, QStringLiteral("F"), QStringLiteral("f"),
                                  2, 5.0), &fId, nullptr).isOk());
    QVERIFY(repo.addNode(makeNode(taskId, subjectId, QStringLiteral("G"), QStringLiteral("g"),
                                  0, 0.5), &gId, nullptr).isOk());
    QVERIFY(repo.setNodeStatus(gId, DiscoveryNodeStatus::Expanded, QString()).isOk());

    QList<DiscoveryNodeRecord> nodes;
    QVERIFY(repo.listNodes(taskId, static_cast<int>(DiscoveryNodeStatus::Pending), 0, &nodes).isOk());
    QCOMPARE(nodes.size(), 6);
    const QList<qint64> expected{eId, bId, dId, cId, aId, fId};
    for (int i = 0; i < expected.size(); ++i)
        QCOMPARE(nodes.at(i).id, expected.at(i));

    // limit 生效：只取前 3 个（深度最浅 + 同层优先级最高）
    QVERIFY(repo.listNodes(taskId, static_cast<int>(DiscoveryNodeStatus::Pending), 3, &nodes).isOk());
    QCOMPARE(nodes.size(), 3);
    QCOMPARE(nodes.at(0).id, eId);
    QCOMPARE(nodes.at(1).id, bId);
    QCOMPARE(nodes.at(2).id, dId);

    // 不过滤时包含 expanded（G：depth0, priority0.5 排在 E 之后、B 之前）
    QVERIFY(repo.listNodes(taskId, -1, 0, &nodes).isOk());
    QCOMPARE(nodes.size(), 7);
    QCOMPARE(nodes.at(0).id, eId);
    QCOMPARE(nodes.at(1).id, gId);
    QCOMPARE(nodes.at(2).id, bId);
    QCOMPARE(nodes.last().id, fId);

    QCOMPARE(repo.listNodes(0, -1, 0, &nodes).code(), ErrorCode::InvalidArgument);
    QCOMPARE(repo.listNodes(taskId, -1, 0, nullptr).code(), ErrorCode::InvalidArgument);
}

void TestDiscoveryRepo::nodeExpansionStateAndCounts()
{
    Database db;
    QVERIFY(db.open(dbPath()).isOk());
    const qint64 subjectId = newSubject(db, QStringLiteral("E11-A 扩展状态主题"));
    DiscoveryRepository repo(db);
    DiscoveryTaskRecord task;
    task.subjectId = subjectId;
    task.rootTopic = QStringLiteral("C++");
    qint64 taskId = 0;
    QVERIFY(repo.createTask(task, &taskId).isOk());

    qint64 nodeId = 0;
    QVERIFY(repo.addNode(makeNode(taskId, subjectId, QStringLiteral("内存管理"),
                                  QStringLiteral("内存管理"), 1, 1.0),
                         &nodeId, nullptr).isOk());

    QVERIFY(repo.markNodeExpanding(nodeId).isOk());
    DiscoveryNodeRecord loaded;
    QVERIFY(repo.findNode(nodeId, &loaded).isOk());
    QCOMPARE(loaded.status, DiscoveryNodeStatus::Expanding);
    QCOMPARE(loaded.expandCount, 1);

    QVERIFY(repo.markNodeExpanding(nodeId).isOk());
    QVERIFY(repo.findNode(nodeId, &loaded).isOk());
    QCOMPARE(loaded.expandCount, 2);

    QVERIFY(repo.setNodeStatus(nodeId, DiscoveryNodeStatus::Expanded, QString()).isOk());
    QVERIFY(repo.findNode(nodeId, &loaded).isOk());
    QCOMPARE(loaded.status, DiscoveryNodeStatus::Expanded);

    QVERIFY(repo.recordNodeRetry(nodeId, QStringLiteral("timeout")).isOk());
    QVERIFY(repo.findNode(nodeId, &loaded).isOk());
    QCOMPARE(loaded.status, DiscoveryNodeStatus::Pending);
    QCOMPARE(loaded.retryCount, 1);
    QCOMPARE(loaded.lastError, QStringLiteral("timeout"));
    QCOMPARE(loaded.expandCount, 2);

    QVERIFY(repo.setNodeStatus(nodeId, DiscoveryNodeStatus::Skipped,
                               QStringLiteral("max_depth")).isOk());
    QVERIFY(repo.findNode(nodeId, &loaded).isOk());
    QCOMPARE(loaded.status, DiscoveryNodeStatus::Skipped);
    QCOMPARE(loaded.lastError, QStringLiteral("max_depth"));

    int count = -1;
    QVERIFY(repo.countNodesByStatus(taskId, DiscoveryNodeStatus::Pending, &count).isOk());
    QCOMPARE(count, 0);
    QVERIFY(repo.countNodesByStatus(taskId, DiscoveryNodeStatus::Skipped, &count).isOk());
    QCOMPARE(count, 1);
    QVERIFY(repo.countNodesByStatus(taskId, DiscoveryNodeStatus::Expanded, &count).isOk());
    QCOMPARE(count, 0);

    qint64 secondId = 0;
    QVERIFY(repo.addNode(makeNode(taskId, subjectId, QStringLiteral("模板"),
                                  QStringLiteral("模板"), 1, 0.9),
                         &secondId, nullptr).isOk());
    QVERIFY(repo.countNodesByStatus(taskId, DiscoveryNodeStatus::Pending, &count).isOk());
    QCOMPARE(count, 1);
    QVERIFY(repo.countNodesByStatus(taskId + 1000, DiscoveryNodeStatus::Pending, &count).isOk());
    QCOMPARE(count, 0);

    QCOMPARE(repo.setNodeStatus(999999, DiscoveryNodeStatus::Failed, QString()).code(),
             ErrorCode::NotFound);
    QCOMPARE(repo.markNodeExpanding(999999).code(), ErrorCode::NotFound);
    QCOMPARE(repo.recordNodeRetry(999999, QStringLiteral("x")).code(), ErrorCode::NotFound);
    QCOMPARE(repo.countNodesByStatus(taskId, DiscoveryNodeStatus::Pending, nullptr).code(),
             ErrorCode::InvalidArgument);
    QCOMPARE(repo.countNodesByStatus(0, DiscoveryNodeStatus::Pending, &count).code(),
             ErrorCode::InvalidArgument);
    QCOMPARE(repo.setNodeStatus(0, DiscoveryNodeStatus::Expanded, QString()).code(),
             ErrorCode::InvalidArgument);
}

void TestDiscoveryRepo::queryLogPersistsOutcome()
{
    Database db;
    QVERIFY(db.open(dbPath()).isOk());
    const qint64 subjectId = newSubject(db, QStringLiteral("E11-A 查询主题"));
    DiscoveryRepository repo(db);
    DiscoveryTaskRecord task;
    task.subjectId = subjectId;
    task.rootTopic = QStringLiteral("C++");
    qint64 taskId = 0;
    QVERIFY(repo.createTask(task, &taskId).isOk());
    qint64 nodeId = 0;
    QVERIFY(repo.addNode(makeNode(taskId, subjectId, QStringLiteral("内存管理"),
                                  QStringLiteral("内存管理"), 1, 1.0),
                         &nodeId, nullptr).isOk());

    DiscoveryQueryRecord query;
    query.taskId = taskId;
    query.nodeId = nodeId;
    query.provider = QStringLiteral("wikipedia");
    query.queryText = QStringLiteral("C++ 内存管理");
    query.language = QStringLiteral("zh");
    query.dimension = QStringLiteral("内存管理");
    query.intent = QStringLiteral("tutorial");
    query.priority = 0.8;
    qint64 queryId = 0;
    QVERIFY(repo.addQuery(query, &queryId).isOk());
    QVERIFY(queryId > 0);

    QList<DiscoveryQueryRecord> queries;
    QVERIFY(repo.listQueries(taskId, &queries).isOk());
    QCOMPARE(queries.size(), 1);
    QCOMPARE(queries.at(0).id, queryId);
    QCOMPARE(queries.at(0).nodeId, nodeId);
    QCOMPARE(queries.at(0).provider, QStringLiteral("wikipedia"));
    QCOMPARE(queries.at(0).queryText, QStringLiteral("C++ 内存管理"));
    QCOMPARE(queries.at(0).language, QStringLiteral("zh"));
    QCOMPARE(queries.at(0).dimension, QStringLiteral("内存管理"));
    QCOMPARE(queries.at(0).intent, QStringLiteral("tutorial"));
    QCOMPARE(queries.at(0).priority, 0.8);
    QCOMPARE(queries.at(0).status, DiscoveryQueryStatus::Pending);
    QCOMPARE(queries.at(0).resultCount, 0);
    QVERIFY(queries.at(0).executedAt.isEmpty());
    QVERIFY(!queries.at(0).createdAt.isEmpty());

    QVERIFY(repo.finishQuery(queryId, DiscoveryQueryStatus::Done, 7, 3, QString()).isOk());
    QVERIFY(repo.listQueries(taskId, &queries).isOk());
    QCOMPARE(queries.at(0).status, DiscoveryQueryStatus::Done);
    QCOMPARE(queries.at(0).resultCount, 7);
    QCOMPARE(queries.at(0).fetchedCount, 3);
    QVERIFY(!queries.at(0).executedAt.isEmpty());
    QVERIFY(queries.at(0).errorMessage.isEmpty());

    query.provider = QStringLiteral("arxiv");
    query.queryText = QStringLiteral("C++ memory model");
    query.nodeId = 0; // 0 → NULL
    qint64 failedQueryId = 0;
    QVERIFY(repo.addQuery(query, &failedQueryId).isOk());
    QVERIFY(repo.finishQuery(failedQueryId, DiscoveryQueryStatus::Failed, 0, 0,
                             QStringLiteral("429 rate limited")).isOk());
    QVERIFY(repo.listQueries(taskId, &queries).isOk());
    QCOMPARE(queries.size(), 2);
    QCOMPARE(queries.at(1).id, failedQueryId);
    QCOMPARE(queries.at(1).nodeId, 0);
    QCOMPARE(queries.at(1).status, DiscoveryQueryStatus::Failed);
    QCOMPARE(queries.at(1).errorMessage, QStringLiteral("429 rate limited"));
    QVERIFY(!queries.at(1).executedAt.isEmpty());

    // 参数校验 / NotFound
    DiscoveryQueryRecord bad;
    bad.taskId = 0;
    bad.provider = QStringLiteral("p");
    bad.queryText = QStringLiteral("q");
    qint64 tmp = 0;
    QCOMPARE(repo.addQuery(bad, &tmp).code(), ErrorCode::InvalidArgument);
    bad.taskId = taskId;
    bad.provider = QStringLiteral("  ");
    QCOMPARE(repo.addQuery(bad, &tmp).code(), ErrorCode::InvalidArgument);
    bad.provider = QStringLiteral("p");
    bad.queryText = QStringLiteral("  ");
    QCOMPARE(repo.addQuery(bad, &tmp).code(), ErrorCode::InvalidArgument);
    QCOMPARE(repo.finishQuery(999999, DiscoveryQueryStatus::Done, 0, 0, QString()).code(),
             ErrorCode::NotFound);
    QCOMPARE(repo.finishQuery(0, DiscoveryQueryStatus::Done, 0, 0, QString()).code(),
             ErrorCode::InvalidArgument);
    QCOMPARE(repo.listQueries(taskId, nullptr).code(), ErrorCode::InvalidArgument);
    QCOMPARE(repo.listQueries(0, &queries).code(), ErrorCode::InvalidArgument);
}

void TestDiscoveryRepo::resultLogTracksCollection()
{
    Database db;
    QVERIFY(db.open(dbPath()).isOk());
    const qint64 subjectId = newSubject(db, QStringLiteral("E11-A 结果主题"));
    DiscoveryRepository repo(db);
    DiscoveryTaskRecord task;
    task.subjectId = subjectId;
    task.rootTopic = QStringLiteral("C++");
    qint64 taskId = 0;
    QVERIFY(repo.createTask(task, &taskId).isOk());
    qint64 nodeId = 0;
    QVERIFY(repo.addNode(makeNode(taskId, subjectId, QStringLiteral("互斥锁"),
                                  QStringLiteral("互斥锁"), 1, 1.0),
                         &nodeId, nullptr).isOk());
    DiscoveryQueryRecord query;
    query.taskId = taskId;
    query.nodeId = nodeId;
    query.provider = QStringLiteral("wikipedia");
    query.queryText = QStringLiteral("互斥锁");
    qint64 queryId = 0;
    QVERIFY(repo.addQuery(query, &queryId).isOk());

    // 真实资料行（resource_id 外键要求存在）
    const QString ts = Database::nowIsoUtc();
    qint64 resourceId = 0;
    {
        QSqlQuery q(db.connection());
        QVERIFY(q.prepare(QStringLiteral(
            "INSERT INTO resources(subject_id,title,url,source_name,author,fetched_at,"
            "content,content_hash,language,status,created_at,updated_at) "
            "VALUES (:s,'互斥锁','http://example.test/mutex','维基百科','',:ts,'正文','hash1',"
            "'zh','raw',:ts,:ts)")));
        q.bindValue(QStringLiteral(":s"), subjectId);
        q.bindValue(QStringLiteral(":ts"), ts);
        QVERIFY(q.exec());
        resourceId = q.lastInsertId().toLongLong();
    }
    QVERIFY(resourceId > 0);

    DiscoveryResultRecord result = makeResult(taskId, QStringLiteral("http://example.test/mutex"));
    result.nodeId = nodeId;
    result.queryId = queryId;
    result.publishedAt = QStringLiteral("2024-01-02");
    qint64 resultId = 0;
    QVERIFY(repo.addResult(result, &resultId).isOk());
    QVERIFY(resultId > 0);

    DiscoveryResultRecord loaded;
    QVERIFY(repo.findResult(resultId, &loaded).isOk());
    QCOMPARE(loaded.taskId, taskId);
    QCOMPARE(loaded.nodeId, nodeId);
    QCOMPARE(loaded.queryId, queryId);
    QCOMPARE(loaded.provider, QStringLiteral("wikipedia"));
    QCOMPARE(loaded.sourceName, QStringLiteral("维基百科"));
    QCOMPARE(loaded.sourceType, SourceType::Encyclopedia);
    QCOMPARE(loaded.credibility, 0.7);
    QCOMPARE(loaded.title, QStringLiteral("互斥锁"));
    QCOMPARE(loaded.normalizedTitle, QStringLiteral("互斥锁"));
    QCOMPARE(loaded.url, QStringLiteral("http://example.test/mutex"));
    QCOMPARE(loaded.normalizedUrl, QStringLiteral("http://example.test/mutex"));
    QCOMPARE(loaded.snippet, QStringLiteral("摘要"));
    QCOMPARE(loaded.language, QStringLiteral("zh"));
    QCOMPARE(loaded.publishedAt, QStringLiteral("2024-01-02"));
    QCOMPARE(loaded.collectionStatus, DiscoveryResultStatus::New);
    QCOMPARE(loaded.resourceId, 0);
    QVERIFY(loaded.fetchedAt.isEmpty());
    QVERIFY(!loaded.createdAt.isEmpty());

    QVERIFY(repo.markResultCollection(resultId, DiscoveryResultStatus::Fetched, resourceId,
                                      QStringLiteral("hash1"), QString()).isOk());
    QVERIFY(repo.findResult(resultId, &loaded).isOk());
    QCOMPARE(loaded.collectionStatus, DiscoveryResultStatus::Fetched);
    QCOMPARE(loaded.resourceId, resourceId);
    QCOMPARE(loaded.contentHash, QStringLiteral("hash1"));
    QVERIFY(!loaded.fetchedAt.isEmpty());
    QVERIFY(loaded.errorMessage.isEmpty());

    // 失败路径：resourceId=0 落 NULL、记录错误原因
    DiscoveryResultRecord failed = makeResult(taskId, QStringLiteral("http://example.test/fail"));
    qint64 failedId = 0;
    QVERIFY(repo.addResult(failed, &failedId).isOk());
    QVERIFY(repo.markResultCollection(failedId, DiscoveryResultStatus::FetchFailed, 0,
                                      QString(), QStringLiteral("HTTP 500")).isOk());
    QVERIFY(repo.findResult(failedId, &loaded).isOk());
    QCOMPARE(loaded.collectionStatus, DiscoveryResultStatus::FetchFailed);
    QCOMPARE(loaded.resourceId, 0);
    QCOMPARE(loaded.errorMessage, QStringLiteral("HTTP 500"));
    QVERIFY(!loaded.fetchedAt.isEmpty());

    // 列表按 id 升序
    QList<DiscoveryResultRecord> results;
    QVERIFY(repo.listResults(taskId, &results).isOk());
    QCOMPARE(results.size(), 2);
    QCOMPARE(results.at(0).id, resultId);
    QCOMPARE(results.at(1).id, failedId);

    // 参数校验 / NotFound
    DiscoveryResultRecord bad;
    bad.taskId = 0;
    bad.url = QStringLiteral("u");
    bad.normalizedUrl = QStringLiteral("u");
    qint64 tmp = 0;
    QCOMPARE(repo.addResult(bad, &tmp).code(), ErrorCode::InvalidArgument);
    bad.taskId = taskId;
    bad.url = QStringLiteral("  ");
    QCOMPARE(repo.addResult(bad, &tmp).code(), ErrorCode::InvalidArgument);
    bad.url = QStringLiteral("u");
    bad.normalizedUrl = QStringLiteral("  ");
    QCOMPARE(repo.addResult(bad, &tmp).code(), ErrorCode::InvalidArgument);
    QCOMPARE(repo.findResult(resultId, nullptr).code(), ErrorCode::InvalidArgument);
    QCOMPARE(repo.findResult(0, &loaded).code(), ErrorCode::InvalidArgument);
    QCOMPARE(repo.findResult(999999, &loaded).code(), ErrorCode::NotFound);
    QCOMPARE(repo.markResultCollection(999999, DiscoveryResultStatus::Skipped, 0, QString(),
                                       QString()).code(), ErrorCode::NotFound);
    QCOMPARE(repo.markResultCollection(0, DiscoveryResultStatus::Skipped, 0, QString(),
                                       QString()).code(), ErrorCode::InvalidArgument);
    QCOMPARE(repo.listResults(taskId, nullptr).code(), ErrorCode::InvalidArgument);
    QCOMPARE(repo.listResults(0, &results).code(), ErrorCode::InvalidArgument);
}

void TestDiscoveryRepo::runLifecycleIncrementsRunIndex()
{
    Database db;
    QVERIFY(db.open(dbPath()).isOk());
    const qint64 subjectId = newSubject(db, QStringLiteral("E11-A 运行主题"));
    DiscoveryRepository repo(db);
    DiscoveryTaskRecord task;
    task.subjectId = subjectId;
    task.rootTopic = QStringLiteral("C++");
    qint64 taskId = 0;
    QVERIFY(repo.createTask(task, &taskId).isOk());

    DiscoveryRunRecord run1;
    QVERIFY(repo.startRun(taskId, &run1).isOk());
    QVERIFY(run1.id > 0);
    QCOMPARE(run1.taskId, taskId);
    QCOMPARE(run1.runIndex, 1);
    QCOMPARE(run1.status, DiscoveryRunStatus::Running);
    QVERIFY(!run1.startedAt.isEmpty());

    DiscoveryRunRecord run2;
    QVERIFY(repo.startRun(taskId, &run2).isOk());
    QCOMPARE(run2.runIndex, 2);
    QVERIFY(run2.id != run1.id);

    // 另一个任务的 run_index 独立从 1 开始
    qint64 otherTaskId = 0;
    QVERIFY(repo.createTask(task, &otherTaskId).isOk());
    DiscoveryRunRecord otherRun;
    QVERIFY(repo.startRun(otherTaskId, &otherRun).isOk());
    QCOMPARE(otherRun.runIndex, 1);

    QVERIFY(repo.finishRun(run1.id, DiscoveryRunStatus::Completed, QStringLiteral("completed"),
                           3, 1, 5, 2, 4, QString()).isOk());
    QVERIFY(repo.finishRun(run2.id, DiscoveryRunStatus::Failed, QStringLiteral("failed"),
                           0, 0, 1, 1, 1, QStringLiteral("timeout")).isOk());

    QList<DiscoveryRunRecord> runs;
    QVERIFY(repo.listRuns(taskId, &runs).isOk());
    QCOMPARE(runs.size(), 2);
    QCOMPARE(runs.at(0).id, run1.id);
    QCOMPARE(runs.at(0).runIndex, 1);
    QCOMPARE(runs.at(0).status, DiscoveryRunStatus::Completed);
    QCOMPARE(runs.at(0).stopReason, QStringLiteral("completed"));
    QCOMPARE(runs.at(0).nodesAdded, 3);
    QCOMPARE(runs.at(0).nodesDuplicate, 1);
    QCOMPARE(runs.at(0).pagesFetched, 5);
    QCOMPARE(runs.at(0).pagesFailed, 2);
    QCOMPARE(runs.at(0).queriesExecuted, 4);
    QVERIFY(!runs.at(0).finishedAt.isEmpty());
    QCOMPARE(runs.at(1).status, DiscoveryRunStatus::Failed);
    QCOMPARE(runs.at(1).errorMessage, QStringLiteral("timeout"));

    QCOMPARE(repo.startRun(taskId, nullptr).code(), ErrorCode::InvalidArgument);
    QCOMPARE(repo.startRun(0, &run1).code(), ErrorCode::InvalidArgument);
    QCOMPARE(repo.finishRun(999999, DiscoveryRunStatus::Completed, QString(), 0, 0, 0, 0, 0,
                            QString()).code(), ErrorCode::NotFound);
    QCOMPARE(repo.finishRun(0, DiscoveryRunStatus::Completed, QString(), 0, 0, 0, 0, 0,
                            QString()).code(), ErrorCode::InvalidArgument);
    QCOMPARE(repo.listRuns(taskId, nullptr).code(), ErrorCode::InvalidArgument);
    QCOMPARE(repo.listRuns(0, &runs).code(), ErrorCode::InvalidArgument);
}

void TestDiscoveryRepo::deleteTaskCascadesDiscoveryChildren()
{
    Database db;
    QVERIFY(db.open(dbPath()).isOk());
    const qint64 subjectId = newSubject(db, QStringLiteral("E11-A 级联任务主题"));
    DiscoveryRepository repo(db);
    DiscoveryTaskRecord task;
    task.subjectId = subjectId;
    task.rootTopic = QStringLiteral("C++");
    qint64 taskId = 0;
    QVERIFY(repo.createTask(task, &taskId).isOk());
    qint64 nodeId = 0;
    QVERIFY(repo.addNode(makeNode(taskId, subjectId, QStringLiteral("内存管理"),
                                  QStringLiteral("内存管理"), 1, 1.0),
                         &nodeId, nullptr).isOk());
    DiscoveryQueryRecord query;
    query.taskId = taskId;
    query.nodeId = nodeId;
    query.provider = QStringLiteral("wikipedia");
    query.queryText = QStringLiteral("C++ 内存管理");
    qint64 queryId = 0;
    QVERIFY(repo.addQuery(query, &queryId).isOk());
    qint64 resultId = 0;
    QVERIFY(repo.addResult(makeResult(taskId, QStringLiteral("http://example.test/a")),
                           &resultId).isOk());
    DiscoveryRunRecord run;
    QVERIFY(repo.startRun(taskId, &run).isOk());

    QVERIFY(repo.deleteTask(taskId).isOk());
    DiscoveryTaskRecord loadedTask;
    QCOMPARE(repo.findTask(taskId, &loadedTask).code(), ErrorCode::NotFound);

    QSqlQuery q(db.connection());
    auto count = [&q, taskId](const QString &table) {
        if (!q.exec(QStringLiteral("SELECT count(*) FROM %1 WHERE task_id=%2")
                        .arg(table).arg(taskId)) || !q.next())
            return -1;
        return q.value(0).toInt();
    };
    QCOMPARE(count(QStringLiteral("discovery_nodes")), 0);
    QCOMPARE(count(QStringLiteral("discovery_queries")), 0);
    QCOMPARE(count(QStringLiteral("discovery_results")), 0);
    QCOMPARE(count(QStringLiteral("discovery_runs")), 0);
}

void TestDiscoveryRepo::deleteSubjectCascadesDiscoveryData()
{
    Database db;
    QVERIFY(db.open(dbPath()).isOk());
    const qint64 subjectId = newSubject(db, QStringLiteral("E11-A 级联主题"));
    DiscoveryRepository repo(db);
    DiscoveryTaskRecord task;
    task.subjectId = subjectId;
    task.rootTopic = QStringLiteral("C++");
    qint64 taskId = 0;
    QVERIFY(repo.createTask(task, &taskId).isOk());
    qint64 nodeId = 0;
    QVERIFY(repo.addNode(makeNode(taskId, subjectId, QStringLiteral("模板"),
                                  QStringLiteral("模板"), 1, 1.0),
                         &nodeId, nullptr).isOk());
    DiscoveryQueryRecord query;
    query.taskId = taskId;
    query.provider = QStringLiteral("wikipedia");
    query.queryText = QStringLiteral("模板");
    qint64 queryId = 0;
    QVERIFY(repo.addQuery(query, &queryId).isOk());
    qint64 resultId = 0;
    QVERIFY(repo.addResult(makeResult(taskId, QStringLiteral("http://example.test/b")),
                           &resultId).isOk());
    DiscoveryRunRecord run;
    QVERIFY(repo.startRun(taskId, &run).isOk());

    SubjectRepository subjects(db);
    QVERIFY(subjects.remove(subjectId).isOk());

    QSqlQuery q(db.connection());
    auto count = [&q](const QString &table) {
        if (!q.exec(QStringLiteral("SELECT count(*) FROM %1").arg(table)) || !q.next())
            return -1;
        return q.value(0).toInt();
    };
    QCOMPARE(count(QStringLiteral("discovery_tasks")), 0);
    QCOMPARE(count(QStringLiteral("discovery_nodes")), 0);
    QCOMPARE(count(QStringLiteral("discovery_queries")), 0);
    QCOMPARE(count(QStringLiteral("discovery_results")), 0);
    QCOMPARE(count(QStringLiteral("discovery_runs")), 0);
    QCOMPARE(repo.findTask(taskId, nullptr).code(), ErrorCode::InvalidArgument);
}

void TestDiscoveryRepo::transactionRollbackOnDiscard()
{
    Database db;
    QVERIFY(db.open(dbPath()).isOk());
    const qint64 subjectId = newSubject(db, QStringLiteral("E11-A 事务主题"));
    DiscoveryRepository repo(db);

    {
        // 仓储使用 acquireForCurrentThread()；主线程内即该线程私有连接，事务必须开在同一连接上。
        DbTransaction tx(db.acquireForCurrentThread());
        QVERIFY(tx.isActive());

        DiscoveryTaskRecord task;
        task.subjectId = subjectId;
        task.rootTopic = QStringLiteral("C++");
        qint64 taskId = 0;
        QVERIFY(repo.createTask(task, &taskId).isOk());
        QVERIFY(taskId > 0);
        qint64 nodeId = 0;
        QVERIFY(repo.addNode(makeNode(taskId, subjectId, QStringLiteral("名称"),
                                      QStringLiteral("名称"), 0, 1.0),
                             &nodeId, nullptr).isOk());
        qint64 resultId = 0;
        QVERIFY(repo.addResult(makeResult(taskId, QStringLiteral("http://example.test/tx")),
                               &resultId).isOk());
        // 不提交，析构回滚
    }

    QSqlQuery q(db.connection());
    auto count = [&q](const QString &table) {
        if (!q.exec(QStringLiteral("SELECT count(*) FROM %1").arg(table)) || !q.next())
            return -1;
        return q.value(0).toInt();
    };
    QCOMPARE(count(QStringLiteral("discovery_tasks")), 0);
    QCOMPARE(count(QStringLiteral("discovery_nodes")), 0);
    QCOMPARE(count(QStringLiteral("discovery_results")), 0);
}

void TestDiscoveryRepo::foreignKeysRejectMissingParents()
{
    Database db;
    QVERIFY(db.open(dbPath()).isOk());
    const qint64 subjectId = newSubject(db, QStringLiteral("E11-A 外键主题"));
    DiscoveryRepository repo(db);

    DiscoveryTaskRecord task;
    task.subjectId = 999999;
    task.rootTopic = QStringLiteral("C++");
    qint64 id = 0;
    QCOMPARE(repo.createTask(task, &id).code(), ErrorCode::DatabaseError);
    QVERIFY(!repo.findTask(1, nullptr).isOk());

    DiscoveryTaskRecord valid;
    valid.subjectId = subjectId;
    valid.rootTopic = QStringLiteral("C++");
    qint64 taskId = 0;
    QVERIFY(repo.createTask(valid, &taskId).isOk());

    // 节点引用不存在的任务
    qint64 nodeId = 0;
    QCOMPARE(repo.addNode(makeNode(999999, subjectId, QStringLiteral("a"), QStringLiteral("a"),
                                   0, 1.0), &nodeId, nullptr).code(),
             ErrorCode::DatabaseError);
    // 节点引用不存在的主题
    QCOMPARE(repo.addNode(makeNode(taskId, 999999, QStringLiteral("b"), QStringLiteral("b"),
                                   0, 1.0), &nodeId, nullptr).code(),
             ErrorCode::DatabaseError);
    // 结果引用不存在的任务
    QCOMPARE(repo.addResult(makeResult(999999, QStringLiteral("http://example.test/fk")),
                            &nodeId).code(),
             ErrorCode::DatabaseError);
    // 结果引用不存在的资料
    DiscoveryResultRecord badResource = makeResult(taskId, QStringLiteral("http://example.test/r"));
    badResource.resourceId = 999999;
    QCOMPARE(repo.addResult(badResource, &nodeId).code(), ErrorCode::DatabaseError);
    // 查询 / 运行引用不存在的任务
    DiscoveryQueryRecord query;
    query.taskId = 999999;
    query.provider = QStringLiteral("wikipedia");
    query.queryText = QStringLiteral("q");
    QCOMPARE(repo.addQuery(query, &nodeId).code(), ErrorCode::DatabaseError);
    DiscoveryRunRecord run;
    QCOMPARE(repo.startRun(999999, &run).code(), ErrorCode::DatabaseError);
}

void TestDiscoveryRepo::repositoryWorksFromWorkerThreadWithOwnConnection()
{
    const QString path = dbPath();
    Database db;
    QVERIFY(db.open(path).isOk());
    const qint64 subjectId = newSubject(db, QStringLiteral("E11-A 线程主题"));
    QVERIFY(subjectId > 0);

    qint64 taskId = 0;
    std::thread worker([&db, subjectId, &taskId]() {
        DiscoveryRepository repo(db);
        DiscoveryTaskRecord task;
        task.subjectId = subjectId;
        task.rootTopic = QStringLiteral("C++");
        if (repo.createTask(task, &taskId).isOk() && taskId > 0)
        {
            qint64 nodeId = 0;
            repo.addNode(makeNode(taskId, subjectId, QStringLiteral("并发"),
                                  QStringLiteral("并发"), 1, 1.0),
                         &nodeId, nullptr);
        }
        Database::releaseCurrentThreadConnections();
    });
    worker.join();

    QVERIFY(taskId > 0);
    // 主线程用自身连接读到同一行
    DiscoveryRepository repo(db);
    DiscoveryTaskRecord loaded;
    QVERIFY(repo.findTask(taskId, &loaded).isOk());
    QCOMPARE(loaded.rootTopic, QStringLiteral("C++"));
    QList<DiscoveryNodeRecord> nodes;
    QVERIFY(repo.listNodes(taskId, -1, 0, &nodes).isOk());
    QCOMPARE(nodes.size(), 1);
    QCOMPARE(nodes.first().normalizedKeyword, QStringLiteral("并发"));
    db.close();
}

QTEST_GUILESS_MAIN(TestDiscoveryRepo)
#include "test_discovery_repo.moc"
