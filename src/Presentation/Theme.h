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
 */
class Theme
{
public:
    // ---- 色彩 ----
    static QColor background();      ///< 主背景：浅冷灰
    static QColor card();            ///< 内容卡片：白
    static QColor accent();          ///< 主强调：靛蓝
    static QColor accentSoft();      ///< 强调浅底（选中/提示）
    static QColor sidebar();         ///< 侧边栏深色底
    static QColor sidebarText();     ///< 侧边栏文字
    static QColor success();         ///< 低饱和绿
    static QColor warning();         ///< 琥珀
    static QColor error();           ///< 柔和红
    static QColor textPrimary();     ///< 深墨
    static QColor textSecondary();   ///< 中灰
    static QColor border();          ///< 浅灰描边

    // ---- 字号层级 ----
    static QFont fontTitle();        ///< 页面标题
    static QFont fontBody();         ///< 正文
    static QFont fontSecondary();    ///< 辅助文字

    // ---- 尺寸 ----
    static int sidebarWidth();       ///< 左侧导航宽度（spec §2：220–240）
    static int radiusPx();           ///< 卡片圆角统一值
    static int controlHeight();      ///< 按钮/输入框统一高度
    static int spacingUnit();        ///< 基础间距

    /// 页面内容区统一外边距（左右 24 / 上下 20）。所有页面必须用它，禁止各页自定，
    /// 否则切换页面时内容会左右跳动（v0.0.9 统一布局口径）。
    static QMargins pageMargins();

    /// 列表类控件按行数折算的最大高度（行高 24px + 间距 4px）。
    static int listHeight(int rows);

    /// 全局应用：palette + 统一 QSS。在 main() 创建 QApplication 后调用一次。
    static void apply();
};

} // namespace presentation
} // namespace kf
