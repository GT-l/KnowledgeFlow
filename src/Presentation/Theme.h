#pragma once

#include <QColor>
#include <QFont>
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
    static QColor background();    ///< 主背景：浅灰白
    static QColor card();          ///< 内容卡片：白
    static QColor accent();        ///< 主强调：克制的蓝
    static QColor success();       ///< 低饱和绿
    static QColor warning();       ///< 琥珀
    static QColor error();         ///< 柔和红
    static QColor textPrimary();   ///< 深灰
    static QColor textSecondary(); ///< 中灰
    static QColor border();        ///< 浅灰

    // ---- 字号层级 ----
    static QFont fontTitle();      ///< 页面标题
    static QFont fontBody();       ///< 正文
    static QFont fontSecondary();  ///< 辅助文字

    // ---- 尺寸 ----
    static int sidebarWidth();     ///< 左侧导航宽度（spec §2：220–240）
    static int radiusPx();         ///< 卡片圆角统一值
    static int controlHeight();    ///< 按钮/输入框统一高度
    static int spacingUnit();      ///< 基础间距

    /// 全局应用：palette + 统一 QSS。在 main() 创建 QApplication 后调用一次。
    static void apply();
};

} // namespace presentation
} // namespace kf
