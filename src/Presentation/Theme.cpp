#include "Theme.h"

#include <QApplication>
#include <QPalette>

namespace kf
{
namespace presentation
{

// v0.0.8：整体改为单一浅色系。侧栏与内容区同为浅色，靠描边/层次区分，
// 不再使用「深色侧栏 + 浅色选中块」造成的深浅交替割裂感。
QColor Theme::background()    { return QColor(0xF5, 0xF7, 0xFC); }
QColor Theme::card()          { return QColor(0xFF, 0xFF, 0xFF); }
QColor Theme::accent()        { return QColor(0x3B, 0x5B, 0xDB); }
QColor Theme::accentSoft()    { return QColor(0xEA, 0xEF, 0xFF); }
QColor Theme::sidebar()       { return QColor(0xFF, 0xFF, 0xFF); }
QColor Theme::sidebarText()   { return QColor(0x5B, 0x64, 0x78); }
QColor Theme::success()       { return QColor(0x12, 0x80, 0x5C); }
QColor Theme::warning()       { return QColor(0xB5, 0x47, 0x08); }
QColor Theme::error()         { return QColor(0xB4, 0x23, 0x18); }
QColor Theme::textPrimary()   { return QColor(0x10, 0x18, 0x28); }
QColor Theme::textSecondary() { return QColor(0x66, 0x70, 0x85); }
QColor Theme::border()        { return QColor(0xE1, 0xE6, 0xEE); }

QFont Theme::fontTitle()
{
    QFont f;
    f.setPixelSize(24);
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
int Theme::radiusPx()       { return 10; }
int Theme::controlHeight()  { return 38; }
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

    // 占位符：%1背景 %2主文字 %3侧栏 %4侧栏文字 %5强调浅底 %6卡片
    //          %7次文字 %8描边 %9圆角 %10控件高度 %11强调 %12强调浅描边 %13标题字号
    const QString qss = QStringLiteral(
        "* { font-family: \"Microsoft YaHei UI\", \"PingFang SC\", \"Segoe UI\", sans-serif; }"
        "QMainWindow, QWidget { background: %1; color: %2; }"
        // QLabel 默认透明：否则会继承 QWidget 的浅灰底，在白侧栏/白顶栏上形成一块块色条。
        "QLabel { background: transparent; }"

        // ---- 侧栏：统一浅色，右侧一道描边分区；选中项主色浅底 + 左侧色条 ----
        "QWidget#sidebar { background: %3; border-right: 1px solid %8; }"
        "QLabel#appBrand { color: %2; font-size: 17px; font-weight: 700; padding: 8px 16px 0 16px; }"
        "QLabel#appBrandSub { color: %7; font-size: 11px; padding: 0 16px 12px 16px; }"
        // UX 修复：分组标题是「层级」，字号必须大于其下的导航项，
        // 否则视觉层级颠倒（旧版 10px 标题 < 13px 导航项，用户反馈「字体大小反了」）。
        "QLabel#navSection { color: #667085; font-size: 14px; font-weight: 700; "
        "  padding: 16px 16px 4px 16px; }"
        "QPushButton#navItem { background: transparent; color: %4; border: none; "
        "  border-left: 3px solid transparent; border-radius: 8px; text-align: left; "
        "  padding: 8px 12px 8px 22px; min-height: 34px; font-size: 13px; }"
        "QPushButton#navItem:hover { background: %5; color: %2; }"
        "QPushButton#navItem:checked { background: %5; color: %11; border-left: 3px solid %11; "
        "  font-weight: 700; }"
        "QPushButton#navItem:disabled { color: #BFC6D4; background: transparent; }"

        // ---- 顶部上下文栏 ----
        "QWidget#topBar { background: %3; border-bottom: 1px solid %8; }"
        "QLabel#topBarTitle { color: %2; font-size: 15px; font-weight: 600; }"
        "QLabel#topBarSub { color: %7; font-size: 12px; }"

        // ---- 按钮 ----
        "QPushButton { background: %6; color: %2; border: 1px solid %8; border-radius: %9px; "
        "  min-height: %10px; padding: 6px 16px; font-size: 13px; }"
        "QPushButton:hover { border-color: %12; background: %5; }"
        "QPushButton:pressed { background: %12; }"
        "QPushButton:disabled { color: #A6AEBD; background: #F1F3F7; border-color: %8; }"
        "QPushButton#primary, QPushButton#homeGenerateButton, QPushButton#quickGenerateButton, "
        "QPushButton#discStartButton, QPushButton#discAnalyzeButton, "
        "QPushButton#homeGoPlanButton, QPushButton#planGenerateButton { "
        "  background: %11; color: #FFFFFF; border: 1px solid %11; "
        "  font-size: 14px; font-weight: 600; min-height: %10px; padding: 6px 22px; }"
        "QPushButton#primary:hover, QPushButton#homeGenerateButton:hover, "
        "QPushButton#quickGenerateButton:hover, QPushButton#discStartButton:hover, "
        "QPushButton#discAnalyzeButton:hover, QPushButton#homeGoPlanButton:hover, "
        "QPushButton#planGenerateButton:hover "
        "{ background: #2F49BE; border-color: #2F49BE; }"
        "QPushButton#primary:pressed, QPushButton#homeGenerateButton:pressed, "
        "QPushButton#quickGenerateButton:pressed, QPushButton#discStartButton:pressed, "
        "QPushButton#discAnalyzeButton:pressed, QPushButton#homeGoPlanButton:pressed, "
        "QPushButton#planGenerateButton:pressed "
        "{ background: #25399E; border-color: #25399E; }"
        "QPushButton#primary:disabled, QPushButton#homeGenerateButton:disabled, "
        "QPushButton#quickGenerateButton:disabled, QPushButton#homeGoPlanButton:disabled, "
        "QPushButton#discStartButton:disabled, QPushButton#discAnalyzeButton:disabled, "
        "QPushButton#planGenerateButton:disabled "
        "{ background: #A9B6E8; border-color: #A9B6E8; color: #FFFFFF; }"
        "QPushButton#chip { background: %6; color: %11; border: 1px solid %12; "
        "  border-radius: 15px; min-height: 28px; padding: 3px 14px; font-size: 12px; }"
        "QPushButton#chip:hover { background: %5; border-color: %11; }"
        "QPushButton#ghost { background: transparent; border: 1px solid %8; color: %7; }"
        // 次要描边按钮：统一的圆角/内边距/字号/三态，避免各页内联样式覆盖全局 QSS
        // 造成「部分组件样式异常」（旧版首页创建按钮内联只写背景/颜色，丢圆角与三态）。
        "QPushButton#secondaryButton { background: transparent; color: %11; "
        "  border: 1px solid %8; border-radius: %9px; min-height: %10px; "
        "  padding: 6px 16px; font-size: 13px; }"
        "QPushButton#secondaryButton:hover { background: %5; border-color: %12; }"
        "QPushButton#secondaryButton:pressed { background: #CDD8FA; border-color: %12; }"
        "QPushButton#secondaryButton:disabled { color: #A6AEBD; border-color: %8; }"

        // ---- 输入控件：统一高度/圆角/focus 主色描边，自定义箭头去原生感 ----
        "QLineEdit, QPlainTextEdit, QTextEdit, QSpinBox, QDoubleSpinBox, QDateEdit, QComboBox { "
        "  background: %6; color: %2; border: 1px solid %8; border-radius: %9px; "
        "  min-height: %10px; padding: 4px 10px; font-size: 13px; "
        "  selection-background-color: %5; selection-color: %2; }"
        "QLineEdit:focus, QPlainTextEdit:focus, QTextEdit:focus, QSpinBox:focus, "
        "QDoubleSpinBox:focus, QDateEdit:focus, QComboBox:focus "
        "{ border: 2px solid %11; padding: 3px 9px; }"
        "QLineEdit:disabled, QSpinBox:disabled, QDateEdit:disabled, QComboBox:disabled "
        "{ background: #F1F3F7; color: #A6AEBD; }"
        "QLineEdit#topicInput { font-size: 17px; min-height: 46px; padding: 6px 14px; }"

        "QSpinBox::up-button, QDoubleSpinBox::up-button, QDateEdit::up-button "
        "{ subcontrol-origin: border; subcontrol-position: top right; width: 18px; "
        "  background: transparent; border: none; }"
        "QSpinBox::down-button, QDoubleSpinBox::down-button, QDateEdit::down-button "
        "{ subcontrol-origin: border; subcontrol-position: bottom right; width: 18px; "
        "  background: transparent; border: none; }"
        "QSpinBox::up-arrow, QDoubleSpinBox::up-arrow, QDateEdit::up-arrow "
        "{ border-left: 4px solid transparent; border-right: 4px solid transparent; "
        "  border-bottom: 5px solid %7; }"
        "QSpinBox::down-arrow, QDoubleSpinBox::down-arrow, QDateEdit::down-arrow "
        "{ border-left: 4px solid transparent; border-right: 4px solid transparent; "
        "  border-top: 5px solid %7; }"

        "QComboBox::drop-down { subcontrol-origin: padding; subcontrol-position: top right; "
        "  width: 22px; border: none; background: transparent; }"
        "QComboBox::down-arrow { border-left: 5px solid transparent; "
        "  border-right: 5px solid transparent; border-top: 6px solid %7; margin-right: 6px; }"
        "QComboBox QAbstractItemView { background: %6; color: %2; border: 1px solid %8; "
        "  border-radius: %9px; padding: 4px; selection-background-color: %5; "
        "  selection-color: %11; outline: none; }"
        "QComboBox QAbstractItemView::item { min-height: 26px; padding: 3px 8px; }"
        "QComboBox QAbstractItemView::item:hover { background: %5; }"

        // ---- 卡片与分组 ----
        "QFrame#card, QWidget#card { background: %6; border: 1px solid %8; border-radius: 12px; }"
        "QFrame#heroCard, QWidget#heroCard { "
        "  background: qlineargradient(x1:0,y1:0,x2:1,y2:1, stop:0 #FFFFFF, stop:1 %5); "
        "  border: 1px solid %12; border-radius: 14px; }"
        "QGroupBox { background: %6; border: 1px solid %8; border-radius: %9px; "
        "  margin-top: 10px; padding: 12px 12px 10px 12px; font-size: 13px; }"
        "QGroupBox::title { subcontrol-origin: margin; left: 12px; padding: 0 6px; "
        "  color: %11; font-weight: 600; }"

        // ---- 文本层级 ----
        "QLabel#pageTitle { font-size: %13px; font-weight: 700; color: %2; }"
        "QLabel#pageSubtitle, QLabel#hint { color: %7; font-size: 12px; }"
        "QLabel#eyebrow { color: %11; font-size: 11px; font-weight: 700; }"
        "QLabel#sectionTitle { color: %2; font-size: 15px; font-weight: 600; }"
        "QLabel#statValue { color: %11; font-size: 24px; font-weight: 700; }"
        "QLabel#statCaption { color: %7; font-size: 12px; }"

        // ---- 列表/树/表：交替行 + 自定义勾选框 ----
        "QListWidget, QTreeWidget, QTableWidget { background: %6; alternate-background-color: %1; "
        "  border: 1px solid %8; border-radius: %9px; font-size: 13px; outline: none; }"
        "QListWidget::item, QTreeWidget::item, QTableWidget::item { padding: 5px 6px; "
        "  border-bottom: 1px solid #EEF1F6; min-height: 22px; }"
        "QListWidget::item:hover, QTreeWidget::item:hover { background: %1; }"
        "QListWidget::item:selected, QTreeWidget::item:selected, QTableWidget::item:selected "
        "{ background: %5; color: %11; }"
        "QListWidget::indicator, QTreeWidget::indicator { width: 18px; height: 18px; "
        "  border: 1px solid #B9C2D2; border-radius: 4px; background: %6; }"
        "QListWidget::indicator:checked, QTreeWidget::indicator:checked "
        "{ background: %11; border: 1px solid %11; }"
        "QHeaderView::section { background: %1; color: %7; border: none; "
        "  border-bottom: 1px solid %8; padding: 6px; font-size: 12px; }"

        "QCheckBox, QRadioButton { color: %2; font-size: 13px; spacing: 6px; }"
        "QCheckBox::indicator { width: 18px; height: 18px; border: 1px solid #B9C2D2; "
        "  border-radius: 4px; background: %6; }"
        "QCheckBox::indicator:checked { background: %11; border: 1px solid %11; }"
        "QRadioButton::indicator { width: 18px; height: 18px; border: 1px solid #B9C2D2; "
        "  border-radius: 9px; background: %6; }"
        "QRadioButton::indicator:checked { background: %11; border: 3px solid %6; "
        "  border-radius: 9px; }"

        // ---- 标签页 ----
        "QTabWidget::pane { border: 1px solid %8; border-radius: %9px; background: %6; "
        "  top: -1px; }"
        "QTabBar::tab { background: %1; color: %7; border: 1px solid %8; padding: 7px 16px; "
        "  min-width: 70px; }"
        "QTabBar::tab:first { border-top-left-radius: %9px; }"
        "QTabBar::tab:last { border-top-right-radius: %9px; }"
        "QTabBar::tab:selected { background: %6; color: %11; font-weight: 600; "
        "  border-bottom: 2px solid %11; }"

        // ---- 进度与反馈 ----
        "QProgressBar { background: #E7EBF3; border: none; border-radius: 6px; "
        "  height: 8px; text-align: center; font-size: 11px; color: %2; }"
        "QProgressBar::chunk { background: %11; border-radius: 6px; }"
        "QFrame#dataErrorBanner, QWidget#dataErrorBanner { background: #FEF3F2; "
        "  border: 1px solid #FDA29B; border-radius: %9px; }"

        // ---- 滚动条：细、圆角、隐藏箭头 ----
        "QScrollBar:vertical { background: transparent; width: 10px; margin: 0; }"
        "QScrollBar::handle:vertical { background: #CFD6E4; border-radius: 5px; min-height: 30px; }"
        "QScrollBar::handle:vertical:hover { background: #98A2B3; }"
        "QScrollBar:add-line:vertical, QScrollBar:sub-line:vertical { height: 0; }"
        "QScrollBar:horizontal { background: transparent; height: 10px; margin: 0; }"
        "QScrollBar::handle:horizontal { background: #CFD6E4; border-radius: 5px; min-width: 30px; }"
        "QScrollBar::handle:horizontal:hover { background: #98A2B3; }"
        "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }"
        "QToolTip { background: %6; color: %2; border: 1px solid %8; "
        "  border-radius: 6px; padding: 5px 8px; font-size: 12px; }"
        )
        .arg(background().name(), textPrimary().name(), sidebar().name(),
             sidebarText().name(), accentSoft().name(), card().name(),
             textSecondary().name(), border().name(), QString::number(radiusPx()),
             QString::number(controlHeight()), accent().name(), QStringLiteral("#CDD8FA"),
             QString::number(fontTitle().pixelSize()));
    qApp->setStyleSheet(qss);
}

} // namespace presentation
} // namespace kf
