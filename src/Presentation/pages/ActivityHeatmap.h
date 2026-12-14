#pragma once

#include <QList>
#include <QWidget>

#include "Domain/Analysis.h"

namespace kf
{
namespace presentation
{

/**
 * @brief B10 学习热力图（自绘，不引入图表第三方依赖）。
 *
 * 每列一周、每行一天（周一→周日），颜色深浅 = 当日学习分钟数相对区间最大值。
 * 无活动日是**确定事实**，画成底色的空格，而不是缺格；鼠标悬停给出真实数字。
 */
class ActivityHeatmap : public QWidget
{
    Q_OBJECT

public:
    explicit ActivityHeatmap(QWidget *parent = nullptr);

    void setDays(const QList<kf::domain::ActivityDay> &days);

    int dayCount() const { return m_days.size(); }
    int maxStudyMinutes() const { return m_maxMinutes; }
    int activeDayCount() const;

    /// 供测试断言：某天的填充色是否与「无活动」不同。
    QColor colorForDate(const QDate &date) const;

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    bool event(QEvent *event) override;

private:
    QColor colorForMinutes(int minutes) const;
    QRect cellRect(int index) const;

    QList<kf::domain::ActivityDay> m_days;
    int m_maxMinutes = 0;
};

} // namespace presentation
} // namespace kf
