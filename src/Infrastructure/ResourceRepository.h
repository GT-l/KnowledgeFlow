#pragma once

#include <QHash>
#include <QList>
#include <QString>

#include "Domain/AppError.h"
#include "Domain/Acquisition.h"
#include "Domain/Parsing.h"
#include "Infrastructure/Database.h"

class QSqlQuery;

namespace kf
{
namespace infra
{

using domain::AppError;
using domain::ErrorCode;

/**
 * @brief resources / resource_segments 表仓储（A05 采集结果落库）。
 *
 * 约定：
 *  - 所有 SQL 参数绑定；连接通过 Database::acquireForCurrentThread() 取得，
 *    遵守 Qt SQL 线程归属规则（后台采集线程独立连接）。
 *  - URL 去重（同主题精确 URL）与内容哈希去重均返回 AlreadyExists，
 *    由用例层转成「跳过」，不伪造成功采集。
 *  - 采集失败可落 status='failed' + 真实 error_message，内容保持为空。
 */
class ResourceRepository
{
public:
    explicit ResourceRepository(Database &db);

    static QString hashContent(const QString &content);

    AppError save(const domain::ResourceRecord &record, qint64 *outId);
    AppError saveFailure(const domain::ResourceRecord &record, qint64 *outId);

    AppError findByUrl(qint64 subjectId, const QString &url,
                       domain::ResourceRecord *out);
    AppError findById(qint64 id, domain::ResourceRecord *out);
    AppError listByStatus(qint64 subjectId, const QString &status,
                          QList<domain::ResourceRecord> *out);
    AppError existsByHash(qint64 subjectId, const QString &hash, bool *out);
    AppError existsByHashExcluding(qint64 subjectId, const QString &hash,
                                   qint64 excludeResourceId, bool *out);
    AppError listBySubject(qint64 subjectId, QList<domain::ResourceRecord> *out);

    /// A06：状态流转 + 清洗结果落库（同一事务，失败整体回滚）。
    AppError updateStatus(qint64 id, const QString &status, const QString &errorMessage);
    AppError replaceSegments(qint64 resourceId,
                             const QList<domain::DocumentSegment> &segments);

    /// A06：一次性原子提交清洗结果（标题/语言/哈希/状态 + 段落片段）。
    AppError applyCleaned(qint64 id, const QString &title, const QString &language,
                          const QString &contentHash,
                          const QList<domain::DocumentSegment> &segments);

    /// A07：读取某资料的已落库片段（含片段 id，供术语证据回指）。
    AppError listSegments(qint64 resourceId, QList<domain::StoredSegment> *out);
    /// FIX-05 F-32：一次查询取回该主题下 status='cleaned' 资料的全部片段，
    /// 按 resourceId 归组——替代「遍历资料逐条 listSegments」的 N+1 查询。
    AppError listCleanedSegmentsBySubject(
        qint64 subjectId, QHash<qint64, QList<domain::StoredSegment>> *out,
        bool includeBuiltIn = true);

private:
    AppError insert(const domain::ResourceRecord &record, qint64 *outId);
    /// FIX-03 F-19：事务内插入，两类唯一冲突（URL / 非空哈希）都返回 AlreadyExists。
    AppError insertDedup(const QSqlDatabase &db, const domain::ResourceRecord &record,
                         qint64 *outId);
    static domain::ResourceRecord fromQuery(const QSqlQuery &q);

    Database &m_db;
};

} // namespace infra
} // namespace kf
