#pragma once

#include <QColor>
#include <QFont>
#include <QMargins>
#include <QString>

class QApplication;

namespace kf
{
namespace presentation
{

/**
 * @brief DesignToken（UI_UX_SPEC §3）。全项目唯一的颜色/字体/尺寸来源，
 * 页面不允许自行定义颜色。修改视觉必须改这里。
 *
 * 视觉风格：科技风（冷色玻璃层、霓虹强调边、细网格感分隔）；
 * 自动跟随系统 light/dark 主题，并在系统主题变化时实时重刷 QSS 与内联样式。
 */
class Theme
{
public:
    // ---- 色彩（随系统主题动态返回当前方案） ----
    static QColor background();      ///< 主背景
    static QColor card();            ///< 内容卡片
    static QColor accent();          ///< 主强调（电光蓝 / 青）
    static QColor accentSoft();      ///< 强调浅底（选中/提示）
    static QColor sidebar();         ///< 侧边栏底
    static QColor sidebarText();     ///< 侧边栏文字
    static QColor success();         ///< 成功绿
    static QColor warning();         ///< 琥珀
    static QColor error();           ///< 柔和红
    static QColor textPrimary();     ///< 主文字
    static QColor textSecondary();   ///< 次文字
    static QColor border();          ///< 描边

    /// 当前生效的是否为深色方案（由系统主题决定）。
    static bool isDark();

    // ---- 字号层级 ----
    static QFont fontTitle();        ///< 页面标题
    static QFont fontBody();         ///< 正文
    static QFont fontSecondary();    ///< 辅助文字

    // ---- 尺寸 ----
    static int sidebarWidth();       ///< 左侧导航宽度
    static int radiusPx();           ///< 卡片圆角统一值
    static int controlHeight();      ///< 按钮/输入框统一高度
    static int spacingUnit();        ///< 基础间距

    /// 页面内容区统一外边距。所有页面必须用它，禁止各页自定。
    static QMargins pageMargins();

    /// 列表类控件按行数折算的最大高度。
    static int listHeight(int rows);

    /// 全局应用：palette + 统一 QSS。在 main() 创建 QApplication 后调用；
    /// 系统主题切换事件也会再次调用，重复调用安全（内部防重入）。
    static void apply();
};

} // namespace presentation
} // namespace kf
