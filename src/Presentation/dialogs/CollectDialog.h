#pragma once

#include <QDialog>

#include "Domain/AppError.h"

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QProgressBar;
class QPushButton;
class QSpinBox;

namespace kf
{
namespace application
{
class CollectService;
}
namespace infra
{
class ResourceRepository;
}
}

namespace kf
{
namespace presentation
{

/**
 * @brief 资料采集对话框（A05）：从某一主题发起网络采集，展示真实进度与逐条结果。
 *
 * 所有数据经 CollectService（Application 层）与 ResourceRepository 获取，UI 不直连网络/DB。
 * 采集在 worker 线程执行，本对话框通过信号接收进度（Qt 自动 queued），可随时取消。
 */
class CollectDialog : public QDialog
{
    Q_OBJECT

public:
    explicit CollectDialog(application::CollectService *service,
                           infra::ResourceRepository *repo,
                           qint64 subjectId,
                           const QString &subjectName,
                           const QString &defaultKeyword,
                           QWidget *parent = nullptr);
    ~CollectDialog() override;

private slots:
    void onStartClicked();
    void onCancelClicked();
    void onProgress(int done, int total, const QString &currentTitle);
    void onFinished(int saved, int failed);
    void onFailed(const domain::AppError &error);
    void onCancelled(int saved);
    void refreshResults();

private:
    void setBusy(bool busy);
    void showStatus(const QString &text);

    application::CollectService *m_service = nullptr;
    infra::ResourceRepository *m_repo = nullptr;
    qint64 m_subjectId = 0;

    QLineEdit *m_keywordEdit = nullptr;
    QComboBox *m_languageCombo = nullptr;
    QSpinBox *m_maxSpin = nullptr;
    QPushButton *m_startBtn = nullptr;
    QPushButton *m_cancelBtn = nullptr;
    QPushButton *m_closeBtn = nullptr;
    QProgressBar *m_progress = nullptr;
    QListWidget *m_results = nullptr;
    QLabel *m_status = nullptr;
    bool m_busy = false;
};

} // namespace presentation
} // namespace kf
