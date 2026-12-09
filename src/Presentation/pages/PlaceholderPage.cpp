#include "PlaceholderPage.h"

#include "../Theme.h"

#include <QLabel>
#include <QVBoxLayout>

namespace kf
{
namespace presentation
{

PlaceholderPage::PlaceholderPage(const QString &title, const QString &batchInfo, QWidget *parent)
    : QWidget(parent)
{
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(32, 28, 32, 28);
    lay->setSpacing(12);

    auto *titleLabel = new QLabel(title, this);
    titleLabel->setObjectName(QStringLiteral("pageTitle"));
    titleLabel->setFont(Theme::fontTitle());
    lay->addWidget(titleLabel);

    auto *info = new QLabel(this);
    info->setObjectName(QStringLiteral("pageSubtitle"));
    info->setText(QStringLiteral("此功能属于批次 %1，尚未实现。").arg(batchInfo));
    lay->addWidget(info);

    auto *note = new QLabel(this);
    note->setObjectName(QStringLiteral("hint"));
    note->setWordWrap(true);
    note->setText(QStringLiteral(
        "当前为开发中占位页。为避免虚假成功状态，本页不显示任何统计数据或占位内容；"
        "对应批次完成后此页面将接入真实功能。"));
    lay->addWidget(note);
    lay->addStretch(1);
}

} // namespace presentation
} // namespace kf
