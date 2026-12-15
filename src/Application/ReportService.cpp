#include "Application/ReportService.h"
#include "Application/AnalysisService.h"

#include "Infrastructure/SubjectRepository.h"

namespace kf
{
namespace application
{

ReportService::ReportService(infra::Database &db) : m_db(db)
{
}

int ReportService::windowDays(domain::ReportPeriod period)
{
    switch (period)
    {
    case domain::ReportPeriod::Day:   return 1;
    case domain::ReportPeriod::Week:  return 7;
    case domain::ReportPeriod::Month: return 30;
    }
    return 7;
}

domain::AppError ReportService::generate(qint64 subjectId, domain::ReportPeriod period,
                                         const QDate &today, domain::StudyReport *out)
{
    if (!out)
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("report generate: out is null"));
    if (subjectId <= 0 || !today.isValid())
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("report generate: subject and valid date required"));

    infra::SubjectRepository subjects(m_db);
    domain::Subject subject;
    domain::AppError err = subjects.findById(subjectId, &subject);
    if (!err.isOk())
        return err;

    AnalysisService analysis(m_db);
    domain::AnalysisResult result;
    err = analysis.analyze(subjectId, today, windowDays(period), &result);
    if (!err.isOk())
        return err;

    domain::StudyReport report;
    report.subjectId = subjectId;
    report.subjectName = subject.name;
    report.period = period;
    report.fromDate = result.fromDate;
    report.toDate = result.toDate;
    report.generatedAt = infra::Database::nowIsoUtc();
    report.gaps = result.gaps;
    for (const domain::MasteryScore &weak : result.weakPoints)
    {
        if (!weak.knowledgeName.isEmpty())
            report.weakPointNames.append(weak.knowledgeName);
    }

    for (const domain::ActivityDay &day : result.days)
    {
        domain::ReportRow row;
        row.date = day.date;
        row.studyMinutes = day.studyMinutes;
        row.tasksCompleted = day.tasksCompleted;
        row.answered = day.answered;
        row.correct = day.correct;
        // 样本 <3 的日期不编造正确率（-1 表示「样本不足」，CSV 里写「样本不足」）。
        row.accuracyPercent = day.answered >= AnalysisService::minSamplesPerPoint()
                                  ? (static_cast<double>(day.correct) / day.answered * 100.0)
                                  : -1.0;
        report.rows.append(row);

        report.totalStudyMinutes += day.studyMinutes;
        report.totalCompletedTasks += day.tasksCompleted;
        report.totalAnswered += day.answered;
        report.totalCorrect += day.correct;
    }
    report.activeDays = result.activeDays;
    // 无答题时正确率标记 -1（「样本不足」），不写 0% 冒充「答了但全错」。
    report.overallAccuracy = report.totalAnswered > 0
                                 ? static_cast<double>(report.totalCorrect) / report.totalAnswered * 100.0
                                 : -1.0;

    const int days = windowDays(period);
    const QString accuracyLabel = report.totalAnswered > 0
                                      ? QStringLiteral("%1%").arg(report.overallAccuracy, 0, 'f', 1)
                                      : QStringLiteral("样本不足");
    report.summary = QStringLiteral("%1：%2 天（%3 至 %4），学习 %5 分钟、完成 %6 项、"
                                    "答题 %7 题（正确 %8，正确率 %9），活跃 %10 天")
                         .arg(domain::reportPeriodLabel(period))
                         .arg(days)
                         .arg(report.fromDate.toString(QStringLiteral("yyyy-MM-dd")))
                         .arg(report.toDate.toString(QStringLiteral("yyyy-MM-dd")))
                         .arg(report.totalStudyMinutes)
                         .arg(report.totalCompletedTasks)
                         .arg(report.totalAnswered)
                         .arg(report.totalCorrect)
                         .arg(accuracyLabel)
                         .arg(report.activeDays);
    if (report.totalAnswered == 0)
        report.summary.append(QStringLiteral("；区间内没有答题记录，正确率不计算"));

    *out = report;
    return domain::AppError::ok();
}

} // namespace application
} // namespace kf
