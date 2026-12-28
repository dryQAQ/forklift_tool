/**
 * @file app_theme.h
 * @brief 可由 ant_ui.json 的 display.theme_* 配置的界面区域配色。
 *
 * 只负责主窗口外壳与部署工具页六个区域的背景/前景/强调色及其派生状态色。
 * 不引入 QtAntWidgets / DesignSystem 依赖，也不改变 Ant 浅色对话框体系。
 * display.style=1 时另在配色取值处叠加风格 1 的区域背景（见 styleOneRegionBackground）。
 */
#ifndef ANT_UI_UI_APP_THEME_H
#define ANT_UI_UI_APP_THEME_H

#include <QColor>
#include <QDebug>
#include <QString>
#include <QStringList>
#include <QVector>

#include <cmath>

#include "ant_ui/storage/config_store.h"

namespace ant_ui
{
namespace ui
{

struct RegionPalette
{
  QColor background;
  QColor foreground;
  QColor accent;
  QColor surface;
  QColor raised;
  QColor border;
  QColor hover;
  QColor pressed;
  QColor selected;
  QColor muted;
  QColor disabled;
  QColor inputBackground;
  QColor accentHover;
  QColor accentPressed;
  QColor onAccent;
};

/** @brief 设置窗口「主题 → 界面配色」里一项可编辑的颜色。 */
struct ThemeColorOption
{
  QString key;
  QString label;
  QString defaultColor;
};

/**
 * @brief 部署工具栏在 ant_ui.json 中可配置的一项整数尺寸。
 *
 * 0 统一表示「默认/自动」：图标类回退到 defaultValue，高度和宽度类由布局
 * 自动决定。非 0 值必须位于 [minimum, maximum] 内，否则告警后回退默认。
 * 这些尺寸仅在配置文件中调整（display.<key>），设置窗口不提供编辑入口。
 */
struct ToolbarMetricOption
{
  QString key;
  QString label;
  int defaultValue{0};
  int minimum{0};
  int maximum{0};
};

inline QVector<ToolbarMetricOption> toolbarMetricOptions()
{
  return {
      {QStringLiteral("toolbar_height"), QStringLiteral("顶部工具栏高度"), 0, 64, 240},
      {QStringLiteral("toolbar_icon_size"), QStringLiteral("顶部 action 图标大小"), 44, 8, 64},
      {QStringLiteral("toolbar_text_size"), QStringLiteral("顶部 action 按钮文字"), 12, 8, 32},
      {QStringLiteral("tooltip_font_size"), QStringLiteral("悬停提示字号"), 0, 8, 32},
      {QStringLiteral("icon_size"), QStringLiteral("左侧 action 图标大小"), 36, 8, 64},
      {QStringLiteral("sidebar_text_size"), QStringLiteral("左侧 action 按钮文字"), 12, 8, 32},
      {QStringLiteral("property_tab_height"), QStringLiteral("右侧页签栏高度"), 0, 24, 72},
      {QStringLiteral("property_tab_min_width"), QStringLiteral("右侧页签最小宽度"), 0, 40, 300},
      {QStringLiteral("property_tab_text_size"), QStringLiteral("右侧页签文字"), 12, 8, 32},
      {QStringLiteral("station_route_panel_width"), QStringLiteral("右侧工具栏整体宽度"), 280,
       280, 640},
  };
}

/** @brief 读取一项工具栏尺寸：空/0 = 默认，非法值告警回退默认。 */
inline int toolbarMetricValue(const ToolbarMetricOption& option)
{
  const QString text = view::ConfigStore::value(option.key).trimmed();
  if (text.isEmpty())
  {
    return option.defaultValue;
  }
  bool ok = false;
  const int value = text.toInt(&ok);
  if (!ok || value < 0 || (value > 0 && (value < option.minimum || value > option.maximum)))
  {
    qWarning().noquote() << QStringLiteral("显示配置 display.%1=%2 无效（0=默认，或 %3–%4）")
                                .arg(option.key, text)
                                .arg(option.minimum)
                                .arg(option.maximum);
    return option.defaultValue;
  }
  // 0 表示默认/自动。高度、宽度和提示字号的原生自动值就是 0；图标和文字
  // 则回退到各自的默认值，和旧的 readIconPixels(0) 语义一致。
  return value == 0 ? option.defaultValue : value;
}

/**
 * @brief 全部界面配色项（显示模块 display.theme_*）。
 *
 * 顺序即设置窗口的显示顺序；默认值与 ConfigStore / ant_ui.json 保持一致。
 */
inline QVector<ThemeColorOption> themeColorOptions()
{
  return {
      {QStringLiteral("theme_top_bar_bg"), QStringLiteral("顶部系统栏 / 标题栏背景"),
       QStringLiteral("#ffffff")},
      {QStringLiteral("theme_top_bar_fg"), QStringLiteral("顶部系统栏 / 标题栏文字"),
       QStringLiteral("#35475a")},
      {QStringLiteral("theme_tool_menu_bar_bg"), QStringLiteral("工具栏背景"),
       QStringLiteral("#2e3235")},
      {QStringLiteral("theme_tool_action_bar_fg"), QStringLiteral("工具栏文字"),
       QStringLiteral("#cfd7df")},
      {QStringLiteral("theme_station_route_bg"), QStringLiteral("站点/路线页背景"),
       QStringLiteral("#2b2f33")},
      {QStringLiteral("theme_station_route_fg"), QStringLiteral("站点/路线页文字"),
       QStringLiteral("#ffffff")},
      {QStringLiteral("theme_tool_sidebar_bg"), QStringLiteral("工具组子栏目背景"),
       QStringLiteral("#262a2d")},
      {QStringLiteral("theme_tool_sidebar_fg"), QStringLiteral("工具组子栏目文字"),
       QStringLiteral("#d6dde4")},
      {QStringLiteral("theme_status_bar_bg"), QStringLiteral("底部状态栏背景"),
       QStringLiteral("#ffffff")},
      {QStringLiteral("theme_status_bar_fg"), QStringLiteral("底部状态栏文字"),
       QStringLiteral("#526274")},
      {QStringLiteral("theme_accent"), QStringLiteral("强调色"), QStringLiteral("#4a90d9")},
  };
}

inline QColor mixColor(const QColor& from, const QColor& to, qreal ratio)
{
  const qreal t = qBound<qreal>(0.0, ratio, 1.0);
  return QColor::fromRgbF(from.redF() + (to.redF() - from.redF()) * t,
                          from.greenF() + (to.greenF() - from.greenF()) * t,
                          from.blueF() + (to.blueF() - from.blueF()) * t,
                          from.alphaF() + (to.alphaF() - from.alphaF()) * t);
}

inline QString cssColor(const QColor& color)
{
  if (color.alpha() == 255)
  {
    return color.name(QColor::HexRgb);
  }
  return QStringLiteral("rgba(%1,%2,%3,%4)")
      .arg(color.red())
      .arg(color.green())
      .arg(color.blue())
      .arg(QString::number(color.alphaF(), 'f', 3));
}

/** @brief QColor → 配置文本；不透明写 #rrggbb，带透明度写 #aarrggbb。 */
inline QString themeColorText(const QColor& color)
{
  return color.alpha() == 255 ? color.name(QColor::HexRgb)
                              : color.name(QColor::HexArgb);
}

/**
 * @brief ant_ui.json 的 display.style：0 = 原有主题设置（默认），1 = 风格 1。
 *
 * 风格 1 是在 display.theme_* 之上叠加的配色预设：只覆盖指定的区域背景色，
 * 不改写配置值，也不影响 display.style=0 时的既有界面。
 */
inline int uiStyle()
{
  return view::ConfigStore::intValue(QStringLiteral("style"), 0, 0, 1);
}

inline bool uiStyleIsOne()
{
  return uiStyle() == 1;
}

/** @brief 风格 1 对六块区域背景色的覆盖；不适用时返回无效 QColor。 */
inline QColor styleOneRegionBackground(const QString& key)
{
  if (!uiStyleIsOne())
  {
    return QColor();
  }
  if (key == QLatin1String("theme_top_bar_bg"))
  {
    return QColor(QStringLiteral("#1c2431"));
  }
  if (key == QLatin1String("theme_tool_menu_bar_bg"))
  {
    return QColor(QStringLiteral("#343841"));
  }
  if (key == QLatin1String("theme_tool_sidebar_bg"))
  {
    return QColor(QStringLiteral("#181f29"));
  }
  if (key == QLatin1String("theme_station_route_bg"))
  {
    return QColor(QStringLiteral("#242c39"));
  }
  if (key == QLatin1String("theme_status_bar_bg"))
  {
    return QColor(QStringLiteral("#27313b"));
  }
  return QColor();
}

/** @brief 风格 1 下站点页「属性操作 / 站点操作」按钮的可点击/禁用底色。 */
inline QColor styleOneStationActionBackground(bool enabled)
{
  return QColor(enabled ? QStringLiteral("#1F8996") : QStringLiteral("#24505E"));
}

/** @brief 风格 1 下站点页「属性操作 / 站点操作」按钮在可点击态的鼠标悬停底色。 */
inline QColor styleOneStationActionHoverBackground()
{
  return QColor(QStringLiteral("#DBA45B"));
}

/** @brief WCAG 相对亮度，用于在风格 1 的新底色上判断原有前景色是否仍可读。 */
inline qreal relativeLuminance(const QColor& color)
{
  const auto linear = [](qreal channel) {
    return channel <= 0.04045 ? channel / 12.92
                              : std::pow((channel + 0.055) / 1.055, 2.4);
  };
  return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF()) +
         0.0722 * linear(color.blueF());
}

inline qreal contrastRatio(const QColor& first, const QColor& second)
{
  const qreal firstLuminance = relativeLuminance(first);
  const qreal secondLuminance = relativeLuminance(second);
  return (qMax(firstLuminance, secondLuminance) + 0.05) /
         (qMin(firstLuminance, secondLuminance) + 0.05);
}

/**
 * @brief 风格 1 覆盖背景后，原前景色对比度不足时自动换成可读的浅色/深色。
 *
 * 仅在风格 1 的覆盖背景上使用；原配置前景色对比度足够时保持不变。
 */
inline QColor readableForegroundOn(const QColor& background, const QColor& preferred)
{
  if (preferred.isValid() && contrastRatio(background, preferred) >= 3.0)
  {
    return preferred;
  }
  const QColor light(QStringLiteral("#e6edf3"));
  const QColor dark(QStringLiteral("#18202a"));
  return contrastRatio(background, light) >= contrastRatio(background, dark) ? light : dark;
}

/** @brief 用有序参数依次替换 %1..%n（Qt 5.12 的多参 QString::arg 上限较低）。 */
inline QString formatThemeCss(QString pattern, const QStringList& values)
{
  for (const QString& value : values)
  {
    pattern = pattern.arg(value);
  }
  return pattern;
}

inline QColor themeColor(const QString& key, const QString& fallback)
{
  const QString configured = view::ConfigStore::value(key).trimmed();
  if (configured.isEmpty())
  {
    return QColor(fallback);
  }
  const QColor color(configured);
  if (color.isValid())
  {
    return color;
  }
  qWarning().noquote() << QStringLiteral("主题颜色配置 %1=%2 无效，回退 %3")
                              .arg(key, configured, fallback);
  return QColor(fallback);
}

inline QColor themeAccent()
{
  return themeColor(QStringLiteral("theme_accent"), QStringLiteral("#4a90d9"));
}

inline RegionPalette makeRegionPalette(const QColor& background, const QColor& foreground,
                                       const QColor& accent)
{
  RegionPalette palette;
  palette.background = background;
  palette.foreground = foreground;
  palette.accent = accent;
  palette.surface = mixColor(palette.background, palette.foreground, 0.025);
  palette.raised = mixColor(palette.background, palette.foreground, 0.075);
  palette.border = mixColor(palette.background, palette.foreground, 0.115);
  palette.hover = mixColor(palette.background, palette.foreground, 0.06);
  palette.pressed = mixColor(palette.background, palette.foreground, 0.11);
  palette.selected = mixColor(palette.background, palette.accent, 0.22);
  palette.muted = mixColor(palette.foreground, palette.background, 0.42);
  palette.disabled = mixColor(palette.foreground, palette.background, 0.58);
  palette.inputBackground = mixColor(palette.background, palette.foreground, 0.04);
  palette.accentHover = palette.accent.lighter(112);
  palette.accentPressed = palette.accent.darker(112);
  const qreal accentLuma = 0.2126 * palette.accent.redF() +
                           0.7152 * palette.accent.greenF() +
                           0.0722 * palette.accent.blueF();
  palette.onAccent = accentLuma > 0.55 ? QColor(QStringLiteral("#101820"))
                                        : QColor(QStringLiteral("#ffffff"));
  return palette;
}

inline RegionPalette buildRegionPalette(const QString& backgroundKey,
                                        const QString& backgroundFallback,
                                        const QString& foregroundKey,
                                        const QString& foregroundFallback)
{
  const QColor styleBackground = styleOneRegionBackground(backgroundKey);
  const QColor background = styleBackground.isValid() ? styleBackground
                                                       : themeColor(backgroundKey, backgroundFallback);
  QColor foreground = themeColor(foregroundKey, foregroundFallback);
  if (styleBackground.isValid())
  {
    foreground = readableForegroundOn(background, foreground);
  }
  return makeRegionPalette(background, foreground, themeAccent());
}

inline RegionPalette topBarPalette()
{
  return buildRegionPalette(QStringLiteral("theme_top_bar_bg"), QStringLiteral("#ffffff"),
                            QStringLiteral("theme_top_bar_fg"), QStringLiteral("#35475a"));
}

inline RegionPalette toolActionBarPalette()
{
  return buildRegionPalette(QStringLiteral("theme_tool_menu_bar_bg"),
                            QStringLiteral("#2e3235"),
                            QStringLiteral("theme_tool_action_bar_fg"),
                            QStringLiteral("#cfd7df"));
}

inline RegionPalette toolMenuBarPalette()
{
  return toolActionBarPalette();
}

inline RegionPalette stationRoutePalette()
{
  return buildRegionPalette(QStringLiteral("theme_station_route_bg"),
                            QStringLiteral("#2b2f33"),
                            QStringLiteral("theme_station_route_fg"),
                            QStringLiteral("#ffffff"));
}

inline RegionPalette toolSidebarPalette()
{
  return buildRegionPalette(QStringLiteral("theme_tool_sidebar_bg"),
                            QStringLiteral("#262a2d"),
                            QStringLiteral("theme_tool_sidebar_fg"),
                            QStringLiteral("#d6dde4"));
}

inline RegionPalette statusBarPalette()
{
  return buildRegionPalette(QStringLiteral("theme_status_bar_bg"),
                            QStringLiteral("#ffffff"),
                            QStringLiteral("theme_status_bar_fg"),
                            QStringLiteral("#526274"));
}

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_APP_THEME_H
