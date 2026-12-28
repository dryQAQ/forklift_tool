/**
 * @file text_layout.h
 * @brief 文字图元的屏幕布局（与 GL 无关，可单测、可基准）
 *
 * 站点名称在 1 万站点规模下是主要 CPU 开销，因此把「投影 + 裁剪 + 字号换算 +
 * 按字号分组」从 `GlMapView::drawTexts()` 里抽出来：
 *   - 渲染时只按分组切换字体，`setFont` 的次数从"每个文字一次"降到"每个字号一次"；
 *   - 布局算法可以在无 GL 环境下计时（见 `ant_ui_render_bench`）。
 *
 * 坐标与字号换算规则**与抽取前逐项一致**，不可随意改动：
 * 正交视角 `heightMeters × scale`，透视视角用"世界点与其上方一点"的屏幕距离，
 * 结果夹在 [10, 96] px，基线在屏幕位置上方约一个字高。
 *
 * 策略：**任何缩放下都绘制站点 ID**，不做“字太小就不画”的可读性裁剪；
 * 仅丢弃空文本和锚点不在视口内的标签。字号下限 10 px 保证缩小到全景后
 * 标签仍可见，上限 96 px 避免放大后盖住整屏。
 *
 * 代价：全景下不再省掉 QPainter 绘制成本，1 万站点的文字绘制会明显变慢；
 * 这是“站点 ID 必须始终显示”的产品要求，不要再恢复按字高整体裁掉的逻辑。
 * 若必须优化性能，应做文字缓存/合批，而不是隐藏 ID。
 */
#ifndef ANT_UI_VIEW_TEXT_LAYOUT_H
#define ANT_UI_VIEW_TEXT_LAYOUT_H

#include <QColor>
#include <QFont>
#include <QPointF>
#include <QRect>
#include <QSizeF>
#include <QString>
#include <QVector>

#include "ant_ui/view/camera.h"
#include "ant_ui/view/marker_types.h"

namespace ant_ui
{
namespace view
{

/**
 * @brief 投影后字号的软下限/上限（逻辑像素）。
 *
 * 下限不是"可读性裁剪"：低于它的标签会放大到 10 px 继续绘制，而不是丢弃。
 * 1 万站点全景下这是刻意的性能代价，见文件头说明。
 */
inline constexpr int kMinTextPixelSize = 10;
inline constexpr int kMaxTextPixelSize = 96;

/** @brief 一条已定位到屏幕的文字。 */
struct TextPlacement
{
  QString text;
  QPointF anchor;   // 绘制基线（逻辑像素；QPainter::drawText(QPointF) 的 position）
  QSizeF size;      // 逻辑像素文字尺寸，供绘制端做视口边缘夹取
  QColor color;
  int pixelSize{12};
  /** @brief 需求 9：站点标识图标（绘制端画在站点位置正上方，标签相应上移）。 */
  StationIconKind icon{StationIconKind::None};
  QColor iconColor;
  QVector3D iconWorld;
};

/**
 * @brief 投影并分组文字图元。
 *
 * 返回顺序按 `pixelSize` 升序排列：同一字号的文字连续，调用方按需切换字体即可。
 * 只丢弃空文本与视口外的文字；**不会**因为缩小后字太小而丢弃站点标签。
 *
 * @param viewport          控件逻辑像素区域（与 `QPainter` 坐标系一致）
 * @param devicePixelRatio  用于修正文字高度（与抽取前的实现保持一致）
 * @param baseFont          地图文字基础字体；为空则用 Qt 默认字体。
 *                          界面字体配置不应传入这里。
 * @param pixelSizeScale    字号上下限的额外缩放（默认 1）。整幅点云导出时传
 *                          `1 / QPainter dpr`，把 [10,96] 从逻辑像素换算成
 *                          输出像素，避免整图导出时标签被放大成巨块。
 */
QVector<TextPlacement> layoutTexts(const QVector<TextItem>& items, const Camera& camera,
                                   const QRect& viewport, double devicePixelRatio,
                                   const QFont& baseFont = QFont(),
                                   double pixelSizeScale = 1.0);

/**
 * @brief 清空文字尺寸缓存。
 *
 * 正常情况下不需要调用（缓存按"字号 + 文本"自管理）。仅用于基准测试区分
 * 冷/热路径；换字体或 DPI 变化时也应由调用方清一次。
 */
void clearTextMetricsCache();

}  // namespace view
}  // namespace ant_ui

#endif  // ANT_UI_VIEW_TEXT_LAYOUT_H
