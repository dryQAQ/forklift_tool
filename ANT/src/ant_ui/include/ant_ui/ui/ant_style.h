/**
 * @file ant_style.h
 * @brief Ant 风格控件（按钮/输入框/数字框/下拉框）的浅色调色板与几何常量。
 *
 * 参考工程 QtAntWidgets 的 DesignSystem 浅色主题；设置窗口是浅色页面，因此这里
 * 固定一组浅色常量，不引入 DesignSystem / MaskWidget / TransparentMask。
 * 后续若把控件用到深色页面（部署工具页），再按页面扩展深色常量，不要在这里
 * 加“全局主题切换”——本文件只做常量，不是第二套主题系统。
 */
#ifndef ANT_UI_UI_ANT_STYLE_H
#define ANT_UI_UI_ANT_STYLE_H

#include <QColor>

namespace ant_ui
{
namespace ui
{
namespace antstyle
{

/** @brief Ant Design 主色 #1677FF（参考 DesignSystem 浅色 primaryColor）。 */
inline QColor primaryColor() { return QColor(22, 119, 255); }
/** @brief 主色悬停/浅一档 #4096FF。 */
inline QColor primaryHoverColor() { return QColor(64, 150, 255); }
/** @brief 主色按下/深一档 #0958D9。 */
inline QColor primaryActiveColor() { return QColor(9, 88, 217); }

/** @brief 主文字 #1F2329。 */
inline QColor textColor() { return QColor(31, 35, 41); }
/** @brief 次要文字 #5C6673。 */
inline QColor textSecondaryColor() { return QColor(92, 102, 115); }
/** @brief 占位文字 #969696（参考 placeholderColor）。 */
inline QColor placeholderColor() { return QColor(150, 150, 150); }

/** @brief 常规边框 #D9D9D9（Ant Design 4 默认边框）。 */
inline QColor borderColor() { return QColor(217, 217, 217); }
/** @brief 数字框边框 #C8C8C8（参考 AntBaseDoubleSpinBox 正常态）。 */
inline QColor spinBorderColor() { return QColor(200, 200, 200); }

/** @brief 控件白底。 */
inline QColor surfaceColor() { return QColor(255, 255, 255); }
/** @brief 禁用底 #F5F5F5。 */
inline QColor disabledSurfaceColor() { return QColor(245, 245, 245); }
/** @brief 禁用文字 #BFBFBF。 */
inline QColor disabledTextColor() { return QColor(191, 191, 191); }
/** @brief 淡色填充（输入框悬停/选中底、下拉选中项底） #E6F4FF。 */
inline QColor primarySoftColor() { return QColor(230, 244, 255); }

/** @brief 下拉弹层悬停项底色 #F5F5F5。 */
inline QColor popupItemHoverColor() { return QColor(245, 245, 245); }
/** @brief 下拉弹层阴影（半透明黑）。 */
inline QColor popupShadowColor() { return QColor(0, 0, 0, 38); }

constexpr int kControlHeight = 32;   ///< 输入框/数字框/下拉框最小高度
constexpr int kButtonHeight = 34;    ///< 按钮最小高度
constexpr int kRadius = 6;           ///< 按钮/数字框/下拉框圆角
constexpr int kInputRadius = 8;      ///< 输入框圆角
constexpr int kComboItemHeight = 36; ///< 下拉弹层单项高度（随字体可增高）
constexpr int kComboPopupMaxHeight = 240; ///< 下拉弹层列表最大高度
constexpr int kComboPopupShadow = 6;      ///< 下拉弹层四周阴影/定位留白
constexpr int kComboPopupPadding = 4;     ///< 下拉弹层卡片内边距

}  // namespace antstyle
}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_ANT_STYLE_H
