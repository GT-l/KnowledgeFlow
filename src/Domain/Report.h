#pragma once

#include <QDate>
#include <QList>
#include <QString>
#include <QStringList>

namespace kf
{
namespace domain
{

/**
 * @brief C06 学习报告领域类型。
 *
 * 报告是 AnalysisResult 的「面向人」投影：日/周/月三种周期，
 * 所有数字直接来自 B10 的真实聚合，不在报告层重算或插值。
 * 导出必须与库内统计一致，空数据/特殊字符如实处理。
 */

enum class ReportPeriod
{
    Day = 0,
    Week,
    Month
};

inline QString reportPeriodToString(ReportPeriod period)
{
    switch (period)
    {
    case ReportPeriod::Day:   return QStringLiteral("day");
    case ReportPeriod::Week:  return QStringLiteral("week");
    case ReportPeriod::Month: return QStringLiteral("month");
    }
    return QStringLiteral("day");
}

inline bool reportPeriodFromString(const QString &text, ReportPeriod *out)
{
    if (!out)
        return false;
    if (text == QStringLiteral("day"))   { *out = ReportPeriod::Day; return true; }
    if (text == QStringLiteral("week"))  { *out = ReportPeriod::Week; return true; }
    if (text == QStringLiteral("month")) { *out = ReportPeriod::Month; return true; }
    return false;
}

inline QString reportPeriodLabel(ReportPeriod period)
{
    switch (period)
    {
    case ReportPeriod::Day:   return QStringLiteral("日报");
    case ReportPeriod::Week:  return QStringLiteral("周报");
    case ReportPeriod::Month: return QStringLiteral("月报");
    }
    return QStringLiteral("日报");
}

enum class ExportFormat
{
    Csv = 0,
    Pdf
};

/// 报告中的一行活动明细（对应 CSV 的一行）。
struct ReportRow
{
    QDate date;
    int studyMinutes = 0;
    int tasksCompleted = 0;
    int answered = 0;
    int correct = 0;
    double accuracyPercent = 0.0; ///< 样本不足为 -1（不编造 0%）
};

/// 一份学习报告。
struct StudyReport
{
    qint64 subjectId = 0;
    QString subjectName;
    ReportPeriod period = ReportPeriod::Week;
    QDate fromDate;
    QDate toDate;
    int totalStudyMinutes = 0;
    int totalCompletedTasks = 0;
    int totalAnswered = 0;
    int totalCorrect = 0;
    double overallAccuracy = 0.0;
    int activeDays = 0;
    QStringList weakPointNames;
    QStringList gaps;
    QList<ReportRow> rows;
    QString generatedAt;
    QString summary;
};

/// 一次导出的结果（含落盘路径与写入字节数，可复查）。
struct ExportResult
{
    QString filePath;
    qint64 bytes = 0;
    int rowCount = 0;
    ExportFormat format = ExportFormat::Csv;
    QString summary;
};

} // namespace domain
} // namespace kf
