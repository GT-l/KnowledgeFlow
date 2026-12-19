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

QMargins Theme::pageMargins()
{
    return QMargins(spacingUnit() * 3, spacingUnit() * 2 + 4, spacingUnit() * 3,
                     spacingUnit() * 2 + 4);
}

int Theme::listHeight(int rows)
{
    return qMax(1, rows) * 28 + 12;
}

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

        // ---- 自绘标题栏：与软件浅色主题一致（软件名 + 最小化/最大化/关闭） ----
        "QWidget#titleBar { background: %6; border-bottom: 1px solid %8; }"
        "QLabel#titleBarBadge { background: %11; color: #FFFFFF; font-size: 11px; "
        "  font-weight: 700; border-radius: 6px; }"
        "QLabel#titleBarTitle { color: %2; font-size: 13px; font-weight: 700; }"
        "QLabel#titleBarSub { color: %7; font-size: 11px; }"
        "QPushButton#titleBarMinButton, QPushButton#titleBarMaxButton, "
        "QPushButton#titleBarCloseButton { background: transparent; border: none; "
        "  border-radius: 6px; min-height: 28px; max-height: 28px; min-width: 36px; "
        "  max-width: 36px; padding: 0; font-size: 13px; color: %7; }"
        "QPushButton#titleBarMinButton:hover, QPushButton#titleBarMaxButton:hover "
        "{ background: #EEF1F6; color: %2; }"
        "QPushButton#titleBarMinButton:pressed, QPushButton#titleBarMaxButton:pressed "
        "{ background: #E1E6EE; }"
        "QPushButton#titleBarCloseButton:hover { background: #E5484D; color: #FFFFFF; }"
        "QPushButton#titleBarCloseButton:pressed { background: #C93A3F; color: #FFFFFF; }"

        // ---- 侧栏：统一浅色，右侧一道描边分区；选中项主色浅底 + 左侧色条 ----
        "QWidget#sidebar { background: %3; border-right: 1px solid %8; }"
        // 侧栏导航放进滚动区：小窗口（960×600）下导航项与分组标题不再被压扁堆叠。
        "QScrollArea#sidebarScroll, QScrollArea#sidebarScroll > QWidget, "
        "QWidget#sidebarContent { background: transparent; border: none; }"
        "QLabel#appBrand { color: %2; font-size: 17px; font-weight: 700; padding: 8px 16px 0 16px; }"
        "QLabel#appBrandSub { color: %7; font-size: 11px; padding: 0 16px 12px 16px; }"
        // 分组标题是「层级」，字号必须大于其下的导航项（14px > 13px）。
        "QLabel#navSection { color: #667085; font-size: 14px; font-weight: 700; "
        "  padding: 16px 16px 4px 16px; }"
        "QPushButton#navItem { background: transparent; color: %4; border: none; "
        "  border-left: 3px solid transparent; border-radius: 8px; text-align: left; "
        "  padding: 8px 12px 8px 22px; min-height: 34px; font-size: 13px; }"
        "QPushButton#navItem:hover { background: %5; color: %2; }"
        "QPushButton#navItem:checked { background: %5; color: %11; border-left: 3px solid %11; "
        "  font-weight: 700; }"
        "QPushButton#navItem:disabled { color: #BFC6D4; background: transparent; }"
        // E12-I：高级工具二级区（默认收起）+ 主导航层级区分
        "QPushButton#navItem[primaryNav=\"true\"] { font-size: 14px; font-weight: 600; }"
        "QPushButton#advancedToolsToggle { background: transparent; color: %7; border: none; "
        "  border-radius: 8px; text-align: left; padding: 8px 12px 8px 22px; "
        "  min-height: 34px; font-size: 12px; font-weight: 600; }"
        "QPushButton#advancedToolsToggle:hover { background: %5; color: %2; }"
        "QWidget#advancedToolsPanel { background: transparent; }"
        "QPushButton#navItem[advancedNav=\"true\"] { color: %7; font-size: 12px; "
        "  padding-left: 28px; min-height: 30px; }"
        "QPushButton#navItem[advancedNav=\"true\"]:checked { color: %11; }"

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
        // 主操作按钮统一口径：同一列表同时用于普通 / hover / disabled 三条规则，
        // 避免某个页面的主按钮因为漏加名单而渲染成普通按钮（v0.0.9 统一控件风格）。
        "QPushButton#primary, QPushButton#homeGenerateButton, QPushButton#quickGenerateButton, "
        "QPushButton#discStartButton, QPushButton#discAnalyzeButton, "
        "QPushButton#homeGoPlanButton, QPushButton#planGenerateButton, "
        "QPushButton#planGoStudyButton, "
        "QPushButton#reportGenerateButton, QPushButton#settingsBackupButton, "
        "QPushButton#dependencyRebuildButton, QPushButton#quizComposeButton, "
        "QPushButton#examStartButton, QPushButton#todayStartButton, "
        "QPushButton#importChooseButton, QPushButton#pathApplyButton { "
        "  background: %11; color: #FFFFFF; border: 1px solid %11; "
        "  font-size: 14px; font-weight: 600; min-height: %10px; padding: 6px 22px; }"
        "QPushButton#primary:hover, QPushButton#homeGenerateButton:hover, "
        "QPushButton#quickGenerateButton:hover, QPushButton#discStartButton:hover, "
        "QPushButton#discAnalyzeButton:hover, QPushButton#homeGoPlanButton:hover, "
        "QPushButton#planGenerateButton:hover, QPushButton#planGoStudyButton:hover, "
        "QPushButton#reportGenerateButton:hover, "
        "QPushButton#settingsBackupButton:hover, QPushButton#dependencyRebuildButton:hover, "
        "QPushButton#quizComposeButton:hover, QPushButton#examStartButton:hover, "
        "QPushButton#todayStartButton:hover, QPushButton#importChooseButton:hover, "
        "QPushButton#pathApplyButton:hover "
        "{ background: #2F49BE; border-color: #2F49BE; }"
        "QPushButton#primary:pressed, QPushButton#homeGenerateButton:pressed, "
        "QPushButton#quickGenerateButton:pressed, QPushButton#discStartButton:pressed, "
        "QPushButton#discAnalyzeButton:pressed, QPushButton#homeGoPlanButton:pressed, "
        "QPushButton#planGenerateButton:pressed, QPushButton#planGoStudyButton:pressed, "
        "QPushButton#reportGenerateButton:pressed, QPushButton#settingsBackupButton:pressed, "
        "QPushButton#dependencyRebuildButton:pressed, QPushButton#quizComposeButton:pressed, "
        "QPushButton#examStartButton:pressed, QPushButton#todayStartButton:pressed, "
        "QPushButton#importChooseButton:pressed, QPushButton#pathApplyButton:pressed "
        "{ background: #25399E; border-color: #25399E; }"
        "QPushButton#primary:disabled, QPushButton#homeGenerateButton:disabled, "
        "QPushButton#quickGenerateButton:disabled, QPushButton#homeGoPlanButton:disabled, "
        "QPushButton#discStartButton:disabled, QPushButton#discAnalyzeButton:disabled, "
        "QPushButton#planGenerateButton:disabled, QPushButton#planGoStudyButton:disabled, "
        "QPushButton#reportGenerateButton:disabled, QPushButton#settingsBackupButton:disabled, "
        "QPushButton#dependencyRebuildButton:disabled, QPushButton#quizComposeButton:disabled, "
        "QPushButton#examStartButton:disabled, QPushButton#todayStartButton:disabled, "
        "QPushButton#importChooseButton:disabled, QPushButton#pathApplyButton:disabled "
        "{ background: #A9B6E8; border-color: #A9B6E8; color: #FFFFFF; }"
        "QPushButton#chip { background: %6; color: %11; border: 1px solid %12; "
        "  border-radius: 15px; min-height: 28px; padding: 3px 14px; font-size: 12px; }"
        "QPushButton#chip:hover { background: %5; border-color: %11; }"
        // 首页「开始今天的学习 →」：主色浅底胶囊按钮，醒目但不与「生成知识体系」抢主操作。
        "QPushButton#homeStartTodayButton { background: %5; color: %11; border: 1px solid %12; "
        "  border-radius: 15px; min-height: 30px; padding: 3px 16px; font-size: 13px; "
        "  font-weight: 600; }"
        "QPushButton#homeStartTodayButton:hover { background: #DDE6FF; border-color: %11; }"
        "QPushButton#ghost { background: transparent; border: 1px solid %8; color: %7; }"
        // 次要描边按钮：统一的圆角/内边距/字号/三态，避免各页内联样式覆盖全局 QSS。
        "QPushButton#secondaryButton { background: transparent; color: %11; "
        "  border: 1px solid %8; border-radius: %9px; min-height: %10px; "
        "  padding: 6px 16px; font-size: 13px; }"
        "QPushButton#secondaryButton:hover { background: %5; border-color: %12; }"
        "QPushButton#secondaryButton:pressed { background: #CDD8FA; border-color: %12; }"
        "QPushButton#secondaryButton:disabled { color: #A6AEBD; border-color: %8; }"
        // 次要操作统一为描边（ghost）：重试/取消/查看/排除等，不再各自长得不一样。
        "QPushButton#ghost, QPushButton#retryButton, QPushButton#dataErrorRetryButton, "
        "QPushButton#quickOpenKnowledgeButton, QPushButton#quickCancelButton, "
        "QPushButton#subjectsSetCurrentButton, QPushButton#dependencyExcludeButton, "
        "QPushButton#planCancelButton, QPushButton#planPreviewButton, "
        "QPushButton#pathPreviewButton { "
        "  background: transparent; border: 1px solid %8; color: %7; }"
        "QPushButton#ghost:hover, QPushButton#retryButton:hover, "
        "QPushButton#dataErrorRetryButton:hover, QPushButton#quickOpenKnowledgeButton:hover, "
        "QPushButton#quickCancelButton:hover, QPushButton#subjectsSetCurrentButton:hover, "
        "QPushButton#dependencyExcludeButton:hover, QPushButton#planCancelButton:hover, "
        "QPushButton#planPreviewButton:hover, QPushButton#pathPreviewButton:hover "
        "{ background: %5; color: %2; border-color: %12; }"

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
        // 下拉框/日期/自旋框右侧给箭头留位置，文字不再压到箭头上。
        // 主题/来源等下拉框在空状态或短文本时会被压缩到只剩箭头，统一给最小宽度。
        "QComboBox { padding-right: 28px; min-width: 150px; }"
        "QDateEdit { padding-right: 28px; min-width: 130px; }"
        "QSpinBox, QDoubleSpinBox { padding-right: 24px; }"

        // 箭头统一用资源 PNG（:/icons/chevron-*.png）。旧实现照搬 CSS 的
        // 「border 三角形」写法，但 Qt 样式表不支持 border 画三角，结果下拉框
        // 与自旋框渲染成一个实心小方块/残缺方块——这是用户反馈的箭头问题根因。
        "QSpinBox::up-button, QDoubleSpinBox::up-button "
        "{ subcontrol-origin: border; subcontrol-position: top right; width: 22px; "
        "  background: transparent; border: none; }"
        "QSpinBox::down-button, QDoubleSpinBox::down-button "
        "{ subcontrol-origin: border; subcontrol-position: bottom right; width: 22px; "
        "  background: transparent; border: none; }"
        "QSpinBox::up-button:hover, QDoubleSpinBox::up-button:hover, "
        "QSpinBox::down-button:hover, QDoubleSpinBox::down-button:hover "
        "{ background: #EEF1F6; border-radius: 4px; }"
        "QSpinBox::up-arrow, QDoubleSpinBox::up-arrow "
        "{ image: url(:/icons/chevron-up.png); width: 12px; height: 12px; }"
        "QSpinBox::down-arrow, QDoubleSpinBox::down-arrow "
        "{ image: url(:/icons/chevron-down.png); width: 12px; height: 12px; }"
        // QDateEdit 开启 calendarPopup 时用 drop-down 按钮；未开启时仍是上下自旋。
        "QDateEdit::drop-down { subcontrol-origin: padding; subcontrol-position: top right; "
        "  width: 26px; border: none; background: transparent; }"
        "QDateEdit::down-arrow { image: url(:/icons/chevron-down.png); width: 12px; height: 12px; }"
        "QDateEdit::up-button { subcontrol-origin: border; subcontrol-position: top right; "
        "  width: 22px; background: transparent; border: none; }"
        "QDateEdit::down-button { subcontrol-origin: border; subcontrol-position: bottom right; "
        "  width: 22px; background: transparent; border: none; }"
        "QDateEdit::up-arrow { image: url(:/icons/chevron-up.png); width: 12px; height: 12px; }"

        "QComboBox::drop-down { subcontrol-origin: padding; subcontrol-position: top right; "
        "  width: 28px; border: none; background: transparent; }"
        "QComboBox::down-arrow { image: url(:/icons/chevron-down.png); width: 14px; height: 14px; }"
        "QComboBox::down-arrow:on { image: url(:/icons/chevron-up.png); }"
        "QComboBox QAbstractItemView { background: %6; color: %2; border: 1px solid %8; "
        "  border-radius: %9px; padding: 4px; selection-background-color: %5; "
        "  selection-color: %11; outline: none; }"
        "QComboBox QAbstractItemView::item { min-height: 26px; padding: 3px 8px; }"
        "QComboBox QAbstractItemView::item:hover { background: %5; }"

        // ---- 卡片与分组 ----
        "QFrame#card, QWidget#card { background: %6; border: 1px solid %8; border-radius: %9px; }"
        "QFrame#heroCard, QWidget#heroCard { "
        "  background: qlineargradient(x1:0,y1:0,x2:1,y2:1, stop:0 #FFFFFF, stop:1 %5); "
        "  border: 1px solid %12; border-radius: %9px; }"
        "QGroupBox { background: %6; border: 1px solid %8; border-radius: %9px; "
        "  margin-top: 10px; padding: 12px 12px 10px 12px; font-size: 13px; }"
        "QGroupBox::title { subcontrol-origin: margin; left: 12px; padding: 0 6px; "
        "  color: %11; font-weight: 600; }"

        // ---- E12-I：继续学习工作区 / 我的学习课时进度与每日总结 ----
        "QFrame#homeContinueCard, QFrame#myLearningProgressCard, QFrame#myLearningDailyCard { "
        "  background: %6; border: 1px solid %12; border-radius: %9px; }"
        "QFrame#homeContinueCard[state=\"unavailable\"], "
        "QFrame#homeContinueCard[state=\"error\"] { border-color: #FDA29B; }"
        "QLabel#continueLessonTitle { color: %2; font-size: 16px; font-weight: 700; }"
        "QLabel#continueLessonMeta { color: %7; font-size: 12px; }"
        "QLabel#continueSummary { color: %7; font-size: 12px; }"
        "QLabel#myLearningProgressNotice, QLabel#myLearningDailyNotice { color: %7; font-size: 12px; }"
        "QPushButton#homeContinueButton, QPushButton#myLearningContinueButton { "
        "  background: %11; color: #FFFFFF; border: 1px solid %11; border-radius: %9px; "
        "  min-height: %10px; padding: 6px 18px; font-size: 13px; font-weight: 600; }"
        "QPushButton#homeContinueButton:hover, QPushButton#myLearningContinueButton:hover { "
        "  background: #1D4ED8; border-color: #1D4ED8; }"
        "QPushButton#homeContinueButton:pressed, QPushButton#myLearningContinueButton:pressed { "
        "  background: #1E40AF; border-color: #1E40AF; }"
        "QPushButton#homeContinueButton:disabled, QPushButton#myLearningContinueButton:disabled { "
        "  background: #A6AEBD; border-color: #A6AEBD; color: #FFFFFF; }"

        // ---- E12-J：学习会话内的练习与自测面板 ----
        "QFrame#sessionPracticeCard { background: %6; border: 1px solid %12; "
        "  border-radius: %9px; }"
        "QLabel#sessionPracticeMeta { color: %7; font-size: 12px; font-weight: 600; }"
        "QLabel#sessionPracticeStem { color: %2; font-size: 15px; font-weight: 600; }"
        "QLabel#sessionPracticeFeedback { background: %5; border: 1px solid %12; "
        "  border-radius: 8px; padding: 8px 10px; color: %2; font-size: 13px; }"
        "QLabel#sessionPracticeFeedback[state=\"error\"] { background: #FEF3F2; "
        "  border-color: #FDA29B; }"
        "QPushButton#sessionPracticeButton { background: %5; color: %11; "
        "  border: 1px solid %12; font-weight: 600; }"
        "QPushButton#sessionPracticeButton:hover { background: #DDE6FF; border-color: %11; }"
        "QPushButton#sessionPracticeSubmitButton { background: %11; color: #FFFFFF; "
        "  border: 1px solid %11; font-weight: 600; }"
        "QPushButton#sessionPracticeSubmitButton:hover { background: #1D4ED8; "
        "  border-color: #1D4ED8; }"
        "QPushButton#sessionPracticeSubmitButton:disabled { background: #A6AEBD; "
        "  border-color: #A6AEBD; color: #FFFFFF; }"
        "QPushButton#sessionPracticeCloseButton, QPushButton#sessionPracticeNextButton { "
        "  background: transparent; border: 1px solid %8; color: %7; }"
        "QPushButton#sessionPracticeCloseButton:hover, QPushButton#sessionPracticeNextButton:hover { "
        "  background: %5; color: %2; border-color: %12; }"

        // ---- 文本层级 ----
        "QLabel#pageTitle { font-size: %13px; font-weight: 700; color: %2; }"
        "QLabel#pageSubtitle, QLabel#hint { color: %7; font-size: 12px; }"
        "QLabel#eyebrow { color: %11; font-size: 11px; font-weight: 700; }"
        "QLabel#sectionTitle { color: %2; font-size: 15px; font-weight: 600; }"
        "QLabel#statValue { color: %11; font-size: 24px; font-weight: 700; }"
        "QLabel#statCaption { color: %7; font-size: 12px; }"
        // 语义文字层级：错误/警告/空列表提示统一走主题，禁止页面内联手写颜色。
        "QLabel#errorText { color: %14; font-size: 13px; }"
        "QLabel#warningText { color: %15; font-size: 13px; }"
        "QLabel#listEmpty { color: %7; font-size: 12px; }"
        // 页面内既有的次级说明文字：原本靠内联 setFont 手工模拟，
        // 会连字体族一起覆盖（页面与全局字体不一致），统一收进主题。
        "QLabel#domainLabel { color: %7; font-size: 12px; }"
        "QLabel#discStepsHint { color: %11; font-size: 13px; font-weight: 600; padding: 4px 0; }"
        // 状态块：页面级「服务不可用 / 读取失败」统一成错误横幅外观。
        // 用属性选择器而不是改 objectName，测试依赖现有 objectName 不能动。
        "QLabel[state=\"error\"] { background: #FEF3F2; border: 1px solid #FDA29B; "
        "  border-radius: %9px; padding: 8px 10px; }"
        "QLabel[state=\"warn\"] { background: #FFF8EB; border: 1px solid #F5C26B; "
        "  border-radius: %9px; padding: 8px 10px; }"

        // ---- 学习内容面板（标题 / 内容 / 示例）与任务条目（标题 + 预计时间） ----
        "QFrame#learningContentCard { background: %6; border: 1px solid %8; "
        "  border-radius: %9px; }"
        "QScrollArea#learningContentScroll, QScrollArea#learningContentScroll > QWidget, "
        "QWidget#learningContentBodyContainer { background: transparent; border: none; }"
        "QLabel#contentCaption { color: %11; font-size: 11px; font-weight: 700; }"
        "QLabel#learningContentTitle { color: %2; font-size: 19px; font-weight: 700; }"
        "QLabel#learningContentBody { color: %2; font-size: 14px; }"
        "QFrame#exampleBox { background: %5; border: 1px solid %12; border-radius: 8px; }"
        "QLabel#learningContentExample { color: %2; font-size: 13px; }"
        "QLabel#learningContentSources { color: %7; font-size: 11px; }"
        "QLabel#learningContentEmpty { color: %7; font-size: 13px; }"
        "QWidget#taskItemWidget { background: transparent; }"
        "QLabel#taskItemTitle { color: %2; font-size: 14px; font-weight: 600; }"
        "QLabel#taskItemMeta { color: %7; font-size: 12px; }"
        "QListWidget#todayTaskList::item, QListWidget#planTaskList::item { padding: 2px; }"
        "QLabel#todaySummary { color: %2; font-size: 13px; font-weight: 600; }"
        "QLabel#todayPacingBanner { background: #FFF8EB; border: 1px solid #F5C26B; "
        "  border-radius: 8px; padding: 8px 10px; color: %2; font-size: 12px; }"
        "QScrollArea#planScroll, QScrollArea#planScroll > QWidget, QWidget#planContent, "
        "QScrollArea#todayScroll, QScrollArea#todayScroll > QWidget, QWidget#todayContent, "
        "QScrollArea#homeScroll, QScrollArea#homeScroll > QWidget, QWidget#homeContent, "
        "QScrollArea#settingsScroll, QScrollArea#settingsScroll > QWidget, QWidget#settingsContent, "
        "QScrollArea#examScroll, QScrollArea#examScroll > QWidget, QWidget#examContent, "
        "QScrollArea#quizScroll, QScrollArea#quizScroll > QWidget, QWidget#quizContent, "
        "QScrollArea#knowledgeRightScroll, QScrollArea#knowledgeRightScroll > QWidget, "
        "QWidget#knowledgeRightContent "
        "{ background: transparent; border: none; }"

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
        "{ background: %11; border: 1px solid %11; image: url(:/icons/check.png); }"
        "QHeaderView::section { background: %1; color: %7; border: none; "
        "  border-bottom: 1px solid %8; padding: 6px; font-size: 12px; }"

        "QCheckBox, QRadioButton { color: %2; font-size: 13px; spacing: 6px; }"
        "QCheckBox::indicator { width: 18px; height: 18px; border: 1px solid #B9C2D2; "
        "  border-radius: 4px; background: %6; }"
        "QCheckBox::indicator:checked { background: %11; border: 1px solid %11; "
        "  image: url(:/icons/check.png); }"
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
             QString::number(fontTitle().pixelSize()), error().name(), warning().name());
    qApp->setStyleSheet(qss);
}

} // namespace presentation
} // namespace kf
