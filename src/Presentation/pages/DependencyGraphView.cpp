#include "Presentation/pages/DependencyGraphView.h"

#include <QFontMetrics>
#include <QHash>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPaintEvent>

#include <algorithm>

#include "Presentation/Theme.h"

namespace kf
{
namespace presentation
{

namespace
{

constexpr int kNodeHeight = 34;
constexpr int kRowGap = 14;
constexpr int kColumnGap = 46;
constexpr int kMargin = 16;
constexpr int kMinNodeWidth = 96;
constexpr int kMaxNodeWidth = 180;

int maxLevelOf(const domain::DependencyGraph &graph)
{
    int level = 0;
    for (const domain::DependencyNode &node : graph.nodes)
    {
        if (node.isolated)
            continue;
        level = std::max(level, node.level);
    }
    return level;
}

} // namespace

DependencyGraphView::DependencyGraphView(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("dependencyGraphView"));
    setMinimumSize(320, 220);
    setAutoFillBackground(false);
}

void DependencyGraphView::setGraph(const domain::DependencyGraph &graph)
{
    m_graph = graph;
    setMinimumHeight(std::max(220, minimumCanvasSize().height()));
    rebuildLayout();
    updateGeometry();
    update();
}

QHash<qint64, QRectF> DependencyGraphView::layoutNodes(
    const domain::DependencyGraph &graph, const QSizeF &canvas)
{
    QHash<qint64, QRectF> rects;

    QHash<int, QList<qint64>> byLevel;
    int levelCount = 1;
    for (const domain::DependencyNode &node : graph.nodes)
    {
        if (node.isolated)
            continue;
        byLevel[node.level].append(node.id);
        levelCount = std::max(levelCount, node.level + 1);
    }
    if (byLevel.isEmpty())
        return rects;

    for (auto it = byLevel.begin(); it != byLevel.end(); ++it)
        std::sort(it.value().begin(), it.value().end());

    const double usableWidth = std::max(1.0, canvas.width() - 2.0 * kMargin);
    const double usableHeight = std::max(1.0, canvas.height() - 2.0 * kMargin);
    const double columnWidth = usableWidth / std::max(1, levelCount);
    const double nodeWidth = std::clamp(columnWidth - kColumnGap, double(kMinNodeWidth),
                                        double(kMaxNodeWidth));

    for (auto it = byLevel.constBegin(); it != byLevel.constEnd(); ++it)
    {
        const int level = it.key();
        const QList<qint64> &ids = it.value();
        const double rows = ids.size();
        const double totalHeight = rows * kNodeHeight + (rows - 1) * kRowGap;
        double y = kMargin + std::max(0.0, (usableHeight - totalHeight) / 2.0);
        for (int i = 0; i < ids.size(); ++i)
        {
            const double x = kMargin + level * columnWidth + (columnWidth - nodeWidth) / 2.0;
            rects.insert(ids.at(i), QRectF(x, y, nodeWidth, kNodeHeight));
            y += kNodeHeight + kRowGap;
        }
    }
    return rects;
}

void DependencyGraphView::rebuildLayout()
{
    // 只在 setGraph/几何变化时重算；不要在 paintEvent 里改 minimumHeight
    // （会触发新一轮布局与重绘，形成递归）。
    m_rects = layoutNodes(m_graph, QSizeF(std::max(width(), 480), std::max(height(), 260)));
}

QSize DependencyGraphView::minimumCanvasSize() const
{
    QHash<int, int> rowCountByLevel;
    for (const domain::DependencyNode &node : m_graph.nodes)
    {
        if (node.isolated)
            continue;
        rowCountByLevel[node.level] += 1;
    }
    int maxRows = 0;
    for (auto it = rowCountByLevel.constBegin(); it != rowCountByLevel.constEnd(); ++it)
        maxRows = std::max(maxRows, it.value());
    const int height = 2 * kMargin + std::max(1, maxRows) * kNodeHeight
                       + std::max(0, std::max(1, maxRows) - 1) * kRowGap;
    const int width = 2 * kMargin + (maxLevelOf(m_graph) + 1) * (kMinNodeWidth + kColumnGap);
    return QSize(width, height);
}

QSize DependencyGraphView::sizeHint() const
{
    return minimumCanvasSize();
}

QRectF DependencyGraphView::nodeRect(qint64 id) const
{
    return m_rects.value(id, QRectF());
}

void DependencyGraphView::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    rebuildLayout();

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.fillRect(rect(), Theme::card());

    // 空图必须说清楚「为什么是空的」，不能只留一片白。
    if (m_rects.isEmpty())
    {
        painter.setPen(Theme::textSecondary());
        const QString text = m_graph.nodes.isEmpty()
                                 ? QStringLiteral("该主题还没有可绘制的知识点")
                                 : QStringLiteral("还没有任何已确认的前置/后续关系可作为依赖画出来");
        painter.drawText(rect().adjusted(16, 16, -16, -16),
                         Qt::AlignCenter | Qt::TextWordWrap, text);
        return;
    }

    const QFontMetrics metrics(font());

    // ---- 先画边，后画节点，避免线压在卡片上 ----
    for (const domain::DependencyEdge &edge : m_graph.edges)
    {
        const QRectF from = m_rects.value(edge.fromId);
        const QRectF to = m_rects.value(edge.toId);
        if (from.isNull() || to.isNull())
            continue;
        const QPointF start(from.right(), from.center().y());
        const QPointF end(to.left(), to.center().y());
        QColor color = edge.admission == domain::DependencyAdmission::Rule
                           ? Theme::textSecondary()
                           : Theme::accent();
        QPen pen(color, edge.kind == domain::DependencyEdgeKind::Contains ? 1.2 : 1.8);
        if (edge.kind == domain::DependencyEdgeKind::Contains)
            pen.setStyle(Qt::DashLine);
        painter.setPen(pen);

        QPainterPath path(start);
        const double midX = (start.x() + end.x()) / 2.0;
        path.cubicTo(QPointF(midX, start.y()), QPointF(midX, end.y()), end);
        painter.drawPath(path);

        // 箭头
        const double size = 6.0;
        QPainterPath head;
        head.moveTo(end);
        head.lineTo(end.x() - size, end.y() - size / 1.6);
        head.lineTo(end.x() - size, end.y() + size / 1.6);
        head.closeSubpath();
        painter.fillPath(head, color);
    }

    // ---- 节点 ----
    for (const domain::DependencyNode &node : m_graph.nodes)
    {
        const QRectF box = m_rects.value(node.id);
        if (box.isNull())
            continue;

        QColor fill = Theme::card();
        QColor border = Theme::border();
        QColor text = Theme::textPrimary();
        if (node.onCycle)
        {
            fill = Theme::warning().lighter(180);
            border = Theme::warning();
        }
        else if (node.blockedByCycle)
        {
            border = Theme::warning();
            text = Theme::textSecondary();
        }
        else if (node.inDegree == 0 && node.outDegree > 0)
        {
            border = Theme::success();
        }

        painter.setPen(QPen(border, 1.4));
        painter.setBrush(fill);
        painter.drawRoundedRect(box, 6.0, 6.0);

        painter.setPen(text);
        const QString label = metrics.elidedText(node.name, Qt::ElideRight,
                                                static_cast<int>(box.width()) - 14);
        painter.drawText(box.adjusted(7, 0, -7, 0), Qt::AlignVCenter | Qt::AlignLeft, label);
    }
}

} // namespace presentation
} // namespace kf
