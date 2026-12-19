#include "Application/LearningLoopService.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include <cmath>

#include "Application/SubjectGuard.h"
#include "Infrastructure/ExerciseRepository.h"
#include "Infrastructure/PlanRepository.h"
#include "Infrastructure/SubjectRepository.h"

namespace kf
{
namespace application
{

using domain::AppError;
using domain::AttemptRecord;
using domain::ErrorCode;
using domain::ExerciseResult;
using domain::LessonProgressRecord;
using domain::LessonProgressStatus;
using domain::LoopEvaluation;

namespace
{

QString statusLabel(LessonProgressStatus status)
{
    switch (status)
    {
    case LessonProgressStatus::Unvisited:   return QStringLiteral("未开始");
    case LessonProgressStatus::Learning:    return QStringLiteral("学习中");
    case LessonProgressStatus::Completed:   return QStringLiteral("已学完");
    case LessonProgressStatus::Verified:    return QStringLiteral("已验证");
    case LessonProgressStatus::Mastered:    return QStringLiteral("已掌握");
    case LessonProgressStatus::NeedsReview: return QStringLiteral("需回顾");
    }
    return QStringLiteral("未知");
}

QString toJson(const QJsonObject &obj)
{
    return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
}

} // namespace

LearningLoopService::LearningLoopService(infra::Database &db)
    : m_db(db)
    , m_curriculum(db)
    , m_loopRepo(db)
    , m_knowledge(db)
    , m_progress(db)
    , m_exercises(db)
    , m_reviews(db)
    , m_mastery(db)
    , m_adaptive(db)
{
}

QString LearningLoopService::algorithmVersion()
{
    return QStringLiteral("e12h-learning-loop-v1");
}

AppError LearningLoopService::resolveWritableLesson(
    qint64 lessonId, infra::CurriculumRepository::LessonRow *out) const
{
    if (lessonId <= 0 || !out)
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("lessonId 非法"));
    const AppError err = m_curriculum.findLesson(lessonId, out);
    if (!err.isOk())
        return err;
    return guard::requireWritableSubject(m_db, out->subjectId);
}

LoopEvaluation LearningLoopService::buildEvaluation(
    qint64 lessonId, qint64 subjectId, int estimatedMinutes,
    const LessonProgressRecord &progress, const QList<AttemptRecord> &attempts) const
{
    LoopEvaluation eval;
    eval.lessonId = lessonId;
    eval.subjectId = subjectId;
    eval.knowledgeId = attempts.isEmpty() ? 0 : attempts.last().knowledgeId;
    eval.totalAttempts = attempts.size();
    eval.completed = !progress.completedAt.isEmpty()
        || progress.status == LessonProgressStatus::Completed
        || progress.status == LessonProgressStatus::Verified
        || progress.status == LessonProgressStatus::Mastered;
    eval.overrun = estimatedMinutes > 0
        && progress.accumulatedSeconds > estimatedMinutes * 60 * 2;

    if (attempts.isEmpty())
    {
        eval.status = progress.status;
        eval.masteryScore = progress.masteryScore;
        eval.reason = QStringLiteral("暂无作答记录：保持「%1」状态，完成 ≠ 掌握")
                          .arg(statusLabel(progress.status));
        return eval;
    }

    // 最近 10 次作答：正确 100 / 部分正确 50 / 错误 0 的加权正确率。
    const int from = qMax(0, attempts.size() - 10);
    int sum = 0;
    for (int i = from; i < attempts.size(); ++i)
    {
        const AttemptRecord &a = attempts.at(i);
        sum += a.correct ? 100 : (a.partial ? 50 : 0);
    }
    const int n = attempts.size() - from;
    eval.gradedCount = n;
    eval.accuracyPercent = static_cast<int>(std::lround(static_cast<double>(sum) / n));

    int streak = 0;
    for (int i = attempts.size() - 1; i >= 0; --i)
    {
        if (attempts.at(i).correct)
            break;
        ++streak;
    }
    eval.consecutiveWrong = streak;

    // 封顶规则（每条都可解释）。
    double cap = 100.0;
    QStringList caps;
    if (!eval.completed)
    {
        cap = qMin(cap, 60.0);
        caps.append(QStringLiteral("未学完：掌握度封顶 60、最高状态为学习中"));
    }
    if (eval.completed && n < 3)
    {
        cap = qMin(cap, 80.0);
        caps.append(QStringLiteral("样本不足 3 次：掌握度封顶 80、暂不验证"));
    }
    if (eval.overrun)
    {
        cap = qMin(cap, 45.0);
        caps.append(QStringLiteral("超时（耗时超过预估 %1 分钟 2 倍）：掌握度封顶 45、不升级已验证/已掌握")
                        .arg(estimatedMinutes));
    }
    if (streak >= 3)
    {
        cap = qMin(cap, 35.0);
        caps.append(QStringLiteral("连续 %1 次未答对：转入「需回顾」、掌握度封顶 35").arg(streak));
    }
    const double raw = static_cast<double>(eval.accuracyPercent);
    eval.masteryScore = qBound(0.0, qMin(raw, cap), 100.0);

    // 状态判定。
    const bool needsByStreak = streak >= 3;
    const bool needsByAccuracy = n >= 3 && eval.accuracyPercent < 40;
    if (needsByStreak || needsByAccuracy)
    {
        eval.status = LessonProgressStatus::NeedsReview;
        if (needsByAccuracy && !needsByStreak)
            caps.append(QStringLiteral("正确率 %1% < 40%：转入「需回顾」").arg(eval.accuracyPercent));
    }
    else if (!eval.completed)
    {
        eval.status = LessonProgressStatus::Learning;
    }
    else if (n < 3)
    {
        eval.status = LessonProgressStatus::Completed;
    }
    else if (!eval.overrun && n >= 5 && eval.accuracyPercent >= 85 && streak == 0)
    {
        eval.status = LessonProgressStatus::Mastered;
        caps.append(QStringLiteral("已学完 + 最近 %1 次正确率 %2% ≥85%：判定「已掌握」")
                        .arg(n).arg(eval.accuracyPercent));
    }
    else if (!eval.overrun && eval.accuracyPercent >= 70)
    {
        eval.status = LessonProgressStatus::Verified;
        caps.append(QStringLiteral("已学完 + 最近 %1 次正确率 %2% ≥70%：判定「已验证」")
                        .arg(n).arg(eval.accuracyPercent));
    }
    else
    {
        eval.status = LessonProgressStatus::Completed;
        caps.append(QStringLiteral("未达验证线（正确率 %1% < 70% 或时长超限）：仅「已学完」")
                        .arg(eval.accuracyPercent));
    }

    eval.reason = QStringLiteral(
                      "最近 %1/%2 次作答（正确 100/部分 50/错误 0 加权）正确率 %3%；"
                      "末尾连续未答对 %4 次；已学完=%5；超时=%6 → 状态「%7」、掌握度 %8。%9")
                      .arg(n).arg(attempts.size()).arg(eval.accuracyPercent)
                      .arg(streak)
                      .arg(eval.completed ? QStringLiteral("是") : QStringLiteral("否"))
                      .arg(eval.overrun ? QStringLiteral("是") : QStringLiteral("否"))
                      .arg(statusLabel(eval.status))
                      .arg(static_cast<int>(std::lround(eval.masteryScore)))
                      .arg(caps.join(QStringLiteral("；")));
    return eval;
}

AppError LearningLoopService::scheduleReviewOnWrong(qint64 knowledgeId, const QDate &today,
                                                    LoopEvaluation *eval)
{
    if (knowledgeId <= 0)
    {
        eval->notes.append(QStringLiteral("题目未关联知识点：仅更新课时掌握度，不写入复习调度"));
        return AppError::ok();
    }
    domain::KnowledgeNode node;
    const AppError findErr = m_knowledge.findNode(knowledgeId, &node);
    if (!findErr.isOk())
        return findErr;
    if (node.reviewStatus != domain::KnowledgeReviewStatus::Confirmed)
    {
        eval->notes.append(QStringLiteral("知识点 %1 未确认：不写入复习调度").arg(knowledgeId));
        return AppError::ok();
    }
    domain::Sm2Outcome outcome;
    const AppError gradeErr = m_reviews.grade(knowledgeId, 1, today, &outcome);
    if (!gradeErr.isOk())
        return gradeErr;
    eval->reviewScheduled = true;
    eval->reviewDueDate = outcome.state.dueDate;
    eval->notes.append(QStringLiteral("答错/部分正确：按 SM-2 质量分 1 重排复习，下次复习 %1")
                           .arg(outcome.state.dueDate));
    return AppError::ok();
}

AppError LearningLoopService::recordAttempt(qint64 lessonId, qint64 exerciseId,
                                            const QString &responseJson, const QDate &today,
                                            ExerciseResult *outResult, LoopEvaluation *outEval)
{
    if (!today.isValid())
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("日期非法"));
    infra::CurriculumRepository::LessonRow lesson;
    const AppError guardErr = resolveWritableLesson(lessonId, &lesson);
    if (!guardErr.isOk())
        return guardErr;

    infra::ExerciseRepository exerciseRepo(m_db);
    domain::Exercise exercise;
    const AppError exErr = exerciseRepo.find(exerciseId, &exercise);
    if (!exErr.isOk())
        return exErr;
    if (exercise.lessonId != lessonId)
        return AppError(ErrorCode::InvalidArgument,
                        QStringLiteral("题目 %1 不属于课时 %2").arg(exerciseId).arg(lessonId));

    ExerciseResult result;
    const AppError gradeErr = m_exercises.submitAnswer(exerciseId, responseJson, &result);
    if (!gradeErr.isOk())
        return gradeErr;

    // 确保进度行存在（首次作答自动开始学习；不覆盖已完成/掌握态）。
    LessonProgressRecord progress;
    AppError pErr = m_progress.progressFor(lessonId, &progress);
    if (!pErr.isOk())
        return pErr;
    if (progress.status == LessonProgressStatus::Unvisited)
    {
        pErr = m_progress.start(lessonId, &progress);
        if (!pErr.isOk())
            return pErr;
    }

    qint64 knowledgeId = exercise.knowledgeId;
    if (knowledgeId <= 0)
    {
        QList<qint64> kids;
        (void)m_curriculum.listLessonKnowledgeIds(lessonId, &kids);
        if (!kids.isEmpty())
            knowledgeId = kids.first();
    }

    AttemptRecord attempt;
    attempt.lessonId = lessonId;
    attempt.exerciseId = exerciseId;
    attempt.knowledgeId = knowledgeId;
    attempt.correct = result.correct;
    attempt.partial = result.partial;
    attempt.score = result.score;
    attempt.wrongReason = result.wrongReason;
    attempt.attemptDate = today.toString(Qt::ISODate);
    const AppError insErr = m_loopRepo.insertAttempt(attempt);
    if (!insErr.isOk())
        return insErr;

    QList<AttemptRecord> attempts;
    const AppError listErr = m_loopRepo.listAttempts(lessonId, &attempts);
    if (!listErr.isOk())
        return listErr;

    LoopEvaluation eval =
        buildEvaluation(lessonId, lesson.subjectId, lesson.estimatedMinutes, progress, attempts);
    eval.knowledgeId = knowledgeId;

    // 先落掌握度与状态，再做复习调度（调度失败时作答流水仍已保存，可重试）。
    const AppError applyErr =
        m_progress.applyEvaluation(lessonId, eval.status, eval.masteryScore, &progress);
    if (!applyErr.isOk())
        return applyErr;

    if (!result.correct)
    {
        const AppError schedErr = scheduleReviewOnWrong(knowledgeId, today, &eval);
        if (!schedErr.isOk())
            return schedErr;
    }
    else
    {
        // 答对：只更新掌握度，不写复习流水；下次复习日沿用已有状态。
        if (knowledgeId > 0)
        {
            domain::KnowledgeNode node;
            if (m_knowledge.findNode(knowledgeId, &node).isOk()
                && node.reviewStatus == domain::KnowledgeReviewStatus::Confirmed)
            {
                domain::ReviewState state;
                bool found = false;
                if (m_reviews.state(knowledgeId, &state, &found).isOk() && found)
                    eval.reviewDueDate = state.dueDate;
                eval.notes.append(QStringLiteral("答对不写复习流水（仅更新掌握度）；下次复习沿用 %1")
                                      .arg(eval.reviewDueDate.isEmpty()
                                               ? QStringLiteral("未安排")
                                               : eval.reviewDueDate));
            }
            else
            {
                eval.notes.append(QStringLiteral("知识点未确认：仅更新课时掌握度"));
            }
        }
        else
        {
            eval.notes.append(QStringLiteral("题目未关联知识点：仅更新课时掌握度"));
        }
    }

    // 知识级掌握度刷新（B07 消费答题/复习/学习记录；本题作答流水用于课时级闭环）。
    const AppError masteryErr = m_mastery.compute(lesson.subjectId, today,
                                                  domain::MasteryOptions(), nullptr);
    if (!masteryErr.isOk())
        return masteryErr;

    if (outResult)
        *outResult = result;
    if (outEval)
        *outEval = eval;
    return AppError::ok();
}

AppError LearningLoopService::finishLesson(qint64 lessonId, const QDate &today,
                                           int *outEnrolled, LoopEvaluation *outEval)
{
    if (!today.isValid())
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("日期非法"));
    if (outEnrolled)
        *outEnrolled = 0;
    infra::CurriculumRepository::LessonRow lesson;
    const AppError guardErr = resolveWritableLesson(lessonId, &lesson);
    if (!guardErr.isOk())
        return guardErr;

    LessonProgressRecord progress;
    AppError pErr = m_progress.progressFor(lessonId, &progress);
    if (!pErr.isOk())
        return pErr;
    if (progress.status == LessonProgressStatus::Unvisited)
    {
        // 未开始也可直接「完成本课」：先建学习记录再置完成（真实计时秒数保持 0，不虚增）。
        pErr = m_progress.start(lessonId, &progress);
        if (!pErr.isOk())
            return pErr;
    }
    const AppError completeErr = m_progress.complete(lessonId, &progress);
    if (!completeErr.isOk())
        return completeErr;

    // 课后自动 enroll：为已确认知识点建立初始复习状态（首次到期 = 次日；幂等）。
    const QDate firstDue = today.addDays(1);
    int created = 0;
    const AppError enrollErr = m_reviews.enroll(lesson.subjectId, firstDue, &created);
    if (!enrollErr.isOk())
        return enrollErr;

    QList<AttemptRecord> attempts;
    const AppError listErr = m_loopRepo.listAttempts(lessonId, &attempts);
    if (!listErr.isOk())
        return listErr;

    LoopEvaluation eval;
    if (!attempts.isEmpty())
    {
        eval = buildEvaluation(lessonId, lesson.subjectId, lesson.estimatedMinutes, progress,
                               attempts);
        const AppError applyErr =
            m_progress.applyEvaluation(lessonId, eval.status, eval.masteryScore, &progress);
        if (!applyErr.isOk())
            return applyErr;
    }
    else
    {
        eval.lessonId = lessonId;
        eval.subjectId = lesson.subjectId;
        eval.status = progress.status;
        eval.masteryScore = progress.masteryScore;
        eval.completed = true;
        eval.totalAttempts = 0;
        eval.reason = QStringLiteral(
                          "已完成课时但暂无作答记录：完成 ≠ 掌握，状态保持「%1」、掌握度 0；"
                          "请通过练习/自测验证后再升级")
                          .arg(statusLabel(progress.status));
    }
    eval.reviewScheduled = created > 0;

    // 取本课时首个知识点的复习到期日作为回执（无则留空）。
    QList<qint64> kids;
    if (m_curriculum.listLessonKnowledgeIds(lessonId, &kids).isOk() && !kids.isEmpty())
    {
        domain::ReviewState state;
        bool found = false;
        if (m_reviews.state(kids.first(), &state, &found).isOk() && found)
            eval.reviewDueDate = state.dueDate;
    }
    eval.notes.append(QStringLiteral("课后自动 enroll：新建 %1 条复习状态，首次到期 %2")
                          .arg(created)
                          .arg(firstDue.toString(Qt::ISODate)));

    const AppError masteryErr = m_mastery.compute(lesson.subjectId, today,
                                                  domain::MasteryOptions(), nullptr);
    if (!masteryErr.isOk())
        return masteryErr;

    if (outEnrolled)
        *outEnrolled = created;
    if (outEval)
        *outEval = eval;
    return AppError::ok();
}

AppError LearningLoopService::evaluateLesson(qint64 lessonId, const QDate &today,
                                             LoopEvaluation *outEval)
{
    if (!outEval || lessonId <= 0 || !today.isValid())
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("参数非法"));
    infra::CurriculumRepository::LessonRow lesson;
    const AppError findErr = m_curriculum.findLesson(lessonId, &lesson);
    if (!findErr.isOk())
        return findErr;
    LessonProgressRecord progress;
    const AppError pErr = m_progress.progressFor(lessonId, &progress);
    if (!pErr.isOk())
        return pErr;
    QList<AttemptRecord> attempts;
    const AppError listErr = m_loopRepo.listAttempts(lessonId, &attempts);
    if (!listErr.isOk())
        return listErr;

    LoopEvaluation eval =
        buildEvaluation(lessonId, lesson.subjectId, lesson.estimatedMinutes, progress, attempts);
    if (eval.knowledgeId > 0)
    {
        domain::ReviewState state;
        bool found = false;
        if (m_reviews.state(eval.knowledgeId, &state, &found).isOk() && found)
            eval.reviewDueDate = state.dueDate;
    }
    eval.reviewScheduled = false;
    *outEval = eval;
    return AppError::ok();
}

AppError LearningLoopService::applyReviewDecay(qint64 subjectId, const QDate &today,
                                               int *outDecayed)
{
    if (outDecayed)
        *outDecayed = 0;
    if (subjectId <= 0 || !today.isValid())
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("主题或日期非法"));
    const AppError guardErr = guard::requireWritableSubject(m_db, subjectId);
    if (!guardErr.isOk())
        return guardErr;

    QList<domain::OverdueReview> overdue;
    const AppError listErr = m_loopRepo.listOverdueReviews(subjectId, today, &overdue);
    if (!listErr.isOk())
        return listErr;

    QSet<qint64> processed;
    int decayed = 0;
    for (const domain::OverdueReview &item : overdue)
    {
        const QDate due = QDate::fromString(item.dueDate, Qt::ISODate);
        if (!due.isValid())
            continue;
        const int days = static_cast<int>(due.daysTo(today));
        if (days < 7)
            continue;
        QList<qint64> lessonIds;
        const AppError mapErr = m_loopRepo.lessonIdsForKnowledge(item.knowledgeId, &lessonIds);
        if (!mapErr.isOk())
            return mapErr;
        for (qint64 lessonId : lessonIds)
        {
            if (processed.contains(lessonId))
                continue;
            infra::CurriculumRepository::LessonRow lesson;
            if (!m_curriculum.findLesson(lessonId, &lesson).isOk()
                || lesson.subjectId != subjectId)
                continue;
            LessonProgressRecord progress;
            const AppError pErr = m_progress.progressFor(lessonId, &progress);
            if (!pErr.isOk())
                return pErr;
            if (progress.status == LessonProgressStatus::Unvisited)
                continue;

            // 逾期 ≥7 天：掌握度 ×0.8；≥14 天：转需回顾且封顶 35。
            double newScore = std::round(progress.masteryScore * 0.8 * 10.0) / 10.0;
            LessonProgressStatus newStatus = progress.status;
            if (days >= 14)
            {
                newStatus = LessonProgressStatus::NeedsReview;
                newScore = qMin(newScore, 35.0);
            }
            else
            {
                if (progress.status == LessonProgressStatus::Mastered)
                    newStatus = newScore >= 60.0 ? LessonProgressStatus::Verified
                                                 : LessonProgressStatus::NeedsReview;
                else if (progress.status == LessonProgressStatus::Verified && newScore < 60.0)
                    newStatus = LessonProgressStatus::NeedsReview;
                else if ((progress.status == LessonProgressStatus::Learning
                          || progress.status == LessonProgressStatus::Completed)
                         && newScore < 50.0)
                    newStatus = LessonProgressStatus::NeedsReview;
            }
            const AppError applyErr =
                m_progress.applyEvaluation(lessonId, newStatus, newScore, &progress);
            if (!applyErr.isOk())
                return applyErr;
            processed.insert(lessonId);
            ++decayed;
        }
    }
    if (outDecayed)
        *outDecayed = decayed;
    return AppError::ok();
}

AppError LearningLoopService::reschedulePlan(qint64 planId,
                                             const domain::AdaptivePlanOptions &options,
                                             domain::AdaptivePlanResult *out,
                                             qint64 *revisionId)
{
    return m_adaptive.apply(planId, options, out, revisionId);
}

AppError LearningLoopService::summarizeDay(qint64 subjectId, const QDate &today,
                                           domain::DailySummary *out)
{
    if (subjectId <= 0 || !today.isValid())
        return AppError(ErrorCode::InvalidArgument, QStringLiteral("主题或日期非法"));
    const AppError guardErr = guard::requireWritableSubject(m_db, subjectId);
    if (!guardErr.isOk())
        return guardErr;

    domain::DailySummary s;
    s.subjectId = subjectId;
    s.date = today;
    const QString dateIso = today.toString(Qt::ISODate);

    AppError err = m_loopRepo.countTasksOnDate(subjectId, today, &s.tasksPlanned,
                                               &s.tasksCompleted);
    if (!err.isOk())
        return err;
    err = m_loopRepo.countLessonsCompletedOnDate(subjectId, dateIso, &s.lessonsCompleted);
    if (!err.isOk())
        return err;
    int totalAttempts = 0;
    int correctAttempts = 0;
    err = m_loopRepo.countAttemptsOnDate(subjectId, dateIso, &totalAttempts, &correctAttempts);
    if (!err.isOk())
        return err;
    s.attemptCount = totalAttempts;
    s.correctAttempts = correctAttempts;
    s.hasAttempts = totalAttempts > 0;
    s.accuracyPercent = totalAttempts > 0
        ? static_cast<int>(std::lround(correctAttempts * 100.0 / totalAttempts)) : 0;

    int due = 0;
    err = m_reviews.dueCount(subjectId, today, &due);
    if (!err.isOk())
        return err;
    s.dueReviews = due;
    int overdue = 0;
    err = m_reviews.dueCount(subjectId, today.addDays(-1), &overdue);
    if (!err.isOk())
        return err;
    s.overdueReviews = overdue;

    err = m_loopRepo.countLessonStatuses(subjectId, &s.lessonsMastered,
                                         &s.lessonsNeedsReview);
    if (!err.isOk())
        return err;

    QList<domain::MasteryScore> weak;
    err = m_mastery.weakPoints(subjectId, 3, &weak);
    if (!err.isOk())
        return err;
    for (const domain::MasteryScore &w : weak)
    {
        QString name = w.knowledgeName;
        if (name.isEmpty())
        {
            domain::KnowledgeNode node;
            if (m_knowledge.findNode(w.knowledgeId, &node).isOk() && !node.name.isEmpty())
                name = node.name;
        }
        s.weakKnowledge.append(name.isEmpty() ? QStringLiteral("知识点 #%1").arg(w.knowledgeId)
                                              : name);
    }

    QStringList recs;
    if (s.overdueReviews > 0)
        recs.append(QStringLiteral("先完成 %1 个逾期复习（截至 %2 共 %3 个到期），避免掌握度衰减")
                        .arg(s.overdueReviews).arg(dateIso).arg(s.dueReviews));
    if (s.lessonsNeedsReview > 0)
        recs.append(QStringLiteral("有 %1 个课时处于「需回顾」，建议重做对应练习再重学")
                        .arg(s.lessonsNeedsReview));
    if (s.hasAttempts && s.accuracyPercent < 60)
        recs.append(QStringLiteral("今日答题正确率 %1%（%2/%3），建议回看错题对应章节")
                        .arg(s.accuracyPercent).arg(s.correctAttempts).arg(s.attemptCount));
    if (s.tasksPlanned > 0 && s.tasksCompleted < s.tasksPlanned)
        recs.append(QStringLiteral("今日任务完成 %1/%2，未完成部分可顺延或自适应重排")
                        .arg(s.tasksCompleted).arg(s.tasksPlanned));
    if (!s.weakKnowledge.isEmpty())
        recs.append(QStringLiteral("薄弱知识点：%1").arg(s.weakKnowledge.join(QStringLiteral("、"))));
    if (recs.isEmpty())
        recs.append(QStringLiteral("今日无到期复习与待办，保持节奏；可按计划预习下一课时"));
    s.recommendations = recs;

    QJsonObject payload;
    payload.insert(QStringLiteral("subject_id"), static_cast<qint64>(subjectId));
    payload.insert(QStringLiteral("date"), dateIso);
    payload.insert(QStringLiteral("tasks_planned"), s.tasksPlanned);
    payload.insert(QStringLiteral("tasks_completed"), s.tasksCompleted);
    payload.insert(QStringLiteral("lessons_completed"), s.lessonsCompleted);
    payload.insert(QStringLiteral("attempt_count"), s.attemptCount);
    payload.insert(QStringLiteral("correct_attempts"), s.correctAttempts);
    payload.insert(QStringLiteral("accuracy_percent"), s.accuracyPercent);
    payload.insert(QStringLiteral("has_attempts"), s.hasAttempts);
    payload.insert(QStringLiteral("due_reviews"), s.dueReviews);
    payload.insert(QStringLiteral("overdue_reviews"), s.overdueReviews);
    payload.insert(QStringLiteral("lessons_mastered"), s.lessonsMastered);
    payload.insert(QStringLiteral("lessons_needs_review"), s.lessonsNeedsReview);
    QJsonArray weakArr;
    for (const QString &w : s.weakKnowledge)
        weakArr.append(w);
    payload.insert(QStringLiteral("weak_knowledge"), weakArr);
    QJsonArray recArr;
    for (const QString &r : s.recommendations)
        recArr.append(r);
    payload.insert(QStringLiteral("recommendations"), recArr);
    payload.insert(QStringLiteral("algorithm"), algorithmVersion());
    s.payloadJson = toJson(payload);

    const AppError saveErr = m_loopRepo.saveSummary(subjectId, today, s.payloadJson);
    if (!saveErr.isOk())
        return saveErr;
    if (out)
        *out = s;
    return AppError::ok();
}

} // namespace application
} // namespace kf
