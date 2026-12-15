#pragma once

#include <QList>

#include "Domain/AppError.h"
#include "Domain/LearningPath.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/LearningPathRepository.h"

namespace kf
{
namespace application
{

/**
 * @brief C04 个性化学习路径编排。
 *
 * 口径：
 *  - 目标必须属于本主题（C00 隔离硬约束），跨主题目标一律 InvalidArgument；
 *  - 依赖边复用 B04 的准入结果（confirmed / 高可信规则），pending 不进路径；
 *  - 估时取 B05 有效值（人工覆盖优先），掌握度取 B07（无记录 = 0.5 + uncertain）；
 *  - preview 只算不落库；apply 单事务落一条路径快照；revoke 只标撤销、不改历史；
 *  - 归档主题只读（SubjectGuard）。
 */
class LearningPathService
{
public:
    explicit LearningPathService(infra::Database &db);

    domain::AppError preview(qint64 subjectId, const QList<qint64> &targetIds,
                             const domain::PathOptions &options,
                             domain::PathResult *out,
                             const QString &name = QString(),
                             const QString &goal = QString());

    domain::AppError apply(qint64 subjectId, const QList<qint64> &targetIds,
                           const domain::PathOptions &options,
                           domain::PathResult *out, qint64 *pathId,
                           const QString &name = QString(),
                           const QString &goal = QString());

    /// 撤销（软删除）：只改 status + revoked_at，历史行保留可查。
    domain::AppError revoke(qint64 pathId);

    domain::AppError find(qint64 pathId, domain::LearningPath *out);
    domain::AppError list(qint64 subjectId, QList<domain::LearningPath> *out);

private:
    domain::AppError buildInput(qint64 subjectId, const QList<qint64> &targetIds,
                                domain::PathInput *out, QString *subjectName);

    infra::Database &m_db;
    infra::LearningPathRepository m_paths;
};

} // namespace application
} // namespace kf
