#include <QtTest/QtTest>

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>

#include <future>
#include <thread>
#include <QTemporaryDir>

#include "Domain/Knowledge.h"
#include "Domain/Subject.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/PlanRepository.h"
#include "Infrastructure/SubjectRepository.h"

using namespace kf;

/**
 * @brief A02 数据库测试：迁移、外键、事务、重启持久化、subjects 仓储。
 * 测试库全部落在 QTemporaryDir，与真实用户数据库隔离（ENGINEERING_RULES §3）。
 */
class TestDatabase : public QObject
{
    Q_OBJECT

private slots:
    void migrationCreatesAllTables();
    void restartPersistsData();
    void foreignKeysEnforced();
    void transactionRollbackOnDiscard();
    void subjectCrudRoundTrip();
    void duplicateNameRejected();
    void deleteCascadesChildren();
    void newerSchemaVersionRejected();
    void v2ColumnsCarryAlgorithmMetadata();
    void v3ColumnsCarryTreeMetadata();
    void v5ColumnsCarryPlanSettingsAndReviewMarks();
    void v1DatabaseIsUpgradedToV5();
    void v4DatabaseIsUpgradedToV5();
    void threadConnectionIsReleasedOnCloseAndNotReusedAcrossDatabases();
    void threadConnectionCanBeReleasedExplicitly();
    // ---- FIX-04 F-22/F-23/F-24 ----
    void queryFailureIsNotReportedAsNotFound();
    void foreignKeysPragmaIsVerifiedOnOpen();
    void upsertCandidateIsAtomicWithEvidence();
    // ---- FIX-05 F-45：线程私有连接只由归属线程回收 ----
    void foreignThreadConnectionIsNotTouchedOnClose();

private:
    QString dbPath() { return m_dir.path() + QStringLiteral("/test-%1.db").arg(m_seq++); }

    QTemporaryDir m_dir;
    int m_seq = 0;
};

void TestDatabase::migrationCreatesAllTables()
{
    infra::Database db;
    const domain::AppError err = db.open(dbPath());
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(db.schemaVersion(), 29);

    static const char *const tables[] = {
        "subjects", "resources", "resource_segments", "knowledge_points",
        "knowledge_sources", "knowledge_relations", "study_plans", "daily_tasks",
        "questions", "question_records", "study_records", "review_records",
        "user_settings", "knowledge_duplicates",
        "discovery_tasks", "discovery_nodes", "discovery_queries",
        "discovery_results", "discovery_runs"
    };
    QSqlQuery q(db.connection());
    for (const char *t : tables)
    {
        q.prepare(QStringLiteral(
            "SELECT count(*) FROM sqlite_master WHERE type='table' AND name=?"));
        q.addBindValue(QString::fromUtf8(t));
        QVERIFY(q.exec());
        QVERIFY(q.next());
        QCOMPARE(q.value(0).toInt(), 1);
    }
}

void TestDatabase::restartPersistsData()
{
    const QString path = dbPath();
    {
        infra::Database db;
        QVERIFY(db.open(path).isOk());
        infra::SubjectRepository repo(db);
        qint64 id = 0;
        QVERIFY(repo.create(QStringLiteral("C++ 多线程"), QStringLiteral("cpp"), QString(), &id)
                    .isOk());
        QVERIFY(id > 0);
    } // close（模拟退出）

    infra::Database db; // 重启重开
    QVERIFY(db.open(path).isOk());
    infra::SubjectRepository repo(db);
    domain::Subject s;
    QVERIFY(repo.findById(1, &s).isOk());
    QCOMPARE(s.name, QStringLiteral("C++ 多线程"));
    QCOMPARE(s.status, domain::SubjectStatus::Active);
    QVERIFY(!s.createdAt.isEmpty());
    QCOMPARE(s.createdAt, s.updatedAt);
}

void TestDatabase::foreignKeysEnforced()
{
    infra::Database db;
    QVERIFY(db.open(dbPath()).isOk());
    QSqlQuery q(db.connection());
    q.prepare(QStringLiteral(
        "INSERT INTO resources (subject_id, title, url, fetched_at, created_at, updated_at) "
        "VALUES (999, 'x', 'https://a', '2026-01-01', '2026-01-01', '2026-01-01')"));
    QVERIFY2(!q.exec(), "FK violation must fail");
    QVERIFY(!q.lastError().text().isEmpty());
}

void TestDatabase::transactionRollbackOnDiscard()
{
    infra::Database db;
    QVERIFY(db.open(dbPath()).isOk());

    {
        infra::DbTransaction tx(db.connection());
        QVERIFY(tx.isActive());
        QSqlQuery q(db.connection());
        q.prepare(QStringLiteral(
            "INSERT INTO subjects (name, keyword, description, status, created_at, updated_at) "
            "VALUES ('事务内', '', '', 'active', 't', 't')"));
        QVERIFY(q.exec());
        // 不 commit，作用域结束 → 回滚
    }

    QSqlQuery q(db.connection());
    QVERIFY(q.exec(QStringLiteral("SELECT count(*) FROM subjects")));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 0);
}

void TestDatabase::subjectCrudRoundTrip()
{
    infra::Database db;
    QVERIFY(db.open(dbPath()).isOk());
    infra::SubjectRepository repo(db);

    qint64 id = 0;
    QVERIFY(repo.create(QStringLiteral("信号与系统"), QStringLiteral("signals"),
                        QStringLiteral("本科阶段"), &id).isOk());

    domain::Subject s;
    QVERIFY(repo.findById(id, &s).isOk());
    QCOMPARE(s.name, QStringLiteral("信号与系统"));

    s.description = QStringLiteral("已编辑");
    s.status = domain::SubjectStatus::Archived;
    QVERIFY(repo.update(s).isOk());

    domain::Subject s2;
    QVERIFY(repo.findById(id, &s2).isOk());
    QCOMPARE(s2.description, QStringLiteral("已编辑"));
    QCOMPARE(s2.status, domain::SubjectStatus::Archived);
    QVERIFY(s2.updatedAt >= s2.createdAt);

    QList<domain::Subject> all;
    QVERIFY(repo.listAll(&all).isOk());
    QCOMPARE(all.size(), 1);

    QVERIFY(repo.remove(id).isOk());
    QVERIFY(repo.findById(id, &s).code() == domain::ErrorCode::NotFound);
    QVERIFY(repo.remove(id).code() == domain::ErrorCode::NotFound);
}

void TestDatabase::duplicateNameRejected()
{
    infra::Database db;
    QVERIFY(db.open(dbPath()).isOk());
    infra::SubjectRepository repo(db);

    qint64 a = 0, b = 0;
    const domain::AppError e1 =
        repo.create(QStringLiteral("线性代数"), QString(), QString(), &a);
    QVERIFY2(e1.isOk(), qPrintable(e1.message()));
    const domain::AppError err =
        repo.create(QStringLiteral("线性代数"), QString(), QString(), &b);
    QCOMPARE(err.code(), domain::ErrorCode::AlreadyExists);
}

void TestDatabase::deleteCascadesChildren()
{
    infra::Database db;
    QVERIFY(db.open(dbPath()).isOk());
    infra::SubjectRepository repo(db);

    qint64 sid = 0;
    const domain::AppError e0 =
        repo.create(QStringLiteral("级联主题"), QString(), QString(), &sid);
    QVERIFY2(e0.isOk(), qPrintable(e0.message()));

    QSqlQuery q(db.connection());
    q.prepare(QStringLiteral(
        "INSERT INTO resources (subject_id, title, url, fetched_at, created_at, updated_at) "
        "VALUES (?, '资料', 'https://b', '2026-01-01', '2026-01-01', '2026-01-01')"));
    q.addBindValue(sid);
    QVERIFY(q.exec());

    QVERIFY(repo.remove(sid).isOk());
    QVERIFY(q.exec(QStringLiteral("SELECT count(*) FROM resources")));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 0); // 子表级联清理，无孤儿
}

void TestDatabase::threadConnectionIsReleasedOnCloseAndNotReusedAcrossDatabases()
{
    // FIX-02 F-08：close() 必须注销线程私有连接，连接名必须带数据库实例标识。
    // 旧实现线程连接一旦建立就永不注销：close() → open 另一个库后，
    // 线程私有连接仍指向旧库（读回旧数据），Windows 上还会占住 -wal/-shm 文件。
    const QString pathA = dbPath();
    const QString pathB = dbPath();
    infra::Database db;

    QVERIFY(db.open(pathA).isOk());
    QStringList threadNames;
    {
        QSqlDatabase conn = db.acquireForCurrentThread();
        QVERIFY(conn.isValid());
        QVERIFY(conn.isOpen());
        threadNames = db.threadConnectionNames();
        QCOMPARE(threadNames.size(), 1);

        QSqlQuery q(conn);
        QVERIFY(q.prepare(QStringLiteral(
            "INSERT INTO user_settings (key,value) VALUES ('f08','42')")));
        QVERIFY2(q.exec(), qPrintable(q.lastError().text()));
    } // 线程私有连接句柄出作用域（模拟线程结束）

    db.close();
    // close() 之后不得残留线程私有连接
    QVERIFY(db.threadConnectionNames().isEmpty());
    const QStringList remaining = QSqlDatabase::connectionNames();
    for (const QString &name : threadNames)
        QVERIFY2(!remaining.contains(name), qPrintable(name));

    // 换库重开：线程私有连接必须指向新库，不能读回旧库的数据
    QVERIFY(db.open(pathB).isOk());
    QVERIFY(db.threadConnectionNames().isEmpty()); // 新实例还没有线程连接
    {
        QSqlDatabase conn = db.acquireForCurrentThread();
        QVERIFY(conn.isValid());
        QVERIFY(conn.isOpen());
        const QStringList current = db.threadConnectionNames();
        QCOMPARE(current.size(), 1);
        QVERIFY2(current.first() != threadNames.first(), qPrintable(current.first()));

        QSqlQuery q(conn);
        QVERIFY(q.prepare(QStringLiteral(
            "INSERT INTO user_settings (key,value) VALUES ('f08','99')")));
        QVERIFY2(q.exec(), qPrintable(q.lastError().text()));
        QVERIFY(q.prepare(QStringLiteral(
            "SELECT value FROM user_settings WHERE key='f08'")));
        QVERIFY(q.exec() && q.next());
        QCOMPARE(q.value(0).toString(), QStringLiteral("99")); // 新库的新值，不是旧库的 42
    }
    db.close();
    QVERIFY(db.threadConnectionNames().isEmpty());
}

void TestDatabase::threadConnectionCanBeReleasedExplicitly()
{
    // FIX-02 F-08：线程退出前可显式释放自己的私有连接（RAII 之外的显式入口）。
    infra::Database db;
    QVERIFY(db.open(dbPath()).isOk());
    {
        QSqlDatabase conn = db.acquireForCurrentThread();
        QVERIFY(conn.isValid());
        QVERIFY(conn.isOpen());
    }
    QCOMPARE(db.threadConnectionNames().size(), 1);

    db.releaseThreadConnection();
    QVERIFY(db.threadConnectionNames().isEmpty());

    // 释放后可以重新获取一条新的线程连接
    {
        QSqlDatabase conn = db.acquireForCurrentThread();
        QVERIFY(conn.isValid());
        QVERIFY(conn.isOpen());
    }
    QCOMPARE(db.threadConnectionNames().size(), 1);
    db.close();
}

void TestDatabase::newerSchemaVersionRejected()
{
    const QString path = dbPath();
    {
        infra::Database db;
        QVERIFY(db.open(path).isOk());
        QSqlQuery q(db.connection());
        QVERIFY(q.exec(QStringLiteral("PRAGMA user_version = 99")));
    }
    infra::Database db2;
    const domain::AppError err = db2.open(path);
    QCOMPARE(err.code(), domain::ErrorCode::DatabaseError);
    QVERIFY(err.message().contains(QStringLiteral("newer")));
}

void TestDatabase::v2ColumnsCarryAlgorithmMetadata()
{
    infra::Database db;
    QVERIFY(db.open(dbPath()).isOk());

    QStringList pointColumns;
    QSqlQuery q(db.connection());
    q.prepare(QStringLiteral("SELECT name FROM pragma_table_info('knowledge_points')"));
    QVERIFY(q.exec());
    while (q.next())
        pointColumns.append(q.value(0).toString());
    for (const QString &column : {QStringLiteral("keywords"), QStringLiteral("algorithm"),
                                  QStringLiteral("algorithm_version"), QStringLiteral("score"),
                                  QStringLiteral("confidence"), QStringLiteral("source_type")})
    {
        QVERIFY2(pointColumns.contains(column), qPrintable(column));
    }

    QStringList sourceColumns;
    QSqlQuery s(db.connection());
    s.prepare(QStringLiteral("SELECT name FROM pragma_table_info('knowledge_sources')"));
    QVERIFY(s.exec());
    while (s.next())
        sourceColumns.append(s.value(0).toString());
    QVERIFY(sourceColumns.contains(QStringLiteral("weight")));
    QVERIFY(sourceColumns.contains(QStringLiteral("algorithm")));
}

void TestDatabase::v3ColumnsCarryTreeMetadata()
{
    infra::Database db;
    QVERIFY(db.open(dbPath()).isOk());
    QSqlQuery q(db.connection());
    QVERIFY(q.prepare(QStringLiteral("SELECT name FROM pragma_table_info('knowledge_points')")));
    QVERIFY(q.exec());
    QStringList columns;
    while (q.next())
        columns.append(q.value(0).toString());
    QVERIFY(columns.contains(QStringLiteral("sort_order")));
    QVERIFY(columns.contains(QStringLiteral("merged_into_id")));
}

void TestDatabase::v5ColumnsCarryPlanSettingsAndReviewMarks()
{
    infra::Database db;
    QVERIFY(db.open(dbPath()).isOk());

    QStringList planColumns;
    QSqlQuery p(db.connection());
    p.prepare(QStringLiteral("SELECT name FROM pragma_table_info('study_plans')"));
    QVERIFY(p.exec());
    while (p.next())
        planColumns.append(p.value(0).toString());
    for (const QString &column : {QStringLiteral("allowed_weekdays"),
                                  QStringLiteral("allow_weekend"),
                                  QStringLiteral("max_new_per_day")})
    {
        QVERIFY2(planColumns.contains(column), qPrintable(column));
    }

    QStringList pointColumns;
    QSqlQuery k(db.connection());
    k.prepare(QStringLiteral("SELECT name FROM pragma_table_info('knowledge_points')"));
    QVERIFY(k.exec());
    while (k.next())
        pointColumns.append(k.value(0).toString());
    QVERIFY(pointColumns.contains(QStringLiteral("reviewed_at")));
    QVERIFY(pointColumns.contains(QStringLiteral("reviewed_by")));
}

void TestDatabase::v1DatabaseIsUpgradedToV5()
{
    const QString path = dbPath();
    {
        infra::Database db;
        QVERIFY(db.open(path).isOk());
        // 把库「降级」成 v1 形态：删掉 A07/A08 及 FIX-01 新增列并把 user_version 改回 1
        QSqlQuery q(db.connection());
        for (const QString &statement : {
                 QStringLiteral("DROP TABLE exams"),
                 QStringLiteral("DROP TABLE learning_paths"),
                 QStringLiteral("DROP TABLE import_jobs"),
                 QStringLiteral("DROP TABLE cross_subject_refs"),
                 QStringLiteral("DROP TABLE pacing_assessments"),
                 QStringLiteral("DROP TABLE quiz_papers"),
                 QStringLiteral("DROP TABLE plan_revisions"),
                 QStringLiteral("DROP TABLE knowledge_mastery"),
                 QStringLiteral("DROP TABLE review_states"),
                 QStringLiteral("DROP TABLE knowledge_effort_estimates"),
                 QStringLiteral("DROP TABLE relation_evidence"),
                 QStringLiteral("DROP TABLE knowledge_classifications"),
                 QStringLiteral("ALTER TABLE resource_segments DROP COLUMN section_path"),
                 QStringLiteral("ALTER TABLE resource_segments DROP COLUMN heading_level"),
                 QStringLiteral("DROP TABLE knowledge_duplicates"),
                 QStringLiteral("DROP INDEX idx_kp_order"),
                 QStringLiteral("ALTER TABLE knowledge_relations DROP COLUMN reason"),
                 QStringLiteral("ALTER TABLE knowledge_relations DROP COLUMN algorithm"),
                 QStringLiteral("ALTER TABLE knowledge_relations DROP COLUMN algorithm_version"),
                 QStringLiteral("ALTER TABLE knowledge_relations DROP COLUMN created_at"),
                 QStringLiteral("ALTER TABLE knowledge_relations DROP COLUMN reviewed_at"),
                 QStringLiteral("ALTER TABLE study_plans DROP COLUMN max_new_per_day"),
                 QStringLiteral("ALTER TABLE study_plans DROP COLUMN allow_weekend"),
                 QStringLiteral("ALTER TABLE study_plans DROP COLUMN allowed_weekdays"),
                 QStringLiteral("ALTER TABLE knowledge_points DROP COLUMN reviewed_by"),
                 QStringLiteral("ALTER TABLE knowledge_points DROP COLUMN reviewed_at"),
                 QStringLiteral("ALTER TABLE knowledge_points DROP COLUMN merged_into_id"),
                 QStringLiteral("ALTER TABLE knowledge_points DROP COLUMN sort_order"),
                 QStringLiteral("ALTER TABLE knowledge_points DROP COLUMN keywords"),
                 QStringLiteral("ALTER TABLE knowledge_points DROP COLUMN algorithm"),
                 QStringLiteral("ALTER TABLE knowledge_points DROP COLUMN algorithm_version"),
                 QStringLiteral("ALTER TABLE knowledge_points DROP COLUMN score"),
                 QStringLiteral("ALTER TABLE knowledge_points DROP COLUMN confidence"),
                 QStringLiteral("ALTER TABLE knowledge_points DROP COLUMN source_type"),
                 QStringLiteral("ALTER TABLE knowledge_sources DROP COLUMN weight"),
                 QStringLiteral("ALTER TABLE knowledge_sources DROP COLUMN algorithm"),
                 QStringLiteral("ALTER TABLE knowledge_sources DROP COLUMN origin_type"),
                 QStringLiteral("ALTER TABLE knowledge_points DROP COLUMN content_origin"),
                 // 把库进一步降级到 v22 之前：移除 v23 新增的表与列，
                 // 否则 open() 触发 v23 迁移时会因列已存在而失败（E12-B 遗漏的收尾）。
                 QStringLiteral("DROP TABLE lesson_sections"),
                 QStringLiteral("DROP TABLE lesson_knowledge_mapping"),
                 QStringLiteral("DROP TABLE curriculum_lessons"),
                 QStringLiteral("DROP TABLE curriculum_modules"),
                 QStringLiteral("DROP TABLE curriculum_generation_jobs"),
                 QStringLiteral("ALTER TABLE knowledge_points DROP COLUMN curriculum_version"),
                 QStringLiteral("ALTER TABLE daily_tasks DROP COLUMN lesson_id"),
                 // v29（E12-R-E）：降级时需移除新增列，否则重跑迁移会 duplicate column。
                 QStringLiteral("ALTER TABLE lesson_progress DROP COLUMN completed_sections_json"),
                 QStringLiteral("ALTER TABLE discovery_queries DROP COLUMN normalized_query"),
                 QStringLiteral("ALTER TABLE discovery_queries DROP COLUMN plan_reason"),
                 QStringLiteral("ALTER TABLE discovery_queries DROP COLUMN source_type"),
                 QStringLiteral("ALTER TABLE discovery_queries DROP COLUMN is_planned"),
                 QStringLiteral("DROP TABLE coverage_assessments"),
                 QStringLiteral("PRAGMA user_version = 1")})
        {
            QVERIFY2(q.exec(statement), qPrintable(statement));
        }
    }

    infra::Database upgraded;
    const domain::AppError err = upgraded.open(path);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(upgraded.schemaVersion(), 29);

    // 升级后新列必须可用（外键约束仍然生效，subject 必须真实存在）
    infra::SubjectRepository repo(upgraded);
    qint64 subjectId = 0;
    QVERIFY(repo.create(QStringLiteral("升级验证主题"), QString(), QString(), &subjectId).isOk());

    QSqlQuery q(upgraded.connection());
    QVERIFY(q.exec(QStringLiteral(
        "SELECT count(*) FROM sqlite_master WHERE type='table' "
        "AND name='knowledge_duplicates'")));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 1);

    // E11-A：v20 发现基础设施表必须随升级链创建。
    QVERIFY(q.exec(QStringLiteral(
        "SELECT count(*) FROM sqlite_master WHERE type='table' "
        "AND name IN ('discovery_tasks','discovery_nodes','discovery_queries',"
        "'discovery_results','discovery_runs')")));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 5);

    // B02：v7 迁移必须建出分类建议表（从 v1 旧库逐级升级的路径）。
    QVERIFY(q.exec(QStringLiteral(
        "SELECT count(*) FROM sqlite_master WHERE type='table' "
        "AND name='knowledge_classifications'")));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 1);

    // B03：v8 迁移必须建出关系证据表。
    QVERIFY(q.exec(QStringLiteral(
        "SELECT count(*) FROM sqlite_master WHERE type='table' "
        "AND name='relation_evidence'")));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 1);

    // B09：v13 迁移必须建出试卷留痕表（组卷可复现、可回看）。
    QVERIFY(q.exec(QStringLiteral(
        "SELECT count(*) FROM sqlite_master WHERE type='table' "
        "AND name='quiz_papers'")));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 1);

    // C01：v16 迁移必须建出导入任务表（逐文件状态与失败原因可复查）。
    QVERIFY(q.exec(QStringLiteral(
        "SELECT count(*) FROM sqlite_master WHERE type='table' AND name='import_jobs'")));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 1);

    // C02：v17 迁移必须给片段表补上章节层级与章节路径（页码复用既有 page_number 列）。
    QStringList segmentColumns;
    QSqlQuery seg(upgraded.connection());
    QVERIFY(seg.exec(QStringLiteral("SELECT name FROM pragma_table_info('resource_segments')")));
    while (seg.next())
        segmentColumns.append(seg.value(0).toString());
    QVERIFY2(segmentColumns.contains(QStringLiteral("heading_level")), "heading_level");
    QVERIFY2(segmentColumns.contains(QStringLiteral("section_path")), "section_path");
    QVERIFY2(segmentColumns.contains(QStringLiteral("page_number")), "page_number");

    // C04：v18 迁移必须建出学习路径快照表。
    QVERIFY(q.exec(QStringLiteral(
        "SELECT count(*) FROM sqlite_master WHERE type='table' AND name='learning_paths'")));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 1);

    // C05：v19 迁移必须建出限时考试表。
    QVERIFY(q.exec(QStringLiteral(
        "SELECT count(*) FROM sqlite_master WHERE type='table' AND name='exams'")));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 1);

    // C00：v15 迁移必须建出受控的跨主题引用表（默认关闭、显式记录理由）。
    QVERIFY(q.exec(QStringLiteral(
        "SELECT count(*) FROM sqlite_master WHERE type='table' "
        "AND name='cross_subject_refs'")));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 1);
    QVERIFY(q.exec(QStringLiteral(
        "SELECT count(*) FROM sqlite_master WHERE type='index' "
        "AND name='idx_xref_triple'")));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 1);

    // B12：v14 迁移必须建出学习状态评估表（结论可复查、可撤销）。
    QVERIFY(q.exec(QStringLiteral(
        "SELECT count(*) FROM sqlite_master WHERE type='table' "
        "AND name='pacing_assessments'")));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 1);
    QVERIFY(q.exec(QStringLiteral(
        "SELECT count(*) FROM sqlite_master WHERE type='index' "
        "AND name='idx_pacing_subject_time'")));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 1);

    q.prepare(QStringLiteral(
        "INSERT INTO knowledge_points (subject_id,name,algorithm,algorithm_version,score,"
        "confidence,source_type,created_at,updated_at) "
        "VALUES (:s,'升级验证','tfidf','1.0.0',0.5,0.4,'auto','t','t')"));
    q.bindValue(QStringLiteral(":s"), subjectId);
    QVERIFY2(q.exec(), qPrintable(q.lastError().text()));
}

void TestDatabase::v4DatabaseIsUpgradedToV5()
{
    const QString path = dbPath();
    qint64 subjectId = 0;
    {
        infra::Database db;
        QVERIFY(db.open(path).isOk());
        infra::SubjectRepository repo(db);
        QVERIFY(repo.create(QStringLiteral("升级验证主题"), QString(), QString(), &subjectId)
                    .isOk());

        QSqlQuery q(db.connection());
        // 旧版本数据：一个知识点 + 一个学习计划
        q.prepare(QStringLiteral(
            "INSERT INTO knowledge_points (subject_id,name,description,content,difficulty,"
            "estimated_minutes,importance,review_status,keywords,algorithm,algorithm_version,"
            "score,confidence,source_type,sort_order,created_at,updated_at) "
            "VALUES (:s,'旧知识点','旧描述','',2,20,2,'confirmed','kw','tfidf','1.0.0',"
            "0.5,0.4,'auto',0,'t','t')"));
        q.bindValue(QStringLiteral(":s"), subjectId);
        QVERIFY2(q.exec(), qPrintable(q.lastError().text()));

        q.prepare(QStringLiteral(
            "INSERT INTO study_plans (subject_id,start_date,end_date,daily_minutes,review_ratio,"
            "status,created_at) "
            "VALUES (:s,'2026-12-15','2026-12-19',45,0.3,'active','t')"));
        q.bindValue(QStringLiteral(":s"), subjectId);
        QVERIFY2(q.exec(), qPrintable(q.lastError().text()));

        // 降级成 v4 形态：删掉 v5 新增列并把 user_version 改回 4
        for (const QString &statement : {
                 QStringLiteral("DROP TABLE exams"),
                 QStringLiteral("DROP TABLE learning_paths"),
                 QStringLiteral("DROP TABLE import_jobs"),
                 QStringLiteral("DROP TABLE cross_subject_refs"),
                 QStringLiteral("DROP TABLE pacing_assessments"),
                 QStringLiteral("DROP TABLE quiz_papers"),
                 QStringLiteral("DROP TABLE plan_revisions"),
                 QStringLiteral("DROP TABLE knowledge_mastery"),
                 QStringLiteral("DROP TABLE review_states"),
                 QStringLiteral("DROP TABLE knowledge_effort_estimates"),
                 QStringLiteral("DROP TABLE relation_evidence"),
                 QStringLiteral("DROP TABLE knowledge_classifications"),
                 QStringLiteral("ALTER TABLE resource_segments DROP COLUMN section_path"),
                 QStringLiteral("ALTER TABLE resource_segments DROP COLUMN heading_level"),
                 QStringLiteral("ALTER TABLE knowledge_relations DROP COLUMN reason"),
                 QStringLiteral("ALTER TABLE knowledge_relations DROP COLUMN algorithm"),
                 QStringLiteral("ALTER TABLE knowledge_relations DROP COLUMN algorithm_version"),
                 QStringLiteral("ALTER TABLE knowledge_relations DROP COLUMN created_at"),
                 QStringLiteral("ALTER TABLE knowledge_relations DROP COLUMN reviewed_at"),
                 QStringLiteral("ALTER TABLE study_plans DROP COLUMN max_new_per_day"),
                 QStringLiteral("ALTER TABLE study_plans DROP COLUMN allow_weekend"),
                 QStringLiteral("ALTER TABLE study_plans DROP COLUMN allowed_weekdays"),
                 QStringLiteral("ALTER TABLE knowledge_points DROP COLUMN reviewed_by"),
                 QStringLiteral("ALTER TABLE knowledge_points DROP COLUMN reviewed_at"),
                 QStringLiteral("ALTER TABLE knowledge_sources DROP COLUMN origin_type"),
                 QStringLiteral("ALTER TABLE knowledge_points DROP COLUMN content_origin"),
                 // 把库进一步降级到 v22 之前：移除 v23 新增的表与列，
                 // 否则 open() 触发 v23 迁移时会因列已存在而失败（E12-B 遗漏的收尾）。
                 QStringLiteral("DROP TABLE lesson_sections"),
                 QStringLiteral("DROP TABLE lesson_knowledge_mapping"),
                 QStringLiteral("DROP TABLE curriculum_lessons"),
                 QStringLiteral("DROP TABLE curriculum_modules"),
                 QStringLiteral("DROP TABLE curriculum_generation_jobs"),
                 QStringLiteral("ALTER TABLE knowledge_points DROP COLUMN curriculum_version"),
                 QStringLiteral("ALTER TABLE daily_tasks DROP COLUMN lesson_id"),
                 // v29（E12-R-E）：降级时需移除新增列，否则重跑迁移会 duplicate column。
                 QStringLiteral("ALTER TABLE lesson_progress DROP COLUMN completed_sections_json"),
                 QStringLiteral("ALTER TABLE discovery_queries DROP COLUMN normalized_query"),
                 QStringLiteral("ALTER TABLE discovery_queries DROP COLUMN plan_reason"),
                 QStringLiteral("ALTER TABLE discovery_queries DROP COLUMN source_type"),
                 QStringLiteral("ALTER TABLE discovery_queries DROP COLUMN is_planned"),
                 QStringLiteral("DROP TABLE coverage_assessments"),
                 QStringLiteral("PRAGMA user_version = 4")})
        {
            QVERIFY2(q.exec(statement), qPrintable(statement));
        }
    }

    infra::Database upgraded;
    const domain::AppError err = upgraded.open(path);
    QVERIFY2(err.isOk(), qPrintable(err.message()));
    QCOMPARE(upgraded.schemaVersion(), 29);

    QSqlQuery q(upgraded.connection());
    // 旧数据必须完整保留
    QVERIFY(q.exec(QStringLiteral(
        "SELECT name,score,confidence FROM knowledge_points WHERE id=1")));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toString(), QStringLiteral("旧知识点"));
    QCOMPARE(q.value(1).toDouble(), 0.5);
    QCOMPARE(q.value(2).toDouble(), 0.4);

    QVERIFY(q.exec(QStringLiteral(
        "SELECT start_date,end_date,daily_minutes FROM study_plans WHERE id=1")));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toString(), QStringLiteral("2026-12-15"));
    QCOMPARE(q.value(1).toString(), QStringLiteral("2026-12-19"));
    QCOMPARE(q.value(2).toInt(), 45);

    // 新列必须存在且带默认值
    QVERIFY(q.exec(QStringLiteral(
        "SELECT allowed_weekdays,allow_weekend,max_new_per_day FROM study_plans WHERE id=1")));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toString(), QStringLiteral("1,2,3,4,5"));
    QCOMPARE(q.value(1).toInt(), 0);
    QCOMPARE(q.value(2).toInt(), 0);

    QVERIFY(q.exec(QStringLiteral(
        "SELECT reviewed_at,reviewed_by FROM knowledge_points WHERE id=1")));
    QVERIFY(q.next());
    QVERIFY(q.value(0).toString().isEmpty());
    QVERIFY(q.value(1).toString().isEmpty());

    // C02：v17 新列必须存在且带默认值（没有章节信息就是没有，不编造）。
    QStringList segmentColumns;
    QSqlQuery seg(upgraded.connection());
    QVERIFY(seg.exec(QStringLiteral("SELECT name FROM pragma_table_info('resource_segments')")));
    while (seg.next())
        segmentColumns.append(seg.value(0).toString());
    QVERIFY2(segmentColumns.contains(QStringLiteral("heading_level")), "heading_level");
    QVERIFY2(segmentColumns.contains(QStringLiteral("section_path")), "section_path");

    // C04：v18 学习路径表与索引必须存在。
    QVERIFY(seg.exec(QStringLiteral(
        "SELECT count(*) FROM sqlite_master WHERE type='table' AND name='learning_paths'")));
    QVERIFY(seg.next());
    QCOMPARE(seg.value(0).toInt(), 1);
    QVERIFY(seg.exec(QStringLiteral(
        "SELECT count(*) FROM sqlite_master WHERE type='index' AND name='idx_path_subject'")));
    QVERIFY(seg.next());
    QCOMPARE(seg.value(0).toInt(), 1);

    // C05：v19 限时考试表与索引必须存在。
    QVERIFY(seg.exec(QStringLiteral(
        "SELECT count(*) FROM sqlite_master WHERE type='table' AND name='exams'")));
    QVERIFY(seg.next());
    QCOMPARE(seg.value(0).toInt(), 1);
    QVERIFY(seg.exec(QStringLiteral(
        "SELECT count(*) FROM sqlite_master WHERE type='index' AND name='idx_exam_subject'")));
    QVERIFY(seg.next());
    QCOMPARE(seg.value(0).toInt(), 1);

    // E11-A：v20 发现基础设施表与索引必须存在。
    QVERIFY(seg.exec(QStringLiteral(
        "SELECT count(*) FROM sqlite_master WHERE type='table' "
        "AND name IN ('discovery_tasks','discovery_nodes','discovery_queries',"
        "'discovery_results','discovery_runs')")));
    QVERIFY(seg.next());
    QCOMPARE(seg.value(0).toInt(), 5);
    QVERIFY(seg.exec(QStringLiteral(
        "SELECT count(*) FROM sqlite_master WHERE type='index' AND name='idx_dtask_status'")));
    QVERIFY(seg.next());
    QCOMPARE(seg.value(0).toInt(), 1);
}

void TestDatabase::queryFailureIsNotReportedAsNotFound()
{
    // FIX-04 F-22：查询**执行失败**必须返回 DatabaseError；只有「执行成功但无行」
    // 才是 NotFound。旧实现把两者合并成 `!exec() || !next()` → NotFound，
    // 数据库故障会被伪装成「这条记录不存在」。
    infra::Database db;
    QVERIFY(db.open(dbPath()).isOk());
    infra::PlanRepository plans(db);

    domain::StudyPlan plan;
    QCOMPARE(plans.findPlan(424242, &plan).code(), domain::ErrorCode::NotFound);

    QSqlQuery drop(db.connection());
    QVERIFY2(drop.exec(QStringLiteral("DROP TABLE study_plans")), "fixture must drop table");
    QCOMPARE(plans.findPlan(424242, &plan).code(), domain::ErrorCode::DatabaseError);
}

void TestDatabase::foreignKeysPragmaIsVerifiedOnOpen()
{
    // FIX-04 F-23：PRAGMA 执行结果必须检查，open 之后要回读确认为 1。
    infra::Database db;
    QVERIFY(db.open(dbPath()).isOk());
    QSqlQuery q(db.connection());
    QVERIFY(q.exec(QStringLiteral("PRAGMA foreign_keys")));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 1);

    // 外键真的生效：引用不存在的主题必须失败。
    QSqlQuery bad(db.connection());
    bad.prepare(QStringLiteral(
        "INSERT INTO resources "
        "(subject_id,title,url,source_name,author,published_at,fetched_at,content,"
        "content_hash,language,status,error_message,created_at,updated_at) "
        "VALUES (999999,'t','u','','','','','c','h','zh','raw','','','')"));
    QVERIFY2(!bad.exec(), "foreign key must reject orphan resource row");
}

void TestDatabase::upsertCandidateIsAtomicWithEvidence()
{
    // FIX-04 F-24：知识点与其证据必须同一事务；证据写失败时知识点不得落库，
    // 否则会出现「零证据候选」（来源不可追溯，违反 A07 验收）。
    infra::Database db;
    QVERIFY(db.open(dbPath()).isOk());
    infra::SubjectRepository subjects(db);
    qint64 subjectId = 0;
    QVERIFY(subjects.create(QStringLiteral("atomic-subject"), QString(), QString(), &subjectId)
                .isOk());

    infra::KnowledgeRepository repo(db);
    domain::KnowledgeCandidate candidate;
    candidate.name = QStringLiteral("零证据候选");
    candidate.summary = QStringLiteral("summary");
    candidate.algorithm = QStringLiteral("fixture");
    candidate.algorithmVersion = QStringLiteral("v1");

    domain::CandidateEvidence evidence;
    evidence.resourceId = 987654; // 不存在的资料 → 外键违例
    evidence.evidenceText = QStringLiteral("证据文本");
    candidate.evidence.append(evidence);

    qint64 id = -1;
    const domain::AppError err = repo.upsertCandidate(subjectId, candidate, nullptr, &id);
    QCOMPARE(err.code(), domain::ErrorCode::DatabaseError);

    QSqlQuery q(db.connection());
    q.prepare(QStringLiteral(
        "SELECT COUNT(*) FROM knowledge_points WHERE subject_id=:s AND name=:n"));
    q.bindValue(QStringLiteral(":s"), subjectId);
    q.bindValue(QStringLiteral(":n"), candidate.name);
    QVERIFY(q.exec());
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 0); // 事务回滚，知识点未落库
}

void TestDatabase::foreignThreadConnectionIsNotTouchedOnClose()
{
    // FIX-05 F-45：旧实现 releaseAllThreadConnections() 会遍历**所有** -t 连接并
    // isOpen()/close()，等于从主线程操作工作线程的 QSqlDatabase——Qt 会报
    // "requested database does not belong to the calling thread"，并发时还可能
    // 拿到失效句柄。现在只有归属线程能回收，主线程的 close() 必须跳过别人的连接。
    infra::Database db;
    QVERIFY(db.open(dbPath()).isOk());

    QString workerName;
    std::promise<void> workerReady;
    std::promise<void> mainReleased;
    bool workerQueryOkAfterRelease = false;
    bool workerNameStillRegistered = false;

    std::thread worker([&] {
        const QSqlDatabase conn = db.acquireForCurrentThread();
        workerName = conn.connectionName();
        {
            QSqlQuery q(conn);
            QVERIFY(q.exec(QStringLiteral("SELECT 1")));
        }
        workerReady.set_value();
        mainReleased.get_future().wait();

        // 主线程 releaseAllThreadConnections() 之后，本线程的连接必须仍然可用
        QSqlQuery q(conn);
        workerQueryOkAfterRelease = q.exec(QStringLiteral("SELECT 1")) && q.next();
        workerNameStillRegistered = QSqlDatabase::contains(workerName);
        db.releaseThreadConnection(); // 归属线程自己回收
    });

    workerReady.get_future().wait();
    QVERIFY(!workerName.isEmpty());
    QStringList names = db.threadConnectionNames();
    QVERIFY2(names.contains(workerName), "worker connection must be registered");

    // close() 内部先调 releaseAllThreadConnections()：不得触碰 worker 的连接。
    db.close();

    mainReleased.set_value();
    worker.join();

    QVERIFY2(workerQueryOkAfterRelease,
             "closing from another thread must not break the owner's connection");
    QVERIFY2(workerNameStillRegistered,
             "worker connection must still be registered after a foreign close()");
    // 归属线程回收后彻底消失（主线程 release 早先调用过，也不应留下残条目）
    QVERIFY2(!QSqlDatabase::contains(workerName),
             "owner thread release must remove the connection");
    QVERIFY(!db.threadConnectionNames().contains(workerName));
}

QTEST_MAIN(TestDatabase)
#include "test_database.moc"
