#include "SubjectDialog.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include "../../Application/SubjectService.h"
#include "../../Domain/Subject.h"
#include "../Theme.h"

namespace kf
{
namespace presentation
{

SubjectDialog::SubjectDialog(application::SubjectService *service,
                             const domain::Subject *subject, QWidget *parent)
    : QDialog(parent), m_service(service)
{
    setWindowTitle(subject ? QStringLiteral("编辑主题") : QStringLiteral("新建学习主题"));
    setMinimumWidth(420);

    auto *lay = new QVBoxLayout(this);
    auto *form = new QFormLayout();
    form->setLabelAlignment(Qt::AlignRight);

    m_name = new QLineEdit(this);
    m_keyword = new QLineEdit(this);
    m_description = new QPlainTextEdit(this);
    m_description->setFixedHeight(72);
    m_description->setPlaceholderText(QStringLiteral("可选：这个主题想达成什么目标？"));

    form->addRow(QStringLiteral("名称 *"), m_name);
    form->addRow(QStringLiteral("关键词"), m_keyword);
    form->addRow(QStringLiteral("描述"), m_description);
    lay->addLayout(form);

    m_errorLabel = new QLabel(this);
    m_errorLabel->setObjectName(QStringLiteral("hint"));
    m_errorLabel->setStyleSheet(QStringLiteral("color: %1;")
        .arg(Theme::error().name()));
    m_errorLabel->setWordWrap(true);
    m_errorLabel->hide();
    lay->addWidget(m_errorLabel);

    auto *buttons = new QDialogButtonBox(this);
    m_okButton = buttons->addButton(QStringLiteral("保存"),
                                    QDialogButtonBox::AcceptRole);
    buttons->addButton(QStringLiteral("取消"), QDialogButtonBox::RejectRole);
    connect(buttons, &QDialogButtonBox::accepted, this, &SubjectDialog::submit);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    lay->addWidget(buttons);

    if (subject)
    {
        m_editId = subject->id;
        m_name->setText(subject->name);
        m_keyword->setText(subject->keyword);
        m_description->setPlainText(subject->description);
    }
}

void SubjectDialog::submit()
{
    m_errorLabel->hide();

    domain::AppError err;
    if (m_editId > 0)
        err = m_service->edit(m_editId, m_name->text(), m_keyword->text(),
                              m_description->toPlainText());
    else
        err = m_service->create(m_name->text(), m_keyword->text(),
                                m_description->toPlainText(), nullptr);

    if (!err.isOk())
    {
        m_errorLabel->setText(err.userMessage().isEmpty() ? err.message()
                                                          : err.userMessage());
        m_errorLabel->show();
        return;
    }
    accept();
}

} // namespace presentation
} // namespace kf
