#include "ant_ui/view/marker_store.h"

#include <QQuaternion>

#include <cmath>

namespace ant_ui
{
namespace view
{
namespace
{

/** @brief 站点标签/标识图标请求的 namespace（与工具 json_rviz_marker_builder.cpp 一致）。 */
constexpr char kStationLabelNamespace[] = "json_v2_editor_labels";
constexpr char kStationIconNamespace[] = "json_v2_editor_station_icons";

StationIconKind stationIconKindFromText(const QString& text)
{
  const QString upper = text.trimmed().toUpper();
  if (upper == QLatin1String("CHARGE"))
  {
    return StationIconKind::Charge;
  }
  if (upper == QLatin1String("STOP"))
  {
    return StationIconKind::Stop;
  }
  return StationIconKind::None;
}

QMatrix4x4 poseMatrix(const MapMarker& marker)
{
  QMatrix4x4 matrix;
  matrix.setToIdentity();

  // 先平移再旋转：QMatrix4x4 的 rotate()/translate() 都是右乘，写反会得到
  // R * T（把位置向量也一起旋转），非零朝向的方框/圆柱与 CUBE_LIST 的
  // 每个点都会整体错位——现场表现为门控/梯控/库位方框不在站点上。
  matrix.translate(marker.position);
  const QVector4D axis = marker.orientationXyzw;
  QQuaternion rotation(axis.w(), axis.x(), axis.y(), axis.z());
  if (!rotation.isNull())
  {
    matrix.rotate(rotation);
  }
  return matrix;
}

/** @brief 线宽：rviz 用 scale.x 表示线的宽度。 */
float lineWidthOf(const MapMarker& marker)
{
  return marker.scale.x() > 1e-4f ? marker.scale.x() : 0.05f;
}

Rgba colorAt(const MapMarker& marker, int index)
{
  if (index >= 0 && index < marker.pointColors.size())
  {
    return marker.pointColors.at(index);
  }
  return marker.color;
}

/** @brief 单个 Marker 的朝向长度（pose 模式箭头）。 */
QVector3D orientDirection(const MapMarker& marker)
{
  const QQuaternion rotation(marker.orientationXyzw.w(), marker.orientationXyzw.x(),
                             marker.orientationXyzw.y(), marker.orientationXyzw.z());
  return rotation.rotatedVector(QVector3D(1.0f, 0.0f, 0.0f));
}

}  // namespace

void MarkerStore::apply(const QVector<MapMarker>& batch)
{
  for (const auto& marker : batch)
  {
    switch (marker.action)
    {
      case MarkerAction::DeleteAll:
        markers_.clear();
        order_.clear();
        break;

      case MarkerAction::Delete:
        if (markers_.remove(marker.key()) > 0)
        {
          order_.removeAll(marker.key());
        }
        break;

      case MarkerAction::Add:
      case MarkerAction::Modify:
        if (!markers_.contains(marker.key()))
        {
          order_.append(marker.key());
        }
        markers_.insert(marker.key(), marker);
        break;
    }
  }
}

void MarkerStore::clear()
{
  markers_.clear();
  order_.clear();
}

QVector<MapMarker> MarkerStore::markers() const
{
  QVector<MapMarker> result;
  result.reserve(order_.size());
  for (const auto& key : order_)
  {
    result.append(markers_.value(key));
  }
  return result;
}

void MarkerStore::appendMarkerGeometry(const MapMarker& marker, MarkerGeometry* geometry,
                                       StationIconKind stationIcon,
                                       const Rgba& stationIconColor,
                                       const QVector3D& stationIconWorld)
{
  if (geometry == nullptr)
  {
    return;
  }

  switch (marker.shape)
  {
    case MarkerShape::Sphere:
    {
      // rviz 的 scale 是直径。
      SphereInstance instance;
      instance.center = marker.position;
      instance.radii = QVector3D(std::max(1e-4f, marker.scale.x() * 0.5f),
                                 std::max(1e-4f, marker.scale.y() * 0.5f),
                                 std::max(1e-4f, marker.scale.z() * 0.5f));
      instance.color = marker.color;
      geometry->spheres.append(instance);
      break;
    }

    case MarkerShape::SphereList:
    {
      const float radius = std::max(1e-4f, marker.scale.x() * 0.5f);
      for (int i = 0; i < marker.points.size(); ++i)
      {
        SphereInstance instance;
        instance.center = marker.points.at(i);
        instance.radii = QVector3D(radius, radius, radius);
        instance.color = colorAt(marker, i);
        geometry->spheres.append(instance);
      }
      break;
    }

    case MarkerShape::Cube:
    case MarkerShape::Cylinder:
    {
      QMatrix4x4 matrix = poseMatrix(marker);
      // 单位立方体/圆柱的包围盒是 1，按 scale 直接缩放即可。
      matrix.scale(std::max(1e-4f, marker.scale.x()), std::max(1e-4f, marker.scale.y()),
                   std::max(1e-4f, marker.scale.z()));
      BoxInstance instance;
      instance.transform = matrix;
      instance.color = marker.color;
      geometry->boxes.append(instance);
      break;
    }

    case MarkerShape::CubeList:
    {
      // 工具把「对接点（CONNECT）半透明橙色方框」并成 CUBE_LIST 批量发：
      // 每个 point 是一个立方体中心，朝向取 marker 位姿，尺寸取 scale，
      // 颜色可逐点给出（colors），否则用 marker.color。渲染层此前直接忽略
      // 该类型，导致画布上只有上方属性名、方框完全不可见。
      const QMatrix4x4 base = poseMatrix(marker);
      for (int i = 0; i < marker.points.size(); ++i)
      {
        QMatrix4x4 matrix = base;
        matrix.translate(marker.points.at(i));
        matrix.scale(std::max(1e-4f, marker.scale.x()), std::max(1e-4f, marker.scale.y()),
                     std::max(1e-4f, marker.scale.z()));
        BoxInstance instance;
        instance.transform = matrix;
        instance.color = colorAt(marker, i);
        geometry->boxes.append(instance);
      }
      break;
    }

    case MarkerShape::Arrow:
    {
      ArrowInstance instance;
      if (marker.points.size() >= 2)
      {
        instance.start = marker.points.at(0);
        instance.end = marker.points.at(1);
      }
      else
      {
        instance.start = marker.position;
        instance.end = marker.position + orientDirection(marker) * marker.scale.x();
      }
      instance.shaftDiameter = std::max(1e-4f, marker.scale.x());
      instance.headDiameter = std::max(1e-4f, marker.scale.y());
      instance.headLength = std::max(1e-4f, marker.scale.z());
      instance.color = marker.color;
      geometry->arrows.append(instance);
      break;
    }

    case MarkerShape::LineList:
    {
      for (int i = 0; i + 1 < marker.points.size(); i += 2)
      {
        LineVertex first;
        first.position = marker.points.at(i);
        first.color = colorAt(marker, i);
        first.width = lineWidthOf(marker);
        LineVertex second;
        second.position = marker.points.at(i + 1);
        second.color = colorAt(marker, i + 1);
        second.width = lineWidthOf(marker);
        geometry->lineList.append(first);
        geometry->lineList.append(second);
      }
      break;
    }

    case MarkerShape::LineStrip:
    {
      LineStrip strip;
      strip.vertices.reserve(marker.points.size());
      for (int i = 0; i < marker.points.size(); ++i)
      {
        LineVertex vertex;
        vertex.position = marker.points.at(i);
        vertex.color = colorAt(marker, i);
        vertex.width = lineWidthOf(marker);
        strip.vertices.append(vertex);
      }
      if (strip.vertices.size() >= 2)
      {
        geometry->lineStrips.append(strip);
      }
      break;
    }

    case MarkerShape::TriangleList:
    {
      for (int i = 0; i + 2 < marker.points.size(); i += 3)
      {
        for (int k = 0; k < 3; ++k)
        {
          TriangleVertex vertex;
          vertex.position = marker.points.at(i + k);
          vertex.color = colorAt(marker, i + k);
          geometry->triangles.append(vertex);
        }
      }
      break;
    }

    case MarkerShape::TextViewFacing:
    {
      TextItem item;
      item.world = marker.position;
      item.heightMeters = marker.scale.z() > 0.0f ? marker.scale.z() : 0.3f;
      item.text = marker.text;
      item.color = marker.color;
      item.icon = stationIcon;
      item.iconColor = stationIconColor;
      item.iconWorld = stationIconWorld;
      if (!item.text.isEmpty())
      {
        geometry->texts.append(item);
      }
      break;
    }

    case MarkerShape::Points:
    case MarkerShape::MeshResource:
      // 工具的 Marker 生成器不使用这两种；显式忽略并保持编译期告警能力。
      break;
  }
}

MarkerGeometry MarkerStore::build() const
{
  MarkerGeometry geometry;

  // 需求 9：先收集站点标识图标请求（工具按站点 id 发的独立 Marker），
  // 再并入同 id 的站点标签；图标请求本身不进入文字列表。
  struct StationIcon
  {
    StationIconKind kind{StationIconKind::None};
    Rgba color;
    QVector3D world;
  };
  QHash<int, StationIcon> stationIcons;
  for (const auto& key : order_)
  {
    const auto it = markers_.constFind(key);
    if (it == markers_.constEnd())
    {
      continue;
    }
    const MapMarker& marker = it.value();
    if (marker.shape != MarkerShape::TextViewFacing ||
        marker.ns != QLatin1String(kStationIconNamespace))
    {
      continue;
    }
    const StationIconKind kind = stationIconKindFromText(marker.text);
    if (kind == StationIconKind::None)
    {
      continue;
    }
    StationIcon icon;
    icon.kind = kind;
    icon.color = marker.color;
    // 图标锚点取图标请求自身的 pose：工具把它放在站点位置正上方。
    icon.world = marker.position;
    stationIcons.insert(marker.id, icon);
  }

  for (const auto& key : order_)
  {
    const auto it = markers_.constFind(key);
    if (it == markers_.constEnd())
    {
      continue;
    }
    const MapMarker& marker = it.value();
    if (marker.shape == MarkerShape::TextViewFacing &&
        marker.ns == QLatin1String(kStationIconNamespace))
    {
      continue;  // 图标请求只用于并入站点标签
    }
    StationIconKind icon = StationIconKind::None;
    Rgba iconColor;
    QVector3D iconWorld;
    if (marker.ns == QLatin1String(kStationLabelNamespace))
    {
      const auto iconIt = stationIcons.constFind(marker.id);
      if (iconIt != stationIcons.constEnd())
      {
        icon = iconIt->kind;
        iconColor = iconIt->color;
        iconWorld = iconIt->world;
      }
    }
    appendMarkerGeometry(marker, &geometry, icon, iconColor, iconWorld);
  }
  return geometry;
}

}  // namespace view
}  // namespace ant_ui
