#include <QtTest/QtTest>

#include <QDir>
#include <QFile>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <memory>

#include "Application/BackupService.h"
#include "Domain/AppPaths.h"
#include "Domain/Backup.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/DiscoveryRepository.h"
#include "Infrastructure/SubjectRepository.h"

using namespace kf;

/**
 * @brief C07 备份与恢复测试。
 *
 * 验收口径（批次提示词）：
 *  1. 自动/手动备份 + 完整性校验（不以文件存在为成功依据）；
 *  2. 恢复预览只读、失败回滚；
 *  3. 真实恢复演练：打开恢复库核对数据一致。
 */
class TestBackup : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void backupIsVerifiedNotJustFileExists();
    void manualAndAutoKindsRecorded();
    void verifyDetectsTamperedFile();
    void verifyDetectsMissingMeta();
    void previewIsReadOnlyAndHonest();
    void restoreRoundTripMatchesData();
    void restoreRefusesExistingTarget();
    void restoreTamperedBackupIsRejectedAndRolledBack();
    void emptyDatabaseCanBeBackedUp();

    // ---- E11-A：发现基础设施表纳入备份核心表 ----
    void discoveryTablesAreCoveredByBackupRoundTrip();

private:
    QString makeData(); ///< 建一个有真实数据的库，返回路径

    QTemporaryDir m_dir;
};

void TestBackup::initTestCase()
{
    QVERIFY(m_dir.isValid());
    domain::AppPaths::setOverrideRoot(m_dir.path());
}

QString TestBackup::makeData()
{
    static int seq = 0;
    const QString path = m_dir.filePath(QStringLiteral("source-%1.db").arg(++seq));
    infra::Database db(QStringLiteral("kf-backup-src-%1").arg(seq));
    if (!db.open(path).isOk())
        return QString();
    QSqlQuery q(db.connection());
    for (int i = 0; i < 3; ++i)
    {
        q.prepare(QStringLiteral(
            "INSERT INTO subjects (name,keyword,description,status,created_at,updated_at) "
            "VALUES (?, '', '', 'active', ?, ?)"));
        q.addBindValue(QStringLiteral("备份主题%1").arg(i));
        q.addBindValue(infra::Database::nowIsoUtc());
        q.addBindValue(infra::Database::nowIsoUtc());
        if (!q.exec())
            return QString();
    }
    db.close();
    return path;
}

void TestBackup::backupIsVerifiedNotJustFileExists()
{
    const QString source = makeData();
    QVERIFY(!source.isEmpty());
    infra::Database db(QStringLiteral("kf-backup-test-1"));
    QVERIFY(db.open(source).isOk());

    const QString dir = m_dir.filePath(QStringLiteral("backups1"));
    application::BackupService service(db);
    domain::BackupResult result;
    QVERIFY(service.backup(dir, domain::BackupKind::Manual, &result).isOk());
    QVERIFY(QFile::exists(result.filePath));
    QVERIFY(QFile::exists(result.metaPath));
    QVERIFY(result.bytes > 0);
    QVERIFY(!result.sha256.isEmpty());
    QVERIFY(result.tableRows.value(QStringLiteral("subjects")) == 3);
    QVERIFY(result.summary.contains(QStringLiteral("校验通过")));

    domain::BackupMeta meta;
    domain::BackupStatus status = domain::BackupStatus::Missing;
    QVERIFY(service.verify(result.filePath, &meta, &status).isOk());
    QCOMPARE(status, domain::BackupStatus::Valid);
    QCOMPARE(meta.tableRows.value(QStringLiteral("subjects")), 3);
    db.close();
}

void TestBackup::manualAndAutoKindsRecorded()
{
    const QString source = makeData();
    infra::Database db(QStringLiteral("kf-backup-test-2"));
    QVERIFY(db.open(source).isOk());
    application::BackupService service(db);
    const QString dir = m_dir.filePath(QStringLiteral("backups2"));

    domain::BackupResult manual;
    QVERIFY(service.backup(dir, domain::BackupKind::Manual, &manual).isOk());
    domain::BackupResult automatic;
    QVERIFY(service.backup(dir, domain::BackupKind::Auto, &automatic).isOk());
    domain::BackupMeta meta;
    QVERIFY(service.verify(manual.filePath, &meta, nullptr).isOk());
    QCOMPARE(meta.kind, domain::BackupKind::Manual);
    QVERIFY(service.verify(automatic.filePath, &meta, nullptr).isOk());
    QCOMPARE(meta.kind, domain::BackupKind::Auto);
    db.close();
}

void TestBackup::verifyDetectsTamperedFile()
{
    const QString source = makeData();
    infra::Database db(QStringLiteral("kf-backup-test-3"));
    QVERIFY(db.open(source).isOk());
    application::BackupService service(db);
    domain::BackupResult result;
    QVERIFY(service.backup(m_dir.filePath(QStringLiteral("backups3")),
                           domain::BackupKind::Manual, &result).isOk());

    // 篡改备份文件一个字节：校验和必须不符，状态 Corrupt。
    QFile file(result.filePath);
    QVERIFY(file.open(QIODevice::ReadWrite));
    file.seek(100);
    const char oldByte = file.read(1).at(0);
    file.seek(100);
    file.write(QByteArray(1, oldByte == 'A' ? 'B' : 'A'));
    file.close();

    domain::BackupStatus status = domain::BackupStatus::Valid;
    QVERIFY(!service.verify(result.filePath, nullptr, &status).isOk());
    QCOMPARE(status, domain::BackupStatus::Corrupt);
    db.close();
}

void TestBackup::verifyDetectsMissingMeta()
{
    const QString source = makeData();
    infra::Database db(QStringLiteral("kf-backup-test-4"));
    QVERIFY(db.open(source).isOk());
    application::BackupService service(db);
    domain::BackupResult result;
    QVERIFY(service.backup(m_dir.filePath(QStringLiteral("backups4")),
                           domain::BackupKind::Manual, &result).isOk());
    QVERIFY(QFile::remove(result.metaPath));
    domain::BackupStatus status = domain::BackupStatus::Valid;
    QVERIFY(!service.verify(result.filePath, nullptr, &status).isOk());
    QCOMPARE(status, domain::BackupStatus::Corrupt);
    db.close();
}

void TestBackup::previewIsReadOnlyAndHonest()
{
    const QString source = makeData();
    infra::Database db(QStringLiteral("kf-backup-test-5"));
    QVERIFY(db.open(source).isOk());
    application::BackupService service(db);
    domain::BackupResult result;
    QVERIFY(service.backup(m_dir.filePath(QStringLiteral("backups5")),
                           domain::BackupKind::Manual, &result).isOk());

    const QString target = m_dir.filePath(QStringLiteral("preview-target.db"));
    domain::RestorePreview preview;
    QVERIFY(service.previewRestore(result.filePath, target, &preview).isOk());
    QVERIFY(preview.canRestore());
    QCOMPARE(preview.status, domain::BackupStatus::Valid);
    QVERIFY(preview.summary.contains(QStringLiteral("可恢复")));
    QVERIFY(!QFile::exists(target)); // 预览不落任何文件

    // 损坏备份：预览如实报不可恢复。
    QFile::remove(result.metaPath);
    domain::RestorePreview bad;
    QVERIFY(!service.previewRestore(result.filePath, target, &bad).isOk());
    QVERIFY(!bad.canRestore());
    QVERIFY(!QFile::exists(target));
    db.close();
}

void TestBackup::restoreRoundTripMatchesData()
{
    const QString source = makeData();
    infra::Database db(QStringLiteral("kf-backup-test-6"));
    QVERIFY(db.open(source).isOk());
    application::BackupService service(db);
    domain::BackupResult result;
    QVERIFY(service.backup(m_dir.filePath(QStringLiteral("backups6")),
                           domain::BackupKind::Manual, &result).isOk());

    const QString target = m_dir.filePath(QStringLiteral("restored.db"));
    domain::RestoreResult restore;
    QVERIFY(service.restore(result.filePath, target, &restore).isOk());
    QCOMPARE(restore.status, domain::BackupStatus::Valid);
    QVERIFY(restore.dataMatches);
    QVERIFY(QFile::exists(target));

    // 真实打开恢复库，确认主题名与行数一致（不是只看文件存在）。
    infra::Database restored(QStringLiteral("kf-restored-check"));
    QVERIFY(restored.open(target).isOk());
    QCOMPARE(restored.schemaVersion(), infra::Database::latestSchemaVersion());
    QSqlQuery q(restored.connection());
    QVERIFY(q.exec(QStringLiteral("SELECT name FROM subjects ORDER BY id")));
    QStringList names;
    while (q.next())
        names.append(q.value(0).toString());
    QCOMPARE(names.size(), 3);
    QCOMPARE(names.first(), QStringLiteral("备份主题0"));
    q.finish();
    restored.close();
    db.close();
}

void TestBackup::restoreRefusesExistingTarget()
{
    const QString source = makeData();
    infra::Database db(QStringLiteral("kf-backup-test-7"));
    QVERIFY(db.open(source).isOk());
    application::BackupService service(db);
    domain::BackupResult result;
    QVERIFY(service.backup(m_dir.filePath(QStringLiteral("backups7")),
                           domain::BackupKind::Manual, &result).isOk());

    const QString target = m_dir.filePath(QStringLiteral("existing.db"));
    QFile existing(target);
    QVERIFY(existing.open(QIODevice::WriteOnly));
    existing.write("do not overwrite");
    existing.close();
    domain::RestoreResult restore;
    QVERIFY(!service.restore(result.filePath, target, &restore).isOk());
    // 原目标未被覆盖。
    QFile check(target);
    QVERIFY(check.open(QIODevice::ReadOnly));
    QCOMPARE(check.readAll(), QByteArray("do not overwrite"));
    db.close();
}

void TestBackup::restoreTamperedBackupIsRejectedAndRolledBack()
{
    const QString source = makeData();
    infra::Database db(QStringLiteral("kf-backup-test-8"));
    QVERIFY(db.open(source).isOk());
    application::BackupService service(db);
    domain::BackupResult result;
    QVERIFY(service.backup(m_dir.filePath(QStringLiteral("backups8")),
                           domain::BackupKind::Manual, &result).isOk());

    QFile file(result.filePath);
    QVERIFY(file.open(QIODevice::ReadWrite));
    file.seek(100);
    const char oldByte = file.read(1).at(0);
    file.seek(100);
    file.write(QByteArray(1, oldByte == 'A' ? 'B' : 'A'));
    file.close();

    const QString target = m_dir.filePath(QStringLiteral("never-created.db"));
    domain::RestoreResult restore;
    QVERIFY(!service.restore(result.filePath, target, &restore).isOk());
    QVERIFY(!QFile::exists(target)); // 失败回滚，不留半成品
    QVERIFY(!QFile::exists(target + QStringLiteral(".kfrestore.tmp")));
    db.close();
}

void TestBackup::emptyDatabaseCanBeBackedUp()
{
    const QString path = m_dir.filePath(QStringLiteral("empty-source.db"));
    infra::Database db(QStringLiteral("kf-backup-test-9"));
    QVERIFY(db.open(path).isOk());
    application::BackupService service(db);
    domain::BackupResult result;
    QVERIFY(service.backup(m_dir.filePath(QStringLiteral("backups9")),
                           domain::BackupKind::Auto, &result).isOk());
    QVERIFY(result.bytes > 0); // 空库备份仍是真实文件，不是空文件冒充
    domain::BackupMeta meta;
    QVERIFY(service.verify(result.filePath, &meta, nullptr).isOk());
    db.close();
}

void TestBackup::discoveryTablesAreCoveredByBackupRoundTrip()
{
    const QString path = m_dir.filePath(QStringLiteral("discovery-source.db"));
    infra::Database db(QStringLiteral("kf-backup-test-10"));
    QVERIFY(db.open(path).isOk());

    // 核心表清单：5 张发现表 + 覆盖度评估表 + E12-B 的 5 张课程表（14 → 25）。
    const QStringList core = application::BackupService::coreTables();
    for (const char *t : {"discovery_tasks", "discovery_nodes", "discovery_queries",
                          "discovery_results", "discovery_runs",
                          "curriculum_modules", "curriculum_lessons",
                          "lesson_knowledge_mapping", "lesson_sections",
                          "curriculum_generation_jobs"})
    {
        QVERIFY2(core.contains(QString::fromLatin1(t)), t);
    }
    QCOMPARE(core.size(), 30);

    infra::SubjectRepository subjects(db);
    qint64 subjectId = 0;
    QVERIFY(subjects.create(QStringLiteral("发现备份主题"), QString(), QString(), &subjectId).isOk());

    infra::DiscoveryRepository repo(db);
    domain::DiscoveryTaskRecord task;
    task.subjectId = subjectId;
    task.rootTopic = QStringLiteral("C++");
    qint64 taskId = 0;
    QVERIFY(repo.createTask(task, &taskId).isOk());

    domain::DiscoveryNodeRecord node;
    node.taskId = taskId;
    node.subjectId = subjectId;
    node.keyword = QStringLiteral("内存管理");
    node.normalizedKeyword = QStringLiteral("内存管理");
    node.depth = 1;
    node.priority = 1.0;
    qint64 nodeId = 0;
    QVERIFY(repo.addNode(node, &nodeId, nullptr).isOk());

    application::BackupService service(db);
    domain::BackupResult result;
    QVERIFY(service.backup(m_dir.filePath(QStringLiteral("backups10")),
                           domain::BackupKind::Manual, &result).isOk());
    QCOMPARE(result.tableRows.value(QStringLiteral("discovery_tasks")), 1);
    QCOMPARE(result.tableRows.value(QStringLiteral("discovery_nodes")), 1);
    QCOMPARE(result.tableRows.value(QStringLiteral("discovery_runs")), 0);

    domain::BackupMeta meta;
    domain::BackupStatus status = domain::BackupStatus::Missing;
    QVERIFY(service.verify(result.filePath, &meta, &status).isOk());
    QCOMPARE(status, domain::BackupStatus::Valid);
    QCOMPARE(meta.tableRows.value(QStringLiteral("discovery_tasks")), 1);
    QCOMPARE(meta.tableRows.value(QStringLiteral("discovery_nodes")), 1);

    const QString target = m_dir.filePath(QStringLiteral("restored-discovery.db"));
    domain::RestoreResult restore;
    QVERIFY(service.restore(result.filePath, target, &restore).isOk());
    QVERIFY(restore.dataMatches);

    // 真实打开恢复库，读回发现任务与节点。
    infra::Database restored(QStringLiteral("kf-restored-discovery-check"));
    QVERIFY(restored.open(target).isOk());
    infra::DiscoveryRepository restoredRepo(restored);
    domain::DiscoveryTaskRecord loaded;
    QVERIFY(restoredRepo.findTask(taskId, &loaded).isOk());
    QCOMPARE(loaded.rootTopic, QStringLiteral("C++"));
    QList<domain::DiscoveryNodeRecord> nodes;
    QVERIFY(restoredRepo.listNodes(taskId, -1, 0, &nodes).isOk());
    QCOMPARE(nodes.size(), 1);
    QCOMPARE(nodes.first().keyword, QStringLiteral("内存管理"));
    restored.close();
    db.close();
}

QTEST_GUILESS_MAIN(TestBackup)
#include "test_backup.moc"
