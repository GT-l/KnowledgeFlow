#pragma once

#include <QLayout>
#include <QList>
#include <QString>
#include <QStyle>

class QLabel;
class QListWidget;
class QTreeWidget;
class QWidget;

namespace kf
{
namespace presentation
{

/**
 * @brief 会换行的横向布局。
 *
 * 页面的控制条（主题 / 模式 / 范围 / 题量 / 难度 / 种子 …）用 QHBoxLayout 排成一行时，
 * 在窄窗口（最小 960px 减去 224px 侧栏）必然横向溢出，主操作按钮会被裁掉。
 * 本布局按可用宽度自动折行，保证「组卷 / 开始考试 / 生成计划」这类按钮永远可见。
 *
 * 用法：auto *lay = new FlowLayout(container); lay->addWidget(w); container->setLayout(lay);
 */
class FlowLayout : public QLayout
{
public:
    explicit FlowLayout(QWidget *parent, int margin = -1, int hSpacing = -1, int vSpacing = -1);
    explicit FlowLayout(int margin = -1, int hSpacing = -1, int vSpacing = -1);
    ~FlowLayout() override;

    void addItem(QLayoutItem *item) override;
    /// Qt6 的 QLayout::addWidget 没有 stretch 重载，这里补一个：
    /// stretch > 0 的控件会分到所在行（最后一行）的剩余宽度。
    void addWidget(QWidget *widget, int stretch = 0);
    int horizontalSpacing() const;
    int verticalSpacing() const;
    void setHorizontalSpacing(int spacing);
    void setVerticalSpacing(int spacing);
    Qt::Orientations expandingDirections() const override;
    bool hasHeightForWidth() const override;
    int heightForWidth(int width) const override;
    int count() const override;
    QLayoutItem *itemAt(int index) const override;
    QLayoutItem *takeAt(int index) override;
    QSize sizeHint() const override;
    QSize minimumSize() const override;
    void setGeometry(const QRect &rect) override;

private:
    int doLayout(const QRect &rect, bool testOnly) const;
    int smartSpacing(QStyle::PixelMetric pm) const;

    QList<QLayoutItem *> m_items;
    int m_hSpacing = -1;
    int m_vSpacing = -1;
};

/// 页面标题（objectName = pageTitle）。
QLabel *makeTitle(const QString &text, QWidget *parent = nullptr);
/// 页面副标题（objectName = pageSubtitle）。
QLabel *makeSubtitle(const QString &text, QWidget *parent = nullptr);
/// 页面提示文字（objectName = hint）。
QLabel *makeHint(const QString &text, QWidget *parent = nullptr);
/// 小节标题（objectName = sectionTitle）。
QLabel *makeSectionTitle(const QString &text, QWidget *parent = nullptr);
/// 错误文字（objectName = errorText，自带自动换行）。
QLabel *makeErrorText(const QString &text, QWidget *parent = nullptr);
/// 空列表/空状态提示（objectName = listEmpty，自带自动换行）。
QLabel *makeEmptyText(const QString &text, QWidget *parent = nullptr);

/// 列表统一外观：交替行底色 + 长文本自动换行（否则长条目被省略号截断）。
void styleListView(QListWidget *list);
/// 树统一外观：交替行底色 + 首列自适应拉伸 + 末列拉伸（否则首列被截断、右侧留白）。
void styleTreeView(QTreeWidget *tree);

/// 设置状态属性（"error" / "warn"）并重新抛光，使 Theme 的 [state=...] 规则立即生效。
/// 设置属性后必须调用本函数，否则 QSS 不会重新求值。
void setState(QWidget *widget, const QString &state);

} // namespace presentation
} // namespace kf
