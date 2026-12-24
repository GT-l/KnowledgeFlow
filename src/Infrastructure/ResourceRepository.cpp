#include "ResourceRepository.h"

#include <QCryptographicHash>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace kf
{
namespace infra
{

namespace
{

AppError sqlError(const QString &stage, const QSqlError &error)
{
    return AppError(ErrorCode::DatabaseError,
                    QStringLiteral("%1 failed: %2").arg(stage, error.text()));
}

// Qt 6 会把空的 QString 绑定成 SQL NULL；schema 中这些列是 NOT NULL DEFAULT ''，
// 必须显式绑定非 null 的空串，不能让空内容变成约束失败。
QVariant nonNullText(const QString &text)
{
    return QVariant(text.isEmpty() ? QStringLiteral("") : text);
}

} // namespace

ResourceRepository::ResourceRepository(Database &db)
    : m_db(db)
{
}

QString ResourceRepository::hashContent(const QString &content)
{
    return QString::fromLatin1(
        QCryptographicHash::hash(content.toUtf8(), QCryptographicHash::Sha256).toHex());
}

AppError ResourceRepository::insert(const domain::ResourceRecord &record, qint64 *outId)
{
    if (outId)
        *outId = 0;

    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for acquisition"));
    }

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "INSERT INTO resources "
            "(subject_id,title,url,source_name,author,published_at,fetched_at,content,"
            "content_hash,language,status,error_message,created_at,updated_at) "
            "VALUES (:subject_id,:title,:url,:source_name,:author,:published_at,:fetched_at,"
            ":content,:content_hash,:language,:status,:error_message,:created_at,:updated_at)")))
    {
        return sqlError(QStringLiteral("prepare insert resource"), q.lastError());
    }

    q.bindValue(QStringLiteral(":subject_id"), record.subjectId);
    q.bindValue(QStringLiteral(":title"), nonNullText(record.title));
    q.bindValue(QStringLiteral(":url"), nonNullText(record.url));
    q.bindValue(QStringLiteral(":source_name"), nonNullText(record.sourceName));
    q.bindValue(QStringLiteral(":author"), nonNullText(record.author));
    q.bindValue(QStringLiteral(":published_at"),
                record.publishedAt.isEmpty() ? QVariant() : QVariant(record.publishedAt));
    q.bindValue(QStringLiteral(":fetched_at"), nonNullText(record.fetchedAt));
    q.bindValue(QStringLiteral(":content"), nonNullText(record.content));
    q.bindValue(QStringLiteral(":content_hash"), nonNullText(record.contentHash));
    q.bindValue(QStringLiteral(":language"), nonNullText(record.language));
    q.bindValue(QStringLiteral(":status"), nonNullText(record.status));
    q.bindValue(QStringLiteral(":error_message"), nonNullText(record.errorMessage));
    q.bindValue(QStringLiteral(":created_at"), nonNullText(record.fetchedAt));
    q.bindValue(QStringLiteral(":updated_at"), nonNullText(record.fetchedAt));

    if (!q.exec())
        return sqlError(QStringLiteral("insert resource"), q.lastError());
    if (outId)
        *outId = q.lastInsertId().toLongLong();
    return AppError::ok();
}

domain::ResourceRecord ResourceRepository::fromQuery(const QSqlQuery &q)
{
    domain::ResourceRecord r;
    r.id = q.value(QStringLiteral("id")).toLongLong();
    r.subjectId = q.value(QStringLiteral("subject_id")).toLongLong();
    r.title = q.value(QStringLiteral("title")).toString();
    r.url = q.value(QStringLiteral("url")).toString();
    r.sourceName = q.value(QStringLiteral("source_name")).toString();
    r.author = q.value(QStringLiteral("author")).toString();
    r.publishedAt = q.value(QStringLiteral("published_at")).toString();
    r.fetchedAt = q.value(QStringLiteral("fetched_at")).toString();
    r.content = q.value(QStringLiteral("content")).toString();
    r.contentHash = q.value(QStringLiteral("content_hash")).toString();
    r.language = q.value(QStringLiteral("language")).toString();
    r.status = q.value(QStringLiteral("status")).toString();
    r.errorMessage = q.value(QStringLiteral("error_message")).toString();
    return r;
}

AppError ResourceRepository::insertDedup(const QSqlDatabase &db,
                                         const domain::ResourceRecord &record, qint64 *outId)
{
    if (outId)
        *outId = 0;
    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "INSERT INTO resources "
            "(subject_id,title,url,source_name,author,published_at,fetched_at,content,"
            "content_hash,language,status,error_message,created_at,updated_at) "
            "VALUES (:subject_id,:title,:url,:source_name,:author,:published_at,:fetched_at,"
            ":content,:content_hash,:language,:status,:error_message,:created_at,:updated_at)")))
        return sqlError(QStringLiteral("prepare insert resource (dedup)"), q.lastError());

    q.bindValue(QStringLiteral(":subject_id"), record.subjectId);
    q.bindValue(QStringLiteral(":title"), nonNullText(record.title));
    q.bindValue(QStringLiteral(":url"), nonNullText(record.url));
    q.bindValue(QStringLiteral(":source_name"), nonNullText(record.sourceName));
    q.bindValue(QStringLiteral(":author"), nonNullText(record.author));
    q.bindValue(QStringLiteral(":published_at"),
                record.publishedAt.isEmpty() ? QVariant() : QVariant(record.publishedAt));
    q.bindValue(QStringLiteral(":fetched_at"), nonNullText(record.fetchedAt));
    q.bindValue(QStringLiteral(":content"), nonNullText(record.content));
    q.bindValue(QStringLiteral(":content_hash"), nonNullText(record.contentHash));
    q.bindValue(QStringLiteral(":language"), nonNullText(record.language));
    q.bindValue(QStringLiteral(":status"), nonNullText(record.status));
    q.bindValue(QStringLiteral(":error_message"), nonNullText(record.errorMessage));
    q.bindValue(QStringLiteral(":created_at"), nonNullText(record.fetchedAt));
    q.bindValue(QStringLiteral(":updated_at"), nonNullText(record.fetchedAt));

    if (!q.exec())
    {
        // FIX-03 F-19：唯一索引（subject_id,url）/（subject_id,content_hash）冲突统一映射
        // 为 AlreadyExists，替代「先查后插」的竞态判断。SQLite 约束码：19 / 2067。
        const QString code = q.lastError().nativeErrorCode();
        if (code == QLatin1String("19") || code == QLatin1String("2067"))
        {
            return AppError(ErrorCode::AlreadyExists,
                            QStringLiteral("resource url or content hash already collected"));
        }
        return sqlError(QStringLiteral("insert resource (dedup)"), q.lastError());
    }
    if (outId)
        *outId = q.lastInsertId().toLongLong();
    return AppError::ok();
}

AppError ResourceRepository::save(const domain::ResourceRecord &record, qint64 *outId)
{
    if (record.subjectId <= 0 || record.url.isEmpty())
    {
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("resource requires subjectId and url"));
    }
    if (record.status != QStringLiteral("raw"))
    {
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("save() only accepts status=raw"));
    }
    if (record.content.isEmpty())
    {
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("empty content cannot be saved as a successful resource"));
    }

    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for acquisition"));
    }

    // FIX-03 F-19：查 + 插入放进同一事务；最终去重交给数据库唯一索引，
    // 冲突映射 AlreadyExists。BEGIN 失败原因入错误链（F-11）。
    DbTransaction tx(db);
    if (!tx.isActive())
        return sqlError(QStringLiteral("BEGIN save resource"),
                        QSqlError(tx.errorText()));

    domain::ResourceRecord toInsert = record;
    if (toInsert.contentHash.isEmpty())
        toInsert.contentHash = hashContent(toInsert.content);

    const AppError insertErr = insertDedup(db, toInsert, outId);
    if (!insertErr.isOk())
        return insertErr; // 析构回滚
    if (!tx.commit())
        return sqlError(QStringLiteral("commit save resource"), QSqlError(tx.errorText()));
    return AppError::ok();
}

AppError ResourceRepository::saveFailure(const domain::ResourceRecord &record, qint64 *outId)
{
    if (record.subjectId <= 0 || record.url.isEmpty() || record.errorMessage.isEmpty())
    {
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("failed resource requires subjectId, url and reason"));
    }
    domain::ResourceRecord failed = record;
    failed.status = QStringLiteral("failed");
    failed.content.clear();
    failed.contentHash.clear();
    return insert(failed, outId);
}

AppError ResourceRepository::findByUrl(qint64 subjectId, const QString &url,
                                       domain::ResourceRecord *out)
{
    if (out)
        *out = domain::ResourceRecord();
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for acquisition"));
    }

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral("SELECT * FROM resources WHERE subject_id=:s AND url=:u LIMIT 1")))
        return sqlError(QStringLiteral("prepare find resource"), q.lastError());
    q.bindValue(QStringLiteral(":s"), subjectId);
    q.bindValue(QStringLiteral(":u"), url);
    if (!q.exec())
        return sqlError(QStringLiteral("find resource"), q.lastError());
    if (q.next() && out)
        *out = fromQuery(q);
    return AppError::ok();
}

AppError ResourceRepository::existsByHash(qint64 subjectId, const QString &hash, bool *out)
{
    if (out)
        *out = false;
    if (hash.isEmpty())
        return AppError::ok();

    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for acquisition"));
    }

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "SELECT 1 FROM resources WHERE subject_id=:s AND content_hash=:h LIMIT 1")))
        return sqlError(QStringLiteral("prepare hash lookup"), q.lastError());
    q.bindValue(QStringLiteral(":s"), subjectId);
    q.bindValue(QStringLiteral(":h"), hash);
    if (!q.exec())
        return sqlError(QStringLiteral("hash lookup"), q.lastError());
    if (out)
        *out = q.next();
    return AppError::ok();
}

AppError ResourceRepository::findById(qint64 id, domain::ResourceRecord *out)
{
    if (out)
        *out = domain::ResourceRecord();
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for parsing"));
    }

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral("SELECT * FROM resources WHERE id=:id LIMIT 1")))
        return sqlError(QStringLiteral("prepare find resource by id"), q.lastError());
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("find resource by id"), q.lastError());
    if (q.next() && out)
        *out = fromQuery(q);
    return AppError::ok();
}

AppError ResourceRepository::listByStatus(qint64 subjectId, const QString &status,
                                          QList<domain::ResourceRecord> *out)
{
    if (out)
        out->clear();
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for parsing"));
    }

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "SELECT * FROM resources WHERE subject_id=:s AND status=:st ORDER BY id")))
        return sqlError(QStringLiteral("prepare list resources by status"), q.lastError());
    q.bindValue(QStringLiteral(":s"), subjectId);
    q.bindValue(QStringLiteral(":st"), status);
    if (!q.exec())
        return sqlError(QStringLiteral("list resources by status"), q.lastError());
    while (q.next())
    {
        if (out)
            out->append(fromQuery(q));
    }
    return AppError::ok();
}

AppError ResourceRepository::existsByHashExcluding(qint64 subjectId, const QString &hash,
                                                   qint64 excludeResourceId, bool *out)
{
    if (out)
        *out = false;
    if (hash.isEmpty())
        return AppError::ok();

    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for parsing"));
    }

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "SELECT 1 FROM resources WHERE subject_id=:s AND content_hash=:h "
            "AND id<>:e LIMIT 1")))
        return sqlError(QStringLiteral("prepare hash lookup excluding self"), q.lastError());
    q.bindValue(QStringLiteral(":s"), subjectId);
    q.bindValue(QStringLiteral(":h"), hash);
    q.bindValue(QStringLiteral(":e"), excludeResourceId);
    if (!q.exec())
        return sqlError(QStringLiteral("hash lookup excluding self"), q.lastError());
    if (out)
        *out = q.next();
    return AppError::ok();
}

AppError ResourceRepository::updateStatus(qint64 id, const QString &status,
                                          const QString &errorMessage)
{
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for parsing"));
    }

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "UPDATE resources SET status=:st, error_message=:e, updated_at=:ts WHERE id=:id")))
        return sqlError(QStringLiteral("prepare update resource status"), q.lastError());
    q.bindValue(QStringLiteral(":st"), status);
    q.bindValue(QStringLiteral(":e"), nonNullText(errorMessage));
    q.bindValue(QStringLiteral(":ts"), Database::nowIsoUtc());
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("update resource status"), q.lastError());
    return AppError::ok();
}

AppError ResourceRepository::replaceSegments(qint64 resourceId,
                                             const QList<domain::DocumentSegment> &segments)
{
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for parsing"));
    }

    DbTransaction tx(db);
    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral("DELETE FROM resource_segments WHERE resource_id=:r")))
        return sqlError(QStringLiteral("prepare delete segments"), q.lastError());
    q.bindValue(QStringLiteral(":r"), resourceId);
    if (!q.exec())
        return sqlError(QStringLiteral("delete segments"), q.lastError());

    for (const domain::DocumentSegment &segment : segments)
    {
        if (!q.prepare(QStringLiteral(
                "INSERT INTO resource_segments "
                "(resource_id,segment_index,heading,content,start_offset,end_offset,"
                "page_number,heading_level,section_path) "
                "VALUES (:r,:i,:h,:c,:s,:e,:p,:hl,:sp)")))
            return sqlError(QStringLiteral("prepare insert segment"), q.lastError());
        q.bindValue(QStringLiteral(":r"), resourceId);
        q.bindValue(QStringLiteral(":i"), segment.index);
        q.bindValue(QStringLiteral(":h"), nonNullText(segment.heading));
        q.bindValue(QStringLiteral(":c"), nonNullText(segment.text));
        q.bindValue(QStringLiteral(":s"), segment.startOffset);
        q.bindValue(QStringLiteral(":e"), segment.endOffset);
        // 页码：无页码概念的格式（TXT/Markdown/HTML）写 NULL，不写 0 冒充第 0 页。
        q.bindValue(QStringLiteral(":p"),
                    segment.pageNo > 0 ? QVariant(segment.pageNo) : QVariant());
        q.bindValue(QStringLiteral(":hl"), segment.headingLevel);
        q.bindValue(QStringLiteral(":sp"), nonNullText(segment.sectionPath));
        if (!q.exec())
            return sqlError(QStringLiteral("insert segment"), q.lastError());
    }

    if (!tx.commit())
        return sqlError(QStringLiteral("commit segments"), QSqlError());
    return AppError::ok();
}

AppError ResourceRepository::applyCleaned(qint64 id, const QString &title,
                                          const QString &language, const QString &contentHash,
                                          const QList<domain::DocumentSegment> &segments)
{
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for parsing"));
    }

    DbTransaction tx(db);
    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "UPDATE resources SET title=:t, language=:l, content_hash=:h, "
            "status='cleaned', error_message='', updated_at=:ts WHERE id=:id")))
        return sqlError(QStringLiteral("prepare apply cleaned"), q.lastError());
    q.bindValue(QStringLiteral(":t"), nonNullText(title));
    q.bindValue(QStringLiteral(":l"), nonNullText(language));
    q.bindValue(QStringLiteral(":h"), nonNullText(contentHash));
    q.bindValue(QStringLiteral(":ts"), Database::nowIsoUtc());
    q.bindValue(QStringLiteral(":id"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("apply cleaned header"), q.lastError());

    if (!q.prepare(QStringLiteral("DELETE FROM resource_segments WHERE resource_id=:r")))
        return sqlError(QStringLiteral("prepare replace segments"), q.lastError());
    q.bindValue(QStringLiteral(":r"), id);
    if (!q.exec())
        return sqlError(QStringLiteral("replace segments delete"), q.lastError());

    for (const domain::DocumentSegment &segment : segments)
    {
        if (!q.prepare(QStringLiteral(
                "INSERT INTO resource_segments "
                "(resource_id,segment_index,heading,content,start_offset,end_offset,"
                "page_number,heading_level,section_path) "
                "VALUES (:r,:i,:h,:c,:s,:e,:p,:hl,:sp)")))
            return sqlError(QStringLiteral("prepare insert segment"), q.lastError());
        q.bindValue(QStringLiteral(":r"), id);
        q.bindValue(QStringLiteral(":i"), segment.index);
        q.bindValue(QStringLiteral(":h"), nonNullText(segment.heading));
        q.bindValue(QStringLiteral(":c"), nonNullText(segment.text));
        q.bindValue(QStringLiteral(":s"), segment.startOffset);
        q.bindValue(QStringLiteral(":e"), segment.endOffset);
        // 页码：无页码概念的格式（TXT/Markdown/HTML）写 NULL，不写 0 冒充第 0 页。
        q.bindValue(QStringLiteral(":p"),
                    segment.pageNo > 0 ? QVariant(segment.pageNo) : QVariant());
        q.bindValue(QStringLiteral(":hl"), segment.headingLevel);
        q.bindValue(QStringLiteral(":sp"), nonNullText(segment.sectionPath));
        if (!q.exec())
            return sqlError(QStringLiteral("insert segment"), q.lastError());
    }

    if (!tx.commit())
        return sqlError(QStringLiteral("commit cleaned document"), QSqlError());
    return AppError::ok();
}

AppError ResourceRepository::listCleanedSegmentsBySubject(
    qint64 subjectId, QHash<qint64, QList<domain::StoredSegment>> *out, bool includeBuiltIn)
{
    // FIX-05 F-32：单条 JOIN 查询替代「每篇资料一次 listSegments」。
    if (out)
        out->clear();
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for parsing"));
    }

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "SELECT s.id,s.resource_id,s.segment_index,s.heading,s.content,"
            "s.start_offset,s.end_offset,s.page_number,s.heading_level,s.section_path "
            "FROM resource_segments s JOIN resources r ON s.resource_id = r.id "
            "WHERE r.subject_id=:s AND r.status='cleaned' "
            "AND (:builtin OR r.url NOT LIKE 'qrc:/courses/%') "
            "ORDER BY s.resource_id, s.segment_index, s.id")))
    {
        return sqlError(QStringLiteral("prepare list subject segments"), q.lastError());
    }
    q.bindValue(QStringLiteral(":s"), subjectId);
    q.bindValue(QStringLiteral(":builtin"), includeBuiltIn ? 1 : 0);
    if (!q.exec())
        return sqlError(QStringLiteral("list subject segments"), q.lastError());

    while (q.next())
    {
        if (!out)
            continue;
        domain::StoredSegment segment;
        segment.id = q.value(QStringLiteral("id")).toLongLong();
        segment.resourceId = q.value(QStringLiteral("resource_id")).toLongLong();
        segment.index = q.value(QStringLiteral("segment_index")).toInt();
        segment.heading = q.value(QStringLiteral("heading")).toString();
        segment.text = q.value(QStringLiteral("content")).toString();
        segment.startOffset = q.value(QStringLiteral("start_offset")).toInt();
        segment.endOffset = q.value(QStringLiteral("end_offset")).toInt();
        segment.pageNo = q.value(QStringLiteral("page_number")).toInt();
        segment.headingLevel = q.value(QStringLiteral("heading_level")).toInt();
        segment.sectionPath = q.value(QStringLiteral("section_path")).toString();
        (*out)[segment.resourceId].append(segment);
    }
    return AppError::ok();
}

AppError ResourceRepository::listSegments(qint64 resourceId,
                                          QList<domain::StoredSegment> *out)
{
    if (out)
        out->clear();
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for parsing"));
    }

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "SELECT id,resource_id,segment_index,heading,content,start_offset,end_offset,"
            "page_number,heading_level,section_path "
            "FROM resource_segments WHERE resource_id=:r ORDER BY segment_index,id")))
        return sqlError(QStringLiteral("prepare list segments"), q.lastError());
    q.bindValue(QStringLiteral(":r"), resourceId);
    if (!q.exec())
        return sqlError(QStringLiteral("list segments"), q.lastError());
    while (q.next())
    {
        if (!out)
            continue;
        domain::StoredSegment segment;
        segment.id = q.value(QStringLiteral("id")).toLongLong();
        segment.resourceId = q.value(QStringLiteral("resource_id")).toLongLong();
        segment.index = q.value(QStringLiteral("segment_index")).toInt();
        segment.heading = q.value(QStringLiteral("heading")).toString();
        segment.text = q.value(QStringLiteral("content")).toString();
        segment.startOffset = q.value(QStringLiteral("start_offset")).toInt();
        segment.endOffset = q.value(QStringLiteral("end_offset")).toInt();
        segment.pageNo = q.value(QStringLiteral("page_number")).toInt();
        segment.headingLevel = q.value(QStringLiteral("heading_level")).toInt();
        segment.sectionPath = q.value(QStringLiteral("section_path")).toString();
        out->append(segment);
    }
    return AppError::ok();
}

AppError ResourceRepository::listBySubject(qint64 subjectId, QList<domain::ResourceRecord> *out)
{
    if (out)
        out->clear();
    const QSqlDatabase db = m_db.acquireForCurrentThread();
    if (!db.isValid() || !db.isOpen())
    {
        return AppError(ErrorCode::DatabaseError,
                        QStringLiteral("no thread-local sqlite connection for acquisition"));
    }

    QSqlQuery q(db);
    if (!q.prepare(QStringLiteral(
            "SELECT * FROM resources WHERE subject_id=:s ORDER BY fetched_at DESC, id DESC")))
        return sqlError(QStringLiteral("prepare list resources"), q.lastError());
    q.bindValue(QStringLiteral(":s"), subjectId);
    if (!q.exec())
        return sqlError(QStringLiteral("list resources"), q.lastError());
    while (q.next())
    {
        if (out)
            out->append(fromQuery(q));
    }
    return AppError::ok();
}

} // namespace infra
} // namespace kf
