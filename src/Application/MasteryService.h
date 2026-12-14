#pragma once

#include <QDate>
#include <QList>

#include "Domain/AppError.h"
#include "Domain/Mastery.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/MasteryRepository.h"
#include "Infrastructure/SubjectRepository.h"

namespace kf
{
namespace application
{

/**
 * @brief B07 掌握度模型用例编排。
 *
 * 口径：
 *  - 只算已确认未合并知识点；
 *  - 证据来自真实流水（答题/复习/学习记录），不打分不猜测；
 *  - 答题不足 minSamples 一律 uncertain，即使复习了很多次；
 *  - 计算是幂等的：同一证据 + 同一日期 → 同一分数；重算只更新存储行。
 */
class MasteryService
{
public:
    explicit MasteryService(infra::Database &db);

    domain::AppError compute(qint64 subjectId, const QDate &today,
                             const domain::MasteryOptions &options,
                             domain::MasteryResult *out);
    domain::AppError compute(qint64 subjectId, domain::MasteryResult *out);

    domain::AppError list(qint64 subjectId, QList<domain::MasteryScore> *out);
    domain::AppError find(qint64 knowledgeId, domain::MasteryScore *out, bool *found);

    /// 薄弱知识点（已计算、非证据不足、score < 0.55），按分数升序。
    domain::AppError weakPoints(qint64 subjectId, int limit,
                                QList<domain::MasteryScore> *out);

private:
    infra::MasteryRepository m_repo;
    infra::SubjectRepository m_subjects;
};

} // namespace application
} // namespace kf
