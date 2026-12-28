#include "ant_ui/view/marker_conversion.h"

#include <QString>

namespace ant_ui
{
namespace view
{
namespace
{

MarkerShape toShape(int type)
{
  switch (type)
  {
    case 0: return MarkerShape::Arrow;
    case 1: return MarkerShape::Cube;
    case 2: return MarkerShape::Sphere;
    case 3: return MarkerShape::Cylinder;
    case 4: return MarkerShape::LineStrip;
    case 5: return MarkerShape::LineList;
    case 6: return MarkerShape::CubeList;
    case 7: return MarkerShape::SphereList;
    case 8: return MarkerShape::Points;
    case 9: return MarkerShape::TextViewFacing;
    case 10: return MarkerShape::MeshResource;
    case 11: return MarkerShape::TriangleList;
    default: return MarkerShape::Sphere;
  }
}

MarkerAction toAction(int action)
{
  switch (action)
  {
    case 0: return MarkerAction::Add;
    case 1: return MarkerAction::Modify;
    case 2: return MarkerAction::Delete;
    case 3: return MarkerAction::DeleteAll;
    default: return MarkerAction::Add;
  }
}

Rgba toColor(const std_msgs::ColorRGBA& color)
{
  Rgba result;
  result.r = color.r;
  result.g = color.g;
  result.b = color.b;
  result.a = color.a;
  return result;
}

}  // namespace

QVector<MapMarker> fromRosMarkerArray(const visualization_msgs::MarkerArray& array)
{
  QVector<MapMarker> markers;
  markers.reserve(static_cast<int>(array.markers.size()));

  for (const auto& source : array.markers)
  {
    MapMarker marker;
    marker.ns = QString::fromStdString(source.ns);
    marker.id = source.id;
    marker.shape = toShape(source.type);
    marker.action = toAction(source.action);

    marker.position = QVector3D(static_cast<float>(source.pose.position.x),
                                static_cast<float>(source.pose.position.y),
                                static_cast<float>(source.pose.position.z));
    marker.orientationXyzw =
        QVector4D(static_cast<float>(source.pose.orientation.x),
                  static_cast<float>(source.pose.orientation.y),
                  static_cast<float>(source.pose.orientation.z),
                  static_cast<float>(source.pose.orientation.w));
    marker.scale = QVector3D(static_cast<float>(source.scale.x),
                             static_cast<float>(source.scale.y),
                             static_cast<float>(source.scale.z));
    marker.color = toColor(source.color);
    marker.text = QString::fromStdString(source.text);

    marker.points.reserve(static_cast<int>(source.points.size()));
    for (const auto& point : source.points)
    {
      marker.points.append(QVector3D(static_cast<float>(point.x), static_cast<float>(point.y),
                                     static_cast<float>(point.z)));
    }

    marker.pointColors.reserve(static_cast<int>(source.colors.size()));
    for (const auto& color : source.colors)
    {
      marker.pointColors.append(toColor(color));
    }

    markers.append(marker);
  }

  return markers;
}

}  // namespace view
}  // namespace ant_ui
