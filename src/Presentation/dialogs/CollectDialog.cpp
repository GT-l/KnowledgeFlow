#include "CollectDialog.h"

#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include "../../Application/CollectService.h"
#include "../../Domain/Resource.h"
#include "../../Infrastructure/ResourceRepository.h"
#include "../Theme.h"

namespace kf
{
namespace presentation
{

CollectDialog::CollectDialog(application::CollectService *service,
                             infra::ResourceRepository *repo,
                             qint64 subjectId,
                             const QString &subjectName,
                             const QString &defaultKeyword,
                             QWidget *parent)
    : QDialog(parent), m_service(service), m_repo(repo), m_subjectId(subjectId)
{
    setWindowTitle(QStringLiteral("采集资料 · %1").arg(subjectName));
    resize(560, 520);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(24, 20, 24, 20);
    root->setSpacing(12);

    auto *hint = new QLabel(
        QStringLiteral("从公开来源检索并采集资料。采集结果保存到主题「%1」，可稍后在知识体系中整理。")
            .arg(subjectName), this);
    hint->setWordWrap(true);
    hint->setObjectName(QStringLiteral("hint"));
    root->addWidget(hint);

    // ---- 采集参数 ----
    auto *form = new QFormLayout();
    m_keywordEdit = new QLineEdit(defaultKeyword, this);
    m_keywordEdit->setPlaceholderText(QStringLiteral("输入检索关键词"));
    m_languageCombo = new QComboBox(this);
    m_languageCombo->addItem(QStringLiteral("中文"), QStringLiteral("zh"));
    m_languageCombo->addItem(QStringLiteral("英文"), QStringLiteral("en"));
    m_maxSpin = new QSpinBox(this);
    m_maxSpin->setRange(1, 10);
    m_maxSpin->setValue(5);
    form->addRow(QStringLiteral("关键词"), m_keywordEdit);
    form->addRow(QStringLiteral("语言"), m_languageCombo);
    form->addRow(QStringLiteral("最多采集"), m_maxSpin);
    root->addLayout(form);

    // ---- 操作按钮 ----
    auto *btnRow = new QHBoxLayout();
    m_startBtn = new QPushButton(QStringLiteral("开始采集"), this);
    m_startBtn->setObjectName(QStringLiteral("primary"));
    m_cancelBtn = new QPushButton(QStringLiteral("取消"), this);
    m_cancelBtn->setEnabled(false);
    m_closeBtn = new QPushButton(QStringLiteral("关闭"), this);
    btnRow->addWidget(m_startBtn);
    btnRow->addWidget(m_cancelBtn);
    btnRow->addWidget(m_closeBtn);
    btnRow->addStretch(1);
    root->addLayout(btnRow);

    // ---- 进度 ----
    m_progress = new QProgressBar(this);
    m_progress->setRange(0, 100);
    m_progress->setValue(0);
    root->addWidget(m_progress);

    m_status = new QLabel(QStringLiteral("尚未开始"), this);
    m_status->setObjectName(QStringLiteral("hint"));
    root->addWidget(m_status);

    // ---- 逐条结果 ----
    auto *resultTitle = new QLabel(QStringLiteral("已采集资料"), this);
    auto boldFont = resultTitle->font();
    boldFont.setBold(true);
    resultTitle->setFont(boldFont);
    root->addWidget(resultTitle);
    m_results = new QListWidget(this);
    m_results->setMinimumHeight(180);
    root->addWidget(m_results, 1);

    connect(m_startBtn, &QPushButton::clicked, this, &CollectDialog::onStartClicked);
    connect(m_cancelBtn, &QPushButton::clicked, this, &CollectDialog::onCancelClicked);
    connect(m_closeBtn, &QPushButton::clicked, this, &QDialog::reject);

    if (m_service)
    {
        connect(m_service, &application::CollectService::progress,
                this, &CollectDialog::onProgress);
        connect(m_service, &application::CollectService::finished,
                this, &CollectDialog::onFinished);
        connect(m_service, &application::CollectService::failed,
                this, &CollectDialog::onFailed);
        connect(m_service, &application::CollectService::cancelled,
                this, &CollectDialog::onCancelled);
    }

    refreshResults();
}

CollectDialog::~CollectDialog() = default;

void CollectDialog::onStartClicked()
{
    if (!m_service || m_busy)
        return;
    const QString keyword = m_keywordEdit->text().trimmed();
    if (keyword.isEmpty())
    {
        showStatus(QStringLiteral("请先输入关键词"));
        return;
    }
    if (m_service->isRunning())
    {
        showStatus(QStringLiteral("已有采集任务正在进行，请稍候"));
        return;
    }

    application::CollectRequest req;
    req.subjectId = m_subjectId;
    req.keyword = keyword;
    req.language = m_languageCombo->currentData().toString();
    req.maxResults = m_maxSpin->value();
    // 礼貌默认（0005 §3）：1s 间隔 / 1 次重试 / 1s 退避；生产走真实网络
    req.minIntervalMs = 1000;
    req.maxRetries = 1;
    req.retryBackoffMs = 1000;

    setBusy(true);
    m_progress->setValue(0);
    showStatus(QStringLiteral("正在检索并采集…"));
    m_service->start(req);
}

void CollectDialog::onCancelClicked()
{
    if (!m_service || !m_busy)
        return;
    showStatus(QStringLiteral("正在取消，已采集到的资料会保留…"));
    m_service->cancel();
    m_cancelBtn->setEnabled(false);
}

void CollectDialog::onProgress(int done, int total, const QString &currentTitle)
{
    if (total > 0)
        m_progress->setValue(static_cast<int>(100.0 * done / total));
    if (!currentTitle.isEmpty())
        showStatus(QStringLiteral("正在采集（%1/%2）：%3").arg(done).arg(total).arg(currentTitle));
    else
        showStatus(QStringLiteral("正在采集（%1/%2）").arg(done).arg(total));
}

void CollectDialog::onFinished(int saved, int failed)
{
    setBusy(false);
    m_progress->setValue(100);
    showStatus(QStringLiteral("采集完成：成功 %1 条，失败 %2 条").arg(saved).arg(failed));
    refreshResults();
}

void CollectDialog::onFailed(const domain::AppError &error)
{
    setBusy(false);
    showStatus(QStringLiteral("采集失败：%1").arg(error.userMessage()));
    refreshResults();
}

void CollectDialog::onCancelled(int saved)
{
    setBusy(false);
    showStatus(QStringLiteral("已取消，保留 %1 条已采集资料").arg(saved));
    refreshResults();
}

void CollectDialog::refreshResults()
{
    if (!m_repo)
        return;
    QList<domain::Resource> rows;
    if (!m_repo->listBySubject(m_subjectId, &rows).isOk())
        return;
    m_results->clear();
    for (const domain::Resource &r : rows)
    {
        const QString mark = r.status == domain::ResourceStatus::Failed
                                 ? QStringLiteral("失败")
                                 : domain::resourceStatusToString(r.status);
        QString text = QStringLiteral("[%1] %2").arg(mark, r.title);
        if (r.status == domain::ResourceStatus::Failed && !r.errorMessage.isEmpty())
            text += QStringLiteral(" — %1").arg(r.errorMessage);
        m_results->addItem(text);
    }
}

void CollectDialog::setBusy(bool busy)
{
    m_busy = busy;
    m_startBtn->setEnabled(!busy);
    m_cancelBtn->setEnabled(busy);
    m_keywordEdit->setEnabled(!busy);
    m_languageCombo->setEnabled(!busy);
    m_maxSpin->setEnabled(!busy);
}

void CollectDialog::showStatus(const QString &text)
{
    m_status->setText(text);
}

} // namespace presentation
} // namespace kf
