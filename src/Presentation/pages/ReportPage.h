#pragma once

#include <QWidget>

#include "Domain/Report.h"

class QComboBox;
class QLabel;
class QListWidget;
class QPushButton;
class QShowEvent;

namespace kf
{
namespace application
{
class ReportService;
class SubjectService;
}
}

namespace kf
{
namespace presentation
{

/**
 * @brief D05 学习报告与导出页（C06 学习报告接入界面）。
 *
 * 口径：
 *  - 预览与导出的所有数字来自 ReportService（复用 B10 真实统计，界面不重算）；
 *  - 周期是固定窗口（日 1 / 周 7 / 月 30 天，含今天）；无答题时正确率显示「样本不足」，
 *    不显示 0%；
 *  - 导出前必须先生成预览；导出使用与预览**同一份** StudyReport，保证文件与屏幕一致；
 *  - CSV 带 UTF-8 BOM，PDF 用 QtGui（系统字体）；空数据也生成真实文件；
 *  - 报告不落库（即时生成），导出文件即留存；
 *  - 服务不可用时明说「不可用」且不建按钮。
 */
class ReportPage : public QWidget
{
    Q_OBJECT

public:
    ReportPage(application::ReportService *reports,
               application::SubjectService *subjects,
               QWidget *parent = nullptr);

    void reloadSubjects();
    /// 生成当前所选主题 / 周期的报告预览（不导出）。
    bool generatePreview();
    /// 把当前预览对应的报告导出为 CSV / PDF（未生成预览时拒绝）。
    bool exportCurrent(domain::ExportFormat format, const QString &filePath);

    QString lastExportPath() const { return m_lastExportPath; }

protected:
    void showEvent(QShowEvent *event) override;

private:
    void chooseExportCsv();
    void chooseExportPdf();
    void invalidatePreview();
    qint64 selectedSubjectId() const;
    domain::ReportPeriod selectedPeriod() const;
    void displayReport(const domain::StudyReport &report);
    void setStatus(const QString &text, bool error);

    application::ReportService *m_reports = nullptr;
    application::SubjectService *m_subjects = nullptr;

    QComboBox *m_subjectCombo = nullptr;
    QComboBox *m_periodCombo = nullptr;
    QPushButton *m_generateButton = nullptr;
    QPushButton *m_csvButton = nullptr;
    QPushButton *m_pdfButton = nullptr;

    QLabel *m_summaryLabel = nullptr;
    QLabel *m_metaLabel = nullptr;
    QListWidget *m_rowList = nullptr;
    QLabel *m_statusLabel = nullptr;

    domain::StudyReport m_report;
    bool m_hasPreview = false;
    QString m_lastExportPath;
};

} // namespace presentation
} // namespace kf
