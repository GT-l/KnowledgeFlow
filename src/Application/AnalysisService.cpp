#include "Application/AnalysisService.h"

#include <QHash>

#include "Domain/Subject.h"

namespace kf
{
namespace application
{

namespace
{

const char *const kAlgorithm = "b10-analysis";
const char *const kVersion = "b10-analysis-v1";

} // namespace

AnalysisService::AnalysisService(infra::Database &db)
    : m_repo(db)
    , m_subjects(db)
    , m_mastery(db)
    , m_review(db)
    , m_stats(db)
{
}

domain::AppError AnalysisService::analyze(qint64 subjectId, const QDate &today, int days,
                                          domain::AnalysisResult *out)
{
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("analyze: out is null"));
    *out = domain::AnalysisResult();

    if (!today.isValid())
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("analyze: today is invalid"));
    if (days < 1 || days > 365)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("analyze: days must be within 1..365"));

    // 主题不存在必须报 NotFound，不能返回一张「全 0 的热力图」假装该主题很干净。
    domain::Subject subject;
    const domain::AppError subjectError = m_subjects.findById(subjectId, &subject);
    if (!subjectError.isOk())
        return subjectError;

    const QDate from = today.addDays(-(days - 1));
    out->subjectId = subjectId;
    out->fromDate = from;
    out->toDate = today;
    out->algorithm = QString::fromLatin1(kAlgorithm);
    out->algorithmVersion = QString::fromLatin1(kVersion);

    // ---- 1. 三个来源分别取，按日期合并 ----
    QHash<QDate, domain::ActivityDay> merged;

    QList<domain::ActivityDay> studyRows;
    const domain::AppError studyError = m_repo.dailyStudySeconds(subjectId, from, today, &studyRows);
    if (!studyError.isOk())
        return studyError;
    for (const domain::ActivityDay &row : studyRows)
        merged[row.date] = row;

    QList<domain::ActivityDay> taskRows;
    const domain::AppError taskError = m_repo.dailyCompletedTasks(subjectId, from, today, &taskRows);
    if (!taskError.isOk())
        return taskError;
    for (const domain::ActivityDay &row : taskRows)
    {
        domain::ActivityDay &day = merged[row.date];
        day.date = row.date;
        day.tasksCompleted = row.tasksCompleted;
    }

    QList<domain::ActivityDay> answerRows;
    const domain::AppError answerError = m_repo.dailyAnswers(subjectId, from, today, &answerRows);
    if (!answerError.isOk())
        return answerError;
    for (const domain::ActivityDay &row : answerRows)
    {
        domain::ActivityDay &day = merged[row.date];
        day.date = row.date;
        day.answered = row.answered;
        day.correct = row.correct;
    }

    // ---- 2. 补全连续日期（无活动日 = 0，是确定事实） ----
    int skippedLowSample = 0;
    for (QDate d = from; d <= today; d = d.addDays(1))
    {
        domain::ActivityDay day = merged.value(d);
        day.date = d;
        day.studyMinutes = day.studySeconds / 60;

        if (day.studyMinutes > out->maxStudyMinutes)
            out->maxStudyMinutes = day.studyMinutes;
        out->totalStudyMinutes += day.studyMinutes;
        out->totalCompletedTasks += day.tasksCompleted;
        if (day.studySeconds > 0 || day.answered > 0 || day.tasksCompleted > 0)
            ++out->activeDays;

        if (day.answered > 0)
        {
            if (day.answered >= minSamplesPerPoint())
            {
                domain::AccuracyPoint point;
                point.date = d;
                point.answered = day.answered;
                point.correct = day.correct;
                point.accuracyPercent =
                    static_cast<double>(day.correct) / static_cast<double>(day.answered) * 100.0;
                out->accuracyTrend.append(point);
            }
            else
            {
                ++skippedLowSample;
            }
        }

        out->days.append(day);
    }

    // ---- 3. 薄弱项（复用 B07 判定，不重新定义） ----
    QList<domain::MasteryScore> allScores;
    const domain::AppError masteryError = m_mastery.list(subjectId, &allScores);
    if (!masteryError.isOk())
        return masteryError;

    int uncertainCount = 0;
    int computedCount = 0;
    for (const domain::MasteryScore &score : allScores)
    {
        ++computedCount;
        if (score.uncertain)
            ++uncertainCount;
    }

    const domain::AppError weakError = m_mastery.weakPoints(subjectId, 5, &out->weakPoints);
    if (!weakError.isOk())
        return weakError;

    // ---- 4. 复习统计与学习摘要 ----
    const domain::AppError reviewError = m_review.stats(subjectId, today, &out->review);
    if (!reviewError.isOk())
        return reviewError;

    const domain::AppError summaryError = m_stats.summary(subjectId, &out->summary);
    if (!summaryError.isOk())
        return summaryError;

    // ---- 5. 数据缺口如实登记 ----
    bool anyActivity = false;
    const domain::AppError activityError = m_repo.hasAnyActivity(subjectId, from, today, &anyActivity);
    if (!activityError.isOk())
        return activityError;

    if (!anyActivity)
    {
        out->gaps.append(QStringLiteral(
            "所选区间内没有已完成的学习记录或答题记录：热力图与趋势为空是真实结果，"
            "不是加载失败。"));
    }
    if (skippedLowSample > 0)
    {
        out->gaps.append(QStringLiteral(
            "有 %1 天答题不足 %2 次，未计入正确率趋势（样本不足不画点，不插值）。")
                            .arg(skippedLowSample)
                            .arg(minSamplesPerPoint()));
    }
    if (computedCount == 0)
    {
        out->gaps.append(QStringLiteral(
            "尚未计算掌握度：薄弱项为空不代表没有薄弱环节，请先在知识体系页执行一次掌握度计算。"));
    }
    else if (uncertainCount > 0)
    {
        out->gaps.append(QStringLiteral(
            "%1 个知识点答题证据不足（少于 3 次），按 B07 判定为「不确定」，"
            "不计入薄弱项。").arg(uncertainCount));
    }
    if (out->review.stateCount == 0)
    {
        out->gaps.append(QStringLiteral(
            "复习状态尚未登记：到期队列为空不代表已经复习完，需要先登记复习计划。"));
    }

    return domain::AppError::ok();
}

domain::AppError AnalysisService::analyze(qint64 subjectId, domain::AnalysisResult *out)
{
    return analyze(subjectId, QDate::currentDate(), 30, out);
}

} // namespace application
} // namespace kf
