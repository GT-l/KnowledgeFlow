#pragma once

#include "Domain/AppError.h"
#include "Domain/Question.h"
#include "Domain/Stats.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/PlanRepository.h"
#include "Infrastructure/QuestionRepository.h"
#include "Infrastructure/StudyRecordRepository.h"

namespace kf
{
namespace application
{

/**
 * @brief A12 错题本与学习统计用例编排。
 */
class StatsService
{
public:
    explicit StatsService(infra::Database &db);

    /// 获取主题下错题列表（question_records 中 is_correct=false 的题目聚合）。
    domain::AppError wrongQuestions(qint64 subjectId,
                                     QList<domain::WrongQuestion> *out);

    /// 标记错题已解决。
    domain::AppError markResolved(qint64 subjectId, qint64 questionId);

    /// 生成学习统计摘要。
    domain::AppError summary(qint64 subjectId, domain::StatsSummary *out);

private:
    infra::Database &m_db;
    infra::PlanRepository m_planRepo;
    infra::QuestionRepository m_questionRepo;
    infra::StudyRecordRepository m_recordRepo;
};

} // namespace application
} // namespace kf
