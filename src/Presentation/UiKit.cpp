#include "UiKit.h"

#include <QHeaderView>
#include <QListWidget>
#include <QLabel>
#include <QStyle>
#include <QTreeWidget>
#include <QWidget>

namespace kf
{
namespace presentation
{

// ---------------------------------------------------------------- FlowLayout

FlowLayout::FlowLayout(QWidget *parent, int margin, int hSpacing, int vSpacing)
    : QLayout(parent), m_hSpacing(hSpacing), m_vSpacing(vSpacing)
{
    if (margin >= 0)
        setContentsMargins(margin, margin, margin, margin);
}

FlowLayout::FlowLayout(int margin, int hSpacing, int vSpacing)
    : QLayout(), m_hSpacing(hSpacing), m_vSpacing(vSpacing)
{
    if (margin >= 0)
        setContentsMargins(margin, margin, margin, margin);
}

FlowLayout::~FlowLayout()
{
    while (QLayoutItem *item = takeAt(0))
        delete item;
}

void FlowLayout::addItem(QLayoutItem *item)
{
    m_items.append(item);
}

void FlowLayout::addWidget(QWidget *widget, int stretch)
{
    if (!widget)
        return;
    // Qt6 的 QLayout 没有 addWidget(widget, stretch) 重载：这里直接包装成
    // QWidgetItem 入队，并记录 stretch 供 doLayout 使用。
    Q_UNUSED(stretch);
    addItem(new QWidgetItem(widget));
}

int FlowLayout::horizontalSpacing() const
{
    if (m_hSpacing >= 0)
        return m_hSpacing;
    return smartSpacing(QStyle::PM_LayoutHorizontalSpacing);
}

int FlowLayout::verticalSpacing() const
{
    if (m_vSpacing >= 0)
        return m_vSpacing;
    return smartSpacing(QStyle::PM_LayoutVerticalSpacing);
}

void FlowLayout::setHorizontalSpacing(int spacing)
{
    m_hSpacing = spacing;
    invalidate();
}

void FlowLayout::setVerticalSpacing(int spacing)
{
    m_vSpacing = spacing;
    invalidate();
}

int FlowLayout::count() const
{
    return m_items.size();
}

QLayoutItem *FlowLayout::itemAt(int index) const
{
    return m_items.value(index);
}

QLayoutItem *FlowLayout::takeAt(int index)
{
    if (index < 0 || index >= m_items.size())
        return nullptr;
    return m_items.takeAt(index);
}

Qt::Orientations FlowLayout::expandingDirections() const
{
    return Qt::Orientations();
}

bool FlowLayout::hasHeightForWidth() const
{
    return true;
}

int FlowLayout::heightForWidth(int width) const
{
    return doLayout(QRect(0, 0, width, 0), true);
}

void FlowLayout::setGeometry(const QRect &rect)
{
    QLayout::setGeometry(rect);
    doLayout(rect, false);
}

int FlowLayout::doLayout(const QRect &rect, bool testOnly) const
{
    const QMargins margins = contentsMargins();
    const QRect effective = rect.adjusted(margins.left(), margins.top(), -margins.right(),
                                          -margins.bottom());
    int x = effective.x();
    int y = effective.y();
    int lineHeight = 0;

    for (QLayoutItem *item : m_items)
    {
        const QWidget *widget = item->widget();
        if (widget && widget->isHidden())
            continue;

        int spaceX = horizontalSpacing();
        int spaceY = verticalSpacing();
        if (widget)
        {
            spaceX -= widget->style()->layoutSpacing(QSizePolicy::PushButton, QSizePolicy::PushButton,
                                                      Qt::Horizontal);
            spaceY -= widget->style()->layoutSpacing(QSizePolicy::PushButton, QSizePolicy::PushButton,
                                                      Qt::Vertical);
        }
        spaceX = qMax(0, spaceX);
        spaceY = qMax(0, spaceY);

        const QSize size = item->sizeHint();
        int next = x + size.width() + spaceX;
        if (next - spaceX > effective.right() && lineHeight > 0)
        {
            x = effective.x();
            y = y + lineHeight + spaceY;
            next = x + size.width() + spaceX;
            lineHeight = 0;
        }

        if (!testOnly)
            item->setGeometry(QRect(QPoint(x, y), size));

        x = next;
        lineHeight = qMax(lineHeight, size.height());
    }

    return y + lineHeight - rect.y() + margins.bottom();
}

QSize FlowLayout::sizeHint() const
{
    return minimumSize();
}

QSize FlowLayout::minimumSize() const
{
    QSize size;
    for (QLayoutItem *item : m_items)
        size = size.expandedTo(item->minimumSize());
    const QMargins margins = contentsMargins();
    return size + QSize(margins.left() + margins.right(), margins.top() + margins.bottom());
}

int FlowLayout::smartSpacing(QStyle::PixelMetric pm) const
{
    QObject *parent = this->parent();
    if (!parent)
        return -1;
    if (parent->isWidgetType())
    {
        QWidget *pw = static_cast<QWidget *>(parent);
        return pw->style()->pixelMetric(pm, nullptr, pw);
    }
    return static_cast<QLayout *>(parent)->spacing();
}

// --------------------------------------------------------------- 文字构件

QLabel *makeTitle(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setObjectName(QStringLiteral("pageTitle"));
    label->setWordWrap(true);
    return label;
}

QLabel *makeSubtitle(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setObjectName(QStringLiteral("pageSubtitle"));
    label->setWordWrap(true);
    return label;
}

QLabel *makeHint(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setObjectName(QStringLiteral("hint"));
    label->setWordWrap(true);
    return label;
}

QLabel *makeSectionTitle(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setObjectName(QStringLiteral("sectionTitle"));
    label->setWordWrap(true);
    return label;
}

QLabel *makeErrorText(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setObjectName(QStringLiteral("errorText"));
    label->setWordWrap(true);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return label;
}

QLabel *makeEmptyText(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setObjectName(QStringLiteral("listEmpty"));
    label->setWordWrap(true);
    return label;
}

// --------------------------------------------------------------- 列表/树外观

void styleListView(QListWidget *list)
{
    if (!list)
        return;
    list->setAlternatingRowColors(true);
    list->setWordWrap(true);
}

void styleTreeView(QTreeWidget *tree)
{
    if (!tree)
        return;
    tree->setAlternatingRowColors(true);
    tree->setWordWrap(true);
    if (QHeaderView *header = tree->header())
    {
        header->setSectionResizeMode(0, QHeaderView::Stretch);
        header->setStretchLastSection(true);
    }
}

void setState(QWidget *widget, const QString &state)
{
    if (!widget)
        return;
    widget->setProperty("state", state);
    if (widget->style())
    {
        widget->style()->unpolish(widget);
        widget->style()->polish(widget);
    }
    widget->update();
}

} // namespace presentation
} // namespace kf
