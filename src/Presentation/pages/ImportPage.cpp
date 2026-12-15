#include "Presentation/pages/ImportPage.h"

#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QShowEvent>
#include <QVBoxLayout>

#include "Application/ImportService.h"
#include "Application/SubjectService.h"
#include "Domain/Import.h"
#include "Domain/Subject.h"
#include "Presentation/Theme.h"

namespace kf
{
namespace presentation
{

namespace
{

QString importStateLabel(domain::ImportState state)
{
    switch (state)
    {
    case domain::ImportState::Queued:    return QStringLiteral("排队中");
    case domain::ImportState::Running:   return QStringLiteral("导入中");
    case domain::ImportState::Completed: return QStringLiteral("已完成");
    case domain::ImportState::Failed:    return QStringLiteral("失败");
    case domain::ImportState::Cancelled: return QStringLiteral("已取消");
    }
    return QString();
}

QString jobRowText(const domain::ImportJob &job)
{
    QString text = QStringLiteral("#%1 [%2] %3（%4，第 %5 次）")
                       .arg(job.id)
                       .arg(importStateLabel(job.state))
                       .arg(job.fileName.isEmpty() ? job.filePath : job.fileName)
                       .arg(domain::importFileTypeToString(job.fileType))
                       .arg(job.attempts);
    if (job.duplicate)
        text += QStringLiteral(" · 重复内容（未新增资料，指向已有资料 #%1）").arg(job.resourceId);
    else if (job.state == domain::ImportState::Completed && job.resourceId > 0)
        text += QStringLiteral(" → 资料 #%1").arg(job.resourceId);
    if (job.state == domain::ImportState::Failed || !job.errorMessage.isEmpty())
        text += QStringLiteral("\n    原因：%1").arg(job.errorMessage.isEmpty()
                                                         ? QStringLiteral("（未记录）")
                                                         : job.errorMessage);
    return text;
}

} // namespace

ImportPage::ImportPage(application::ImportService *import,
                       application::SubjectService *subjects,
                       QWidget *parent)
    : QWidget(parent)
    , m_import(import)
    , m_subjects(subjects)
{
    setObjectName(QStringLiteral("importPage"));
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(24, 20, 24, 20);
    outer->setSpacing(10);

    auto *title = new QLabel(QStringLiteral("资料导入"), this);
    title->setFont(Theme::fontTitle());
    outer->addWidget(title);

    auto *hint = new QLabel(
        QStringLiteral("导入本地资料并复用解析管线：TXT / Markdown / HTML / PDF / DOCX / EPUB，"
                       "单文件上限 20 MB。PDF 需未加密且有文本层（扫描件不做 OCR）；"
                       "DOCX/EPUB 的表格结构不保留、图片不做 OCR；仅接受 UTF-8 与带 BOM 的 UTF-16。"
                       "失败原因会落库并显示在下方列表。"),
        this);
    hint->setFont(Theme::fontSecondary());
    hint->setWordWrap(true);
    outer->addWidget(hint);

    if (!m_import || !m_subjects)
    {
        auto *unavailable = new QLabel(
            QStringLiteral("导入服务不可用：读不到本地数据，无法导入资料。"), this);
        unavailable->setObjectName(QStringLiteral("importUnavailable"));
        unavailable->setProperty("state", QStringLiteral("error"));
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

    m_subjectCombo = new QComboBox(controls);
    m_subjectCombo->setObjectName(QStringLiteral("importSubjectCombo"));
    controlLayout->addWidget(m_subjectCombo);

    m_chooseButton = new QPushButton(QStringLiteral("选择文件并导入…"), controls);
    m_chooseButton->setObjectName(QStringLiteral("importChooseButton"));
    controlLayout->addWidget(m_chooseButton);

    m_refreshButton = new QPushButton(QStringLiteral("刷新列表"), controls);
    m_refreshButton->setObjectName(QStringLiteral("importRefreshButton"));
    controlLayout->addWidget(m_refreshButton);
    controlLayout->addStretch(1);
    outer->addWidget(controls);

    m_jobList = new QListWidget(this);
    m_jobList->setObjectName(QStringLiteral("importJobList"));
    m_jobList->setWordWrap(true);
    outer->addWidget(m_jobList, 1);

    auto *jobActions = new QWidget(this);
    auto *jobLayout = new QHBoxLayout(jobActions);
    jobLayout->setContentsMargins(0, 0, 0, 0);
    jobLayout->setSpacing(8);
    m_retryButton = new QPushButton(QStringLiteral("重试所选"), jobActions);
    m_retryButton->setObjectName(QStringLiteral("importRetryButton"));
    jobLayout->addWidget(m_retryButton);
    m_cancelButton = new QPushButton(QStringLiteral("取消所选"), jobActions);
    m_cancelButton->setObjectName(QStringLiteral("importCancelButton"));
    jobLayout->addWidget(m_cancelButton);
    jobLayout->addStretch(1);
    outer->addWidget(jobActions);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("importStatus"));
    m_statusLabel->setWordWrap(true);
    m_statusLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    outer->addWidget(m_statusLabel);

    connect(m_subjectCombo, &QComboBox::currentIndexChanged, this,
            [this](int) { reloadJobs(); });
    connect(m_chooseButton, &QPushButton::clicked, this, &ImportPage::chooseFiles);
    connect(m_refreshButton, &QPushButton::clicked, this, [this] {
        reloadSubjects();
        reloadJobs();
    });
    connect(m_retryButton, &QPushButton::clicked, this, [this] { retrySelected(); });
    connect(m_cancelButton, &QPushButton::clicked, this, [this] { cancelSelected(); });

    reloadSubjects();
}

void ImportPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    reloadSubjects();
    reloadJobs();
}

void ImportPage::reloadSubjects()
{
    if (!m_subjects || !m_subjectCombo)
        return;
    const qint64 previous = selectedSubjectId();
    m_subjectCombo->blockSignals(true);
    m_subjectCombo->clear();
    QList<domain::Subject> list;
    int count = 0;
    const domain::AppError err = m_subjects->list(&count, &list);
    if (!err.isOk())
    {
        m_subjectCombo->blockSignals(false);
        setStatus(QStringLiteral("读取学习主题失败：%1").arg(err.message()), true);
        if (m_chooseButton)
            m_chooseButton->setEnabled(false);
        return;
    }
    for (const domain::Subject &subject : list)
    {
        QString name = subject.name;
        if (subject.status != domain::SubjectStatus::Active)
            name += QStringLiteral("（%1）").arg(
                subject.status == domain::SubjectStatus::Archived ? QStringLiteral("已归档")
                                                                  : QStringLiteral("已暂停"));
        m_subjectCombo->addItem(name, subject.id);
    }
    int selectIndex = m_subjectCombo->findData(previous);
    if (selectIndex < 0 && m_subjectCombo->count() > 0)
        selectIndex = 0;
    if (selectIndex >= 0)
        m_subjectCombo->setCurrentIndex(selectIndex);
    m_subjectCombo->blockSignals(false);

    const bool hasSubject = m_subjectCombo->count() > 0;
    if (m_chooseButton)
        m_chooseButton->setEnabled(hasSubject);
    if (!hasSubject)
        setStatus(QStringLiteral("还没有学习主题：请先在「学习主题」创建主题，再导入资料。"), true);
}

void ImportPage::reloadJobs()
{
    if (!m_jobList || !m_import)
        return;
    m_jobList->clear();
    const qint64 subjectId = selectedSubjectId();
    if (subjectId <= 0)
        return;
    QList<domain::ImportJob> jobs;
    const domain::AppError err = m_import->list(subjectId, &jobs);
    if (!err.isOk())
    {
        setStatus(QStringLiteral("读取导入任务失败：%1").arg(err.message()), true);
        return;
    }
    for (const domain::ImportJob &job : jobs)
    {
        auto *item = new QListWidgetItem(jobRowText(job), m_jobList);
        item->setData(Qt::UserRole, job.id);
    }
    if (jobs.isEmpty() && m_statusLabel && m_statusLabel->text().isEmpty())
        setStatus(QStringLiteral("该主题还没有导入任务。"), false);
}

qint64 ImportPage::selectedSubjectId() const
{
    if (!m_subjectCombo || m_subjectCombo->currentIndex() < 0)
        return 0;
    return m_subjectCombo->currentData().toLongLong();
}

qint64 ImportPage::selectedJobId() const
{
    if (!m_jobList || !m_jobList->currentItem())
        return 0;
    return m_jobList->currentItem()->data(Qt::UserRole).toLongLong();
}

void ImportPage::setStatus(const QString &text, bool error)
{
    if (!m_statusLabel)
        return;
    m_statusLabel->setText(text);
    m_statusLabel->setStyleSheet(QStringLiteral("color: %1;")
                                     .arg(error ? Theme::error().name() : Theme::textPrimary().name()));
}

void ImportPage::chooseFiles()
{
    const QStringList paths = QFileDialog::getOpenFileNames(
        this, QStringLiteral("选择要导入的本地资料"), QString(),
        QStringLiteral("支持的格式 (*.txt *.md *.markdown *.html *.htm *.pdf *.docx *.epub);;"
                       "所有文件 (*)"));
    if (!paths.isEmpty())
        importFiles(paths);
}

int ImportPage::importFiles(const QStringList &paths)
{
    if (!m_import || !m_subjectCombo || !m_statusLabel)
        return 0;
    const qint64 subjectId = selectedSubjectId();
    if (subjectId <= 0)
    {
        setStatus(QStringLiteral("导入失败：请先选择学习主题。"), true);
        return 0;
    }
    if (paths.isEmpty())
    {
        setStatus(QStringLiteral("未选择任何文件。"), true);
        return 0;
    }

    int succeeded = 0;
    QStringList lines;
    for (const QString &path : paths)
    {
        const QString fileName = QFileInfo(path).fileName();
        qint64 jobId = 0;
        domain::AppError err = m_import->enqueue(subjectId, path, &jobId);
        if (!err.isOk())
        {
            lines << QStringLiteral("失败：%1 —— %2").arg(fileName, err.message());
            continue;
        }
        domain::ImportJob job;
        err = m_import->run(jobId, &job);
        if (err.isOk())
        {
            ++succeeded;
            if (job.duplicate)
                lines << QStringLiteral("完成（重复内容，未新增资料）：%1 → 资料 #%2")
                             .arg(fileName)
                             .arg(job.resourceId);
            else
                lines << QStringLiteral("完成：%1 → 资料 #%2").arg(fileName).arg(job.resourceId);
        }
        else
        {
            lines << QStringLiteral("失败：%1 —— %2").arg(
                fileName, job.errorMessage.isEmpty() ? err.message() : job.errorMessage);
        }
    }

    reloadJobs();
    setStatus(QStringLiteral("本次处理 %1 个文件：成功 %2，失败 %3")
                  .arg(paths.size())
                  .arg(succeeded)
                  .arg(paths.size() - succeeded) +
                  QStringLiteral("\n") + lines.join(QLatin1Char('\n')),
              succeeded != paths.size());
    return succeeded;
}

bool ImportPage::retrySelected()
{
    if (!m_import || !m_statusLabel)
        return false;
    const qint64 jobId = selectedJobId();
    if (jobId <= 0)
    {
        setStatus(QStringLiteral("请先在列表中选择一个导入任务。"), true);
        return false;
    }
    domain::AppError err = m_import->retry(jobId);
    if (!err.isOk())
    {
        setStatus(QStringLiteral("无法重试任务 #%1：%2").arg(jobId).arg(err.message()), true);
        reloadJobs();
        return false;
    }
    domain::ImportJob job;
    err = m_import->run(jobId, &job);
    reloadJobs();
    if (err.isOk())
    {
        setStatus(QStringLiteral("任务 #%1 重试完成。").arg(jobId), false);
        return true;
    }
    setStatus(QStringLiteral("任务 #%1 重试后仍失败：%2")
                  .arg(jobId)
                  .arg(job.errorMessage.isEmpty() ? err.message() : job.errorMessage),
              true);
    return false;
}

bool ImportPage::cancelSelected()
{
    if (!m_import || !m_statusLabel)
        return false;
    const qint64 jobId = selectedJobId();
    if (jobId <= 0)
    {
        setStatus(QStringLiteral("请先在列表中选择一个导入任务。"), true);
        return false;
    }
    const domain::AppError err = m_import->cancel(jobId);
    reloadJobs();
    if (!err.isOk())
    {
        setStatus(QStringLiteral("无法取消任务 #%1：%2").arg(jobId).arg(err.message()), true);
        return false;
    }
    setStatus(QStringLiteral("任务 #%1 已取消。").arg(jobId), false);
    return true;
}

} // namespace presentation
} // namespace kf
