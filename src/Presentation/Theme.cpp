#include "Theme.h"

#include <QApplication>

namespace kf
{
namespace presentation
{

QColor Theme::background()    { return QColor(0xF5, 0xF6, 0xF8); }
QColor Theme::card()          { return QColor(0xFF, 0xFF, 0xFF); }
QColor Theme::accent()        { return QColor(0x3B, 0x6E, 0xA5); }
QColor Theme::success()       { return QColor(0x4C, 0x9A, 0x6C); }
QColor Theme::warning()       { return QColor(0xC9, 0x9A, 0x3C); }
QColor Theme::error()         { return QColor(0xC0, 0x60, 0x5C); }
QColor Theme::textPrimary()   { return QColor(0x33, 0x38, 0x3F); }
QColor Theme::textSecondary() { return QColor(0x7A, 0x82, 0x8C); }
QColor Theme::border()        { return QColor(0xDC, 0xDF, 0xE3); }

QFont Theme::fontTitle()
{
    QFont f;
    f.setPixelSize(20);
    f.setWeight(QFont::DemiBold);
    return f;
}

QFont Theme::fontBody()
{
    QFont f;
    f.setPixelSize(14);
    return f;
}

QFont Theme::fontSecondary()
{
    QFont f;
    f.setPixelSize(12);
    return f;
}

int Theme::sidebarWidth()   { return 224; }
int Theme::radiusPx()       { return 8; }
int Theme::controlHeight()  { return 32; }
int Theme::spacingUnit()    { return 8; }

void Theme::apply()
{
    const QString qss = QStringLiteral(
        // 状态不得只靠颜色表达 → 全局控件默认用文字与边框区分层级
        "QMainWindow, QWidget { background: %1; color: %2; }"
        "QPushButton { background: %3; border: 1px solid %4; border-radius: %5px; "
        "  min-height: %6px; padding: 4px 14px; }"
        "QPushButton:hover { border-color: %7; }"
        "QPushButton#primary { background: %7; color: %3; border: 1px solid %7; }"
        "QPushButton#navItem { background: transparent; border: none; border-radius: %5px; "
        "  text-align: left; padding: 6px 12px; font-size: 14px; color: %2; }"
        "QPushButton#navItem:hover { background: rgba(59,110,165,0.10); }"
        "QPushButton#navItem:checked { background: rgba(59,110,165,0.16); color: %7; font-weight: 600; }"
        "QLineEdit, QPlainTextEdit, QTextEdit { background: %3; border: 1px solid %4; "
        "  border-radius: %5px; min-height: %6px; padding: 2px 8px; }"
        "QPushButton:pressed { padding: 5px 13px; }"
        "QComboBox, QSpinBox { background: %3; border: 1px solid %4; border-radius: %5px; "
        "  min-height: %6px; padding: 2px 8px; }"
        "QComboBox::drop-down { border: none; }"
        "QGroupBox { background: %3; border: 1px solid %4; border-radius: %5px; "
        "  margin-top: 12px; padding: 10px 10px 8px 10px; }"
        "QGroupBox::title { subcontrol-origin: margin; left: 12px; padding: 0 6px; "
        "  color: %7; font-weight: 600; }"
        "QFrame#quickStartCard { background: %3; border: 1px solid %4; border-radius: %5px; }"
        "QListWidget, QTreeWidget { background: %3; border: 1px solid %4; border-radius: %5px; }"
        "QListWidget::item { padding: 3px 4px; }"
        "QListWidget::item:selected { background: rgba(59,110,165,0.18); }"
        "QListWidget::indicator { width: 18px; height: 18px; }"
        "QTreeWidget::item { padding: 2px 0; }"
        "QScrollBar:vertical { background: %1; width: 10px; margin: 0; }"
        "QScrollBar::handle:vertical { background: %4; border-radius: 5px; min-height: 30px; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
        "QScrollBar:horizontal { background: %1; height: 10px; margin: 0; }"
        "QScrollBar::handle:horizontal { background: %4; border-radius: 5px; min-width: 30px; }"
        "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }"
        "QToolTip { background: %3; color: %2; border: 1px solid %4; padding: 4px; }"
        "QLabel#pageTitle { font-size: 20px; font-weight: 600; }"
        "QLabel#pageSubtitle { font-size: 13px; color: %8; }"
        "QLabel#hint { color: %8; font-size: 12px; }")
        .arg(background().name(), textPrimary().name(), card().name(),
             border().name(), QString::number(radiusPx()), QString::number(controlHeight() - 12),
             accent().name(), textSecondary().name());
    qApp->setStyleSheet(qss);
}

} // namespace presentation
} // namespace kf
