/**
 * @file vehicle_model.h
 * @brief 车体模型的显示参数（POD，不依赖 Qt Widgets / GL）
 *
 * 单独成头的原因：`stl_mesh.h` 的解析与变换要能在无 GL 的单测里编译，
 * 而 `map_view.h` 继承了 QOpenGLWidget。这里只留纯数据。
 */
#ifndef ANT_UI_VIEW_VEHICLE_MODEL_H
#define ANT_UI_VIEW_VEHICLE_MODEL_H

#include <QColor>

namespace ant_ui
{
namespace view
{

/** @brief 工具「调整模型位置」的 9 个参数（与 rviz 版语义一致）。 */
struct VehicleModelAdjust
{
  /** @brief 相对默认 base_link 锚点（STL 优先叉臂轮组中点，否则包围盒中心）的平移。 */
  double offsetX{0.0};
  double offsetY{0.0};
  double offsetZ{0.0};
  double roll{0.0};
  double pitch{0.0};
  double yaw{0.0};
  /** @brief 界面倍数；实际作用到网格时再 ×0.001（STL 按毫米建模）。 */
  double scale{1.0};
  QColor color{200, 200, 200};
  double baseLinkScale{1.0};
};

}  // namespace view
}  // namespace ant_ui

#endif  // ANT_UI_VIEW_VEHICLE_MODEL_H
