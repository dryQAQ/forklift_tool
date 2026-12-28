/**
 * @file map_ruler_widget.h
 * @brief 地图画布的上/左米制标尺
 */
#ifndef ANT_UI_TOOL_MAP_RULER_WIDGET_H
#define ANT_UI_TOOL_MAP_RULER_WIDGET_H

#include <QPointF>
#include <QPointer>
#include <QWidget>

#include <functional>

#include "ant_ui/view/map_view.h"

class QContextMenuEvent;
class QEvent;
class QMouseEvent;
class QPaintEvent;

namespace ant_ui
{
namespace tool
{

/**
 * @brief 与地图画布同长的标尺条。
 *
 * 标尺本身不接管编辑交互：光标位置由托管的地图视图通过 worldMouseMovedSignal
 * 推过来，双击/右键只用于"复位画布旋转"。任何视图状态（含平面旋转、透视）都
 * 会画出刻度；不能给出线性坐标时退化为米制比例尺。
 */
class MapRulerWidget : public QWidget
{
  Q_OBJECT

public:
  explicit MapRulerWidget(Qt::Orientation orientation, QWidget* parent = nullptr);

  /** @brief 绑定地图视图；仅保留 QPointer，视图析构后自动失效。 */
  void setView(ant_ui::view::IMapView* view);

  /**
   * @brief 设置视图解析器，供首帧视图尚未就绪时延迟绑定。
   *
   * 绘制时若 view() 为空会调用一次；解析成功即按 setView() 绑定。
   */
  void setViewResolver(std::function<ant_ui::view::IMapView*()> resolver);

  /** @brief 是否已绑定到地图视图（测试/诊断用）。 */
  bool hasView() const { return view_ != nullptr; }

  /** @brief 设置光标世界坐标；valid=false 时清除指示线。 */
  void setCursorPosition(const QPointF& world, bool valid);

  Qt::Orientation orientation() const { return orientation_; }

protected:
  void paintEvent(QPaintEvent* event) override;
  bool eventFilter(QObject* watched, QEvent* event) override;
  void contextMenuEvent(QContextMenuEvent* event) override;
  void mouseDoubleClickEvent(QMouseEvent* event) override;

private:
  Qt::Orientation orientation_{Qt::Horizontal};
  QPointer<ant_ui::view::IMapView> view_;
  std::function<ant_ui::view::IMapView*()> resolver_;
  QPointF cursorWorld_;
  bool cursorValid_{false};
};

}  // namespace tool
}  // namespace ant_ui

#endif  // ANT_UI_TOOL_MAP_RULER_WIDGET_H
