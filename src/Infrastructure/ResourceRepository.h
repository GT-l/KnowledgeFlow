#pragma once

#include <QList>
#include "Domain/AppError.h"
#include "Domain/Resource.h"

namespace kf
{
namespace infra
{

using domain::AppError;

class Database;

/**
 * @brief resources 表仓储（A05）。重名/去重策略见 docs/decisions/0005 §3：
 * 同一主题下 URL 已存在即跳过；内容哈希只做索引不做唯一约束（同 URL 不同版本合法）。
 */
class ResourceRepository
{
public:
    explicit ResourceRepository(Database &db);

    /// 插入（fetchedAt/contentHash 由调用方提供真实值；createdAt/updatedAt 本层生成）。
    AppError insert(const domain::Resource &resource, qint64 *outId);

    AppError urlExists(qint64 subjectId, const QString &url, bool *out);
    AppError findById(qint64 id, domain::Resource *out);
    AppError listBySubject(qint64 subjectId, QList<domain::Resource> *out);

    /// 采集统计（UI 展示 已找到/已采集/失败）。
    AppError countByStatus(qint64 subjectId, domain::ResourceStatus status, int *out);

private:
    Database &m_db;
};

} // namespace infra
} // namespace kf
