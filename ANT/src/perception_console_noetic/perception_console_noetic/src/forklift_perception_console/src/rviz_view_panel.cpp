#include "forklift_perception_console/rviz_view_panel.h"
#include "forklift_perception_console/display_bounds.h"
#include <OgreSceneManager.h>
#include "forklift_perception_console/display_pointcloud.h"
#include "forklift_perception_console/calibration_intrusion.h"
#include <forklift_3d_protection/region_core.hpp>
#include "forklift_perception_console/intrusion_pointcloud.h"
#include "forklift_perception_console/route_path_utils.h"
#include "forklift_perception_console/point_cloud_topics.h"

#include <QVBoxLayout>
#include <QColor>
#include <rviz/view_manager.h>
#include <std_msgs/ColorRGBA.h>
#include <visualization_msgs/MarkerArray.h>
#include <ros/serialization.h>

#include <string>
#include <utility>
#include <algorithm>
#include <cmath>
#include <limits>
#include <iomanip>
#include <sstream>
#include <vector>

namespace {
// 序列化实际配置但忽略心跳 Header；返回稳定配置键。 / Ignore heartbeat headers in runtime configuration keys.
template <typename Message>
std::string runtimeCloudConfigKey(Message message) {
  message.header = std_msgs::Header{};
  std::string bytes(ros::serialization::serializationLength(message), '\0');
  ros::serialization::OStream stream(
      reinterpret_cast<std::uint8_t*>(&bytes[0]), bytes.size());
  ros::serialization::serialize(stream, message);
  return std::to_string(bytes.size()) + ":" + bytes;
}

// 输入显示几何，返回可比较键，避免状态刷新重复清空新鲜缓存。 / Fingerprint effective preview geometry without heartbeat churn.
std::string intrusionProfileKey(const forklift_perception_console::Profile& profile) {
  using namespace forklift_perception_console;
  std::ostringstream out;
  out << std::setprecision(std::numeric_limits<double>::max_digits10);
  const auto text = [&out](const QString& value) {
    const auto bytes = value.toStdString();
    out << bytes.size() << ':' << bytes << ';';
  };
  const auto point = [&out](const ReferencePointConfig& value) {
    out << value.x << ',' << value.y << ',' << value.z << ';';
  };
  const auto box = [&out](const BoxConfig& value) {
    out << value.x << ',' << value.y << ',' << value.z << ','
        << value.length << ',' << value.width << ',' << value.height << ';';
  };
  text(profile.profileId);
  text(profile.vehicleId);
  out << profile.bodyEnabled << ',' << profile.rearEnabled << ',';
  point(profile.frontReferenceOffset);
  point(profile.rearReferenceOffset);
  point(profile.leftReferenceOffset);
  point(profile.rightReferenceOffset);
  visitCalibrationIntrusionZones(profile, [&](const ZoneConfig& zone, VehicleReference reference) {
    out << static_cast<int>(reference) << ':';
    point(zone.referencePoint);
    out << zone.cloudSources.size() << ':';
    for (const auto& source : zone.cloudSources) text(source);
    for (const auto* list : {&zone.stopBoxes, &zone.decelBoxes}) {
      out << list->size() << ':';
      for (const auto& item : *list) {
        out << item.enabled << ':';
        box(item.box);
      }
    }
  });
  out << profile.routeEnabled << ':' << profile.startOffset << ':';
  box(profile.routeStop);
  box(profile.routeDecel);
  return out.str();
}

// 输入车辆尺寸和错误状态，返回预览几何键。 / Detect reference-geometry changes including invalid models.
std::string intrusionVehicleKey(const forklift_perception_console::VehicleModel& model,
                                const QString& error) {
  std::ostringstream out;
  out << std::setprecision(std::numeric_limits<double>::max_digits10)
      << model.vehicleId.toStdString() << ':' << model.length << ',' << model.width
      << ',' << model.height << ',' << model.rearOverhang << ',' << model.wheelbase
      << ',' << model.frontOverhang << ',' << model.hasWheelbase << ','
      << model.hasFrontOverhang << ':' << error.toStdString();
  return out.str();
}

visualization_msgs::Marker makeZoneMarker(
    const std::string& name, int id,
    const forklift_perception_console::BoxConfig& box,
    float red, float green, float blue) {
  visualization_msgs::Marker marker;
  marker.header.frame_id = "base_link";
  marker.ns = name;
  marker.id = id;
  marker.type = visualization_msgs::Marker::CUBE;
  marker.action = visualization_msgs::Marker::ADD;
  marker.pose.position.x = box.x;
  marker.pose.position.y = box.y;
  marker.pose.position.z = box.z;
  marker.pose.orientation.w = 1.0;
  marker.scale.x = box.length;
  marker.scale.y = box.width;
  marker.scale.z = box.height;
  marker.color.r = red;
  marker.color.g = green;
  marker.color.b = blue;
  marker.color.a = red > 0.95F && green > 0.5F ? 0.10F : 0.13F;
  return marker;
}

visualization_msgs::Marker makeZoneOutline(
    const std::string& name, int id,
    const forklift_perception_console::BoxConfig& box,
    float red, float green, float blue) {
  visualization_msgs::Marker marker;
  marker.header.frame_id = "base_link";
  marker.ns = name;
  marker.id = id;
  marker.type = visualization_msgs::Marker::LINE_LIST;
  marker.action = visualization_msgs::Marker::ADD;
  marker.pose.orientation.w = 1.0;
  marker.scale.x = 0.025;
  marker.color.r = red;
  marker.color.g = green;
  marker.color.b = blue;
  marker.color.a = 0.95F;
  const double x0 = box.x - box.length / 2.0;
  const double x1 = box.x + box.length / 2.0;
  const double y0 = box.y - box.width / 2.0;
  const double y1 = box.y + box.width / 2.0;
  const double z0 = box.z - box.height / 2.0;
  const double z1 = box.z + box.height / 2.0;
  const auto edge = [&marker](double ax, double ay, double az,
                              double bx, double by, double bz) {
    geometry_msgs::Point a;
    geometry_msgs::Point b;
    a.x = ax; a.y = ay; a.z = az;
    b.x = bx; b.y = by; b.z = bz;
    marker.points.push_back(a);
    marker.points.push_back(b);
  };
  edge(x0,y0,z0, x1,y0,z0); edge(x1,y0,z0, x1,y1,z0);
  edge(x1,y1,z0, x0,y1,z0); edge(x0,y1,z0, x0,y0,z0);
  edge(x0,y0,z1, x1,y0,z1); edge(x1,y0,z1, x1,y1,z1);
  edge(x1,y1,z1, x0,y1,z1); edge(x0,y1,z1, x0,y0,z1);
  edge(x0,y0,z0, x0,y0,z1); edge(x1,y0,z0, x1,y0,z1);
  edge(x1,y1,z0, x1,y1,z1); edge(x0,y1,z0, x0,y1,z1);
  return marker;
}

forklift_perception_console::BoxConfig resolveRelativeBox(
    const forklift_perception_console::BoxConfig& relative,
    const forklift_perception_console::VehiclePoint& reference) {
  forklift_perception_console::BoxConfig absolute = relative;
  absolute.x += reference.x;
  absolute.y += reference.y;
  absolute.z += reference.z;
  return absolute;
}

visualization_msgs::Marker makeVehicleReferenceMarker(
    int id,
    const forklift_perception_console::VehiclePoint& point) {
  visualization_msgs::Marker marker;
  marker.header.frame_id = "base_link";
  marker.ns = "vehicle_reference_points";
  marker.id = id;
  marker.type = visualization_msgs::Marker::SPHERE;
  marker.action = visualization_msgs::Marker::ADD;
  marker.pose.position.x = point.x;
  marker.pose.position.y = point.y;
  marker.pose.position.z = point.z;
  marker.pose.orientation.w = 1.0;
  marker.scale.x = 0.14;
  marker.scale.y = 0.14;
  marker.scale.z = 0.14;
  marker.color.r = 0.20F;
  marker.color.g = 0.92F;
  marker.color.b = 0.95F;
  marker.color.a = 0.95F;
  return marker;
}

visualization_msgs::Marker makeVehicleReferenceLabel(
    const std::string& label, int id,
    const forklift_perception_console::VehiclePoint& point) {
  visualization_msgs::Marker marker;
  marker.header.frame_id = "base_link";
  marker.ns = "vehicle_reference_labels";
  marker.id = id;
  marker.type = visualization_msgs::Marker::TEXT_VIEW_FACING;
  marker.action = visualization_msgs::Marker::ADD;
  marker.pose.position.x = point.x;
  marker.pose.position.y = point.y;
  marker.pose.position.z = point.z + 0.14;
  marker.pose.orientation.w = 1.0;
  marker.scale.z = 0.20;
  marker.color.r = 0.72F;
  marker.color.g = 1.0F;
  marker.color.b = 1.0F;
  marker.color.a = 1.0F;
  marker.text = label;
  return marker;
}

struct RoutePoint {
  double x{0.0};
  double y{0.0};
  double z{0.0};
  double distance{0.0};
};

struct RouteProjection {
  RoutePoint point;
  double distanceSquared{0.0};
};

struct RouteSample {
  RoutePoint point;
  double tangentX{1.0};
  double tangentY{0.0};
};

RoutePoint interpolateRoutePoint(const RoutePoint& from, const RoutePoint& to,
                                 double distance) {
  const double span = to.distance - from.distance;
  const double ratio = span > 1e-9 ? (distance - from.distance) / span : 0.0;
  RoutePoint result;
  result.x = from.x + (to.x - from.x) * ratio;
  result.y = from.y + (to.y - from.y) * ratio;
  result.z = from.z + (to.z - from.z) * ratio;
  result.distance = distance;
  return result;
}

RouteProjection projectPointToRouteSegment(
    double x, double y, const RoutePoint& from, const RoutePoint& to) {
  const double dx = to.x - from.x;
  const double dy = to.y - from.y;
  const double lengthSquared = dx * dx + dy * dy;
  double ratio = 0.0;
  if (lengthSquared > 1e-12) {
    ratio = ((x - from.x) * dx + (y - from.y) * dy) / lengthSquared;
    ratio = std::max(0.0, std::min(1.0, ratio));
  }
  RouteProjection projection;
  projection.point.x = from.x + ratio * dx;
  projection.point.y = from.y + ratio * dy;
  projection.point.z = from.z + ratio * (to.z - from.z);
  projection.point.distance =
      from.distance + ratio * (to.distance - from.distance);
  const double errorX = x - projection.point.x;
  const double errorY = y - projection.point.y;
  projection.distanceSquared = errorX * errorX + errorY * errorY;
  return projection;
}

RoutePoint routePointAtDistance(const std::vector<RoutePoint>& route,
                               double distance) {
  if (distance <= 0.0) return route.front();
  if (distance >= route.back().distance) return route.back();
  for (std::size_t index = 1; index < route.size(); ++index) {
    if (distance <= route[index].distance) {
      return interpolateRoutePoint(route[index - 1], route[index], distance);
    }
  }
  return route.back();
}

RouteSample makeRouteSample(const std::vector<RoutePoint>& route,
                            double distance) {
  RouteSample sample;
  sample.point = routePointAtDistance(route, distance);
  const double epsilon = std::min(0.2, std::max(0.02, route.back().distance * 0.01));
  const RoutePoint before = routePointAtDistance(
      route, std::max(0.0, distance - epsilon));
  const RoutePoint after = routePointAtDistance(
      route, std::min(route.back().distance, distance + epsilon));
  const double dx = after.x - before.x;
  const double dy = after.y - before.y;
  const double norm = std::hypot(dx, dy);
  if (norm > 1e-9) {
    sample.tangentX = dx / norm;
    sample.tangentY = dy / norm;
  } else {
    // At a very sharp reversal, the symmetric finite difference can cancel
    // out. Fall back to the nearest non-zero route segment.
    double bestDistance = std::numeric_limits<double>::infinity();
    for (std::size_t index = 1; index < route.size(); ++index) {
      const double segmentDx = route[index].x - route[index - 1].x;
      const double segmentDy = route[index].y - route[index - 1].y;
      const double segmentLength = std::hypot(segmentDx, segmentDy);
      if (segmentLength <= 1e-9) continue;
      const double segmentStart = route[index - 1].distance;
      const double segmentEnd = route[index].distance;
      const double segmentDistance =
          distance < segmentStart
              ? segmentStart - distance
              : (distance > segmentEnd ? distance - segmentEnd : 0.0);
      if (segmentDistance < bestDistance) {
        bestDistance = segmentDistance;
        sample.tangentX = segmentDx / segmentLength;
        sample.tangentY = segmentDy / segmentLength;
      }
    }
  }
  return sample;
}

std::vector<RouteSample> sampleRouteInterval(
    const std::vector<RoutePoint>& route, double start, double end) {
  std::vector<RouteSample> samples;
  if (end <= start) return samples;
  constexpr double kSampleSpacing = 0.1;
  samples.push_back(makeRouteSample(route, start));
  for (double distance = start + kSampleSpacing;
       distance < end - 1e-6; distance += kSampleSpacing) {
    samples.push_back(makeRouteSample(route, distance));
  }
  samples.push_back(makeRouteSample(route, end));
  return samples;
}

geometry_msgs::Point routeOffsetPoint(const RouteSample& sample,
                                      double lateral, double vertical) {
  geometry_msgs::Point point;
  point.x = sample.point.x - sample.tangentY * lateral;
  point.y = sample.point.y + sample.tangentX * lateral;
  point.z = sample.point.z + vertical;
  return point;
}

visualization_msgs::Marker makeRouteBand(
    const std::string& frame, const std::string& name, int id,
    const std::vector<RouteSample>& samples,
    const forklift_perception_console::BoxConfig& box,
    float red, float green, float blue) {
  visualization_msgs::Marker marker;
  marker.header.frame_id = frame;
  marker.ns = name;
  marker.id = id;
  marker.type = visualization_msgs::Marker::TRIANGLE_LIST;
  marker.action = visualization_msgs::Marker::ADD;
  marker.frame_locked = true;
  marker.pose.orientation.w = 1.0;
  // TRIANGLE_LIST does not need a geometric scale, but setting it explicitly
  // avoids older RViz versions treating the default zero scale as invisible.
  marker.scale.x = 1.0;
  marker.scale.y = 1.0;
  marker.scale.z = 1.0;
  marker.color.r = red;
  marker.color.g = green;
  marker.color.b = blue;
  // Keep the band translucent so point clouds and the centerline remain
  // visible, while making the filled area clear in RViz's default view.
  marker.color.a = 0.46F;
  if (samples.size() < 2) return marker;

  const double halfWidth = box.width / 2.0;
  const double halfHeight = box.height / 2.0;
  const auto addTriangle = [&marker](const geometry_msgs::Point& a,
                                     const geometry_msgs::Point& b,
                                     const geometry_msgs::Point& c) {
    marker.points.push_back(a);
    marker.points.push_back(b);
    marker.points.push_back(c);
    std_msgs::ColorRGBA color;
    color.r = marker.color.r;
    color.g = marker.color.g;
    color.b = marker.color.b;
    color.a = marker.color.a;
    marker.colors.push_back(color);
    marker.colors.push_back(color);
    marker.colors.push_back(color);
  };
  for (std::size_t index = 1; index < samples.size(); ++index) {
    const RouteSample& previous = samples[index - 1];
    const RouteSample& current = samples[index];
    const geometry_msgs::Point p0 = routeOffsetPoint(
        previous, box.y - halfWidth, box.z - halfHeight);
    const geometry_msgs::Point p1 = routeOffsetPoint(
        previous, box.y + halfWidth, box.z - halfHeight);
    const geometry_msgs::Point p2 = routeOffsetPoint(
        current, box.y - halfWidth, box.z - halfHeight);
    const geometry_msgs::Point p3 = routeOffsetPoint(
        current, box.y + halfWidth, box.z - halfHeight);
    const geometry_msgs::Point p4 = routeOffsetPoint(
        previous, box.y - halfWidth, box.z + halfHeight);
    const geometry_msgs::Point p5 = routeOffsetPoint(
        previous, box.y + halfWidth, box.z + halfHeight);
    const geometry_msgs::Point p6 = routeOffsetPoint(
        current, box.y - halfWidth, box.z + halfHeight);
    const geometry_msgs::Point p7 = routeOffsetPoint(
        current, box.y + halfWidth, box.z + halfHeight);
    addTriangle(p4, p6, p5); addTriangle(p5, p6, p7);  // top
    addTriangle(p0, p1, p2); addTriangle(p1, p3, p2);  // bottom
    addTriangle(p0, p2, p4); addTriangle(p4, p2, p6);  // left side
    addTriangle(p1, p5, p3); addTriangle(p5, p7, p3);  // right side
  }
  const RouteSample& first = samples.front();
  const RouteSample& last = samples.back();
  const geometry_msgs::Point firstLowLeft = routeOffsetPoint(
      first, box.y - halfWidth, box.z - halfHeight);
  const geometry_msgs::Point firstLowRight = routeOffsetPoint(
      first, box.y + halfWidth, box.z - halfHeight);
  const geometry_msgs::Point firstHighLeft = routeOffsetPoint(
      first, box.y - halfWidth, box.z + halfHeight);
  const geometry_msgs::Point firstHighRight = routeOffsetPoint(
      first, box.y + halfWidth, box.z + halfHeight);
  const geometry_msgs::Point lastLowLeft = routeOffsetPoint(
      last, box.y - halfWidth, box.z - halfHeight);
  const geometry_msgs::Point lastLowRight = routeOffsetPoint(
      last, box.y + halfWidth, box.z - halfHeight);
  const geometry_msgs::Point lastHighLeft = routeOffsetPoint(
      last, box.y - halfWidth, box.z + halfHeight);
  const geometry_msgs::Point lastHighRight = routeOffsetPoint(
      last, box.y + halfWidth, box.z + halfHeight);
  addTriangle(firstHighLeft, firstLowLeft, firstHighRight);
  addTriangle(firstHighRight, firstLowLeft, firstLowRight);
  addTriangle(lastHighLeft, lastHighRight, lastLowLeft);
  addTriangle(lastHighRight, lastLowRight, lastLowLeft);
  return marker;
}

visualization_msgs::Marker makeRouteBoundary(
    const std::string& frame, const std::string& name, int id,
    const std::vector<RouteSample>& samples,
    const forklift_perception_console::BoxConfig& box,
    float red, float green, float blue, bool dashed) {
  visualization_msgs::Marker marker;
  marker.header.frame_id = frame;
  marker.ns = name;
  marker.id = id;
  // Explicit segments avoid LINE_STRIP joining the two sides with diagonal
  // connectors at every sample.
  marker.type = visualization_msgs::Marker::LINE_LIST;
  marker.action = visualization_msgs::Marker::ADD;
  marker.frame_locked = true;
  marker.pose.orientation.w = 1.0;
  marker.scale.x = 0.035;
  marker.color.r = red;
  marker.color.g = green;
  marker.color.b = blue;
  marker.color.a = 0.95F;
  if (samples.size() < 2) return marker;
  std::vector<geometry_msgs::Point> left;
  std::vector<geometry_msgs::Point> right;
  left.reserve(samples.size());
  right.reserve(samples.size());
  for (const auto& sample : samples) {
    left.push_back(routeOffsetPoint(sample, box.y - box.width / 2.0,
                                     box.z + box.height / 2.0 + 0.015));
    right.push_back(routeOffsetPoint(sample, box.y + box.width / 2.0,
                                      box.z + box.height / 2.0 + 0.015));
  }
  const auto addLine = [&marker](const geometry_msgs::Point& a,
                                 const geometry_msgs::Point& b) {
    marker.points.push_back(a);
    marker.points.push_back(b);
  };
  if (!dashed) {
    for (std::size_t index = 1; index < samples.size(); ++index) {
      addLine(left[index - 1], left[index]);
      addLine(right[index - 1], right[index]);
    }
  } else {
    // Split each boundary by travelled distance instead of alternating whole
    // samples. This keeps dash lengths stable when waypoint spacing changes.
    constexpr double kDashLength = 0.35;
    constexpr double kGapLength = 0.25;
    const double cycleLength = kDashLength + kGapLength;
    const auto pointAt = [](const geometry_msgs::Point& from,
                            const geometry_msgs::Point& to, double ratio) {
      geometry_msgs::Point point;
      point.x = from.x + (to.x - from.x) * ratio;
      point.y = from.y + (to.y - from.y) * ratio;
      point.z = from.z + (to.z - from.z) * ratio;
      return point;
    };
    const auto addDashedSide = [&](const std::vector<geometry_msgs::Point>& side) {
      for (std::size_t index = 1; index < side.size(); ++index) {
        const double begin = samples[index - 1].point.distance;
        const double end = samples[index].point.distance;
        const double span = end - begin;
        if (span <= 1e-9) continue;
        double cursor = begin;
        while (cursor < end - 1e-9) {
          const double phase = std::fmod(std::max(0.0, cursor), cycleLength);
          const bool inDash = phase < kDashLength;
          const double boundary = cursor + (inDash ? kDashLength - phase
                                                   : cycleLength - phase);
          const double next = std::min(end, boundary);
          if (next <= cursor + 1e-12) {
            cursor = std::min(end, cursor + 1e-6);
            continue;
          }
          if (inDash && next > cursor + 1e-9) {
            const double startRatio = (cursor - begin) / span;
            const double endRatio = (next - begin) / span;
            addLine(pointAt(side[index - 1], side[index], startRatio),
                    pointAt(side[index - 1], side[index], endRatio));
          }
          cursor = next;
        }
      }
    };
    addDashedSide(left);
    addDashedSide(right);
    const auto addDashedSegment = [&](const geometry_msgs::Point& from,
                                      const geometry_msgs::Point& to,
                                      double startDistance) {
      const double dx = to.x - from.x;
      const double dy = to.y - from.y;
      const double dz = to.z - from.z;
      const double length = std::sqrt(dx * dx + dy * dy + dz * dz);
      if (length <= 1e-9) return;
      double cursor = 0.0;
      while (cursor < length - 1e-9) {
        const double phase = std::fmod(std::max(0.0, startDistance + cursor),
                                       cycleLength);
        const bool inDash = phase < kDashLength;
        const double boundary = cursor + (inDash ? kDashLength - phase
                                                 : cycleLength - phase);
        const double next = std::min(length, boundary);
        if (next <= cursor + 1e-12) {
          cursor = std::min(length, cursor + 1e-6);
          continue;
        }
        if (inDash && next > cursor + 1e-9) {
          addLine(pointAt(from, to, cursor / length),
                  pointAt(from, to, next / length));
        }
        cursor = next;
      }
    };
    addDashedSegment(left.front(), right.front(),
                     samples.front().point.distance);
    addDashedSegment(right.back(), left.back(), samples.back().point.distance);
  }
  if (!dashed) {
    addLine(left.front(), right.front());
    addLine(right.back(), left.back());
  }
  return marker;
}

visualization_msgs::Marker makeRouteLabel(
    const std::string& frame, const std::string& name, int id,
    const RouteSample& sample, double lateral, double vertical,
    const std::string& text, float red, float green, float blue) {
  visualization_msgs::Marker marker;
  marker.header.frame_id = frame;
  marker.ns = name;
  marker.id = id;
  marker.type = visualization_msgs::Marker::TEXT_VIEW_FACING;
  marker.action = visualization_msgs::Marker::ADD;
  marker.frame_locked = true;
  marker.pose.position = routeOffsetPoint(sample, lateral, vertical);
  marker.pose.orientation.w = 1.0;
  marker.scale.z = 0.28;
  marker.color.r = red;
  marker.color.g = green;
  marker.color.b = blue;
  marker.color.a = 1.0F;
  marker.text = text;
  return marker;
}

visualization_msgs::Marker makeRouteArrow(
    const std::string& frame, const std::vector<RoutePoint>& route) {
  visualization_msgs::Marker marker;
  marker.header.frame_id = frame;
  marker.ns = "route_direction_arrow";
  marker.id = 0;
  marker.type = visualization_msgs::Marker::ARROW;
  marker.action = visualization_msgs::Marker::ADD;
  marker.frame_locked = true;
  // For a two-point ARROW, x/y/z are shaft diameter, head diameter and head
  // length respectively (the point pair already defines the arrow length).
  marker.scale.x = 0.08;
  marker.scale.y = 0.18;
  marker.scale.z = 0.26;
  marker.color.r = 0.05F;
  marker.color.g = 0.77F;
  marker.color.b = 0.80F;
  marker.color.a = 0.95F;
  const RouteSample sample = makeRouteSample(route, route.back().distance);
  geometry_msgs::Point start;
  start.x = sample.point.x - sample.tangentX * 0.8;
  start.y = sample.point.y - sample.tangentY * 0.8;
  start.z = sample.point.z + 0.08;
  geometry_msgs::Point end;
  end.x = sample.point.x;
  end.y = sample.point.y;
  end.z = sample.point.z + 0.08;
  marker.points.push_back(start);
  marker.points.push_back(end);
  return marker;
}

visualization_msgs::Marker makeRouteCenterline(
    const std::string& frame, const std::vector<RoutePoint>& points) {
  visualization_msgs::Marker marker;
  marker.header.frame_id = frame;
  marker.ns = "route_centerline";
  marker.id = 0;
  marker.type = visualization_msgs::Marker::LINE_STRIP;
  marker.action = visualization_msgs::Marker::ADD;
  marker.frame_locked = true;
  marker.pose.orientation.w = 1.0;
  marker.scale.x = 0.045;
  marker.color.r = 0.25F;
  marker.color.g = 0.86F;
  marker.color.b = 0.92F;
  marker.color.a = 0.95F;
  if (points.size() < 2) return marker;
  std::vector<RouteSample> samples;
  samples.reserve(static_cast<std::size_t>(points.back().distance / 0.1) + 2);
  constexpr double kSampleSpacing = 0.1;
  for (double distance = 0.0; distance < points.back().distance - 1e-6;
       distance += kSampleSpacing) {
    samples.push_back(makeRouteSample(points, distance));
  }
  samples.push_back(makeRouteSample(points, points.back().distance));
  for (const auto& sample : samples) {
    geometry_msgs::Point output;
    output.x = sample.point.x;
    output.y = sample.point.y;
    output.z = sample.point.z + 0.04;
    marker.points.push_back(output);
  }
  return marker;
}

}  // namespace

namespace forklift_perception_console {

RvizViewPanel::RvizViewPanel(const QString& routeWaypointsTopic,
                             QWidget* parent)
    : QWidget(parent), routeWaypointsTopic_(routeWaypointsTopic) {
  ros::NodeHandle privateNode("~");
  privateNode.param<double>("display_voxel_leaf_size", displayVoxelLeafSize_,
                            0.10);
  if (!std::isfinite(displayVoxelLeafSize_) || displayVoxelLeafSize_ <= 0.0) {
    ROS_WARN("Invalid display_voxel_leaf_size; using 0.10 m");
    displayVoxelLeafSize_ = 0.10;
  }
  privateNode.param<double>("display_update_hz", displayUpdateHz_, 4.0);
  if (!std::isfinite(displayUpdateHz_) || displayUpdateHz_ <= 0.0) {
    ROS_WARN("Invalid display_update_hz; using 4.0 Hz");
    displayUpdateHz_ = 4.0;
  }
  int displayMaxPoints = 0;
  privateNode.param<int>("display_max_points", displayMaxPoints, 5000);
  displayMaxPoints_ = displayMaxPoints > 0
      ? static_cast<std::size_t>(displayMaxPoints) : 0U;
  displayNodeHandle_.setCallbackQueue(&displayCallbackQueue_);

  renderPanel_ = new rviz::RenderPanel(this);
  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->addWidget(renderPanel_);

  manager_ = new rviz::VisualizationManager(renderPanel_);
  renderPanel_->initialize(manager_->getSceneManager(), manager_);
  manager_->initialize();
  manager_->startUpdate();
  manager_->setFixedFrame("base_link");
  manager_->getViewManager()->setCurrentViewControllerType("rviz/TopDownOrtho");

  displayBounds_ = std::make_shared<DisplayBounds>(manager_->getViewManager());
  renderPanel_->getRenderWindow()->addListener(displayBounds_.get());
  manager_->getSceneManager()->addRenderQueueListener(displayBounds_.get());

  grid_ = manager_->createDisplay("rviz/Grid", "参考网格", true);
  grid_->subProp("Plane Cell Count")->setValue(10);
  grid_->subProp("Cell Size")->setValue(1.0);
  grid_->subProp("Color")->setValue(QColor(52, 67, 78));
  grid_->subProp("Alpha")->setValue(0.55);

  // 先设置 Console 专用描述再启用，避免初次加载全局机器人描述。
  // Configure the Console description before enabling to avoid loading the global URDF.
  robotModel_ = manager_->createDisplay("rviz/RobotModel", "车辆模型", false);
  robotModel_->subProp("Robot Description")->setValue("/robot_description_console");
  robotModel_->subProp("Visual Enabled")->setValue(true);
  robotModel_->subProp("Collision Enabled")->setValue(false);
  robotModel_->subProp("Alpha")->setValue(1.0);
  robotModel_->setEnabled(true);

  visualCloud_ = manager_->createDisplay("rviz/PointCloud2", "侵入点云", true);
  visualCloud_->subProp("Topic")->setValue(
      "/forklift_perception_console/display/intrusions");
  visualCloud_->subProp("Style")->setValue("Points");
  visualCloud_->subProp("Size (Pixels)")->setValue(2);
  visualCloud_->subProp("Color Transformer")->setValue("FlatColor");
  visualCloud_->subProp("Color")->setValue(QColor(73, 216, 212));

  // RViz 只接收后台采样的显示云，绝不直接处理全量源。
  // RViz receives the sampled preview; only the background queue sees the full source.
  fullCalibrationCloud_ = manager_->createDisplay(
      "rviz/PointCloud2", "全量标定点云", false);
  fullCalibrationCloud_->subProp("Topic")->setValue(
      "/forklift_perception_console/display/calibration");
  fullCalibrationCloud_->subProp("Queue Size")->setValue(1);
  fullCalibrationCloud_->subProp("Style")->setValue("Points");
  fullCalibrationCloud_->subProp("Size (Pixels)")->setValue(2);
  fullCalibrationCloud_->subProp("Decay Time")->setValue(0.0);
  fullCalibrationCloud_->subProp("Color Transformer")->setValue("FlatColor");
  fullCalibrationCloud_->subProp("Color")->setValue(QColor(180, 192, 210));

  bodyZones_ = manager_->createDisplay("rviz/MarkerArray", "车体感知框", true);
  bodyZones_->subProp("Marker Topic")->setValue("/forklift_perception_console/body_zones");
  bodyZonesPublisher_ = nodeHandle_.advertise<visualization_msgs::MarkerArray>(
      "/forklift_perception_console/body_zones", 1, true);
  vehicleReferences_ = manager_->createDisplay(
      "rviz/MarkerArray", "车辆方向基准点", false);
  vehicleReferences_->subProp("Marker Topic")->setValue(
      "/forklift_perception_console/vehicle_reference_points");
  vehicleReferencesPublisher_ = nodeHandle_.advertise<visualization_msgs::MarkerArray>(
      "/forklift_perception_console/vehicle_reference_points", 1, true);
  routeZones_ = manager_->createDisplay("rviz/MarkerArray", "路线感知区域", true);
  routeZones_->subProp("Marker Topic")->setValue(
      "/forklift_perception/trajectory_avoidance_zones");
  routeZonesPublisher_ = nodeHandle_.advertise<visualization_msgs::MarkerArray>(
      "/forklift_perception_console/route_zones", 1, true);
  intrusionCloudPublisher_ = displayNodeHandle_.advertise<sensor_msgs::PointCloud2>(
      "/forklift_perception_console/display/intrusions", 1, false);
  fullCalibrationCloudPublisher_ = displayNodeHandle_.advertise<sensor_msgs::PointCloud2>(
      "/forklift_perception_console/display/calibration", 1, false);
  routeWaypointsSubscriber_ = displayNodeHandle_.subscribe(
      routeWaypointsTopic.trimmed().toStdString(), 1,
      &RvizViewPanel::routeCallback, this);
  displayCallbackThread_ = std::thread(
      &RvizViewPanel::displayCallbackLoop, this);
}

void RvizViewPanel::setPointSize(double pixels) {
  if (!visualCloud_ || !std::isfinite(pixels)) return;
  const double bounded = std::max(1.0, std::min(20.0, pixels));
  visualCloud_->subProp("Size (Pixels)")->setValue(bounded);
  if (fullCalibrationCloud_)
    fullCalibrationCloud_->subProp("Size (Pixels)")->setValue(bounded);
}

RvizViewPanel::~RvizViewPanel() {
  setRuntimeTransportEnabled(false);
  displayStop_.store(true);
  intrusionCondition_.notify_all();
  displayCallbackQueue_.disable();
  if (displayCallbackThread_.joinable()) displayCallbackThread_.join();
  if (manager_) manager_->stopUpdate();
  if (displayBounds_) {
    renderPanel_->getRenderWindow()->removeListener(displayBounds_.get());
    manager_->getSceneManager()->removeRenderQueueListener(displayBounds_.get());
  }
  displayBounds_.reset();
  delete manager_;
}

void RvizViewPanel::setRuntimeTransportEnabled(bool enabled) {
  if (enabled == runtimeTransportEnabled_ &&
      (!enabled || displayCallbackThread_.joinable())) return;
  runtimeTransportEnabled_ = enabled;
  if (!enabled) displayStop_.store(true);
  if (visualCloud_) {
    visualCloud_->setEnabled(enabled && intrusionCloudVisible_);
    if (!enabled) visualCloud_->reset();
  }
  if (fullCalibrationCloud_) {
    fullCalibrationCloud_->setEnabled(enabled && fullCalibrationCloudVisible_);
    if (!enabled) fullCalibrationCloud_->reset();
  }
  if (!enabled) {
    {
      std::lock_guard<std::mutex> lock(intrusionMutex_);
      invalidateIntrusionStateLocked();
      intrusionTransportActive_ = false;
      fullCalibrationTransportActive_ = false;
      ++fullCalibrationGeneration_;
    }
    for (auto& source : intrusionCloudSubscribers_) source.second.shutdown();
    intrusionCloudSubscribers_.clear();
    fullCalibrationCloudSubscriber_.shutdown();
    routeWaypointsSubscriber_.shutdown();
    displayStop_.store(true);
    displayCallbackQueue_.disable();
    intrusionCondition_.notify_all();
    if (displayCallbackThread_.joinable()) displayCallbackThread_.join();
    displayCallbackQueue_.clear();
    intrusionCloudPublisher_.shutdown();
    fullCalibrationCloudPublisher_.shutdown();
    routeZonesPublisher_.shutdown();
    {
      std::lock_guard<std::mutex> lock(intrusionMutex_);
      intrusionSources_.clear();
      latestFullCalibrationCloud_.reset();
    }
    {
      std::lock_guard<std::mutex> lock(previewMutex_);
      latestRoutePath_.reset();
      cachedRoute_.clear();
      routeCacheValid_ = false;
    }
    return;
  }
  displayStop_.store(false);
  displayCallbackQueue_.enable();
  if (!intrusionCloudPublisher_)
    intrusionCloudPublisher_ = displayNodeHandle_.advertise<sensor_msgs::PointCloud2>(
        "/forklift_perception_console/display/intrusions", 1, false);
  if (!fullCalibrationCloudPublisher_)
    fullCalibrationCloudPublisher_ = displayNodeHandle_.advertise<sensor_msgs::PointCloud2>(
        "/forklift_perception_console/display/calibration", 1, false);
  {
    std::lock_guard<std::mutex> lock(intrusionMutex_);
    fullCalibrationTransportActive_ = fullCalibrationCloudVisible_;
    ++fullCalibrationGeneration_;
  }
  if (fullCalibrationCloudVisible_ && !fullCalibrationCloudSubscriber_)
    subscribeFullCalibrationCloud();
  if (!routeZonesPublisher_)
    routeZonesPublisher_ = nodeHandle_.advertise<visualization_msgs::MarkerArray>(
        "/forklift_perception_console/route_zones", 1, true);
  rebuildIntrusionCloudSubscriptions();
  if (!routeWaypointsSubscriber_)
    routeWaypointsSubscriber_ = displayNodeHandle_.subscribe(
        routeWaypointsTopic_.toStdString(), 1, &RvizViewPanel::routeCallback, this);
  if (!displayCallbackThread_.joinable())
    displayCallbackThread_ = std::thread(&RvizViewPanel::displayCallbackLoop, this);
}

void RvizViewPanel::displayCallbackLoop() {
  const auto interval = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
      std::chrono::duration<double>(1.0 / displayUpdateHz_));
  auto nextProcess = std::chrono::steady_clock::now();
  auto nextCalibrationProcess = nextProcess;
  while (!displayStop_.load() && ros::ok()) {
    displayCallbackQueue_.callAvailable(ros::WallDuration(0.01));

    sensor_msgs::PointCloud2::ConstPtr calibration;
    bool processIntrusions = false;
    std::uint64_t intrusionGeneration = 0U;
    std::uint64_t calibrationGeneration = 0U;
    {
      std::lock_guard<std::mutex> lock(intrusionMutex_);
      // 即使没有新消息也检查每路接收超时，断流不能保留上一帧。 / Expire sources even when no callback arrives.
      if (intrusionTransportActive_ && std::chrono::steady_clock::now() >= nextProcess) {
        processIntrusions = true;
        intrusionGeneration = intrusionGeneration_;
      }
      if (fullCalibrationTransportActive_ && latestFullCalibrationCloud_ &&
          (std::chrono::steady_clock::now() >= nextCalibrationProcess ||
           latestFullCalibrationCloud_->data.empty())) {
        calibration = latestFullCalibrationCloud_;
        latestFullCalibrationCloud_.reset();
        calibrationGeneration = fullCalibrationGeneration_;
      }
    }
    if (processIntrusions) {
      publishIntrusionCloud(intrusionGeneration);
      nextProcess = std::chrono::steady_clock::now() + interval;
    }
    if (calibration) {
      publishFullCalibrationCloud(calibration, calibrationGeneration);
      nextCalibrationProcess = std::chrono::steady_clock::now() + interval;
    }
  }
}

// 仅保留最新只读源指针，所有逐点工作都在后台队列完成。
// Retain only the latest immutable source; per-point processing stays off the GUI.
void RvizViewPanel::fullCalibrationCloudCallback(
    const sensor_msgs::PointCloud2::ConstPtr& message, std::uint64_t generation) {
  if (!message) return;
  std::lock_guard<std::mutex> lock(intrusionMutex_);
  if (fullCalibrationTransportActive_ && generation == fullCalibrationGeneration_)
    latestFullCalibrationCloud_ = message;
}

// 订阅绑定代次，快速关开后旧回调不能变成新帧。 / Bind each subscription to its transport generation.
void RvizViewPanel::subscribeFullCalibrationCloud() {
  std::uint64_t generation;
  {
    std::lock_guard<std::mutex> lock(intrusionMutex_);
    generation = fullCalibrationGeneration_;
  }
  fullCalibrationCloudSubscriber_ = displayNodeHandle_.subscribe<sensor_msgs::PointCloud2>(
      fullCalibrationPointCloudTopic().toStdString(), 1,
      [this, generation](const sensor_msgs::PointCloud2::ConstPtr& message) {
        fullCalibrationCloudCallback(message, generation);
      });
}

// 全量源仅做显示体素和预算；无区域或 ±5m 截断，错误/空输入清空显示。
// Apply only shared display sampling; invalid or empty inputs clear previous points.
void RvizViewPanel::publishFullCalibrationCloud(
    const sensor_msgs::PointCloud2::ConstPtr& message, std::uint64_t generation) {
  if (!message) return;
  sensor_msgs::PointCloud2 output;
  pcl::PointCloud<pcl::PointXYZ> empty;
  pcl::toROSMsg(empty, output);
  output.header = message->header;
  output.header.frame_id = "base_link";
  output.height = 1U;
  std::string error;
  if (message->header.frame_id != "base_link" ||
      !downsamplePointCloudForDisplay(*message, displayVoxelLeafSize_, &output,
                                      &error, displayMaxPoints_)) {
    pcl::toROSMsg(empty, output);
    output.header = message->header;
    output.header.frame_id = "base_link";
    output.height = 1U;
    ROS_WARN_THROTTLE(1.0, "Console calibration point cloud dropped: %s",
                      error.empty() ? "DISPLAY_POINTCLOUD_FRAME_INVALID" : error.c_str());
  }
  // 防止关闭/训练/重新开启后旧批次回流；锁内仅发布已处理的小消息。
  // Reject previous transport generations; only the small publish holds the lock.
  std::lock_guard<std::mutex> lock(intrusionMutex_);
  if (fullCalibrationTransportActive_ && generation == fullCalibrationGeneration_ &&
      !displayStop_.load() && fullCalibrationCloudPublisher_)
    fullCalibrationCloudPublisher_.publish(output);
}

// 缓存只读源和首次接收时刻；代次隔离关开、训练和外参切换。 / Cache immutable frames with their original reception time.
void RvizViewPanel::calibrationIntrusionCloudCallback(
    const sensor_msgs::PointCloud2::ConstPtr& message,
    const std::string& topic, std::uint64_t generation) {
  if (!message) return;
  {
    std::lock_guard<std::mutex> lock(intrusionMutex_);
    if (!intrusionTransportActive_ || generation != intrusionGeneration_ ||
        displayStop_.load()) return;
    auto source = intrusionSources_.find(topic);
    if (source == intrusionSources_.end()) return;
    if (source->second.pending) intrusionDroppedFrames_.fetch_add(1U);
    source->second.cloud = message;
    source->second.received_at = std::chrono::steady_clock::now();
    source->second.pending = true;
  }
  intrusionCondition_.notify_one();
}

// 调用者持锁；清空所有源并撤销在途结果。 / Caller holds intrusionMutex_; invalidate cached and in-flight frames.
void RvizViewPanel::invalidateIntrusionStateLocked() {
  ++intrusionGeneration_;
  for (auto& source : intrusionSources_) {
    source.second.cloud.reset();
    source.second.received_at = std::chrono::steady_clock::time_point{};
    source.second.pending = false;
  }
}

// 输入运行快照，忽略 Header 心跳，仅配置变化触发重新订阅。 / Accept runtime configuration, not editable draft sensor mappings.
void RvizViewPanel::setRuntimePointCloudConfig(
    const forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot& filter,
    const forklift_perception_business::Forklift3DProtectionConfigSnapshot& protection,
    const forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot& evaluator) {
  const std::string key = runtimeCloudConfigKey(filter) +
      runtimeCloudConfigKey(protection) + runtimeCloudConfigKey(evaluator);
  {
    std::lock_guard<std::mutex> lock(intrusionMutex_);
    if (runtimePointCloudConfigAvailable_ && runtimePointCloudConfigKey_ == key) return;
    runtimePointCloudConfigAvailable_ = true;
    runtimePointCloudConfigKey_ = key;
    runtimeFilterConfig_ = filter;
    bodyReceiveTimeoutMs_ = protection.sensor_receive_timeout_ms;
    routeReceiveTimeoutMs_ = evaluator.input_timeout_ms;
    fusionMembers_.clear();
    for (const auto& sensor : filter.sensors)
      if (sensor.enabled && sensor.fusion_enabled) fusionMembers_.insert(sensor.sensor_id);
    invalidateIntrusionStateLocked();
  }
  rebuildIntrusionCloudSubscriptions();
}

// 在 GUI 线程规划需要的滤波话题；同话题只订阅一次，锁内不停止 ROS 订阅。 / Rebuild a deduplicated filtered-source plan without blocking callbacks under a lock.
void RvizViewPanel::rebuildIntrusionCloudSubscriptions() {
  Profile body;
  Profile route;
  bool visible = false;
  {
    std::lock_guard<std::mutex> lock(previewMutex_);
    body = bodyProfile_;
    if (!bodyProfileAvailable_) body.bodyEnabled = false;
    route = routeProfile_;
    if (!routeProfileAvailable_) route.routeEnabled = false;
    visible = intrusionCloudVisible_;
  }
  forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot filter;
  std::set<std::string> fusion_members;
  bool configured = false;
  {
    std::lock_guard<std::mutex> lock(intrusionMutex_);
    filter = runtimeFilterConfig_;
    fusion_members = fusionMembers_;
    configured = runtimePointCloudConfigAvailable_;
  }
  std::set<std::string> selected_sources;
  const auto select = [&selected_sources, &fusion_members](const QString& name) {
    if (name == QStringLiteral("fused"))
      selected_sources.insert(fusion_members.begin(), fusion_members.end());
    else
      selected_sources.insert(name.toStdString());
  };
  visitCalibrationIntrusionZones(body, [&](const ZoneConfig& zone, VehicleReference) {
    for (const auto& source : zone.cloudSources) select(source);
  });
  if (route.routeEnabled) select(QStringLiteral("fused"));
  std::map<std::string, IntrusionSourceState> sources;
  const bool active = runtimeTransportEnabled_ && visible && configured;
  if (active) {
    for (const auto& sensor : filter.sensors) {
      if (!sensor.enabled || sensor.sensor_id.empty() ||
          selected_sources.count(sensor.sensor_id) == 0U) continue;
      const QString topic = QString::fromStdString(sensor.output_topic).trimmed();
      std::string topic_error;
      if (topic.isEmpty() || !ros::names::validate(topic.toStdString(), topic_error)) {
        ROS_WARN("Console filtered source %s has invalid output_topic: %s",
                 sensor.sensor_id.c_str(), sensor.output_topic.c_str());
        continue;
      }
      try {
        sources[displayNodeHandle_.resolveName(topic.toStdString())].sensor_ids.insert(sensor.sensor_id);
      } catch (const ros::InvalidNameException& exception) {
        ROS_WARN("Console filtered source %s cannot resolve output_topic: %s",
                 sensor.sensor_id.c_str(), exception.what());
      }
    }
  }
  std::uint64_t generation;
  {
    std::lock_guard<std::mutex> lock(intrusionMutex_);
    invalidateIntrusionStateLocked();
    intrusionTransportActive_ = active;
    intrusionSources_ = std::move(sources);
    generation = intrusionGeneration_;
  }
  for (auto& subscription : intrusionCloudSubscribers_) subscription.second.shutdown();
  intrusionCloudSubscribers_.clear();
  if (visualCloud_) visualCloud_->reset();
  std::vector<std::string> topics;
  {
    std::lock_guard<std::mutex> lock(intrusionMutex_);
    for (const auto& source : intrusionSources_) topics.push_back(source.first);
  }
  for (const auto& topic : topics) {
    intrusionCloudSubscribers_.emplace(topic,
        displayNodeHandle_.subscribe<sensor_msgs::PointCloud2>(topic, 1,
            [this, topic, generation](const sensor_msgs::PointCloud2::ConstPtr& message) {
              calibrationIntrusionCloudCallback(message, topic, generation);
            }));
  }
}

// 每次显示周期独立检查所有源；逐点筛选及拼接均在锁外后台执行。 / Recheck source freshness every display tick and process outside shared locks.
void RvizViewPanel::publishIntrusionCloud(std::uint64_t generation) {
  if (displayStop_.load()) return;
  const auto publish = [this, generation](const sensor_msgs::PointCloud2& output) {
    std::lock_guard<std::mutex> lock(intrusionMutex_);
    if (intrusionTransportActive_ && generation == intrusionGeneration_ &&
        !displayStop_.load() && intrusionCloudPublisher_)
      intrusionCloudPublisher_.publish(output);
  };
  const auto processingStarted = std::chrono::steady_clock::now();

  std::vector<CalibrationIntrusionFrame> frames;
  std::set<std::string> fusion_members;
  std::size_t input_points = 0U;
  {
    std::lock_guard<std::mutex> lock(intrusionMutex_);
    if (!intrusionTransportActive_ || generation != intrusionGeneration_) return;
    fusion_members = fusionMembers_;
    for (auto& source : intrusionSources_) {
      if (!source.second.cloud) continue;
      source.second.pending = false;
      const auto age = processingStarted - source.second.received_at;
      CalibrationIntrusionFrame frame;
      frame.sensor_ids = source.second.sensor_ids;
      frame.cloud = source.second.cloud;
      frame.body_fresh = age <= std::chrono::milliseconds(bodyReceiveTimeoutMs_);
      frame.route_fresh = age <= std::chrono::milliseconds(routeReceiveTimeoutMs_);
      if (!frame.body_fresh && !frame.route_fresh) continue;
      input_points += static_cast<std::size_t>(frame.cloud->width) * frame.cloud->height;
      frames.push_back(std::move(frame));
    }
  }

  Profile body_profile;
  Profile route_profile;
  VehicleModel vehicle_model;
  QString vehicle_error;
  nav_msgs::Path::ConstPtr route_path;
  bool body_available = false;
  bool route_available = false;
  bool intrusion_visible = false;
  {
    std::lock_guard<std::mutex> lock(previewMutex_);
    body_profile = bodyProfile_;
    route_profile = routeProfile_;
    vehicle_model = vehicleModel_;
    vehicle_error = vehicleModelError_;
    route_path = latestRoutePath_;
    body_available = bodyProfileAvailable_;
    route_available = routeProfileAvailable_;
    intrusion_visible = intrusionCloudVisible_;
  }

  if (!intrusion_visible) return;

  sensor_msgs::PointCloud2 output;
  // 异常分支也发布含 XYZ 字段的合法空云。 / Keep empty clouds structurally valid.
  pcl::PointCloud<pcl::PointXYZ> empty;
  pcl::toROSMsg(empty, output);
  output.header.stamp = ros::Time::now();
  output.header.frame_id = "base_link";
  output.height = 1U;
  output.width = 0U;
  output.row_step = 0U;
  output.data.clear();

  if (!vehicle_error.isEmpty()) {
    publish(output);
    return;
  }

  std::string error;
  if (!body_available) body_profile.bodyEnabled = false;
  if (!route_available) route_profile.routeEnabled = false;

  std::vector<IntrusionRoutePoint> route;
  double route_origin = 0.0;
  if (route_path && route_profile.routeEnabled) {
    const std::string route_frame = route_path->header.frame_id.empty()
        ? "map" : route_path->header.frame_id;
    bool use_cache = false;
    {
      std::lock_guard<std::mutex> lock(previewMutex_);
      use_cache = routeCacheValid_ &&
          cachedRouteStamp_ == route_path->header.stamp &&
          cachedRouteFrame_ == route_frame &&
          (ros::WallTime::now() - cachedRouteBuiltAt_).toSec() < 0.10;
      if (use_cache) {
        route = cachedRoute_;
        route_origin = cachedRouteOrigin_;
      }
    }
    if (!use_cache) {
      std::vector<geometry_msgs::Point> path_points;
      if (extractRoutePathPoints(*route_path, &path_points, &error)) {
        try {
          route.reserve(path_points.size());
          for (const auto& point : path_points) {
            tf::Stamped<tf::Point> in_route(
                tf::Point(point.x, point.y, point.z), ros::Time(0), route_frame);
            tf::Stamped<tf::Point> in_base;
            transformListener_.transformPoint("base_link", in_route, in_base);
            IntrusionRoutePoint converted;
            converted.x = in_base.x();
            converted.y = in_base.y();
            converted.z = in_base.z();
            if (!route.empty()) {
              converted.distance = route.back().distance + std::hypot(
                  converted.x - route.back().x, converted.y - route.back().y);
            }
            route.push_back(converted);
          }
          double nearest_squared = std::numeric_limits<double>::infinity();
          for (std::size_t index = 1; index < route.size(); ++index) {
            const auto& from = route[index - 1];
            const auto& to = route[index];
            const double dx = to.x - from.x;
            const double dy = to.y - from.y;
            const double length_squared = dx * dx + dy * dy;
            if (length_squared <= 1.0e-12) continue;
            double ratio = -(from.x * dx + from.y * dy) / length_squared;
            ratio = std::max(0.0, std::min(1.0, ratio));
            const double projected_x = from.x + ratio * dx;
            const double projected_y = from.y + ratio * dy;
            const double squared = projected_x * projected_x +
                projected_y * projected_y;
            if (squared < nearest_squared) {
              nearest_squared = squared;
              route_origin = from.distance +
                  ratio * (to.distance - from.distance);
            }
          }
          {
            std::lock_guard<std::mutex> lock(previewMutex_);
            if (latestRoutePath_ == route_path) {
              cachedRoute_ = route;
              cachedRouteOrigin_ = route_origin;
              cachedRouteStamp_ = route_path->header.stamp;
              cachedRouteFrame_ = route_frame;
              cachedRouteBuiltAt_ = ros::WallTime::now();
              routeCacheValid_ = true;
            }
          }
        } catch (const tf::TransformException& exception) {
          ROS_WARN_THROTTLE(1.0,
                            "Console intrusion route transform unavailable: %s",
                            exception.what());
          route.clear();
          std::lock_guard<std::mutex> lock(previewMutex_);
          routeCacheValid_ = false;
        }
      }
    }
  }

  if ((body_profile.bodyEnabled &&
       body_profile.vehicleId.trimmed() != vehicle_model.vehicleId.trimmed()) ||
      !filterCalibrationIntrusionPointCloud(frames, fusion_members, body_profile,
          route_profile, vehicle_model, route, route_origin, &output,
          &error, displayMaxPoints_, displayVoxelLeafSize_)) {
    ROS_WARN_THROTTLE(1.0, "Console intrusion point cloud dropped: %s",
                      error.c_str());
    output.header.frame_id = "base_link";
    output.header.stamp = ros::Time::now();
    output.height = 1U;
    output.width = 0U;
    output.row_step = 0U;
    output.data.clear();
  }
  if (output.header.stamp.isZero()) output.header.stamp = ros::Time::now();
  publish(output);
  const auto processingMs = std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now() - processingStarted).count();
  ROS_INFO_THROTTLE(
      5.0,
      "Console display: input_points=%zu output_points=%u processing_ms=%ld dropped=%llu",
      input_points, output.width, processingMs,
      static_cast<unsigned long long>(intrusionDroppedFrames_.load()));
}

void RvizViewPanel::setIntrusionPointCloudVisible(bool enabled) {
  {
    std::lock_guard<std::mutex> lock(previewMutex_);
    if (intrusionCloudVisible_ == enabled) return;
    {
      std::lock_guard<std::mutex> sourceLock(intrusionMutex_);
      invalidateIntrusionStateLocked();
    }
    intrusionCloudVisible_ = enabled;
  }
  rebuildIntrusionCloudSubscriptions();
  if (visualCloud_) {
    visualCloud_->setEnabled(enabled && runtimeTransportEnabled_);
    if (!enabled) visualCloud_->reset();
  }
}

// Save the whole view once, allowing free calibration navigation until disabled.
// 开启时保存完整相机，标定中自由切换视角；关闭时恢复原视角、位置和缩放。
void RvizViewPanel::setFullCalibrationPointCloudVisible(bool enabled) {
  if (enabled == fullCalibrationCloudVisible_ || !manager_) return;
  fullCalibrationCloudVisible_ = enabled;
  {
    std::lock_guard<std::mutex> lock(intrusionMutex_);
    fullCalibrationTransportActive_ = enabled && runtimeTransportEnabled_;
    ++fullCalibrationGeneration_;
    latestFullCalibrationCloud_.reset();
  }
  if (enabled && runtimeTransportEnabled_) {
    if (!fullCalibrationCloudSubscriber_)
      subscribeFullCalibrationCloud();
  } else {
    fullCalibrationCloudSubscriber_.shutdown();
  }
  auto* views = manager_->getViewManager();
  if (enabled) {
    boundedViewConfig_ = rviz::Config();
    if (auto* view = views->getCurrent()) {
      boundedViewClassId_ = view->getClassId();
      view->save(boundedViewConfig_);
    }
    if (displayBounds_) displayBounds_->setRestricted(false);
  } else {
    if (!boundedViewClassId_.isEmpty()) {
      views->setCurrentViewControllerType(boundedViewClassId_);
      views->getCurrent()->load(boundedViewConfig_);
      emit viewModeChanged(boundedViewClassId_ == "rviz/Orbit" ? "3d" : "topdown");
      boundedViewClassId_.clear();
    }
    if (displayBounds_) displayBounds_->setRestricted(true);
  }
  if (fullCalibrationCloud_) {
    fullCalibrationCloud_->setEnabled(enabled && runtimeTransportEnabled_);
    if (!enabled) fullCalibrationCloud_->reset();
  }
  manager_->queueRender();
}

void RvizViewPanel::setSafetyRegionsVisible(bool enabled) {
  {
    std::lock_guard<std::mutex> lock(previewMutex_);
    safetyRegionsVisible_ = enabled;
  }
  if (bodyZones_) bodyZones_->setEnabled(enabled);
  publishBodyZones();
}

void RvizViewPanel::setRouteRegionsVisible(bool enabled) {
  {
    std::lock_guard<std::mutex> lock(previewMutex_);
    routeRegionsVisible_ = enabled;
  }
  if (routeZones_) routeZones_->setEnabled(enabled);
  publishRouteZones();
}

void RvizViewPanel::setGridVisible(bool enabled) {
  if (grid_) grid_->setEnabled(enabled);
}

void RvizViewPanel::setGridResolution(double meters) {
  if (grid_ && meters > 0.0) {
    grid_->subProp("Cell Size")->setValue(meters);
    grid_->subProp("Plane Cell Count")->setValue(std::max(1, static_cast<int>(std::floor(10.0 / meters))));
  }
}

void RvizViewPanel::setViewMode(const QString& mode) {
  if (!manager_) return;
  const QString normalized = mode.trimmed().toLower();
  manager_->getViewManager()->setCurrentViewControllerType(
      normalized == "3d" || normalized == QString::fromUtf8("三维")
          ? "rviz/Orbit"
          : "rviz/TopDownOrtho");
  if (displayBounds_) displayBounds_->reset();
}

// 按钮缩放入口，不生成滚轮事件。 / Button zoom without synthetic wheel events.
void RvizViewPanel::zoomIn() { zoomBy(1.2); }
void RvizViewPanel::zoomOut() { zoomBy(1.0 / 1.2); }

// 保留观察中心与朝向，仅修改比例或距离并执行边界截断。 / Clamp zoom while preserving focus/orientation.
void RvizViewPanel::zoomBy(double factor) {
  if (!manager_ || !renderPanel_ || !std::isfinite(factor) || factor <= 0.0) return;
  auto* view = manager_->getViewManager()->getCurrent();
  if (!view || !view->getCamera()) return;
  if (view->getClassId() == "rviz/TopDownOrtho") {
    auto* scale = view->subProp("Scale");
    if (fullCalibrationCloudVisible_) {
      scale->setValue(std::max(1e-6, scale->getValue().toDouble() * factor));
      manager_->queueRender();
      return;
    }
    const double minimum = std::min(renderPanel_->width(), renderPanel_->height()) / 10.0;
    if (minimum <= 0.0) return;
    const double current = std::max(minimum, scale->getValue().toDouble());
    scale->setValue(std::max(minimum, std::min(current * factor, minimum * 20.0)));
  } else {
    auto* distance = view->subProp("Distance");
    if (fullCalibrationCloudVisible_) {
      distance->setValue(std::max(1e-6, distance->getValue().toDouble() / factor));
      manager_->queueRender();
      return;
    }
    const double maximum = 5.0 / std::tan(view->getCamera()->getFOVy().valueRadians() / 2.0);
    distance->setValue(std::max(0.1, std::min(distance->getValue().toDouble() / factor, maximum)));
  }
  manager_->queueRender();
}

void RvizViewPanel::setVehicleModel(const VehicleModel& model, const QString& error) {
  const auto key = intrusionVehicleKey(model, error);
  bool changed = false;
  {
    std::lock_guard<std::mutex> lock(previewMutex_);
    changed = vehicleModelKey_ != key;
    if (changed) {
      std::lock_guard<std::mutex> sourceLock(intrusionMutex_);
      invalidateIntrusionStateLocked();
    }
    vehicleModelKey_ = key;
    vehicleModel_ = model;
    vehicleModelError_ = error;
  }
  if (changed) rebuildIntrusionCloudSubscriptions();
  publishVehicleReferences();
}

void RvizViewPanel::setVehicleReferenceVisible(bool enabled) {
  if (vehicleReferences_) vehicleReferences_->setEnabled(enabled);
  if (enabled) publishVehicleReferences();
}

void RvizViewPanel::publishVehicleReferences() {
  if (!vehicleReferencesPublisher_) return;
  visualization_msgs::MarkerArray markers;
  visualization_msgs::Marker clear;
  clear.header.frame_id = "base_link";
  clear.action = visualization_msgs::Marker::DELETEALL;
  markers.markers.push_back(clear);
  if (vehicleModelError_.isEmpty()) {
    const VehiclePoint front = bodyProfileAvailable_
        ? resolveProfileReference(bodyProfile_, vehicleModel_, VehicleReference::Front)
        : vehicleModel_.referencePoint(VehicleReference::Front);
    const VehiclePoint rear = bodyProfileAvailable_
        ? resolveProfileReference(bodyProfile_, vehicleModel_, VehicleReference::Rear)
        : vehicleModel_.referencePoint(VehicleReference::Rear);
    const VehiclePoint left = bodyProfileAvailable_
        ? resolveProfileReference(bodyProfile_, vehicleModel_, VehicleReference::Left)
        : vehicleModel_.referencePoint(VehicleReference::Left);
    const VehiclePoint right = bodyProfileAvailable_
        ? resolveProfileReference(bodyProfile_, vehicleModel_, VehicleReference::Right)
        : vehicleModel_.referencePoint(VehicleReference::Right);
    const std::pair<const char*, VehiclePoint> references[] = {
        {"前方基准点", front}, {"后方基准点", rear},
        {"左方基准点", left}, {"右方基准点", right}};
    int id = 0;
    for (const auto& item : references) {
      markers.markers.push_back(makeVehicleReferenceMarker(id++, item.second));
      markers.markers.push_back(makeVehicleReferenceLabel(item.first, id++, item.second));
    }
  }
  vehicleReferencesPublisher_.publish(markers);
}

void RvizViewPanel::setBodyZones(const Profile& profile) {
  const auto key = intrusionProfileKey(profile);
  bool changed = false;
  {
    std::lock_guard<std::mutex> lock(previewMutex_);
    changed = !bodyProfileAvailable_ || bodyProfileKey_ != key;
    if (changed) {
      std::lock_guard<std::mutex> sourceLock(intrusionMutex_);
      invalidateIntrusionStateLocked();
    }
    bodyProfileKey_ = key;
    bodyProfile_ = profile;
    bodyProfileAvailable_ = true;
  }
  if (changed) rebuildIntrusionCloudSubscriptions();
  publishBodyZones();
}

void RvizViewPanel::publishBodyZones() {
  if (!bodyZonesPublisher_) return;

  Profile profile;
  VehicleModel vehicle_model;
  QString vehicle_error;
  bool visible = false;
  {
    std::lock_guard<std::mutex> lock(previewMutex_);
    profile = bodyProfile_;
    vehicle_model = vehicleModel_;
    vehicle_error = vehicleModelError_;
    visible = safetyRegionsVisible_;
  }
  publishVehicleReferences();

  visualization_msgs::MarkerArray markers;
  visualization_msgs::Marker clear;
  clear.header.frame_id = "base_link";
  clear.action = visualization_msgs::Marker::DELETEALL;
  markers.markers.push_back(clear);

  if (!visible || !vehicle_error.isEmpty() ||
      profile.vehicleId.trimmed() != vehicle_model.vehicleId.trimmed()) {
    bodyZonesPublisher_.publish(markers);
    return;
  }

  if (profile.bodyEnabled) {
    int id = 0;
    const auto appendZone = [&markers, &id](const std::string& name,
                                             const ZoneConfig& zone,
                                             const VehiclePoint& reference) {
      if (!zone.enabled) return;
      for (const auto& box : zone.decelBoxes) {
        if (!box.enabled) continue;
        const std::string markerName = name + "/decel/" + box.key.toStdString();
        const BoxConfig absolute = resolveRelativeBox(box.box, reference);
        markers.markers.push_back(makeZoneMarker(markerName, id++, absolute,
                                                 1.0F, 0.75F, 0.05F));
        markers.markers.push_back(makeZoneOutline(markerName, id++, absolute,
                                                  1.0F, 0.75F, 0.05F));
      }
      for (const auto& box : zone.stopBoxes) {
        if (!box.enabled) continue;
        const std::string markerName = name + "/stop/" + box.key.toStdString();
        const BoxConfig absolute = resolveRelativeBox(box.box, reference);
        markers.markers.push_back(makeZoneMarker(markerName, id++, absolute,
                                                 0.93F, 0.22F, 0.20F));
        markers.markers.push_back(makeZoneOutline(markerName, id++, absolute,
                                                  0.93F, 0.22F, 0.20F));
      }
    };
    if (!profile.directionGroups.isEmpty()) {
      for (const auto& direction : profile.directionGroups) {
        if (!direction.enabled) continue;
        const VehicleReference kind = direction.direction == "front" ? VehicleReference::Front :
            direction.direction == "rear" ? VehicleReference::Rear :
            direction.direction == "left" ? VehicleReference::Left : VehicleReference::Right;
        const VehiclePoint reference = resolveProfileReference(profile, vehicle_model, kind);
        for (const auto& group : direction.groups)
          appendZone((direction.direction + "/" + group.id).toStdString(), group.zone, reference);
      }
    } else {
    appendZone("front", profile.front,
               resolveProfileReference(profile, vehicle_model, VehicleReference::Front));
    appendZone("left", profile.left,
               resolveProfileReference(profile, vehicle_model, VehicleReference::Left));
    appendZone("right", profile.right,
               resolveProfileReference(profile, vehicle_model, VehicleReference::Right));
    const VehiclePoint rear = resolveProfileReference(profile, vehicle_model,
                                                       VehicleReference::Rear);
    if (profile.rearLeftFork.enabled)
      appendZone("rear/rear_left_fork", profile.rearLeftFork, rear);
    if (profile.rearRightFork.enabled)
      appendZone("rear/rear_right_fork", profile.rearRightFork, rear);
    }
  }
  bodyZonesPublisher_.publish(markers);
}

void RvizViewPanel::setRouteProfile(const Profile& profile) {
  const auto key = intrusionProfileKey(profile);
  bool changed = false;
  {
    std::lock_guard<std::mutex> lock(previewMutex_);
    changed = !routeProfileAvailable_ || routeProfileKey_ != key;
    if (changed) {
      std::lock_guard<std::mutex> sourceLock(intrusionMutex_);
      invalidateIntrusionStateLocked();
      routeCacheValid_ = false;
    }
    routeProfileKey_ = key;
    routeProfile_ = profile;
    routeProfileAvailable_ = true;
  }
  if (changed) rebuildIntrusionCloudSubscriptions();
  publishRouteZones();
}

void RvizViewPanel::setRoutePreviewMode(bool enabled) {
  {
    std::lock_guard<std::mutex> lock(previewMutex_);
    routePreviewMode_ = enabled;
  }
  if (routeZones_) {
    routeZones_->subProp("Marker Topic")->setValue(
        enabled ? "/forklift_perception_console/route_zones"
                : "/forklift_perception/trajectory_avoidance_zones");
  }
  publishRouteZones();
}

void RvizViewPanel::routeCallback(
    const nav_msgs::Path::ConstPtr& message) {
  bool publish_now = true;
  {
    std::lock_guard<std::mutex> lock(previewMutex_);
    latestRoutePath_ = message;
    routeCacheValid_ = false;
    const auto now = std::chrono::steady_clock::now();
    if (lastRoutePublish_ != std::chrono::steady_clock::time_point{} &&
        now - lastRoutePublish_ < std::chrono::milliseconds(200)) {
      publish_now = false;
    } else {
      lastRoutePublish_ = now;
    }
  }
  std::vector<geometry_msgs::Point> points;
  std::string error;
  const bool valid = message && extractRoutePathPoints(*message, &points, &error);
  emit routeStatusChanged(
      valid
          ? QString("已接收 %1 个路径点")
                .arg(static_cast<qulonglong>(points.size()))
          : QStringLiteral("路径点不足"));
  if (publish_now) publishRouteZones();
}

void RvizViewPanel::publishRouteZones() {
  if (!routeZonesPublisher_) return;
  visualization_msgs::MarkerArray markers;
  Profile route_profile;
  VehicleModel vehicle_model;
  QString vehicle_error;
  nav_msgs::Path::ConstPtr route_path;
  bool preview_mode = false;
  bool route_visible = false;
  bool route_available = false;
  {
    std::lock_guard<std::mutex> lock(previewMutex_);
    route_profile = routeProfile_;
    vehicle_model = vehicleModel_;
    vehicle_error = vehicleModelError_;
    route_path = latestRoutePath_;
    preview_mode = routePreviewMode_;
    route_visible = routeRegionsVisible_;
    route_available = routeProfileAvailable_;
  }
  const bool canRender = route_visible && preview_mode && route_available &&
                         route_profile.routeEnabled && vehicle_error.isEmpty() &&
                         route_profile.vehicleId.trimmed() ==
                             vehicle_model.vehicleId.trimmed() && route_path;

  if (canRender) {
    std::string frame = route_path->header.frame_id;
    if (frame.empty()) frame = "map";

    tf::Stamped<tf::Point> originInBase(
        tf::Point(0.0, 0.0, 0.0),
        ros::Time(0), "base_link");
    tf::Stamped<tf::Point> originInRoute;
    try {
      transformListener_.transformPoint(frame, originInBase, originInRoute);
    } catch (const tf::TransformException& exception) {
      emit routeStatusChanged(
          QString("等待车辆到路线坐标变换: %1")
              .arg(QString::fromStdString(exception.what())));
      return;
    }

    std::vector<geometry_msgs::Point> pathPoints;
    std::string pathError;
    std::vector<RoutePoint> route;
    if (extractRoutePathPoints(*route_path, &pathPoints, &pathError)) {
      route.reserve(pathPoints.size());
      for (const auto& position : pathPoints) {
        RoutePoint point;
        point.x = position.x;
        point.y = position.y;
        point.z = position.z;
        if (!route.empty()) {
          point.distance = route.back().distance + std::hypot(
              point.x - route.back().x, point.y - route.back().y);
        }
        route.push_back(point);
      }
    }
    if (route.size() >= 2) {
      RouteProjection frontProjection = projectPointToRouteSegment(
          originInRoute.x(), originInRoute.y(), route[0], route[1]);
      for (std::size_t index = 2; index < route.size(); ++index) {
        const RouteProjection candidate = projectPointToRouteSegment(
            originInRoute.x(), originInRoute.y(), route[index - 1], route[index]);
        if (candidate.distanceSquared < frontProjection.distanceSquared) {
          frontProjection = candidate;
        }
      }
      const double routeOrigin = frontProjection.point.distance;
      markers.markers.push_back(makeRouteCenterline(frame, route));
      markers.markers.push_back(makeRouteArrow(frame, route));

      const auto appendRegion =
          [&markers, &route, &frame, routeOrigin, this](
          const char* name, const BoxConfig& box,
          float fillRed, float fillGreen, float fillBlue,
          float edgeRed, float edgeGreen, float edgeBlue,
          bool dashed, double regionStartOffset, int markerId) {
        const double routeLength = route.back().distance;
        // Route length is measured from the front-reference projection. The
        // longitudinal offset field is retained in YAML for compatibility,
        // but regions are laid out consecutively: stop first, then decel.
        const double requestedStart = routeOrigin + regionStartOffset;
        const double requestedEnd = requestedStart + box.length;
        const double start = std::max(0.0, requestedStart);
        const double end = std::min(routeLength, requestedEnd);
        if (end <= start) return;
        const std::vector<RouteSample> samples =
            sampleRouteInterval(route, start, end);
        if (samples.size() < 2) return;
        markers.markers.push_back(makeRouteBand(
            frame, std::string(name) + "_fill", markerId, samples, box,
            fillRed, fillGreen, fillBlue));
        markers.markers.push_back(makeRouteBoundary(
            frame, std::string(name) + "_edge", markerId + 1, samples, box,
            edgeRed, edgeGreen, edgeBlue, dashed));
        const RouteSample labelSample = samples[samples.size() / 2];
        markers.markers.push_back(makeRouteLabel(
            frame, std::string(name) + "_label", markerId + 2, labelSample,
            box.y, box.z + box.height / 2.0 + 0.25,
            std::string(name) == "route_stop" ? "停车区域" : "减速区域",
            edgeRed, edgeGreen, edgeBlue));
      };
      appendRegion("route_stop", route_profile.routeStop,
                   1.0F, 0.48F, 0.45F, 0.78F, 0.15F, 0.14F, false,
                   route_profile.startOffset, 1);
      appendRegion("route_decel", route_profile.routeDecel,
                   1.0F, 0.88F, 0.45F, 0.95F, 0.67F, 0.12F, true,
                   route_profile.startOffset + route_profile.routeStop.length, 4);
      const RouteSample originSample = makeRouteSample(route, routeOrigin);
      markers.markers.push_back(makeRouteLabel(
          frame, "route_origin_label", 7, originSample, 0.0,
          0.30, "d=0 / 车前基准点", 0.20F, 0.37F, 0.62F));
    }
  }

  std::set<std::pair<std::string, int>> currentKeys;
  for (const auto& marker : markers.markers) {
    if (marker.action == visualization_msgs::Marker::ADD) {
      currentKeys.insert(std::make_pair(marker.ns, marker.id));
    }
  }
  std::set<std::pair<std::string, int>> previous_keys;
  {
    std::lock_guard<std::mutex> lock(previewMutex_);
    previous_keys = routeMarkerKeys_;
  }
  for (const auto& oldKey : previous_keys) {
    if (currentKeys.count(oldKey) != 0) continue;
    visualization_msgs::Marker stale;
    stale.header.frame_id = "base_link";
    stale.ns = oldKey.first;
    stale.id = oldKey.second;
    stale.action = visualization_msgs::Marker::DELETE;
    markers.markers.push_back(stale);
  }
  routeZonesPublisher_.publish(markers);
  {
    std::lock_guard<std::mutex> lock(previewMutex_);
    routeMarkerKeys_.swap(currentKeys);
  }
}

}  // namespace forklift_perception_console
