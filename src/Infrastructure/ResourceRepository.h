#pragma once

#include <QList>
#include <QString>

#include "Domain/AppError.h"
#include "Domain/Acquisition.h"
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
    AppError existsByHash(qint64 subjectId, const QString &hash, bool *out);
    AppError listBySubject(qint64 subjectId, QList<domain::ResourceRecord> *out);

private:
    AppError insert(const domain::ResourceRecord &record, qint64 *outId);
    static domain::ResourceRecord fromQuery(const QSqlQuery &q);

    Database &m_db;
};

} // namespace infra
} // namespace kf
