#pragma once

#include <QList>

#include "Domain/AppError.h"
#include "Domain/LearningPath.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace infra
{

/**
 * @brief C04 学习路径仓储（schema v18 `learning_paths`）。
 *
 * 步骤以 JSON 列随路径一起存：路径是一次性生成的快照，不随知识点改名而漂移，
 * 「生成时是什么样」必须可复查。撤销只改 status，不删行、不改历史。
 */
class LearningPathRepository
{
public:
    explicit LearningPathRepository(Database &db);

    /// 在给定连接上插入路径 + 步骤（供 Service 把校验与写入纳入单事务）。
    AppError insertInTransaction(const QSqlDatabase &connection,
                                 const domain::LearningPath &path, qint64 *outId);
    AppError find(qint64 pathId, domain::LearningPath *out);
    AppError listBySubject(qint64 subjectId, QList<domain::LearningPath> *out);
    AppError revoke(qint64 pathId);
    AppError countBySubject(qint64 subjectId, int *out);

private:
    Database &m_db;
};

} // namespace infra
} // namespace kf
