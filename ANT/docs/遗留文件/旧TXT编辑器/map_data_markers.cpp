#include "ant_ui/tool/map_data_markers.h"

#include <QQuaternion>
#include <QString>

#include <cmath>

#include "forklift_nav_deploy/core/enums.h"
#include "forklift_nav_deploy/core/map_data.h"
#include "forklift_nav_deploy/core/nested_models.h"
#include "forklift_nav_deploy/core/station.h"

namespace ant_ui
{
namespace tool
{
namespace
{

constexpr int kMarkerIdBase = 1000;      // 站点图元的 id 起点（避免与工具其它 ns 冲突）
constexpr int kPathMarkerIdBase = 500000;

const char* kStationNs = "ant_ui_txt_stations";
const char* kLabelNs = "ant_ui_txt_labels";
const char* kArrowNs = "ant_ui_txt_heading";
const char* kPathNs = "ant_ui_txt_paths";

view::Rgba colorOf(const forklift_nav::Station& station, int selectedStationId, bool highlighted)
{
  if (station.id == selectedStationId)
  {
    return view::Rgba{1.0f, 0.85f, 0.2f, 1.0f};  // 选中：黄
  }
  if (highlighted)
  {
    return view::Rgba{0.3f, 0.75f, 1.0f, 1.0f};  // 高亮：蓝
  }
  if (station.carport)
  {
    return view::Rgba{0.55f, 0.85f, 0.45f, 1.0f};  // 库位：绿
  }
  if (station.charge)
  {
    return view::Rgba{0.95f, 0.6f, 0.2f, 1.0f};  // 充电：橙
  }
  return view::Rgba{0.85f, 0.85f, 0.88f, 1.0f};  // 普通：浅灰
}

view::Rgba pathColor(forklift_nav::EPathType type)
{
  switch (type)
  {
    case forklift_nav::EPathType::REVERSE:
      return view::Rgba{0.95f, 0.45f, 0.35f, 1.0f};  // 倒车：红
    case forklift_nav::EPathType::RAMP:
      return view::Rgba{0.75f, 0.55f, 0.95f, 1.0f};  // 坡道：紫
    case forklift_nav::EPathType::NO_AVOID:
      return view::Rgba{0.95f, 0.75f, 0.25f, 1.0f};  // 不避让：黄
    case forklift_nav::EPathType::NORMAL:
    default:
      return view::Rgba{0.35f, 0.85f, 0.55f, 1.0f};  // 正常：绿
  }
}

QVector3D positionOf(const forklift_nav::Station& station)
{
  return QVector3D(static_cast<float>(station.pose.position.x),
                   static_cast<float>(station.pose.position.y),
                   static_cast<float>(station.pose.position.z));
}

/** @brief 由四元数取 yaw（只用于朝向箭头的平面方向）。 */
float yawOf(const forklift_nav::Station& station)
{
  const geometry_msgs::Quaternion& q = station.pose.orientation;
  // yaw = atan2(2(wz + xy), 1 - 2(y^2 + z^2))
  const double siny = 2.0 * (q.w * q.z + q.x * q.y);
  const double cosy = 1.0 - 2.0 * (q.y * q.y + q.z * q.z);
  return static_cast<float>(std::atan2(siny, cosy));
}

bool visibleOnFloor(const forklift_nav::Station& station, int floor, bool showAllFloors)
{
  return showAllFloors || station.floor == floor;
}

}  // namespace

QVector<view::MapMarker> buildClearAllMarker()
{
  view::MapMarker marker;
  marker.ns = QString::fromLatin1(kStationNs);
  marker.id = 0;
  marker.shape = view::MarkerShape::Sphere;
  marker.action = view::MarkerAction::DeleteAll;
  return {marker};
}

QVector<view::MapMarker> buildStationMarkers(const forklift_nav::MapData& data,
                                             const forklift_nav::Station& station,
                                             int selectedStationId, bool highlighted)
{
  QVector<view::MapMarker> markers;
  const QVector3D position = positionOf(station);
  const view::Rgba color = colorOf(station, selectedStationId, highlighted);

  // 站点球
  view::MapMarker sphere;
  sphere.ns = QString::fromLatin1(kStationNs);
  sphere.id = kMarkerIdBase + station.id;
  sphere.shape = view::MarkerShape::Sphere;
  sphere.action = view::MarkerAction::Add;
  sphere.position = position;
  sphere.scale = QVector3D(0.6f, 0.6f, 0.6f);  // rviz 语义：直径
  sphere.color = color;
  markers.append(sphere);

  // 朝向箭头（长度 1 m）
  const float yaw = yawOf(station);
  view::MapMarker arrow;
  arrow.ns = QString::fromLatin1(kArrowNs);
  arrow.id = kMarkerIdBase + station.id;
  arrow.shape = view::MarkerShape::Arrow;
  arrow.action = view::MarkerAction::Add;
  arrow.points = {position, position + QVector3D(std::cos(yaw), std::sin(yaw), 0.0f) * 1.2f};
  arrow.scale = QVector3D(0.06f, 0.12f, 0.18f);  // 杆径 / 头径 / 头长
  arrow.color = color;
  markers.append(arrow);

  // 名称标签
  const QString label = station.name.empty() ? QStringLiteral("#%1").arg(station.id)
                                             : QString::fromStdString(station.name);
  if (!label.isEmpty())
  {
    view::MapMarker text;
    text.ns = QString::fromLatin1(kLabelNs);
    text.id = kMarkerIdBase + station.id;
    text.shape = view::MarkerShape::TextViewFacing;
    text.action = view::MarkerAction::Add;
    text.position = position + QVector3D(0.0f, 0.0f, 0.45f);
    text.scale = QVector3D(0.0f, 0.0f, 0.32f);
    text.color = view::Rgba{0.95f, 0.95f, 0.95f, 0.95f};
    text.text = label;
    markers.append(text);
  }

  Q_UNUSED(data);
  return markers;
}

QVector<view::MapMarker> buildMapDataMarkers(const forklift_nav::MapData& data, int floor,
                                             bool showAllFloors, int selectedStationId,
                                             const QVector<int>& highlightedStationIds)
{
  QVector<view::MapMarker> markers;
  markers.append(buildClearAllMarker().front());

  int pathId = 0;
  for (const auto& station : data.stations)
  {
    if (!visibleOnFloor(station, floor, showAllFloors))
    {
      continue;
    }

    const bool highlighted = highlightedStationIds.contains(station.id);
    markers.append(buildStationMarkers(data, station, selectedStationId, highlighted));

    // 路径：只画本楼层起点的出边，避免双向重复
    const QVector3D from = positionOf(station);
    for (const auto& path : station.outgoingPaths)
    {
      const forklift_nav::Station* target = data.getStation(path.toStationId);
      if (target == nullptr || !visibleOnFloor(*target, floor, showAllFloors))
      {
        continue;
      }

      view::MapMarker line;
      line.ns = QString::fromLatin1(kPathNs);
      line.id = kPathMarkerIdBase + pathId++;
      line.shape = view::MarkerShape::LineList;
      line.action = view::MarkerAction::Add;
      line.points = {from, positionOf(*target)};
      line.scale = QVector3D(1.0f, 1.0f, 1.0f);
      line.color = pathColor(path.type);
      markers.append(line);
    }
  }

  return markers;
}

}  // namespace tool
}  // namespace ant_ui
