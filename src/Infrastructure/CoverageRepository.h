#pragma once

#include <QList>

#include "Domain/Coverage.h"
#include "Infrastructure/Database.h"

namespace kf
{
namespace infra
{

/**
 * @brief E11-G 覆盖度评估落库仓储（schema v22 coverage_assessments）。
 */
class CoverageRepository
{
public:
    explicit CoverageRepository(Database &db);

    /// 新增一条评估记录（taskId<=0 写 NULL），回填自增 id。
    domain::AppError save(const domain::CoverageAssessmentRecord &record, qint64 *outId);

    /// 按 id 查询；不存在 → NotFound。
    domain::AppError find(qint64 id, domain::CoverageAssessmentRecord *out);

    /// 按主题列出评估记录（新→旧，created_at DESC, id DESC）；limit<=0 取默认 50，上限 500。
    domain::AppError listBySubject(qint64 subjectId, int limit,
                                   QList<domain::CoverageAssessmentRecord> *out);

    /// 删除单条评估；不存在 → NotFound。
    domain::AppError remove(qint64 id);

private:
    Database &m_db;
};

} // namespace infra
} // namespace kf
