#include "Infrastructure/ReportExporter.h"

#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QPainter>
#include <QPdfWriter>
#include <QTextStream>

namespace kf
{
namespace infra
{

namespace
{

QString accuracyText(double percent)
{
    return percent < 0 ? QStringLiteral("样本不足")
                       : QStringLiteral("%1%").arg(percent, 0, 'f', 1);
}

domain::AppError fileFailure(const QString &message)
{
    return domain::AppError(domain::ErrorCode::FileSystemError, message);
}

} // namespace

QString ReportExporter::escapeCsv(const QString &value)
{
    if (!value.contains(QLatin1Char(',')) && !value.contains(QLatin1Char('"'))
        && !value.contains(QLatin1Char('\n')) && !value.contains(QLatin1Char('\r')))
        return value;
    QString escaped = value;
    escaped.replace(QLatin1Char('"'), QStringLiteral("\"\""));
    return QLatin1Char('"') + escaped + QLatin1Char('"');
}

domain::AppError ReportExporter::exportCsv(const domain::StudyReport &report,
                                           const QString &filePath,
                                           domain::ExportResult *out)
{
    if (filePath.isEmpty())
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("exportCsv: empty path"));

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly))
        return fileFailure(QStringLiteral("无法写入 CSV：%1").arg(file.errorString()));

    QString content;
    content += QStringLiteral("主题,%1\n").arg(escapeCsv(report.subjectName));
    content += QStringLiteral("周期,%1\n").arg(escapeCsv(domain::reportPeriodLabel(report.period)));
    content += QStringLiteral("区间,%1 至 %2\n")
                   .arg(report.fromDate.toString(QStringLiteral("yyyy-MM-dd")),
                        report.toDate.toString(QStringLiteral("yyyy-MM-dd")));
    content += QStringLiteral("生成时间,%1\n").arg(report.generatedAt);
    content += QStringLiteral("总学习分钟,%1\n").arg(report.totalStudyMinutes);
    content += QStringLiteral("完成任务,%1\n").arg(report.totalCompletedTasks);
    content += QStringLiteral("答题数,%1\n").arg(report.totalAnswered);
    content += QStringLiteral("正确数,%1\n").arg(report.totalCorrect);
    content += QStringLiteral("正确率,%1\n").arg(accuracyText(report.overallAccuracy));
    content += QStringLiteral("活跃天数,%1\n").arg(report.activeDays);
    for (const QString &gap : report.gaps)
        content += QStringLiteral("数据缺口,%1\n").arg(escapeCsv(gap));
    for (const QString &weak : report.weakPointNames)
        content += QStringLiteral("薄弱知识点,%1\n").arg(escapeCsv(weak));

    content += QStringLiteral("\n日期,学习分钟,完成任务,答题数,正确数,正确率\n");
    for (const domain::ReportRow &row : report.rows)
    {
        content += QStringLiteral("%1,%2,%3,%4,%5,%6\n")
                       .arg(row.date.toString(QStringLiteral("yyyy-MM-dd")))
                       .arg(row.studyMinutes)
                       .arg(row.tasksCompleted)
                       .arg(row.answered)
                       .arg(row.correct)
                       .arg(accuracyText(row.accuracyPercent));
    }
    if (report.rows.isEmpty())
        content += QStringLiteral("（区间内无活动记录）\n");

    QByteArray bytes = content.toUtf8();
    // BOM：Excel 识别 UTF-8 中文。
    const QByteArray utf8Bom("\xEF\xBB\xBF", 3);
    bytes.prepend(utf8Bom);
    if (file.write(bytes) != bytes.size())
    {
        file.close();
        return fileFailure(QStringLiteral("CSV 写入不完整：%1").arg(filePath));
    }
    file.close();

    if (out)
    {
        out->filePath = QFileInfo(filePath).absoluteFilePath();
        out->bytes = bytes.size();
        out->rowCount = report.rows.size();
        out->format = domain::ExportFormat::Csv;
        out->summary = QStringLiteral("CSV 导出 %1 天明细，%2 字节").arg(report.rows.size()).arg(bytes.size());
    }
    return domain::AppError::ok();
}

domain::AppError ReportExporter::exportPdf(const domain::StudyReport &report,
                                           const QString &filePath,
                                           domain::ExportResult *out)
{
    if (filePath.isEmpty())
        return domain::AppError(domain::ErrorCode::InvalidArgument,
                                QStringLiteral("exportPdf: empty path"));

    QPdfWriter writer(filePath);
    writer.setTitle(QStringLiteral("%1 - %2")
                        .arg(report.subjectName, domain::reportPeriodLabel(report.period)));
    writer.setPageSize(QPageSize(QPageSize::A4));
    writer.setResolution(96);

    QPainter painter(&writer);
    if (!painter.isActive())
        return fileFailure(QStringLiteral("无法创建 PDF：%1").arg(filePath));

    QFont titleFont = painter.font();
    titleFont.setPointSize(18);
    titleFont.setBold(true);
    QFont bodyFont = painter.font();
    bodyFont.setPointSize(10);

    int y = 40;
    const int left = 40;
    const int lineHeight = 18;
    const auto writeLine = [&](const QString &text, const QFont &font) {
        painter.setFont(font);
        painter.drawText(left, y, text);
        y += lineHeight;
    };

    writeLine(QStringLiteral("%1 · %2").arg(report.subjectName,
                                            domain::reportPeriodLabel(report.period)), titleFont);
    y += 8;
    writeLine(QStringLiteral("区间：%1 至 %2")
                  .arg(report.fromDate.toString(QStringLiteral("yyyy-MM-dd")),
                       report.toDate.toString(QStringLiteral("yyyy-MM-dd"))), bodyFont);
    writeLine(report.summary, bodyFont);
    for (const QString &weak : report.weakPointNames)
        writeLine(QStringLiteral("薄弱知识点：%1").arg(weak), bodyFont);
    for (const QString &gap : report.gaps)
        writeLine(QStringLiteral("数据缺口：%1").arg(gap), bodyFont);

    y += 8;
    writeLine(QStringLiteral("日期        学习分  完成  答题  正确  正确率"), bodyFont);
    for (const domain::ReportRow &row : report.rows)
    {
        if (y > writer.height() - 60)
        {
            writer.newPage();
            y = 40;
            writeLine(QStringLiteral("日期        学习分  完成  答题  正确  正确率"), bodyFont);
        }
        writeLine(QStringLiteral("%1  %2  %3  %4  %5  %6")
                      .arg(row.date.toString(QStringLiteral("yyyy-MM-dd")))
                      .arg(row.studyMinutes, 5)
                      .arg(row.tasksCompleted, 4)
                      .arg(row.answered, 4)
                      .arg(row.correct, 4)
                      .arg(accuracyText(row.accuracyPercent)), bodyFont);
    }
    if (report.rows.isEmpty())
        writeLine(QStringLiteral("（区间内无活动记录）"), bodyFont);
    painter.end();

    const QFileInfo info(filePath);
    if (!info.exists() || info.size() <= 0)
        return fileFailure(QStringLiteral("PDF 未生成：%1").arg(filePath));
    if (out)
    {
        out->filePath = info.absoluteFilePath();
        out->bytes = info.size();
        out->rowCount = report.rows.size();
        out->format = domain::ExportFormat::Pdf;
        out->summary = QStringLiteral("PDF 导出 %1 天明细，%2 字节").arg(report.rows.size()).arg(info.size());
    }
    return domain::AppError::ok();
}

} // namespace infra
} // namespace kf
