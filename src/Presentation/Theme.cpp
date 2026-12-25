#include "Theme.h"

#include <QApplication>
#include <QGuiApplication>
#include <QHash>
#include <QPalette>
#include <QStyleHints>
#include <QWidget>

namespace kf
{
namespace presentation
{

namespace
{

struct Tokens
{
    bool dark = false;
    QString bg;             // 主背景
    QString bgAlt;          // 次级/交替行/悬浮面
    QString sidebar;        // 侧栏
    QString card;           // 卡片
    QString cardHover;      // 卡片/控件悬浮
    QString text;           // 主文字
    QString textSecondary;  // 次文字
    QString textMuted;      // 禁用/弱化文字
    QString sidebarText;    // 侧栏文字
    QString accent;         // 主强调
    QString accentHover;    // 主强调 hover
    QString accentPressed;  // 主强调 pressed
    QString accentOn;       // 强调底上的文字
    QString accentSoft;     // 强调浅底
    QString accentSoftHover;
    QString accentSoftPressed;
    QString accentBorder;   // 强调描边
    QString border;         // 常规描边
    QString borderStrong;   // 强描边（输入框/勾选框）
    QString rowLine;        // 列表分隔线
    QString disabledBg;
    QString disabledSolidBg;
    QString success;
    QString warning;
    QString error;
    QString errorBg;
    QString errorBorder;
    QString warnBg;
    QString warnBorder;
    QString progressTrack;
    QString scrollHandle;
    QString scrollHandleHover;
    QString indicator;
    QString headerBg;
    QString heroGrad;
    QString primaryGrad;
    QString primaryGradHover;
    QString glow;
};

Tokens lightTokens()
{
    Tokens t;
    t.dark = false;
    t.bg = QStringLiteral("#F2F6FC");
    t.bgAlt = QStringLiteral("#E8F0FA");
    t.sidebar = QStringLiteral("#E9F1FB");
    t.card = QStringLiteral("#FFFFFF");
    t.cardHover = QStringLiteral("#F4F9FF");
    t.text = QStringLiteral("#12233A");
    t.textSecondary = QStringLiteral("#526982");
    t.textMuted = QStringLiteral("#9AAABF");
    t.sidebarText = QStringLiteral("#3B5270");
    t.accent = QStringLiteral("#0369D6");
    t.accentHover = QStringLiteral("#0B84EE");
    t.accentPressed = QStringLiteral("#0556B4");
    t.accentOn = QStringLiteral("#FFFFFF");
    t.accentSoft = QStringLiteral("#DFF1FF");
    t.accentSoftHover = QStringLiteral("#CDE8FF");
    t.accentSoftPressed = QStringLiteral("#B8DCFF");
    t.accentBorder = QStringLiteral("#7CC4FF");
    t.border = QStringLiteral("#D3E1F2");
    t.borderStrong = QStringLiteral("#B2C6DF");
    t.rowLine = QStringLiteral("#E7EEF8");
    t.disabledBg = QStringLiteral("#EDF2F8");
    t.disabledSolidBg = QStringLiteral("#A9BDD6");
    t.success = QStringLiteral("#0D7A5F");
    t.warning = QStringLiteral("#B14A09");
    t.error = QStringLiteral("#C52A24");
    t.errorBg = QStringLiteral("#FEF2F2");
    t.errorBorder = QStringLiteral("#F5A6A0");
    t.warnBg = QStringLiteral("#FFF7E7");
    t.warnBorder = QStringLiteral("#F2C16B");
    t.progressTrack = QStringLiteral("#DFE9F6");
    t.scrollHandle = QStringLiteral("#B9CCE4");
    t.scrollHandleHover = QStringLiteral("#7FA6D4");
    t.indicator = QStringLiteral("#A5BAD3");
    t.headerBg = QStringLiteral("#EAF2FC");
    t.heroGrad = QStringLiteral("qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 #FFFFFF,stop:0.55 #F4FAFF,stop:1 #E7F3FF)");
    t.primaryGrad = QStringLiteral("qlineargradient(x1:0,y1:0,x2:1,y2:0,stop:0 #0369D6,stop:1 #0891D8)");
    t.primaryGradHover = QStringLiteral("qlineargradient(x1:0,y1:0,x2:1,y2:0,stop:0 #0B84EE,stop:1 #14A6E8)");
    t.glow = QStringLiteral("#38BDF8");
    return t;
}

Tokens darkTokens()
{
    Tokens t;
    t.dark = true;
    t.bg = QStringLiteral("#0A1220");
    t.bgAlt = QStringLiteral("#101C30");
    t.sidebar = QStringLiteral("#0D1728");
    t.card = QStringLiteral("#111F34");
    t.cardHover = QStringLiteral("#172A45");
    t.text = QStringLiteral("#E6F1FB");
    t.textSecondary = QStringLiteral("#94AAC4");
    t.textMuted = QStringLiteral("#5C7290");
    t.sidebarText = QStringLiteral("#A8BDD6");
    t.accent = QStringLiteral("#38BDF8");
    t.accentHover = QStringLiteral("#5CCBFF");
    t.accentPressed = QStringLiteral("#1F9FDF");
    t.accentOn = QStringLiteral("#06182A");
    t.accentSoft = QStringLiteral("#13324B");
    t.accentSoftHover = QStringLiteral("#1A4160");
    t.accentSoftPressed = QStringLiteral("#225275");
    t.accentBorder = QStringLiteral("#2A7EB0");
    t.border = QStringLiteral("#223854");
    t.borderStrong = QStringLiteral("#34516F");
    t.rowLine = QStringLiteral("#1A2B43");
    t.disabledBg = QStringLiteral("#162438");
    t.disabledSolidBg = QStringLiteral("#2A3C55");
    t.success = QStringLiteral("#34D399");
    t.warning = QStringLiteral("#FBBF24");
    t.error = QStringLiteral("#FB7185");
    t.errorBg = QStringLiteral("#341924");
    t.errorBorder = QStringLiteral("#7F3345");
    t.warnBg = QStringLiteral("#332716");
    t.warnBorder = QStringLiteral("#7C5B23");
    t.progressTrack = QStringLiteral("#1B2C44");
    t.scrollHandle = QStringLiteral("#2C4665");
    t.scrollHandleHover = QStringLiteral("#42749F");
    t.indicator = QStringLiteral("#416080");
    t.headerBg = QStringLiteral("#14243B");
    t.heroGrad = QStringLiteral("qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 #13243C,stop:0.6 #101E33,stop:1 #0D2B43)");
    t.primaryGrad = QStringLiteral("qlineargradient(x1:0,y1:0,x2:1,y2:0,stop:0 #0EA5E9,stop:1 #38BDF8)");
    t.primaryGradHover = QStringLiteral("qlineargradient(x1:0,y1:0,x2:1,y2:0,stop:0 #38BDF8,stop:1 #67D5FF)");
    t.glow = QStringLiteral("#7DD3FC");
    return t;
}

Tokens currentTokens;
bool applyingTheme = false;

bool systemPrefersDark()
{
    // 可选环境变量覆盖（默认跟随系统；便于无系统主题环境下验证深色方案）。
    const QByteArray override = qgetenv("KF_THEME");
    if (override.compare("dark", Qt::CaseInsensitive) == 0)
        return true;
    if (override.compare("light", Qt::CaseInsensitive) == 0)
        return false;
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    const auto scheme = QGuiApplication::styleHints()->colorScheme();
    if (scheme == Qt::ColorScheme::Dark)
        return true;
    if (scheme == Qt::ColorScheme::Light)
        return false;
#endif
    return qApp->palette().window().color().lightness() < 128;
}

QHash<QString, QString> tokenMap(const Tokens &t)
{
    return {
        { QStringLiteral("%bg%"), t.bg },
        { QStringLiteral("%bgAlt%"), t.bgAlt },
        { QStringLiteral("%sidebar%"), t.sidebar },
        { QStringLiteral("%card%"), t.card },
        { QStringLiteral("%cardHover%"), t.cardHover },
        { QStringLiteral("%text%"), t.text },
        { QStringLiteral("%textSecondary%"), t.textSecondary },
        { QStringLiteral("%textMuted%"), t.textMuted },
        { QStringLiteral("%sidebarText%"), t.sidebarText },
        { QStringLiteral("%accent%"), t.accent },
        { QStringLiteral("%accentHover%"), t.accentHover },
        { QStringLiteral("%accentPressed%"), t.accentPressed },
        { QStringLiteral("%accentOn%"), t.accentOn },
        { QStringLiteral("%accentSoft%"), t.accentSoft },
        { QStringLiteral("%accentSoftHover%"), t.accentSoftHover },
        { QStringLiteral("%accentSoftPressed%"), t.accentSoftPressed },
        { QStringLiteral("%accentBorder%"), t.accentBorder },
        { QStringLiteral("%border%"), t.border },
        { QStringLiteral("%borderStrong%"), t.borderStrong },
        { QStringLiteral("%rowLine%"), t.rowLine },
        { QStringLiteral("%disabledBg%"), t.disabledBg },
        { QStringLiteral("%disabledSolidBg%"), t.disabledSolidBg },
        { QStringLiteral("%success%"), t.success },
        { QStringLiteral("%warning%"), t.warning },
        { QStringLiteral("%error%"), t.error },
        { QStringLiteral("%errorBg%"), t.errorBg },
        { QStringLiteral("%errorBorder%"), t.errorBorder },
        { QStringLiteral("%warnBg%"), t.warnBg },
        { QStringLiteral("%warnBorder%"), t.warnBorder },
        { QStringLiteral("%progressTrack%"), t.progressTrack },
        { QStringLiteral("%scrollHandle%"), t.scrollHandle },
        { QStringLiteral("%scrollHandleHover%"), t.scrollHandleHover },
        { QStringLiteral("%indicator%"), t.indicator },
        { QStringLiteral("%headerBg%"), t.headerBg },
        { QStringLiteral("%heroGrad%"), t.heroGrad },
        { QStringLiteral("%primaryGrad%"), t.primaryGrad },
        { QStringLiteral("%primaryGradHover%"), t.primaryGradHover },
        { QStringLiteral("%glow%"), t.glow },
        { QStringLiteral("%radius%"), QString::number(Theme::radiusPx()) },
        { QStringLiteral("%ctrlH%"), QString::number(Theme::controlHeight()) },
        { QStringLiteral("%titleSize%"), QString::number(Theme::fontTitle().pixelSize()) },
        { QStringLiteral("%chevronDown%"),
          t.dark ? QStringLiteral(":/icons/chevron-down-dark.png") : QStringLiteral(":/icons/chevron-down.png") },
        { QStringLiteral("%chevronUp%"),
          t.dark ? QStringLiteral(":/icons/chevron-up-dark.png") : QStringLiteral(":/icons/chevron-up.png") }
    };
}

QString expandTokens(QString qss, const QHash<QString, QString> &map)
{
    for (auto it = map.constBegin(); it != map.constEnd(); ++it)
        qss.replace(it.key(), it.value());
    return qss;
}

/// 各页面构造时用 Theme::error()/warning()/textSecondary() 等生成的内联样式，
/// 在系统主题切换时同步替换旧的色值，避免深色下残留浅色文字。
void refreshInlineStyles(const Tokens &oldTokens, const Tokens &newTokens, QWidget *root)
{
    if (!root)
        return;
    QHash<QString, QString> colorMap;
    auto pair = [&](const QString &from, const QString &to) {
        if (!from.isEmpty() && from != to)
            colorMap.insert(from, to);
    };
    pair(oldTokens.text, newTokens.text);
    pair(oldTokens.textSecondary, newTokens.textSecondary);
    pair(oldTokens.sidebarText, newTokens.sidebarText);
    pair(oldTokens.accent, newTokens.accent);
    pair(oldTokens.success, newTokens.success);
    pair(oldTokens.warning, newTokens.warning);
    pair(oldTokens.error, newTokens.error);
    pair(oldTokens.errorBg, newTokens.errorBg);
    pair(oldTokens.errorBorder, newTokens.errorBorder);
    pair(oldTokens.warnBg, newTokens.warnBg);
    pair(oldTokens.warnBorder, newTokens.warnBorder);
    pair(oldTokens.border, newTokens.border);
    pair(oldTokens.card, newTokens.card);
    pair(oldTokens.bg, newTokens.bg);
    if (colorMap.isEmpty())
        return;
    for (QWidget *w : root->findChildren<QWidget *>())
    {
        const QString qss = w->styleSheet();
        if (qss.isEmpty())
            continue;
        QString updated = qss;
        for (auto it = colorMap.constBegin(); it != colorMap.constEnd(); ++it)
            updated.replace(it.key(), it.value());
        if (updated != qss)
            w->setStyleSheet(updated);
    }
}

QColor colorOf(const QString &hex)
{
    return QColor(hex);
}

} // namespace

QColor Theme::background()    { return colorOf(currentTokens.bg); }
QColor Theme::card()          { return colorOf(currentTokens.card); }
QColor Theme::accent()        { return colorOf(currentTokens.accent); }
QColor Theme::accentSoft()    { return colorOf(currentTokens.accentSoft); }
QColor Theme::sidebar()       { return colorOf(currentTokens.sidebar); }
QColor Theme::sidebarText()   { return colorOf(currentTokens.sidebarText); }
QColor Theme::success()       { return colorOf(currentTokens.success); }
QColor Theme::warning()       { return colorOf(currentTokens.warning); }
QColor Theme::error()         { return colorOf(currentTokens.error); }
QColor Theme::textPrimary()   { return colorOf(currentTokens.text); }
QColor Theme::textSecondary() { return colorOf(currentTokens.textSecondary); }
QColor Theme::border()        { return colorOf(currentTokens.border); }
bool Theme::isDark()          { return currentTokens.dark; }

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

int Theme::sidebarWidth()   { return 214; }
int Theme::radiusPx()       { return 10; }
int Theme::controlHeight()  { return 24; }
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
    if (applyingTheme)
        return;
    applyingTheme = true;
    const Tokens oldTokens = currentTokens;
    currentTokens = systemPrefersDark() ? darkTokens() : lightTokens();
    const Tokens &t = currentTokens;

    QPalette palette;
    palette.setColor(QPalette::Window, colorOf(t.bg));
    palette.setColor(QPalette::WindowText, colorOf(t.text));
    palette.setColor(QPalette::Base, colorOf(t.card));
    palette.setColor(QPalette::Text, colorOf(t.text));
    palette.setColor(QPalette::Button, colorOf(t.card));
    palette.setColor(QPalette::ButtonText, colorOf(t.text));
    palette.setColor(QPalette::Highlight, colorOf(t.accent));
    palette.setColor(QPalette::HighlightedText, colorOf(t.accentOn));
    palette.setColor(QPalette::Link, colorOf(t.accent));
    palette.setColor(QPalette::ToolTipBase, colorOf(t.card));
    palette.setColor(QPalette::ToolTipText, colorOf(t.text));
    palette.setColor(QPalette::PlaceholderText, colorOf(t.textSecondary));
    palette.setColor(QPalette::AlternateBase, colorOf(t.bgAlt));
    palette.setColor(QPalette::Disabled, QPalette::Text, colorOf(t.textMuted));
    palette.setColor(QPalette::Disabled, QPalette::ButtonText, colorOf(t.textMuted));
    qApp->setPalette(palette);

    // 科技风统一 QSS：冷色分层、细描边、电光蓝主操作、左侧导航发光选中条。
    // 所有颜色走 %token% 占位，随系统 light/dark 实时切换。
    const QString qss = QStringLiteral(
        "QMainWindow, QWidget { background: %bg%; color: %text%; }"
        "QLabel { background: transparent; }"
        "QFrame#centralRoot, QWidget#centralRoot { background: %bg%; }"

        // ---- 侧栏：细描边分区 + 发光选中条 ----
        "QWidget#sidebar { background: %sidebar%; border-right: 1px solid %border%; }"
        "QScrollArea#sidebarScroll, QScrollArea#sidebarScroll > QWidget, "
        "QWidget#sidebarContent { background: transparent; border: none; }"
        "QLabel#appBrand { color: %text%; font-size: 17px; font-weight: 700; "
        "  padding: 8px 10px 0 10px; border-left: 3px solid %glow%; border-radius: 2px; }"
        "QPushButton#navItem { background: transparent; color: %sidebarText%; border: none; "
        "  border-radius: 8px; text-align: left; "
        "  padding: 4px 10px 4px 14px; min-height: 28px; font-size: 13px; }"
        "QPushButton#navItem:hover { background: %accentSoft%; color: %text%; }"
        "QPushButton#navItem:checked { background: %accentSoft%; color: %accent%; "
        "  border-left: 3px solid %accent%; padding-left: 11px; font-weight: 700; }"
        "QPushButton#navItem:disabled { color: %textMuted%; background: transparent; }"
        "QPushButton#navItem[primaryNav=\"true\"] { font-size: 14px; font-weight: 500; }"
        "QPushButton#advancedToolsToggle { background: transparent; color: %textSecondary%; "
        "  border: none; border-radius: 8px; text-align: left; padding: 4px 10px 4px 14px; "
        "  min-height: 28px; font-size: 13px; font-weight: 600; }"
        "QPushButton#advancedToolsToggle:hover { background: %accentSoft%; color: %text%; }"
        "QWidget#advancedToolsPanel { background: transparent; }"
        "QPushButton#navItem[advancedNav=\"true\"] { color: %textSecondary%; font-size: 12px; "
        "  padding-left: 28px; min-height: 30px; }"
        "QPushButton#navItem[advancedNav=\"true\"]:checked { color: %accent%; "
        "  border-left: 3px solid %accent%; padding-left: 25px; }"

        // ---- 基础按钮 ----
        "QPushButton { background: %card%; color: %text%; border: 1px solid %border%; "
        "  border-radius: %radius%px; min-height: %ctrlH%px; padding: 6px 16px; font-size: 13px; }"
        "QPushButton:hover { border-color: %accentBorder%; background: %cardHover%; }"
        "QPushButton:pressed { background: %accentSoft%; }"
        "QPushButton:disabled { color: %textMuted%; background: %disabledBg%; border-color: %border%; }"
        "QPushButton:focus { border-color: %accent%; }"

        // 主操作按钮统一渐变 + 高亮描边
        "QPushButton#primary, QPushButton#homeGenerateButton, QPushButton#quickGenerateButton, "
        "QPushButton#discStartButton, QPushButton#discAnalyzeButton, "
        "QPushButton#homeGoPlanButton, QPushButton#planGenerateButton, "
        "QPushButton#planGoStudyButton, "
        "QPushButton#reportGenerateButton, QPushButton#settingsBackupButton, "
        "QPushButton#dependencyRebuildButton, QPushButton#quizComposeButton, "
        "QPushButton#examStartButton, QPushButton#todayStartButton, "
        "QPushButton#importChooseButton, QPushButton#pathApplyButton { "
        "  background: %primaryGrad%; color: %accentOn%; border: 1px solid %accent%; "
        "  font-size: 14px; font-weight: 600; min-height: %ctrlH%px; padding: 6px 22px; }"
        "QPushButton#primary:hover, QPushButton#homeGenerateButton:hover, "
        "QPushButton#quickGenerateButton:hover, QPushButton#discStartButton:hover, "
        "QPushButton#discAnalyzeButton:hover, QPushButton#homeGoPlanButton:hover, "
        "QPushButton#planGenerateButton:hover, QPushButton#planGoStudyButton:hover, "
        "QPushButton#reportGenerateButton:hover, "
        "QPushButton#settingsBackupButton:hover, QPushButton#dependencyRebuildButton:hover, "
        "QPushButton#quizComposeButton:hover, QPushButton#examStartButton:hover, "
        "QPushButton#todayStartButton:hover, QPushButton#importChooseButton:hover, "
        "QPushButton#pathApplyButton:hover "
        "{ background: %primaryGradHover%; border-color: %accentHover%; }"
        "QPushButton#primary:pressed, QPushButton#homeGenerateButton:pressed, "
        "QPushButton#quickGenerateButton:pressed, QPushButton#discStartButton:pressed, "
        "QPushButton#discAnalyzeButton:pressed, QPushButton#homeGoPlanButton:pressed, "
        "QPushButton#planGenerateButton:pressed, QPushButton#planGoStudyButton:pressed, "
        "QPushButton#reportGenerateButton:pressed, QPushButton#settingsBackupButton:pressed, "
        "QPushButton#dependencyRebuildButton:pressed, QPushButton#quizComposeButton:pressed, "
        "QPushButton#examStartButton:pressed, QPushButton#todayStartButton:pressed, "
        "QPushButton#importChooseButton:pressed, QPushButton#pathApplyButton:pressed "
        "{ background: %accentPressed%; border-color: %accentPressed%; }"
        "QPushButton#primary:disabled, QPushButton#homeGenerateButton:disabled, "
        "QPushButton#quickGenerateButton:disabled, QPushButton#homeGoPlanButton:disabled, "
        "QPushButton#discStartButton:disabled, QPushButton#discAnalyzeButton:disabled, "
        "QPushButton#planGenerateButton:disabled, QPushButton#planGoStudyButton:disabled, "
        "QPushButton#reportGenerateButton:disabled, QPushButton#settingsBackupButton:disabled, "
        "QPushButton#dependencyRebuildButton:disabled, QPushButton#quizComposeButton:disabled, "
        "QPushButton#examStartButton:disabled, QPushButton#todayStartButton:disabled, "
        "QPushButton#importChooseButton:disabled, QPushButton#pathApplyButton:disabled "
        "{ background: %disabledSolidBg%; border-color: %disabledSolidBg%; color: %accentOn%; }"

        "QPushButton#chip { background: %card%; color: %accent%; border: 1px solid %accentBorder%; "
        "  border-radius: 15px; min-height: 28px; padding: 3px 14px; font-size: 12px; }"
        "QPushButton#chip:hover { background: %accentSoft%; border-color: %accent%; }"
        "QPushButton#homeStartTodayButton { background: %accentSoft%; color: %accent%; "
        "  border: 1px solid %accentBorder%; border-radius: 15px; min-height: 30px; "
        "  padding: 3px 16px; font-size: 13px; font-weight: 600; }"
        "QPushButton#homeStartTodayButton:hover { background: %accentSoftHover%; border-color: %accent%; }"
        "QPushButton#secondaryButton { background: transparent; color: %accent%; "
        "  border: 1px solid %borderStrong%; border-radius: %radius%px; min-height: %ctrlH%px; "
        "  padding: 6px 16px; font-size: 13px; }"
        "QPushButton#secondaryButton:hover { background: %accentSoft%; border-color: %accentBorder%; }"
        "QPushButton#secondaryButton:pressed { background: %accentSoftPressed%; border-color: %accent%; }"
        "QPushButton#secondaryButton:disabled { color: %textMuted%; border-color: %border%; }"
        "QPushButton#ghost, QPushButton#retryButton, QPushButton#dataErrorRetryButton, "
        "QPushButton#quickOpenKnowledgeButton, QPushButton#quickCancelButton, "
        "QPushButton#subjectsSetCurrentButton, QPushButton#dependencyExcludeButton, "
        "QPushButton#planCancelButton, QPushButton#planPreviewButton, "
        "QPushButton#pathPreviewButton { "
        "  background: transparent; border: 1px solid %border%; color: %textSecondary%; }"
        "QPushButton#ghost:hover, QPushButton#retryButton:hover, "
        "QPushButton#dataErrorRetryButton:hover, QPushButton#quickOpenKnowledgeButton:hover, "
        "QPushButton#quickCancelButton:hover, QPushButton#subjectsSetCurrentButton:hover, "
        "QPushButton#dependencyExcludeButton:hover, QPushButton#planCancelButton:hover, "
        "QPushButton#planPreviewButton:hover, QPushButton#pathPreviewButton:hover "
        "{ background: %accentSoft%; color: %text%; border-color: %accentBorder%; }"

        // ---- 输入控件 ----
        "QLineEdit, QPlainTextEdit, QTextEdit, QSpinBox, QDoubleSpinBox, QDateEdit, QComboBox { "
        "  background: %card%; color: %text%; border: 1px solid %borderStrong%; "
        "  border-radius: %radius%px; min-height: %ctrlH%px; padding: 4px 10px; font-size: 13px; "
        "  selection-background-color: %accentSoft%; selection-color: %text%; }"
        "QLineEdit:focus, QPlainTextEdit:focus, QTextEdit:focus, QSpinBox:focus, "
        "QDoubleSpinBox:focus, QDateEdit:focus, QComboBox:focus "
        "{ border: 2px solid %accent%; padding: 3px 9px; }"
        "QLineEdit:disabled, QSpinBox:disabled, QDateEdit:disabled, QComboBox:disabled "
        "{ background: %disabledBg%; color: %textMuted%; }"
        "QComboBox { padding-right: 28px; min-width: 150px; }"
        "QDateEdit { padding-right: 28px; min-width: 130px; }"
        "QSpinBox, QDoubleSpinBox { padding-right: 24px; }"
        "QSpinBox::up-button, QDoubleSpinBox::up-button "
        "{ subcontrol-origin: border; subcontrol-position: top right; width: 22px; "
        "  background: transparent; border: none; }"
        "QSpinBox::down-button, QDoubleSpinBox::down-button "
        "{ subcontrol-origin: border; subcontrol-position: bottom right; width: 22px; "
        "  background: transparent; border: none; }"
        "QSpinBox::up-button:hover, QDoubleSpinBox::up-button:hover, "
        "QSpinBox::down-button:hover, QDoubleSpinBox::down-button:hover "
        "{ background: %accentSoft%; border-radius: 4px; }"
        "QSpinBox::up-arrow, QDoubleSpinBox::up-arrow "
        "{ image: url(%chevronUp%); width: 12px; height: 12px; }"
        "QSpinBox::down-arrow, QDoubleSpinBox::down-arrow "
        "{ image: url(%chevronDown%); width: 12px; height: 12px; }"
        "QDateEdit::drop-down { subcontrol-origin: padding; subcontrol-position: top right; "
        "  width: 26px; border: none; background: transparent; }"
        "QDateEdit::down-arrow { image: url(%chevronDown%); width: 12px; height: 12px; }"
        "QDateEdit::up-button { subcontrol-origin: border; subcontrol-position: top right; "
        "  width: 22px; background: transparent; border: none; }"
        "QDateEdit::down-button { subcontrol-origin: border; subcontrol-position: bottom right; "
        "  width: 22px; background: transparent; border: none; }"
        "QDateEdit::up-arrow { image: url(%chevronUp%); width: 12px; height: 12px; }"
        "QComboBox::drop-down { subcontrol-origin: padding; subcontrol-position: top right; "
        "  width: 28px; border: none; background: transparent; }"
        "QComboBox::down-arrow { image: url(%chevronDown%); width: 14px; height: 14px; }"
        "QComboBox::down-arrow:on { image: url(%chevronUp%); }"
        "QComboBox QAbstractItemView { background: %card%; color: %text%; border: 1px solid %borderStrong%; "
        "  border-radius: %radius%px; padding: 4px; selection-background-color: %accentSoft%; "
        "  selection-color: %accent%; outline: none; }"
        "QComboBox QAbstractItemView::item { min-height: 26px; padding: 3px 8px; }"
        "QComboBox QAbstractItemView::item:hover { background: %accentSoft%; }"

        // ---- 卡片与分组：科技风细顶边高光 ----
        "QFrame#card, QWidget#card { background: %card%; border: 1px solid %border%; "
        "  border-top: 2px solid %glow%; border-radius: %radius%px; }"
        "QFrame#heroCard, QWidget#heroCard { background: %heroGrad%; "
        "  border: 1px solid %border%; border-radius: %radius%px; }"
        "QGroupBox { background: %card%; border: 1px solid %border%; border-radius: %radius%px; "
        "  margin-top: 10px; padding: 12px 12px 10px 12px; font-size: 13px; }"
        "QGroupBox::title { subcontrol-origin: margin; left: 12px; padding: 0 6px; "
        "  color: %accent%; font-weight: 600; }"

        // ---- 继续学习 / 我的学习 ----
        "QFrame#homeContinueCard, QFrame#myLearningProgressCard, QFrame#myLearningDailyCard { "
        "  background: %card%; border: 1px solid %accentBorder%; border-radius: %radius%px; }"
        "QFrame#homeContinueCard[state=\"unavailable\"], "
        "QFrame#homeContinueCard[state=\"error\"] { border-color: %errorBorder%; }"
        "QLabel#continueLessonTitle { color: %text%; font-size: 16px; font-weight: 700; }"
        "QLabel#continueLessonMeta, QLabel#continueSummary, "
        "QLabel#myLearningProgressNotice, QLabel#myLearningDailyNotice { "
        "  color: %textSecondary%; font-size: 12px; }"
        "QPushButton#homeContinueButton, QPushButton#myLearningContinueButton { "
        "  background: %primaryGrad%; color: %accentOn%; border: 1px solid %accent%; "
        "  border-radius: %radius%px; min-height: %ctrlH%px; padding: 6px 18px; "
        "  font-size: 13px; font-weight: 600; }"
        "QPushButton#homeContinueButton:hover, QPushButton#myLearningContinueButton:hover { "
        "  background: %primaryGradHover%; border-color: %accentHover%; }"
        "QPushButton#homeContinueButton:pressed, QPushButton#myLearningContinueButton:pressed { "
        "  background: %accentPressed%; border-color: %accentPressed%; }"
        "QPushButton#homeContinueButton:disabled, QPushButton#myLearningContinueButton:disabled { "
        "  background: %disabledSolidBg%; border-color: %disabledSolidBg%; color: %accentOn%; }"

        // ---- 学习会话练习面板 ----
        "QFrame#sessionPracticeCard { background: %card%; border: 1px solid %accentBorder%; "
        "  border-radius: %radius%px; }"
        "QLabel#sessionPracticeMeta { color: %textSecondary%; font-size: 12px; font-weight: 600; }"
        "QLabel#sessionPracticeStem { color: %text%; font-size: 15px; font-weight: 600; }"
        "QLabel#sessionPracticeFeedback { background: %accentSoft%; border: 1px solid %accentBorder%; "
        "  border-radius: 8px; padding: 8px 10px; color: %text%; font-size: 13px; }"
        "QLabel#sessionPracticeFeedback[state=\"error\"] { background: %errorBg%; "
        "  border-color: %errorBorder%; }"
        "QPushButton#sessionPracticeButton { background: %accentSoft%; color: %accent%; "
        "  border: 1px solid %accentBorder%; font-weight: 600; }"
        "QPushButton#sessionPracticeButton:hover { background: %accentSoftHover%; border-color: %accent%; }"
        "QPushButton#sessionPracticeSubmitButton { background: %primaryGrad%; color: %accentOn%; "
        "  border: 1px solid %accent%; font-weight: 600; }"
        "QPushButton#sessionPracticeSubmitButton:hover { background: %primaryGradHover%; "
        "  border-color: %accentHover%; }"
        "QPushButton#sessionPracticeSubmitButton:disabled { background: %disabledSolidBg%; "
        "  border-color: %disabledSolidBg%; color: %accentOn%; }"
        "QPushButton#sessionPracticeCloseButton, QPushButton#sessionPracticeNextButton { "
        "  background: transparent; border: 1px solid %border%; color: %textSecondary%; }"
        "QPushButton#sessionPracticeCloseButton:hover, QPushButton#sessionPracticeNextButton:hover { "
        "  background: %accentSoft%; color: %text%; border-color: %accentBorder%; }"

        // ---- 文本层级 ----
        "QLabel#pageTitle { font-size: %titleSize%px; font-weight: 700; color: %text%; }"
        "QLabel#pageSubtitle, QLabel#hint { color: %textSecondary%; font-size: 12px; }"
        "QLabel#eyebrow { color: %accent%; font-size: 11px; font-weight: 700; }"
        "QLabel#sectionTitle { color: %text%; font-size: 15px; font-weight: 600; }"
        "QLabel#statValue { color: %accent%; font-size: 24px; font-weight: 700; }"
        "QLabel#statCaption { color: %textSecondary%; font-size: 12px; }"
        "QLabel#errorText { color: %error%; font-size: 13px; }"
        "QLabel#warningText { color: %warning%; font-size: 13px; }"
        "QLabel#listEmpty { color: %textSecondary%; font-size: 12px; }"
        "QLabel#domainLabel { color: %textSecondary%; font-size: 12px; }"
        "QLabel#discStepsHint { color: %accent%; font-size: 13px; font-weight: 600; padding: 4px 0; }"
        "QLabel[state=\"error\"] { background: %errorBg%; border: 1px solid %errorBorder%; "
        "  border-radius: %radius%px; padding: 8px 10px; }"
        "QLabel[state=\"warn\"] { background: %warnBg%; border: 1px solid %warnBorder%; "
        "  border-radius: %radius%px; padding: 8px 10px; }"

        // ---- 学习内容面板 ----
        "QFrame#learningContentCard { background: %card%; border: 1px solid %border%; "
        "  border-radius: %radius%px; }"
        "QScrollArea#learningContentScroll, QScrollArea#learningContentScroll > QWidget, "
        "QWidget#learningContentBodyContainer { background: transparent; border: none; }"
        "QLabel#contentCaption { color: %accent%; font-size: 11px; font-weight: 700; }"
        "QLabel#learningContentTitle { color: %text%; font-size: 19px; font-weight: 700; }"
        "QLabel#learningContentBody { color: %text%; font-size: 14px; }"
        "QFrame#exampleBox { background: %accentSoft%; border: 1px solid %accentBorder%; "
        "  border-radius: 8px; }"
        "QLabel#learningContentExample { color: %text%; font-size: 13px; }"
        "QLabel#learningContentSources, QLabel#learningContentEmpty { "
        "  color: %textSecondary%; font-size: 12px; }"
        // SectionCard 动态构建的教学块：走全局主题，避免深色下浅底浅字。
        "QFrame#sectionCard { background: %card%; border: 1px solid %border%; border-radius: 10px; }"
        "QLabel#sectionBadge { color: %accent%; background: %accentSoft%; "
        "  border-radius: 6px; padding: 2px 10px; font-weight: 600; }"
        "QPlainTextEdit#codeBlock { background: #0F172A; color: #E6EDF3; border: 1px solid %border%; "
        "  border-radius: 8px; padding: 8px; selection-background-color: %accentBorder%; }"
        "QLabel#formulaBlock { background: %bgAlt%; color: %text%; border-left: 3px solid %accent%; "
        "  border-radius: 6px; padding: 14px; }"
        "QLabel#selfCheckAnswer { background: %cardHover%; color: %text%; "
        "  border: 1px solid %accentBorder%; border-radius: 6px; padding: 10px; }"
        "QWidget#taskItemWidget { background: transparent; }"
        "QLabel#taskItemTitle { color: %text%; font-size: 14px; font-weight: 600; }"
        "QLabel#taskItemMeta { color: %textSecondary%; font-size: 12px; }"
        "QListWidget#todayTaskList::item, QListWidget#planTaskList::item { padding: 2px; }"
        "QLabel#todaySummary { color: %text%; font-size: 13px; font-weight: 600; }"
        "QLabel#todayPacingBanner { background: %warnBg%; border: 1px solid %warnBorder%; "
        "  border-radius: 8px; padding: 8px 10px; color: %text%; font-size: 12px; }"
        "QScrollArea#planScroll, QScrollArea#planScroll > QWidget, QWidget#planContent, "
        "QScrollArea#todayScroll, QScrollArea#todayScroll > QWidget, QWidget#todayContent, "
        "QScrollArea#homeScroll, QScrollArea#homeScroll > QWidget, QWidget#homeContent, "
        "QScrollArea#settingsScroll, QScrollArea#settingsScroll > QWidget, QWidget#settingsContent, "
        "QScrollArea#examScroll, QScrollArea#examScroll > QWidget, QWidget#examContent, "
        "QScrollArea#quizScroll, QScrollArea#quizScroll > QWidget, QWidget#quizContent, "
        "QScrollArea#knowledgeRightScroll, QScrollArea#knowledgeRightScroll > QWidget, "
        "QWidget#knowledgeRightContent "
        "{ background: transparent; border: none; }"

        // ---- 列表/树/表 ----
        "QListWidget, QTreeWidget, QTableWidget { background: %card%; "
        "  alternate-background-color: %bgAlt%; border: 1px solid %border%; "
        "  border-radius: %radius%px; font-size: 13px; outline: none; }"
        "QListWidget::item, QTreeWidget::item, QTableWidget::item { padding: 5px 6px; "
        "  border-bottom: 1px solid %rowLine%; min-height: 22px; }"
        "QListWidget::item:hover, QTreeWidget::item:hover { background: %cardHover%; }"
        "QListWidget::item:selected, QTreeWidget::item:selected, QTableWidget::item:selected "
        "{ background: %accentSoft%; color: %accent%; }"
        "QListWidget::indicator, QTreeWidget::indicator { width: 18px; height: 18px; "
        "  border: 1px solid %indicator%; border-radius: 4px; background: %card%; }"
        "QListWidget::indicator:checked, QTreeWidget::indicator:checked "
        "{ background: %accent%; border: 1px solid %accent%; image: url(:/icons/check.png); }"
        "QHeaderView::section { background: %headerBg%; color: %textSecondary%; border: none; "
        "  border-bottom: 1px solid %border%; padding: 6px; font-size: 12px; }"

        "QCheckBox, QRadioButton { color: %text%; font-size: 13px; spacing: 6px; }"
        "QCheckBox::indicator { width: 18px; height: 18px; border: 1px solid %indicator%; "
        "  border-radius: 4px; background: %card%; }"
        "QCheckBox::indicator:checked { background: %accent%; border: 1px solid %accent%; "
        "  image: url(:/icons/check.png); }"
        "QRadioButton::indicator { width: 18px; height: 18px; border: 1px solid %indicator%; "
        "  border-radius: 9px; background: %card%; }"
        "QRadioButton::indicator:checked { background: %accent%; border: 3px solid %card%; "
        "  border-radius: 9px; }"

        // ---- 标签页 ----
        "QTabWidget::pane { border: 1px solid %border%; border-radius: %radius%px; background: %card%; "
        "  top: -1px; }"
        "QTabBar::tab { background: %bgAlt%; color: %textSecondary%; border: 1px solid %border%; "
        "  padding: 7px 16px; min-width: 70px; }"
        "QTabBar::tab:first { border-top-left-radius: %radius%px; }"
        "QTabBar::tab:last { border-top-right-radius: %radius%px; }"
        "QTabBar::tab:selected { background: %card%; color: %accent%; font-weight: 600; "
        "  border-bottom: 2px solid %accent%; }"

        // ---- 进度与反馈 ----
        "QProgressBar { background: %progressTrack%; border: none; border-radius: 6px; "
        "  height: 8px; text-align: center; font-size: 11px; color: %text%; }"
        "QProgressBar::chunk { background: %primaryGrad%; border-radius: 6px; }"
        "QFrame#dataErrorBanner, QWidget#dataErrorBanner { background: %errorBg%; "
        "  border: 1px solid %errorBorder%; border-radius: %radius%px; }"

        // ---- 滚动条：细、圆角、隐藏箭头 ----
        "QScrollBar:vertical { background: transparent; width: 10px; margin: 0; }"
        "QScrollBar::handle:vertical { background: %scrollHandle%; border-radius: 5px; min-height: 30px; }"
        "QScrollBar::handle:vertical:hover { background: %scrollHandleHover%; }"
        "QScrollBar:add-line:vertical, QScrollBar:sub-line:vertical { height: 0; }"
        "QScrollBar:horizontal { background: transparent; height: 10px; margin: 0; }"
        "QScrollBar::handle:horizontal { background: %scrollHandle%; border-radius: 5px; min-width: 30px; }"
        "QScrollBar::handle:horizontal:hover { background: %scrollHandleHover%; }"
        "QScrollBar:add-line:horizontal, QScrollBar:sub-line:horizontal { width: 0; }"
        "QLabel#homeEvidencePreview { color: %text%; font-size: 15px; padding: 6px 14px; }"
        "QTreeWidget#quickResultTree, QListWidget#sessionSectionList { border: none; background: %sidebar%; }"
        "QTreeWidget#quickResultTree::item, QListWidget#sessionSectionList::item { border: none; padding: 6px; }"
        "QLineEdit#topicInput { min-height: 32px; padding: 4px 12px; background: %card%; "
        "  border: 1px solid %accentBorder%; font-size: 15px; }"
        "QLineEdit#topicInput:focus { border: 2px solid %accent%; }"
        "QPushButton#homeGenerateButton { min-height: 28px; }"
        "QPushButton#sessionNextButton { background: %primaryGrad%; color: %accentOn%; "
        "  border-color: %accent%; }"
        "QPushButton#sessionNextButton:disabled { background: %disabledBg%; color: %textMuted%; "
        "  border-color: %border%; }"
        // ---- 顶栏命令栏与品牌细节 ----
        "QFrame#topCommandBar { background: %sidebar%; border: none; "
        "  border-bottom: 1px solid %border%; min-height: 52px; max-height: 52px; }"
        "QLabel#topCrumbPath { color: %textMuted%; font-size: 11px; font-weight: 700; }"
        "QLabel#topCrumbTitle { color: %text%; font-size: 13px; font-weight: 700; }"
        "QLabel#topThemeBadge { color: %accent%; background: %accentSoft%; "
        "  border: 1px solid %accentBorder%; border-radius: 12px; padding: 3px 10px; font-size: 11px; }"
        "QPushButton#topQuickAction { background: %accentSoft%; color: %accent%; "
        "  border: 1px solid %accentBorder%; border-radius: 14px; min-height: 26px; "
        "  padding: 3px 14px; font-size: 12px; font-weight: 600; }"
        "QPushButton#topQuickAction:hover { background: %accentSoftHover%; border-color: %accent%; }"
        "QLabel#appBrandSub { color: %accent%; font-size: 10px; font-weight: 700; "
        "  padding: 2px 0 6px 13px; letter-spacing: 1px; }"
        "QLabel#navGroupLabel { color: %textMuted%; font-size: 11px; font-weight: 700; "
        "  padding: 2px 10px 4px 14px; }"
        "QLabel#sidebarFooterHint { color: %textMuted%; font-size: 11px; padding: 6px 12px 2px 14px; }"

        // ---- 首页三步流程与双栏审阅工作台 ----
        "QFrame#flowStrip { background: %card%; border: 1px solid %border%; "
        "  border-top: 2px solid %accentBorder%; border-radius: %radius%px; }"
        "QLabel#stepBadge { color: %accentOn%; background: %accent%; border-radius: 6px; "
        "  padding: 2px 7px; font-size: 11px; font-weight: 700; min-width: 20px; }"
        "QLabel#flowStepTitle { color: %text%; font-size: 13px; font-weight: 700; padding-left: 6px; }"
        "QLabel#flowStepDesc { color: %textSecondary%; font-size: 11px; }"
        "QLabel#flowArrow { color: %accent%; font-size: 18px; font-weight: 700; }"
        "QFrame#homeReader { background: %card%; border: 1px solid %accentBorder%; "
        "  border-top: 2px solid %accent%; border-radius: %radius%px; }"
        "QFrame#homeTreePane { background: transparent; border: none; }"
        "QFrame#homePreviewShell { background: %sidebar%; border: 1px solid %border%; "
        "  border-radius: 10px; }"
        "QScrollArea#homePreviewScroll, QScrollArea#homePreviewScroll > QWidget { "
        "  background: transparent; border: none; }"
        "QLabel#homePreviewTitle { color: %text%; font-size: 15px; font-weight: 700; }"
        "QLabel#homePreviewMeta { color: %accent%; font-size: 11px; font-weight: 600; }"
        "QLabel#homeStructureStats { color: %accent%; background: %accentSoft%; "
        "  border: 1px solid %accentBorder%; border-radius: 8px; padding: 8px 12px; font-size: 12px; }"
        "QLineEdit#homeTreeFilter { min-height: 30px; font-size: 13px; }"

        // ---- 知识体系三视图阅读器 ----
        "QWidget#knowledgeRightPanel { background: %bg%; }"
        "QTextBrowser#knowledgeCardReader { background: %card%; color: %text%; "
        "  border: 1px solid %border%; border-radius: 10px; padding: 8px; font-size: 14px; }"
        "QLabel#knowledgeCardMeta { color: %accent%; font-size: 12px; font-weight: 600; }"
        "QLabel#knowledgeMissingAspects { color: %textSecondary%; background: %bgAlt%; "
        "  border: 1px solid %border%; border-radius: 8px; padding: 6px 10px; font-size: 11px; }"
        "QPushButton#knowledgeConfirmButton { background: %primaryGrad%; color: %accentOn%; "
        "  border: 1px solid %accent%; font-weight: 600; }"

        // ---- 学习会话专注页 ----
        "QLabel#sessionTitle { color: %text%; font-size: 20px; font-weight: 700; }"
        "QLabel#sessionMetaLabel, QLabel#sessionTimeLabel, QLabel#sessionRemainingLabel, "
        "QLabel#sessionProgressLabel { color: %textSecondary%; font-size: 12px; }"
        "QPushButton#sessionCompleteButton { background: %primaryGrad%; color: %accentOn%; "
        "  border: 1px solid %accent%; font-weight: 600; }"
        "QPushButton#sessionMarkKeyButton, QPushButton#sessionCompleteSectionButton { "
        "  background: %accentSoft%; color: %accent%; border: 1px solid %accentBorder%; font-weight: 600; }"

        "QToolTip { background: %card%; color: %text%; border: 1px solid %accentBorder%; "
        "  border-radius: 6px; padding: 5px 8px; font-size: 12px; }"
        );

    qApp->setStyleSheet(expandTokens(qss, tokenMap(t)));
    // 仅当旧方案确实生效过才回填内联样式，避免首次 apply 时无谓遍历。
    if (!oldTokens.bg.isEmpty())
    {
        for (QWidget *top : qApp->topLevelWidgets())
            refreshInlineStyles(oldTokens, t, top);
    }
    applyingTheme = false;
}

} // namespace presentation
} // namespace kf
