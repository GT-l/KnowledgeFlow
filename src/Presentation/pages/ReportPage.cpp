#include "Presentation/pages/ReportPage.h"

#include <QComboBox>
#include <QDate>
#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QShowEvent>
#include <QVBoxLayout>

#include "Application/ReportService.h"
#include "Application/SubjectService.h"
#include "Domain/Subject.h"
#include "Infrastructure/ReportExporter.h"
#include "Presentation/Theme.h"

namespace kf
{
namespace presentation
{

namespace
{

QString describeError(const domain::AppError &err)
{
    if (err.message().isEmpty())
        return err.userMessage();
    return QStringLiteral("%1（%2）").arg(err.userMessage(), err.message());
}

QString accuracyText(double percent)
{
    if (percent < 0.0)
        return QStringLiteral("样本不足");
    return QStringLiteral("%1%").arg(QString::number(percent, 'f', 1));
}

} // namespace

ReportPage::ReportPage(application::ReportService *reports,
                       application::SubjectService *subjects,
                       QWidget *parent)
    : QWidget(parent)
    , m_reports(reports)
    , m_subjects(subjects)
{
    setObjectName(QStringLiteral("reportPage"));
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(24, 20, 24, 20);
    outer->setSpacing(10);

    auto *title = new QLabel(QStringLiteral("学习报告"), this);
    title->setFont(Theme::fontTitle());
    outer->addWidget(title);

    auto *hint = new QLabel(
        QStringLiteral("日 / 周 / 月三种周期（固定窗口 1 / 7 / 30 天，含今天，按 UTC 日期聚合）。"
                       "数字直接来自学习统计；无答题时正确率显示「样本不足」而不是 0%。"
                       "报告即时生成不存档，导出 CSV / PDF 即留存；导出与预览使用同一份报告。"),
        this);
    hint->setFont(Theme::fontSecondary());
    hint->setWordWrap(true);
    outer->addWidget(hint);

    if (!m_reports || !m_subjects)
    {
        auto *unavailable = new QLabel(
            QStringLiteral("学习报告服务不可用：无法读取统计或导出文件（请检查本地数据库是否正常打开）。"),
            this);
        unavailable->setObjectName(QStringLiteral("reportUnavailable"));
        unavailable->setWordWrap(true);
        unavailable->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::error().name()));
        outer->addWidget(unavailable);
        outer->addStretch(1);
        return;
    }

    auto *controls = new QWidget(this);
    auto *controlLayout = new QHBoxLayout(controls);
    controlLayout->setContentsMargins(0, 0, 0, 0);
    controlLayout->setSpacing(8);

    auto *subjectLabel = new QLabel(QStringLiteral("主题"), controls);
    subjectLabel->setFont(Theme::fontSecondary());
    controlLayout->addWidget(subjectLabel);

    m_subjectCombo = new QComboBox(controls);
    m_subjectCombo->setObjectName(QStringLiteral("reportSubjectCombo"));
    m_subjectCombo->setMinimumWidth(150);
    connect(m_subjectCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        invalidatePreview();
        setStatus(QStringLiteral("主题已切换，请重新生成预览。"), false);
    });
    controlLayout->addWidget(m_subjectCombo, 1);

    auto *periodLabel = new QLabel(QStringLiteral("周期"), controls);
    periodLabel->setFont(Theme::fontSecondary());
    controlLayout->addWidget(periodLabel);

    m_periodCombo = new QComboBox(controls);
    m_periodCombo->setObjectName(QStringLiteral("reportPeriodCombo"));
    m_periodCombo->addItem(QStringLiteral("日报（最近 1 天）"),
                           static_cast<int>(domain::ReportPeriod::Day));
    m_periodCombo->addItem(QStringLiteral("周报（最近 7 天）"),
                           static_cast<int>(domain::ReportPeriod::Week));
    m_periodCombo->addItem(QStringLiteral("月报（最近 30 天）"),
                           static_cast<int>(domain::ReportPeriod::Month));
    m_periodCombo->setCurrentIndex(1);
    connect(m_periodCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        invalidatePreview();
        setStatus(QStringLiteral("周期已切换，请重新生成预览。"), false);
    });
    controlLayout->addWidget(m_periodCombo);

    m_generateButton = new QPushButton(QStringLiteral("生成预览"), controls);
    m_generateButton->setObjectName(QStringLiteral("reportGenerateButton"));
    m_generateButton->setCursor(Qt::PointingHandCursor);
    connect(m_generateButton, &QPushButton::clicked, this, [this] { generatePreview(); });
    controlLayout->addWidget(m_generateButton);

    m_csvButton = new QPushButton(QStringLiteral("导出 CSV…"), controls);
    m_csvButton->setObjectName(QStringLiteral("reportExportCsvButton"));
    m_csvButton->setCursor(Qt::PointingHandCursor);
    m_csvButton->setEnabled(false);
    connect(m_csvButton, &QPushButton::clicked, this, [this] { chooseExportCsv(); });
    controlLayout->addWidget(m_csvButton);

    m_pdfButton = new QPushButton(QStringLiteral("导出 PDF…"), controls);
    m_pdfButton->setObjectName(QStringLiteral("reportExportPdfButton"));
    m_pdfButton->setCursor(Qt::PointingHandCursor);
    m_pdfButton->setEnabled(false);
    connect(m_pdfButton, &QPushButton::clicked, this, [this] { chooseExportPdf(); });
    controlLayout->addWidget(m_pdfButton);

    outer->addWidget(controls);

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setObjectName(QStringLiteral("reportSummary"));
    m_summaryLabel->setFont(Theme::fontBody());
    m_summaryLabel->setWordWrap(true);
    m_summaryLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    outer->addWidget(m_summaryLabel);

    m_metaLabel = new QLabel(this);
    m_metaLabel->setObjectName(QStringLiteral("reportMeta"));
    m_metaLabel->setFont(Theme::fontSecondary());
    m_metaLabel->setWordWrap(true);
    m_metaLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    outer->addWidget(m_metaLabel);

    m_rowList = new QListWidget(this);
    m_rowList->setObjectName(QStringLiteral("reportRowList"));
    outer->addWidget(m_rowList, 1);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("reportStatus"));
    m_statusLabel->setWordWrap(true);
    m_statusLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    outer->addWidget(m_statusLabel);

    invalidatePreview();
    reloadSubjects();
}

void ReportPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    reloadSubjects();
}

qint64 ReportPage::selectedSubjectId() const
{
    return m_subjectCombo ? m_subjectCombo->currentData().toLongLong() : 0;
}

domain::ReportPeriod ReportPage::selectedPeriod() const
{
    if (!m_periodCombo)
        return domain::ReportPeriod::Week;
    return static_cast<domain::ReportPeriod>(m_periodCombo->currentData().toInt());
}

void ReportPage::reloadSubjects()
{
    if (!m_subjects || !m_subjectCombo)
        return;
    const qint64 previous = m_subjectCombo->currentData().toLongLong();
    QList<domain::Subject> subjects;
    const domain::AppError err = m_subjects->list(&subjects);

    m_subjectCombo->blockSignals(true);
    m_subjectCombo->clear();
    if (!err.isOk())
    {
        m_subjectCombo->addItem(QStringLiteral("读取主题失败"), qint64(0));
        setStatus(QStringLiteral("读取学习主题失败：%1").arg(describeError(err)), true);
    }
    else if (subjects.isEmpty())
    {
        m_subjectCombo->addItem(QStringLiteral("还没有学习主题"), qint64(0));
    }
    else
    {
        for (const domain::Subject &subject : subjects)
        {
            QString text = subject.name;
            if (subject.status == domain::SubjectStatus::Archived)
                text += QStringLiteral("（已归档）");
            else if (subject.status == domain::SubjectStatus::Paused)
                text += QStringLiteral("（已暂停）");
            m_subjectCombo->addItem(text, subject.id);
        }
    }
    if (previous > 0)
    {
        const int index = m_subjectCombo->findData(previous);
        if (index >= 0)
            m_subjectCombo->setCurrentIndex(index);
    }
    m_subjectCombo->blockSignals(false);

    const bool hasSubject = selectedSubjectId() > 0;
    if (m_generateButton)
        m_generateButton->setEnabled(hasSubject);
    if (selectedSubjectId() != previous)
        invalidatePreview();
}

void ReportPage::invalidatePreview()
{
    m_hasPreview = false;
    m_report = domain::StudyReport();
    if (m_summaryLabel)
        m_summaryLabel->setText(QStringLiteral("尚未生成预览。选择主题与周期后点「生成预览」。"));
    if (m_metaLabel)
        m_metaLabel->clear();
    if (m_rowList)
        m_rowList->clear();
    if (m_csvButton)
        m_csvButton->setEnabled(false);
    if (m_pdfButton)
        m_pdfButton->setEnabled(false);
}

bool ReportPage::generatePreview()
{
    if (!m_reports)
        return false;
    const qint64 subjectId = selectedSubjectId();
    if (subjectId <= 0)
    {
        invalidatePreview();
        setStatus(QStringLiteral("请先创建并选择一个学习主题，再生成报告。"), true);
        return false;
    }
    const domain::ReportPeriod period = selectedPeriod();
    domain::StudyReport report;
    const domain::AppError err =
        m_reports->generate(subjectId, period, QDate::currentDate(), &report);
    if (!err.isOk())
    {
        invalidatePreview();
        setStatus(QStringLiteral("生成报告失败：%1").arg(describeError(err)), true);
        return false;
    }
    m_report = report;
    m_hasPreview = true;
    displayReport(report);
    if (m_csvButton)
        m_csvButton->setEnabled(true);
    if (m_pdfButton)
        m_pdfButton->setEnabled(true);
    setStatus(QStringLiteral("已生成预览：%1（%2 至 %3，固定窗口 %4 天）。")
                  .arg(domain::reportPeriodLabel(report.period))
                  .arg(report.fromDate.toString(QStringLiteral("yyyy-MM-dd")))
                  .arg(report.toDate.toString(QStringLiteral("yyyy-MM-dd")))
                  .arg(application::ReportService::windowDays(report.period)),
              false);
    return true;
}

void ReportPage::displayReport(const domain::StudyReport &report)
{
    m_summaryLabel->setText(report.summary);

    const QString weakText = report.weakPointNames.isEmpty()
                                 ? QStringLiteral("（无）")
                                 : report.weakPointNames.join(QStringLiteral("、"));
    const QString gapsText = report.gaps.isEmpty() ? QStringLiteral("（无）")
                                                    : report.gaps.join(QStringLiteral("；"));
    m_metaLabel->setText(
        QStringLiteral("主题：%1 · 周期：%2（固定窗口 %3 天，%4 至 %5）\n"
                       "总学习 %6 分钟 · 完成任务 %7 · 答题 %8（正确 %9，正确率 %10）· 活跃天数 %11\n"
                       "薄弱知识点：%12\n数据缺口：%13")
            .arg(report.subjectName)
            .arg(domain::reportPeriodLabel(report.period))
            .arg(application::ReportService::windowDays(report.period))
            .arg(report.fromDate.toString(QStringLiteral("yyyy-MM-dd")))
            .arg(report.toDate.toString(QStringLiteral("yyyy-MM-dd")))
            .arg(report.totalStudyMinutes)
            .arg(report.totalCompletedTasks)
            .arg(report.totalAnswered)
            .arg(report.totalCorrect)
            .arg(accuracyText(report.overallAccuracy))
            .arg(report.activeDays)
            .arg(weakText, gapsText));

    m_rowList->clear();
    for (const domain::ReportRow &row : report.rows)
    {
        m_rowList->addItem(
            QStringLiteral("%1 · 学习 %2 分钟 · 完成任务 %3 · 答题 %4（正确 %5，正确率 %6）")
                .arg(row.date.toString(QStringLiteral("yyyy-MM-dd")))
                .arg(row.studyMinutes)
                .arg(row.tasksCompleted)
                .arg(row.answered)
                .arg(row.correct)
                .arg(accuracyText(row.accuracyPercent)));
    }
}

bool ReportPage::exportCurrent(domain::ExportFormat format, const QString &filePath)
{
    if (!m_hasPreview)
    {
        setStatus(QStringLiteral("请先生成预览，再导出（导出与预览使用同一份报告）。"), true);
        return false;
    }
    if (filePath.trimmed().isEmpty())
    {
        setStatus(QStringLiteral("导出失败：未指定导出文件路径。"), true);
        return false;
    }

    domain::ExportResult result;
    const domain::AppError err =
        format == domain::ExportFormat::Csv
            ? infra::ReportExporter::exportCsv(m_report, filePath, &result)
            : infra::ReportExporter::exportPdf(m_report, filePath, &result);
    if (!err.isOk())
    {
        setStatus(QStringLiteral("导出失败：%1").arg(describeError(err)), true);
        return false;
    }
    m_lastExportPath = result.filePath;
    const QString label = format == domain::ExportFormat::Csv
                              ? QStringLiteral("CSV")
                              : QStringLiteral("PDF");
    setStatus(QStringLiteral("已导出 %1：%2（%3 字节，%4 行）。")
                  .arg(label, result.filePath)
                  .arg(result.bytes)
                  .arg(result.rowCount),
              false);
    return true;
}

void ReportPage::chooseExportCsv()
{
    if (!m_hasPreview)
        return;
    const QString suggested =
        QDir::homePath() + QLatin1Char('/')
        + QStringLiteral("KnowledgeFlow-%1-%2-%3.csv")
              .arg(m_report.subjectName,
                   domain::reportPeriodToString(m_report.period),
                   m_report.toDate.toString(QStringLiteral("yyyyMMdd")));
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("导出 CSV 报告"), suggested, QStringLiteral("CSV 文件 (*.csv)"));
    if (path.isEmpty())
        return;
    exportCurrent(domain::ExportFormat::Csv, path);
}

void ReportPage::chooseExportPdf()
{
    if (!m_hasPreview)
        return;
    const QString suggested =
        QDir::homePath() + QLatin1Char('/')
        + QStringLiteral("KnowledgeFlow-%1-%2-%3.pdf")
              .arg(m_report.subjectName,
                   domain::reportPeriodToString(m_report.period),
                   m_report.toDate.toString(QStringLiteral("yyyyMMdd")));
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("导出 PDF 报告"), suggested, QStringLiteral("PDF 文件 (*.pdf)"));
    if (path.isEmpty())
        return;
    exportCurrent(domain::ExportFormat::Pdf, path);
}

void ReportPage::setStatus(const QString &text, bool error)
{
    if (!m_statusLabel)
        return;
    m_statusLabel->setText(text);
    m_statusLabel->setStyleSheet(
        text.isEmpty() ? QString()
                       : QStringLiteral("color: %1;")
                             .arg(error ? Theme::error().name() : Theme::textSecondary().name()));
}

} // namespace presentation
} // namespace kf
