#pragma once

#include <QList>

#include "Domain/AppError.h"
#include "Domain/Import.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace infra
{

using domain::AppError;
using domain::ErrorCode;

/**
 * @brief C01 导入任务仓储（schema v16 `import_jobs`）。
 *
 * 每次入队一行；状态机流转只改状态与原因字段，历史尝试次数只增不减，
 * 因此「这个文件试过几次、每次为什么失败」都能回看。
 */
class ImportRepository
{
public:
    explicit ImportRepository(Database &db);

    AppError insert(const domain::ImportJob &job, qint64 *outId);
    AppError find(qint64 id, domain::ImportJob *out);
    AppError listBySubject(qint64 subjectId, QList<domain::ImportJob> *out);
    /// 写回可变字段（状态 / 原因 / 产物 / 尝试次数 / 字节数 / 类型）。
    AppError update(const domain::ImportJob &job);
    AppError countBySubject(qint64 subjectId, int *out);

private:
    Database &m_db;
};

} // namespace infra
} // namespace kf
