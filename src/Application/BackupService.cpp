#include "Application/BackupService.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

#include <functional>

namespace kf
{
namespace application
{

namespace
{

QString sqlQuote(const QString &value)
{
    return QStringLiteral("'%1'").arg(QString(value).replace(QLatin1Char('\''),
                                                            QStringLiteral("''")));
}

QString sidecarPath(const QString &backupPath)
{
    return backupPath + QStringLiteral(".kfbak.json");
}

domain::AppError fail(domain::ErrorCode code, const QString &message)
{
    return domain::AppError(code, message);
}

/// 以「只读、独立连接」打开指定库并执行校验回调；用完即关，不污染主库连接。
domain::AppError inspectDatabase(const QString &path,
                                 const std::function<domain::AppError(QSqlDatabase &)> &fn)
{
    const QString name = QStringLiteral("kf-verify-%1")
                             .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    domain::AppError result;
    {
        // 独立作用域：确保 QSqlDatabase 与 lambda 内的 QSqlQuery 全部析构后
        // 再 removeDatabase，否则 Qt 报「connection still in use」运行时告警。
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
        db.setDatabaseName(path);
        if (!db.open())
        {
            result = fail(domain::ErrorCode::DatabaseError,
                          QStringLiteral("无法打开数据库进行校验：%1").arg(db.lastError().text()));
        }
        else
        {
            result = fn(db);
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(name);
    return result;
}

} // namespace

BackupService::BackupService(infra::Database &db) : m_db(db)
{
}

QStringList BackupService::coreTables()
{
    // 只列「用户数据」核心表；sqlite_sequence 等内部表不参与核对。
    return QStringList{QStringLiteral("subjects"),
                       QStringLiteral("resources"),
                       QStringLiteral("resource_segments"),
                       QStringLiteral("knowledge_points"),
                       QStringLiteral("knowledge_sources"),
                       QStringLiteral("study_plans"),
                       QStringLiteral("daily_tasks"),
                       QStringLiteral("questions"),
                       QStringLiteral("question_records"),
                       QStringLiteral("study_records"),
                       QStringLiteral("review_records"),
                       QStringLiteral("import_jobs"),
                       QStringLiteral("learning_paths"),
                       QStringLiteral("exams")};
}

domain::AppError BackupService::writeSidecar(const domain::BackupMeta &meta,
                                             const QString &metaPath)
{
    QJsonObject root;
    root[QStringLiteral("database_path")] = meta.databasePath;
    root[QStringLiteral("file")] = QFileInfo(meta.filePath).fileName();
    root[QStringLiteral("bytes")] = meta.bytes;
    root[QStringLiteral("sha256")] = meta.sha256;
    root[QStringLiteral("kind")] = domain::backupKindToString(meta.kind);
    root[QStringLiteral("created_at")] = meta.createdAt;
    root[QStringLiteral("schema_version")] = meta.schemaVersion;
    QJsonObject rows;
    for (auto it = meta.tableRows.constBegin(); it != meta.tableRows.constEnd(); ++it)
        rows[it.key()] = it.value();
    root[QStringLiteral("table_rows")] = rows;

    QSaveFile file(metaPath);
    if (!file.open(QIODevice::WriteOnly))
        return fail(domain::ErrorCode::FileSystemError,
                    QStringLiteral("无法写备份元数据：%1").arg(file.errorString()));
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!file.commit())
        return fail(domain::ErrorCode::FileSystemError,
                    QStringLiteral("备份元数据提交失败：%1").arg(file.errorString()));
    return domain::AppError::ok();
}

domain::AppError BackupService::readSidecar(const QString &backupPath,
                                            domain::BackupMeta *out)
{
    const QString path = sidecarPath(backupPath);
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return fail(domain::ErrorCode::NotFound,
                    QStringLiteral("备份元数据缺失：%1").arg(path));
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
        return fail(domain::ErrorCode::ParseError,
                    QStringLiteral("备份元数据损坏：%1").arg(parseError.errorString()));
    const QJsonObject root = doc.object();
    domain::BackupMeta meta;
    meta.filePath = backupPath;
    meta.databasePath = root.value(QStringLiteral("database_path")).toString();
    meta.bytes = static_cast<qint64>(root.value(QStringLiteral("bytes")).toDouble());
    meta.sha256 = root.value(QStringLiteral("sha256")).toString();
    meta.kind = root.value(QStringLiteral("kind")).toString() == QStringLiteral("auto")
                    ? domain::BackupKind::Auto
                    : domain::BackupKind::Manual;
    meta.createdAt = root.value(QStringLiteral("created_at")).toString();
    meta.schemaVersion = root.value(QStringLiteral("schema_version")).toInt();
    const QJsonObject rows = root.value(QStringLiteral("table_rows")).toObject();
    for (auto it = rows.constBegin(); it != rows.constEnd(); ++it)
        meta.tableRows.insert(it.key(), it.value().toInt());
    if (out)
        *out = meta;
    return domain::AppError::ok();
}

domain::AppError BackupService::backup(const QString &dirPath, domain::BackupKind kind,
                                       domain::BackupResult *out)
{
    if (dirPath.isEmpty() || !m_db.isOpen())
        return fail(domain::ErrorCode::InvalidArgument,
                    QStringLiteral("backup: directory required and database must be open"));

    QDir dir(dirPath);
    if (!dir.exists() && !dir.mkpath(QStringLiteral(".")))
        return fail(domain::ErrorCode::FileSystemError,
                    QStringLiteral("无法创建备份目录：%1").arg(dirPath));

    const QString stamp = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
    const QString backupPath = dir.filePath(QStringLiteral("knowledgeflow-%1.db").arg(stamp));

    // SQLite 在线一致性快照：VACUUM INTO 的目标不能事先存在。
    QSqlQuery q(m_db.connection());
    const QString sql = QStringLiteral("VACUUM INTO %1").arg(sqlQuote(backupPath));
    if (!q.exec(sql))
        return fail(domain::ErrorCode::DatabaseError,
                    QStringLiteral("备份失败（VACUUM INTO）：%1").arg(q.lastError().text()));

    // 备份后立刻校验：integrity_check + 核心表行数 + SHA-256。
    domain::BackupMeta meta;
    meta.filePath = backupPath;
    meta.databasePath = m_db.connection().databaseName();
    meta.kind = kind;
    meta.createdAt = infra::Database::nowIsoUtc();
    meta.schemaVersion = m_db.schemaVersion();

    QFile file(backupPath);
    if (!file.open(QIODevice::ReadOnly))
        return fail(domain::ErrorCode::FileSystemError,
                    QStringLiteral("备份文件不可读：%1").arg(file.errorString()));
    meta.bytes = file.size();
    // SHA-256：分块读取，避免大库整体入内存。
    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!file.atEnd())
        hash.addData(file.read(64 * 1024));
    meta.sha256 = QString::fromLatin1(hash.result().toHex());
    file.close();

    const domain::AppError inspected = inspectDatabase(backupPath, [&](QSqlDatabase &db) {
        QSqlQuery check(db);
        if (!check.exec(QStringLiteral("PRAGMA integrity_check"))
            || !check.next()
            || check.value(0).toString().compare(QStringLiteral("ok"), Qt::CaseInsensitive) != 0)
            return fail(domain::ErrorCode::DatabaseError,
                        QStringLiteral("备份完整性校验失败：integrity_check 不为 ok"));
        check.finish();
        for (const QString &table : coreTables())
        {
            QSqlQuery count(db);
            if (!count.exec(QStringLiteral("SELECT COUNT(*) FROM %1").arg(table))
                || !count.next())
                return fail(domain::ErrorCode::DatabaseError,
                            QStringLiteral("备份行数校验失败：%1").arg(table));
            meta.tableRows.insert(table, count.value(0).toInt());
            count.finish();
        }
        return domain::AppError::ok();
    });
    if (!inspected.isOk())
    {
        QFile::remove(backupPath); // 校验失败不留「看似成功」的残缺备份
        return inspected;
    }

    const domain::AppError sidecar = writeSidecar(meta, sidecarPath(backupPath));
    if (!sidecar.isOk())
    {
        QFile::remove(backupPath);
        return sidecar;
    }

    if (out)
    {
        out->filePath = backupPath;
        out->metaPath = sidecarPath(backupPath);
        out->bytes = meta.bytes;
        out->sha256 = meta.sha256;
        out->kind = kind;
        out->createdAt = meta.createdAt;
        out->tableRows = meta.tableRows;
        out->summary = QStringLiteral("备份完成并校验通过：%1 字节，%2 张核心表")
                           .arg(meta.bytes)
                           .arg(meta.tableRows.size());
    }
    return domain::AppError::ok();
}

domain::AppError BackupService::verify(const QString &backupPath, domain::BackupMeta *out,
                                       domain::BackupStatus *status)
{
    if (status)
        *status = domain::BackupStatus::Missing;
    QFileInfo info(backupPath);
    if (!info.exists() || !info.isFile())
        return fail(domain::ErrorCode::NotFound,
                    QStringLiteral("备份文件不存在：%1").arg(backupPath));

    domain::BackupMeta meta;
    domain::AppError err = readSidecar(backupPath, &meta);
    if (!err.isOk())
    {
        if (status)
            *status = domain::BackupStatus::Corrupt;
        return err;
    }

    // 重算 SHA-256，与 sidecar 比对（文件内容被改过即损坏）。
    QFile file(backupPath);
    if (!file.open(QIODevice::ReadOnly))
        return fail(domain::ErrorCode::FileSystemError,
                    QStringLiteral("备份文件不可读：%1").arg(file.errorString()));
    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!file.atEnd())
        hash.addData(file.read(64 * 1024));
    const QString actualHash = QString::fromLatin1(hash.result().toHex());
    file.close();
    if (actualHash != meta.sha256 || info.size() != meta.bytes)
    {
        if (status)
            *status = domain::BackupStatus::Corrupt;
        return fail(domain::ErrorCode::ParseError,
                    QStringLiteral("备份校验和不符：文件已被修改或截断"));
    }

    err = inspectDatabase(backupPath, [&](QSqlDatabase &db) {
        QSqlQuery check(db);
        if (!check.exec(QStringLiteral("PRAGMA integrity_check"))
            || !check.next()
            || check.value(0).toString().compare(QStringLiteral("ok"), Qt::CaseInsensitive) != 0)
            return fail(domain::ErrorCode::ParseError,
                        QStringLiteral("备份完整性校验失败"));
        check.finish();
        for (auto it = meta.tableRows.constBegin(); it != meta.tableRows.constEnd(); ++it)
        {
            QSqlQuery count(db);
            if (!count.exec(QStringLiteral("SELECT COUNT(*) FROM %1").arg(it.key()))
                || !count.next() || count.value(0).toInt() != it.value())
                return fail(domain::ErrorCode::ParseError,
                            QStringLiteral("备份表 %1 行数与元数据不符").arg(it.key()));
            count.finish();
        }
        return domain::AppError::ok();
    });
    if (!err.isOk())
    {
        if (status)
            *status = domain::BackupStatus::Corrupt;
        return err;
    }
    if (status)
        *status = domain::BackupStatus::Valid;
    if (out)
        *out = meta;
    return domain::AppError::ok();
}

domain::AppError BackupService::previewRestore(const QString &backupPath,
                                               const QString &targetPath,
                                               domain::RestorePreview *out)
{
    domain::RestorePreview preview;
    preview.backupPath = backupPath;
    preview.targetPath = targetPath;
    domain::BackupMeta meta;
    const domain::AppError err = verify(backupPath, &meta, &preview.status);
    if (out)
    {
        preview.sha256 = meta.sha256;
        preview.createdAt = meta.createdAt;
        preview.schemaVersion = meta.schemaVersion;
        preview.tableRows = meta.tableRows;
        preview.summary = err.isOk()
                              ? QStringLiteral("备份有效，可恢复到 %1（%2 张表）")
                                    .arg(targetPath)
                                    .arg(meta.tableRows.size())
                              : QStringLiteral("备份无效，不可恢复：%1").arg(err.message());
        *out = preview;
    }
    return err; // 校验失败如实返回；preview 只读，不改任何数据
}

domain::AppError BackupService::restore(const QString &backupPath, const QString &targetPath,
                                        domain::RestoreResult *out)
{
    domain::RestorePreview preview;
    const domain::AppError checked = previewRestore(backupPath, targetPath, &preview);
    if (!checked.isOk())
    {
        if (out)
        {
            out->targetPath = targetPath;
            out->status = preview.status;
            out->summary = QStringLiteral("恢复中止：备份校验未通过");
        }
        return checked;
    }

    if (targetPath.isEmpty())
        return fail(domain::ErrorCode::InvalidArgument, QStringLiteral("restore: empty target"));
    QFileInfo targetInfo(targetPath);
    if (targetInfo.exists())
        return fail(domain::ErrorCode::AlreadyExists,
                    QStringLiteral("恢复目标已存在，为防止覆盖真实数据已中止：%1")
                        .arg(targetPath));

    const QString tempPath = targetPath + QStringLiteral(".kfrestore.tmp");
    QFile::remove(tempPath); // 清掉上次失败遗留
    if (!QFile::copy(backupPath, tempPath))
        return fail(domain::ErrorCode::FileSystemError,
                    QStringLiteral("恢复复制失败"));

    // 真实打开恢复库，逐表核对行数（不以文件存在为成功）。
    QHash<QString, int> verified;
    const domain::AppError inspected = inspectDatabase(tempPath, [&](QSqlDatabase &db) {
        QSqlQuery check(db);
        if (!check.exec(QStringLiteral("PRAGMA integrity_check"))
            || !check.next()
            || check.value(0).toString().compare(QStringLiteral("ok"), Qt::CaseInsensitive) != 0)
            return fail(domain::ErrorCode::ParseError,
                        QStringLiteral("恢复库完整性校验失败"));
        check.finish();
        for (auto it = preview.tableRows.constBegin(); it != preview.tableRows.constEnd(); ++it)
        {
            QSqlQuery count(db);
            if (!count.exec(QStringLiteral("SELECT COUNT(*) FROM %1").arg(it.key()))
                || !count.next() || count.value(0).toInt() != it.value())
                return fail(domain::ErrorCode::ParseError,
                            QStringLiteral("恢复库表 %1 行数不符").arg(it.key()));
            verified.insert(it.key(), count.value(0).toInt());
            count.finish();
        }
        return domain::AppError::ok();
    });

    if (!inspected.isOk())
    {
        QFile::remove(tempPath); // 失败回滚：不留半成品
        if (out)
        {
            out->targetPath = targetPath;
            out->status = domain::BackupStatus::Corrupt;
            out->summary = QStringLiteral("恢复失败并已回滚：%1").arg(inspected.message());
        }
        return inspected;
    }

    // 原子落位：临时文件覆盖到最终目标（此时目标不存在，rename 安全）。
    if (!QFile::rename(tempPath, targetPath))
    {
        QFile::remove(tempPath);
        return fail(domain::ErrorCode::FileSystemError,
                    QStringLiteral("恢复落位失败并已回滚"));
    }

    if (out)
    {
        out->targetPath = targetPath;
        out->status = domain::BackupStatus::Valid;
        out->verifiedRows = verified;
        out->dataMatches = true;
        out->summary = QStringLiteral("恢复成功：%1 张表行数与备份一致，已真实打开校验")
                           .arg(verified.size());
    }
    return domain::AppError::ok();
}

} // namespace application
} // namespace kf
