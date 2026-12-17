#include "Theme.h"

#include <QApplication>
#include <QPalette>

namespace kf
{
namespace presentation
{

QColor Theme::background()    { return QColor(0xF6, 0xF7, 0xFB); }
QColor Theme::card()          { return QColor(0xFF, 0xFF, 0xFF); }
QColor Theme::accent()        { return QColor(0x3B, 0x5B, 0xDB); }
QColor Theme::accentSoft()    { return QColor(0xEE, 0xF2, 0xFF); }
QColor Theme::sidebar()       { return QColor(0x11, 0x18, 0x27); }
QColor Theme::sidebarText()   { return QColor(0xCF, 0xD8, 0xE6); }
QColor Theme::success()       { return QColor(0x12, 0x80, 0x5C); }
QColor Theme::warning()       { return QColor(0xB5, 0x47, 0x08); }
QColor Theme::error()         { return QColor(0xB4, 0x23, 0x18); }
QColor Theme::textPrimary()   { return QColor(0x10, 0x18, 0x28); }
QColor Theme::textSecondary() { return QColor(0x66, 0x70, 0x85); }
QColor Theme::border()        { return QColor(0xE4, 0xE7, 0xEC); }

QFont Theme::fontTitle()
{
    QFont f;
    f.setPixelSize(26);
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

int Theme::sidebarWidth()   { return 232; }
int Theme::radiusPx()       { return 12; }
int Theme::controlHeight()  { return 40; }
int Theme::spacingUnit()    { return 8; }

void Theme::apply()
{
    QPalette palette;
    palette.setColor(QPalette::Window, background());
    palette.setColor(QPalette::WindowText, textPrimary());
    palette.setColor(QPalette::Base, card());
    palette.setColor(QPalette::Text, textPrimary());
    palette.setColor(QPalette::Button, card());
    palette.setColor(QPalette::ButtonText, textPrimary());
    palette.setColor(QPalette::Highlight, accent());
    palette.setColor(QPalette::HighlightedText, card());
    palette.setColor(QPalette::Link, accent());
    palette.setColor(QPalette::ToolTipBase, card());
    palette.setColor(QPalette::ToolTipText, textPrimary());
    palette.setColor(QPalette::PlaceholderText, textSecondary());
    qApp->setPalette(palette);

    const QString qss = QStringLiteral(
        "* { font-family: \"Microsoft YaHei UI\", \"PingFang SC\", \"Segoe UI\", sans-serif; }"
        "QMainWindow, QWidget { background: %1; color: %2; }"

        // ---- 侧边栏：深色锚点；导航按钮数量与顺序由 MainWindow 控制 ----
        "QWidget#sidebar { background: %3; border: none; }"
        "QLabel#appBrand { color: #FFFFFF; font-size: 18px; font-weight: 700; "
        "  padding: 4px 12px 0px 12px; }"
        "QLabel#appBrandSub { color: #8DA2C0; font-size: 11px; padding: 0px 12px 10px 12px; }"
        "QLabel#navSection { color: #7183A3; font-size: 11px; font-weight: 700; "
        "  padding: 12px 12px 2px 12px; }"
        "QPushButton#navItem { background: transparent; color: %4; border: none; "
        "  border-radius: 9px; text-align: left; padding: 9px 12px; font-size: 14px; }"
        "QPushButton#navItem:hover { background: #1F2B41; color: #FFFFFF; }"
        "QPushButton#navItem:checked { background: %5; color: #FFFFFF; font-weight: 600; }"
        "QPushButton#navItem:disabled { color: #4B5568; background: transparent; }"

        // ---- 顶部上下文栏 ----
        "QWidget#topBar { background: %6; border: none; }"
        "QLabel#topBarTitle { color: %2; font-size: 15px; font-weight: 600; }"
        "QLabel#topBarSub { color: %7; font-size: 12px; }"

        // ---- 统一控件 ----
        "QPushButton { background: %6; color: %2; border: 1px solid %8; border-radius: %9px; "
        "  min-height: %10px; padding: 6px 16px; font-size: 13px; }"
        "QPushButton:hover { border-color: %11; background: %5; }"
        "QPushButton:pressed { padding: 7px 15px; background: %5; }"
        "QPushButton:disabled { color: #98A2B3; background: #F2F4F7; border-color: %8; }"
        "QPushButton#primary, QPushButton#homeGenerateButton, QPushButton#quickGenerateButton, "
        "QPushButton#discStartButton, QPushButton#discAnalyzeButton { "
        "  background: %11; color: #FFFFFF; border: 1px solid %11; "
        "  font-size: 14px; font-weight: 600; min-height: %10px; padding: 6px 22px; }"
        "QPushButton#primary:hover, QPushButton#homeGenerateButton:hover, "
        "QPushButton#quickGenerateButton:hover, QPushButton#discStartButton:hover, "
        "QPushButton#discAnalyzeButton:hover { background: #2F4BC0; border-color: #2F4BC0; }"
        "QPushButton#primary:disabled, QPushButton#homeGenerateButton:disabled, "
        "QPushButton#quickGenerateButton:disabled { background: #A9B6E8; border-color: #A9B6E8; color: #FFFFFF; }"
        "QPushButton#chip { background: %6; color: %11; border: 1px solid %12; "
        "  border-radius: 15px; min-height: 28px; padding: 3px 14px; font-size: 12px; }"
        "QPushButton#chip:hover { background: %5; border-color: %11; }"
        "QPushButton#ghost { background: transparent; border: 1px solid %8; color: %7; }"

        "QLineEdit, QPlainTextEdit, QTextEdit, QSpinBox, QComboBox { "
        "  background: %6; color: %2; border: 1px solid %8; border-radius: %9px; "
        "  min-height: %10px; padding: 4px 10px; font-size: 14px; selection-background-color: %5; }"
        "QLineEdit:focus, QPlainTextEdit:focus, QTextEdit:focus, QSpinBox:focus, QComboBox:focus "
        "{ border: 2px solid %11; padding: 3px 9px; }"
        "QLineEdit#topicInput { font-size: 18px; min-height: 48px; padding: 6px 14px; }"
        "QComboBox::drop-down { border: none; width: 20px; }"
        "QComboBox QAbstractItemView { background: %6; color: %2; border: 1px solid %8; "
        "  selection-background-color: %5; selection-color: #FFFFFF; }"

        // ---- 卡片与分组 ----
        "QFrame#card, QWidget#card, QFrame#heroCard, QWidget#heroCard { "
        "  background: %6; border: 1px solid %8; border-radius: 14px; }"
        "QFrame#heroCard, QWidget#heroCard { background: qlineargradient(x1:0, y1:0, x2:1, y2:1, "
        "  stop:0 #FFFFFF, stop:1 %5); }"
        "QGroupBox { background: %6; border: 1px solid %8; border-radius: %9px; "
        "  margin-top: 10px; padding: 10px 12px 10px 12px; font-size: 13px; }"
        "QGroupBox::title { subcontrol-origin: margin; left: 12px; padding: 0 6px; "
        "  color: %11; font-weight: 600; }"

        // ---- 文本层级 ----
        "QLabel#pageTitle { font-size: %13px; font-weight: 700; color: %2; }"
        "QLabel#pageSubtitle { font-size: 13px; color: %7; }"
        "QLabel#hint { color: %7; font-size: 12px; }"
        "QLabel#eyebrow { color: %11; font-size: 11px; font-weight: 700; }"
        "QLabel#sectionTitle { color: %2; font-size: 15px; font-weight: 600; }"
        "QLabel#statValue { color: %11; font-size: 24px; font-weight: 700; }"
        "QLabel#statCaption { color: %7; font-size: 12px; }"

        // ---- 列表/树 ----
        "QListWidget, QTreeWidget, QTableWidget { background: %6; alternate-background-color: %1; "
        "  border: 1px solid %8; border-radius: %9px; font-size: 13px; }"
        "QListWidget::item { padding: 5px 6px; border-bottom: 1px solid #F2F4F7; }"
        "QListWidget::item:selected, QTreeWidget::item:selected, QTableWidget::item:selected "
        "{ background: %5; color: %2; }"
        "QListWidget::indicator { width: 20px; height: 20px; border: 1px solid %8; "
        "  border-radius: 4px; background: %6; }"
        "QListWidget::indicator:checked { background: %11; border: 1px solid %11; }"
        "QTreeWidget::item { padding: 4px 2px; border-bottom: 1px solid #F2F4F7; }"
        "QHeaderView::section { background: %1; color: %7; border: none; "
        "  border-bottom: 1px solid %8; padding: 6px; font-size: 12px; }"

        // ---- 进度与反馈 ----
        "QProgressBar { background: #E9EDF5; border: none; border-radius: 6px; "
        "  height: 10px; text-align: center; font-size: 11px; color: %2; }"
        "QProgressBar::chunk { background: %11; border-radius: 6px; }"
        "QFrame#dataErrorBanner, QWidget#dataErrorBanner { background: #FEF3F2; "
        "  border: 1px solid #FDA29B; border-radius: %9px; }"

        "QScrollBar:vertical { background: transparent; width: 10px; margin: 0; }"
        "QScrollBar::handle:vertical { background: #D0D5DD; border-radius: 5px; min-height: 30px; }"
        "QScrollBar::handle:vertical:hover { background: #98A2B3; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
        "QScrollBar:horizontal { background: transparent; height: 10px; margin: 0; }"
        "QScrollBar::handle:horizontal { background: #D0D5DD; border-radius: 5px; min-width: 30px; }"
        "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }"
        "QToolTip { background: %6; color: %2; border: 1px solid %8; "
        "  border-radius: 6px; padding: 5px 8px; font-size: 12px; }"
        )
        .arg(background().name(), textPrimary().name(), sidebar().name(),
             sidebarText().name(), accentSoft().name(), card().name(),
             textSecondary().name(), border().name(), QString::number(radiusPx()),
             QString::number(controlHeight()), accent().name(), QStringLiteral("#D5DDF5"),
             QString::number(fontTitle().pixelSize()));
    qApp->setStyleSheet(qss);
}

} // namespace presentation
} // namespace kf
