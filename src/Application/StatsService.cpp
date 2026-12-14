#include "StatsService.h"

namespace kf
{
namespace application
{

StatsService::StatsService(infra::Database &db)
    : m_questions(db)
    , m_records(db)
    , m_plans(db)
{
}

domain::AppError StatsService::wrongQuestions(qint64 subjectId,
                                             QList<domain::WrongQuestion> *out)
{
    // FIX-05 F-37：聚合 SQL 已下沉到 QuestionRepository。
    return m_questions.wrongQuestions(subjectId, out);
}

domain::AppError StatsService::summary(qint64 subjectId, domain::StatsSummary *out)
{
    if (!out)
        return domain::AppError::ok();
    *out = domain::StatsSummary();

    // 1. 题库题目数
    int questions = 0;
    const domain::AppError countError = m_questions.countBySubject(subjectId, &questions);
    if (!countError.isOk())
        return countError;
    out->totalQuestions = questions;

    // 2. 答题统计（question_records JOIN questions）
    int attempts = 0;
    int correct = 0;
    const domain::AppError statsError = m_questions.answerStats(subjectId, &attempts, &correct);
    if (!statsError.isOk())
        return statsError;
    out->totalAttempts = attempts;
    out->totalAnswered = correct;
    out->accuracy = attempts > 0 ? static_cast<double>(correct) / attempts * 100.0 : 0.0;

    // 3. 错题数
    QList<domain::WrongQuestion> wrong;
    const domain::AppError wrongError = m_questions.wrongQuestions(subjectId, &wrong);
    if (!wrongError.isOk())
        return wrongError;
    out->wrongCount = wrong.size();

    // 4. 学习时长（study_records JOIN knowledge_points）
    qint64 seconds = 0;
    const domain::AppError secondsError = m_records.totalCompletedSeconds(subjectId, &seconds);
    if (!secondsError.isOk())
        return secondsError;
    out->totalStudySeconds = seconds;

    // 5. 计划数
    int plans = 0;
    int active = 0;
    const domain::AppError planError = m_plans.countPlans(subjectId, &plans, &active);
    if (!planError.isOk())
        return planError;
    out->plansCreated = plans;
    out->activePlans = active;

    return domain::AppError::ok();
}

} // namespace application
} // namespace kf
