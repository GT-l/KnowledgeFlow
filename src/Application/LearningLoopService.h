#pragma once

#include <QDate>
#include <QList>
#include <QString>

#include "Application/AdaptivePlanService.h"
#include "Application/ExerciseService.h"
#include "Application/LessonProgressService.h"
#include "Application/MasteryService.h"
#include "Application/ReviewService.h"
#include "Domain/AppError.h"
#include "Domain/Exercise.h"
#include "Domain/LearningLoop.h"
#include "Domain/LessonProgress.h"
#include "Infrastructure/CurriculumRepository.h"
#include "Infrastructure/Database.h"
#include "Infrastructure/KnowledgeRepository.h"
#include "Infrastructure/LearningLoopRepository.h"

namespace kf
{
namespace application
{

/**
 * @brief E12-H：学习闭环编排（作答 → 掌握度 → 复习 → 自适应重排 → 每日总结）。
 *
 * 规则全部可解释、确定性，只消费真实流水（exercise_attempts / lesson_progress /
 * review_records / daily_tasks），不编造数据：
 *  - 作答更新课时掌握度与 6 级状态；答错/部分正确按 SM-2 q=1 写入复习调度；
 *  - 连续 3 次未答对 → NeedsReview 且掌握度封顶 35；
 *  - 学习耗时超过预估 2 倍（超时）→ 掌握度封顶 45，且不升级 Verified/Mastered；
 *  - 未学完（未 complete）→ 掌握度封顶 60，状态不高于 Learning；
 *  - 已验证条件：已学完 + 最近 ≥3 次加权正确率 ≥70%（未超时）→ Verified；
 *    已学完 + 最近 ≥5 次加权正确率 ≥85% 且无连续未答对（未超时）→ Mastered；
 *  - 逾期复习 ≥7 天 → 掌握度 ×0.8，Mastered 降为 Verified；≥14 天 → NeedsReview 且封顶 35。
 *  - 「完成 ≠ 掌握」：只 complete 不答题，状态保持 Completed、分数不虚增。
 */
class LearningLoopService
{
public:
    explicit LearningLoopService(infra::Database &db);

    static QString algorithmVersion();

    /// 作答并推进闭环：判分 → 写作答流水 → 重算课时掌握度/状态 → 答错重排复习。
    domain::AppError recordAttempt(qint64 lessonId, qint64 exerciseId,
                                   const QString &responseJson, const QDate &today,
                                   domain::ExerciseResult *outResult = nullptr,
                                   domain::LoopEvaluation *outEval = nullptr);

    /// 完成课时：complete 落库 → 自动 enroll 复习（首次到期 = 次日）→ 依已有作答重算状态。
    domain::AppError finishLesson(qint64 lessonId, const QDate &today,
                                  int *outEnrolled = nullptr,
                                  domain::LoopEvaluation *outEval = nullptr);

    /// 只读评估（不写库、不排复习）：给定当前流水推算状态与分数。
    domain::AppError evaluateLesson(qint64 lessonId, const QDate &today,
                                    domain::LoopEvaluation *outEval);

    /// 长期未复习处理：逾期 ≥7 天衰减、≥14 天转 NeedsReview（返回受影响课时数）。
    domain::AppError applyReviewDecay(qint64 subjectId, const QDate &today,
                                      int *outDecayed = nullptr);

    /// 自适应重排（委托 AdaptivePlanService::apply，保留已完成与锁定任务并留痕）。
    domain::AppError reschedulePlan(qint64 planId, const domain::AdaptivePlanOptions &options,
                                    domain::AdaptivePlanResult *out = nullptr,
                                    qint64 *revisionId = nullptr);

    /// 生成并落库每日总结（任务完成/学习完成/答题正确率/到期与逾期复习/薄弱点/建议）。
    domain::AppError summarizeDay(qint64 subjectId, const QDate &today,
                                  domain::DailySummary *out = nullptr);

private:
    domain::AppError resolveWritableLesson(qint64 lessonId,
                                           infra::CurriculumRepository::LessonRow *out) const;
    domain::LoopEvaluation buildEvaluation(
        qint64 lessonId, qint64 subjectId, int estimatedMinutes,
        const domain::LessonProgressRecord &progress,
        const QList<domain::AttemptRecord> &attempts) const;
    domain::AppError scheduleReviewOnWrong(qint64 knowledgeId, const QDate &today,
                                           domain::LoopEvaluation *eval);

    infra::Database &m_db;
    infra::CurriculumRepository m_curriculum;
    infra::LearningLoopRepository m_loopRepo;
    infra::KnowledgeRepository m_knowledge;
    LessonProgressService m_progress;
    ExerciseService m_exercises;
    ReviewService m_reviews;
    MasteryService m_mastery;
    AdaptivePlanService m_adaptive;
};

} // namespace application
} // namespace kf
