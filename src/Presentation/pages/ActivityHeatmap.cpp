#include "Presentation/pages/ActivityHeatmap.h"

#include <QHelpEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QToolTip>

#include "Presentation/Theme.h"

namespace kf
{
namespace presentation
{

namespace
{

constexpr int kCell = 14;
constexpr int kGap = 3;
constexpr int kGutterLeft = 26;  ///< 星期标签宽度
constexpr int kGutterTop = 4;

QColor mixColor(const QColor &from, const QColor &to, double t)
{
    const double k = qBound(0.0, t, 1.0);
    return QColor::fromRgbF(from.redF() + (to.redF() - from.redF()) * k,
                            from.greenF() + (to.greenF() - from.greenF()) * k,
                            from.blueF() + (to.blueF() - from.blueF()) * k);
}

} // namespace

ActivityHeatmap::ActivityHeatmap(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("statsHeatmap"));
    setMouseTracking(true);
    setMinimumHeight(kGutterTop + 7 * (kCell + kGap));
    setToolTip(QString());
}

void ActivityHeatmap::setDays(const QList<kf::domain::ActivityDay> &days)
{
    m_days = days;
    m_maxMinutes = 0;
    for (const kf::domain::ActivityDay &day : m_days)
    {
        if (day.studyMinutes > m_maxMinutes)
            m_maxMinutes = day.studyMinutes;
    }
    updateGeometry();
    update();
}

int ActivityHeatmap::activeDayCount() const
{
    int count = 0;
    for (const kf::domain::ActivityDay &day : m_days)
    {
        if (day.studySeconds > 0 || day.answered > 0 || day.tasksCompleted > 0)
            ++count;
    }
    return count;
}

QColor ActivityHeatmap::colorForMinutes(int minutes) const
{
    if (minutes <= 0)
        return mixColor(Theme::card(), Theme::border(), 0.55);
    const double base = m_maxMinutes > 0 ? static_cast<double>(minutes) / m_maxMinutes : 1.0;
    // 最低 0.18 保证「有活动」与「无活动」肉眼可辨（不能只靠色相）。
    return mixColor(Theme::card(), Theme::accent(), 0.18 + 0.82 * base);
}

QColor ActivityHeatmap::colorForDate(const QDate &date) const
{
    for (const kf::domain::ActivityDay &day : m_days)
    {
        if (day.date == date)
            return colorForMinutes(day.studyMinutes);
    }
    return QColor();
}

QSize ActivityHeatmap::sizeHint() const
{
    if (m_days.isEmpty())
        return QSize(kGutterLeft + 7 * (kCell + kGap), kGutterTop + 7 * (kCell + kGap));
    const int offset = m_days.first().date.dayOfWeek() - 1; // 周一 = 0
    const int cells = offset + m_days.size();
    const int weeks = (cells + 6) / 7;
    return QSize(kGutterLeft + weeks * (kCell + kGap),
                 kGutterTop + 7 * (kCell + kGap));
}

QRect ActivityHeatmap::cellRect(int index) const
{
    if (index < 0 || index >= m_days.size())
        return QRect();
    const int offset = m_days.first().date.dayOfWeek() - 1;
    const int cell = offset + index;
    const int row = cell % 7;
    const int col = cell / 7;
    return QRect(kGutterLeft + col * (kCell + kGap), kGutterTop + row * (kCell + kGap),
                 kCell, kCell);
}

void ActivityHeatmap::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.fillRect(rect(), Theme::card());

    painter.setPen(Theme::textSecondary());
    QFont small = Theme::fontSecondary();
    painter.setFont(small);
    const char *const labels[] = {"一", "三", "五", "日"};
    const int rows[] = {0, 2, 4, 6};
    for (int i = 0; i < 4; ++i)
    {
        const int y = kGutterTop + rows[i] * (kCell + kGap) + kCell - 3;
        painter.drawText(QRect(0, y - kCell / 2, kGutterLeft - 6, kCell),
                         Qt::AlignRight | Qt::AlignVCenter, QString::fromUtf8(labels[i]));
    }

    painter.setPen(Qt::NoPen);
    for (int i = 0; i < m_days.size(); ++i)
    {
        const QRect cell = cellRect(i);
        painter.setBrush(colorForMinutes(m_days.at(i).studyMinutes));
        painter.drawRoundedRect(cell, 3, 3);
    }
}

bool ActivityHeatmap::event(QEvent *event)
{
    if (event->type() == QEvent::ToolTip)
    {
        auto *help = static_cast<QHelpEvent *>(event);
        for (int i = 0; i < m_days.size(); ++i)
        {
            if (!cellRect(i).contains(help->pos()))
                continue;
            const kf::domain::ActivityDay &day = m_days.at(i);
            const QString text =
                QStringLiteral("%1\n学习 %2 分钟 · 完成 %3 个任务 · 答题 %4 道（对 %5）")
                    .arg(day.date.toString(QStringLiteral("yyyy-MM-dd")))
                    .arg(day.studyMinutes)
                    .arg(day.tasksCompleted)
                    .arg(day.answered)
                    .arg(day.correct);
            QToolTip::showText(help->globalPos(), text, this);
            return true;
        }
        QToolTip::hideText();
        return true;
    }
    return QWidget::event(event);
}

} // namespace presentation
} // namespace kf
