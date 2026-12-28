/**
 * @file marker_types.h
 * @brief 视图层的图元数据结构（不含 ROS，也不含 GL）
 *
 * 为什么自己再定义一套：视图层必须能在无 ROS 的 Windows 构建与单测里工作。
 * ROS 的 visualization_msgs::Marker 只在转换层出现一次
 * （marker_conversion.h），之后全部使用这里的 POD。
 */
#ifndef ANT_UI_VIEW_MARKER_TYPES_H
#define ANT_UI_VIEW_MARKER_TYPES_H

#include <QMatrix4x4>
#include <QPointF>
#include <algorithm>
#include <QString>
#include <QVector>
#include <QVector3D>
#include <QVector4D>

namespace ant_ui
{
namespace view
{

struct Rgba
{
  float r{1.0f};
  float g{1.0f};
  float b{1.0f};
  float a{1.0f};
};

/**
 * @brief 带停止点 / 充电点属性的站点，在站点位置正上方显示的标识图标。
 *
 * 工具另发一条 namespace=json_v2_editor_station_icons 的 TEXT_VIEW_FACING
 * 「图标请求」Marker（id 与站点标签相同，pose 在站点上方，text 为 CHARGE/STOP，
 * 颜色取自 charge_color/stop_color）；MarkerStore 把它并入同 id 的标签，再由
 * QPainter 在站点位置正上方绘制易懂的图标（充电=闪电、停止=停），而不是把请求
 * 本身当文字画。站点标签会相应上移，避免与图标重叠。
 */
enum class StationIconKind
{
  None,
  Charge,
  Stop,
};

/** @brief 与 visualization_msgs::Marker 的类型常量保持一致。 */
enum class MarkerShape
{
  Arrow = 0,
  Cube = 1,
  Sphere = 2,
  Cylinder = 3,
  LineStrip = 4,
  LineList = 5,
  CubeList = 6,
  SphereList = 7,
  Points = 8,
  TextViewFacing = 9,
  MeshResource = 10,
  TriangleList = 11,
};

/**
 * @brief Marker 图层。
 *
 * 工具的 handler 会发 DELETEALL 清场（虚拟路径、测距、曲线控制点），
 * 如果与底图共用一层，会把站点/路径一起清掉。因此底图与叠加层分开存。
 */
enum class MarkerLayer
{
  Base,     // 地图本身（站点/路径/区域）
  Overlay,  // 交互产生的临时图元（高亮、预览、测距、控制点）
  // 第二个叠加层：工具把「曲线预览」单独发一个话题，且每批都以 DELETEALL 开头，
  // 与 Overlay 共用一份状态会互相清空，因此单独一层。
  Preview,
  // 需求 12：区域站点高亮（闪烁）。独立成层，避免被工具批内 DELETEALL 清掉，
  // 也避免清高亮时误清测量/预览图元。
  Highlight,
  // 标尺测距：RulerMeasureHandler 每批以 DELETEALL 开头重新发布，独立成层后
  // 不会清掉底图/叠加层，也不会与曲线预览互相覆盖。
  Measure,
};

enum class MarkerAction
{
  Add = 0,
  Modify = 1,
  Delete = 2,
  DeleteAll = 3,
};

/**
 * @brief 视图层使用的 Marker（已脱离 ROS 类型）
 *
 * points 为世界坐标，pose 为 Marker 自身位姿（用于 SPHERE/CUBE/CYLINDER/TEXT）。
 */
struct MapMarker
{
  QString ns;
  int id{0};
  MarkerShape shape{MarkerShape::Sphere};
  MarkerAction action{MarkerAction::Add};

  QVector3D position;
  QVector4D orientationXyzw{0.0f, 0.0f, 0.0f, 1.0f};  // x, y, z, w
  QVector3D scale{1.0f, 1.0f, 1.0f};
  Rgba color;

  QVector<QVector3D> points;
  QVector<Rgba> pointColors;

  QString text;

  QString key() const { return ns + QLatin1Char('\x1f') + QString::number(id); }
};

struct SphereInstance
{
  QVector3D center;
  QVector3D radii;
  Rgba color;
};

struct BoxInstance
{
  QMatrix4x4 transform;  // 已包含 pose（旋转 + 平移）与 scale
  Rgba color;
};

struct ArrowInstance
{
  QVector3D start;
  QVector3D end;
  float shaftDiameter{0.05f};
  float headDiameter{0.1f};
  float headLength{0.1f};
  Rgba color;
};

struct LineVertex
{
  QVector3D position;
  Rgba color;
  /**
   * @brief 世界单位的线宽（来自 Marker 的 scale.x）。
   *
   * 只有按真实线宽绘制，箭头箭体（同样以世界单位给出的圆柱）才能与路线等宽；
   * 渲染时按相机比例换算成像素，并夹在 1px 以上保证可见。
   */
  float width{0.05f};
};

struct LineStrip
{
  QVector<LineVertex> vertices;
};

struct TriangleVertex
{
  QVector3D position;
  Rgba color;
};

struct TextItem
{
  QVector3D world;
  float heightMeters{0.3f};
  QString text;
  Rgba color;
  /** @brief 文字在投影后的屏幕偏移（逻辑像素）；测距数据文字用于上移 2px。 */
  QPointF screenOffset;
  /** @brief 站点位置正上方要绘制的标识图标；None = 普通站点。 */
  StationIconKind icon{StationIconKind::None};
  Rgba iconColor;
  /** @brief 图标锚点（站点位置，来自图标请求 Marker 的 pose；world 坐标）。 */
  QVector3D iconWorld;
};

/** @brief 一次构建的产物：按图元类型分桶，便于各自合批上传。 */
struct MarkerGeometry
{
  QVector<SphereInstance> spheres;
  QVector<BoxInstance> boxes;
  QVector<ArrowInstance> arrows;
  QVector<LineVertex> lineList;  // 两两成段
  QVector<LineStrip> lineStrips;
  QVector<TriangleVertex> triangles;
  QVector<TextItem> texts;

  bool isEmpty() const
  {
    return spheres.isEmpty() && boxes.isEmpty() && arrows.isEmpty() && lineList.isEmpty() &&
           lineStrips.isEmpty() && triangles.isEmpty() && texts.isEmpty();
  }

  int totalPrimitives() const
  {
    int count = spheres.size() + boxes.size() + arrows.size() + texts.size() + triangles.size() / 3;
    count += lineList.size() / 2;
    for (const auto& strip : lineStrips)
    {
      count += std::max(0, strip.vertices.size() - 1);
    }
    return count;
  }
};

}  // namespace view
}  // namespace ant_ui

#endif  // ANT_UI_VIEW_MARKER_TYPES_H
