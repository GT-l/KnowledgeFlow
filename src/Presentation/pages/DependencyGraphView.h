#pragma once

#include <QHash>
#include <QRectF>
#include <QSizeF>
#include <QWidget>

#include "Domain/DependencyGraph.h"

/**
 * @brief B04 依赖图可视化：按拓扑层号分列的只读有向图。
 *
 * 设计取舍：
 *  - 不做力导向/拖拽（用户不能编辑图，编辑关系在关系审核里做），只做「分层 + 箭头」
 *    这种能被看懂、也能被断言的布局；
 *  - 孤立节点不画在画布上（没有边可画），由页面文字列出，避免画布被无关点撑爆；
 *  - 布局计算抽成静态函数 `layoutNodes`，测试可在无 GUI 的情况下断言「不重叠、
 *    层号小的节点在左」，不依赖像素比对。
 */
namespace kf
{
namespace presentation
{

class DependencyGraphView : public QWidget
{
    Q_OBJECT

public:
    explicit DependencyGraphView(QWidget *parent = nullptr);

    void setGraph(const domain::DependencyGraph &graph);
    const domain::DependencyGraph &graph() const { return m_graph; }

    /**
     * @brief 分层布局：层号 → 列（层号小的在左），层内按节点 id 升序自上而下。
     * @return 节点 id → 矩形（只包含参与依赖网络的节点）
     */
    static QHash<qint64, QRectF> layoutNodes(const domain::DependencyGraph &graph,
                                             const QSizeF &canvas);

    QRectF nodeRect(qint64 id) const;
    /// 画布需要的最小尺寸（节点多于一列容量时用于外层滚动）。
    QSize minimumCanvasSize() const;

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    void rebuildLayout();

    domain::DependencyGraph m_graph;
    QHash<qint64, QRectF> m_rects;
};

} // namespace presentation
} // namespace kf
