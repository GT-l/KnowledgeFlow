#pragma once

#include <QDialog>

class QLineEdit;
class QPlainTextEdit;
class QLabel;
class QPushButton;

namespace kf
{
namespace application
{
class SubjectService;
}
namespace domain
{
struct Subject;
}
}

namespace kf
{
namespace presentation
{

/**
 * @brief 新建/编辑主题对话框（A04）。校验失败就地显示原因，不弹窗轰炸。
 */
class SubjectDialog : public QDialog
{
    Q_OBJECT

public:
    /// subject 为空 → 新建模式；否则编辑该主题。
    explicit SubjectDialog(application::SubjectService *service,
                           const domain::Subject *subject = nullptr,
                           QWidget *parent = nullptr);

private slots:
    void submit();

private:
    application::SubjectService *m_service = nullptr;
    qint64 m_editId = 0;
    QLineEdit *m_name = nullptr;
    QLineEdit *m_keyword = nullptr;
    QPlainTextEdit *m_description = nullptr;
    QLabel *m_errorLabel = nullptr;
    QPushButton *m_okButton = nullptr;
};

} // namespace presentation
} // namespace kf
