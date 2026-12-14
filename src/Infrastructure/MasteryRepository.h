#pragma once

#include <QList>

#include "Domain/AppError.h"
#include "Domain/Mastery.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace infra
{

/**
 * @brief B07 掌握度证据聚合与结果仓储。
 *
 * 证据查询固定为 4 条 SQL（知识点 / 答题 / 复习 / 学习记录），
 * 在内存里按 knowledgeId 聚合，避免每个知识点 3 次查询的 N+1。
 */
class MasteryRepository
{
public:
    explicit MasteryRepository(Database &db);

    AppError listEvidence(qint64 subjectId, QList<domain::MasteryEvidence> *out);

    AppError upsert(const domain::MasteryScore &score);
    AppError listBySubject(qint64 subjectId, QList<domain::MasteryScore> *out);
    AppError find(qint64 knowledgeId, domain::MasteryScore *out, bool *found);

private:
    Database &m_db;
};

} // namespace infra
} // namespace kf
