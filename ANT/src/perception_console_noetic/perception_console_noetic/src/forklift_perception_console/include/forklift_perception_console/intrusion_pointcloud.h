#pragma once

#include "forklift_perception_console/profile_model.h"
#include "forklift_perception_console/vehicle_model.h"
#include "forklift_perception_console/display_pointcloud.h"

#include <geometry_msgs/Point.h>
#include <sensor_msgs/PointCloud2.h>
#include <std_msgs/Header.h>

#include <cmath>
#include <algorithm>
#include <cstddef>
#include <limits>
#include <string>
#include <vector>
#include <set>

#include <pcl/point_cloud.h>
#include <pcl/point_types.h>
#include <pcl_conversions/pcl_conversions.h>

namespace forklift_perception_console {

struct IntrusionRoutePoint {
  double x{0.0};
  double y{0.0};
  double z{0.0};
  double distance{0.0};
};

inline bool finitePoint(const pcl::PointXYZ& point) {
  return std::isfinite(point.x) && std::isfinite(point.y) &&
      std::isfinite(point.z);
}

inline bool pointInsideBox(const pcl::PointXYZ& point, const BoxConfig& box) {
  return point.x >= box.x - box.length / 2.0 &&
      point.x <= box.x + box.length / 2.0 &&
      point.y >= box.y - box.width / 2.0 &&
      point.y <= box.y + box.width / 2.0 &&
      point.z >= box.z - box.height / 2.0 &&
      point.z <= box.z + box.height / 2.0;
}

inline double pointToSegmentProjectionDistance(
    double x, double y, const IntrusionRoutePoint& from,
    const IntrusionRoutePoint& to) {
  const double dx = to.x - from.x;
  const double dy = to.y - from.y;
  const double length_squared = dx * dx + dy * dy;
  if (length_squared <= 1.0e-12) return from.distance;
  double ratio = ((x - from.x) * dx + (y - from.y) * dy) / length_squared;
  ratio = std::max(0.0, std::min(1.0, ratio));
  return from.distance + ratio * (to.distance - from.distance);
}

inline bool pointInsideRouteBox(
    const pcl::PointXYZ& point, const std::vector<IntrusionRoutePoint>& route,
    double route_origin, const BoxConfig& box, double start_offset) {
  if (route.size() < 2U || box.length <= 0.0 || box.width <= 0.0 ||
      box.height <= 0.0) {
    return false;
  }
  const double lower_z = box.z - box.height / 2.0;
  const double upper_z = box.z + box.height / 2.0;
  if (point.z < lower_z || point.z > upper_z) return false;

  for (std::size_t index = 1; index < route.size(); ++index) {
    const auto& from = route[index - 1];
    const auto& to = route[index];
    const double dx = to.x - from.x;
    const double dy = to.y - from.y;
    const double length_squared = dx * dx + dy * dy;
    if (length_squared <= 1.0e-12) continue;
    double ratio = ((point.x - from.x) * dx + (point.y - from.y) * dy) /
        length_squared;
    // 不截断投影：端点之外不是区域。 / Reject projections outside the clipped segment.
    const double start = route_origin + start_offset;
    const double end = start + box.length;
    const double span = to.distance - from.distance;
    if (span <= 1.0e-12) continue;
    const double lower = std::max(0.0, (start - from.distance) / span);
    const double upper = std::min(1.0, (end - from.distance) / span);
    if (lower > upper || ratio < lower || ratio > upper) continue;
    const double projected_x = from.x + ratio * dx;
    const double projected_y = from.y + ratio * dy;
    const double error_x = point.x - projected_x;
    const double error_y = point.y - projected_y;
    const double segment_length = std::sqrt(length_squared);
    const double lateral = (-dy * error_x + dx * error_y) / segment_length;
    const double longitudinal = from.distance +
        ratio * (to.distance - from.distance);
    if (longitudinal >= start && longitudinal <= end &&
        std::fabs(lateral - box.y) <= box.width / 2.0) {
      return true;
    }
  }
  return false;
}

// 所有启用组共享完整显示遍历。 / Traverse every enabled group for preview classification.
template <typename Visitor>
inline void visitSafetyZones(const Profile& profile, const VehicleModel& model, Visitor visitor) {
  if (!profile.directionGroups.isEmpty()) {
    for (const auto& direction : profile.directionGroups) {
      if (!direction.enabled) continue;
      const VehicleReference kind = direction.direction == "front" ? VehicleReference::Front :
          direction.direction == "rear" ? VehicleReference::Rear :
          direction.direction == "left" ? VehicleReference::Left : VehicleReference::Right;
      for (const auto& group : direction.groups)
        if (group.zone.enabled) visitor(group.zone, resolveProfileReference(profile, model, kind));
    }
    return;
  }
  const ZoneConfig* zones[] = {&profile.front, &profile.rearLeftFork, &profile.rearRightFork, &profile.left, &profile.right};
  const VehicleReference kinds[] = {VehicleReference::Front, VehicleReference::Rear, VehicleReference::Rear, VehicleReference::Left, VehicleReference::Right};
  for (std::size_t index = 0; index < 5U; ++index)
    if (zones[index]->enabled) visitor(*zones[index], resolveProfileReference(profile, model, kinds[index]));
}

inline bool pointInsideSafetyProfile(
    const pcl::PointXYZ& point, const Profile& profile,
    const VehicleModel& vehicle_model) {
  if (!profile.bodyEnabled) return false;
  bool hit = false;
  visitSafetyZones(profile, vehicle_model, [&point, &hit](const ZoneConfig& zone, const VehiclePoint& reference) {
    for (const auto* list : {&zone.stopBoxes, &zone.decelBoxes}) for (const auto& item : *list) {
      if (!item.enabled) continue;
      BoxConfig absolute = item.box;
      absolute.x += reference.x; absolute.y += reference.y; absolute.z += reference.z;
      hit = hit || pointInsideBox(point, absolute);
    }
  });
  return hit;
}

inline bool pointInsideConfiguredRegions(
    const pcl::PointXYZ& point, const Profile& profile,
    const VehicleModel& vehicle_model,
    const std::vector<IntrusionRoutePoint>& route, double route_origin) {
  if (pointInsideSafetyProfile(point, profile, vehicle_model)) return true;
  if (!profile.routeEnabled) return false;
  return pointInsideRouteBox(point, route, route_origin, profile.routeStop,
                             profile.startOffset) ||
      pointInsideRouteBox(
          point, route, route_origin, profile.routeDecel,
          profile.startOffset + profile.routeStop.length);
}

inline bool filterIntrusionPointCloud(
    const pcl::PointCloud<pcl::PointXYZ>& source,
    const std_msgs::Header& header, const Profile& profile,
    const VehicleModel& vehicle_model,
    const std::vector<IntrusionRoutePoint>& route, double route_origin,
    sensor_msgs::PointCloud2* output, std::string* error,
    std::size_t max_points = 0U, double leaf_size = 0.10) {
  if (!output || !error) return false;
  if (header.frame_id != "base_link") {
    *error = "DISPLAY_POINTCLOUD_FRAME_INVALID";
    return false;
  }

  try {
    // 原始点先判定区域；每框保留一个真实代表点。 / Classify originals before display sampling.
    std::vector<BoxConfig> boxes;
    if (profile.bodyEnabled) {
      visitSafetyZones(profile, vehicle_model, [&boxes](const ZoneConfig& zone, const VehiclePoint& reference) {
        for (const auto* list : {&zone.stopBoxes, &zone.decelBoxes}) for (const auto& item : *list) {
          if (!item.enabled) continue;
          BoxConfig box = item.box;
          box.x += reference.x; box.y += reference.y; box.z += reference.z;
          boxes.push_back(box);
        }
      });
    }
    std::vector<bool> represented(boxes.size() + 2U, false);
    std::set<std::size_t> representatives;
    pcl::PointCloud<pcl::PointXYZ> filtered;
    for (const auto& point : source) {
      if (!finitePoint(point) || std::fabs(point.x) > 5.0 || std::fabs(point.y) > 5.0) continue;
      bool hit = false;
      const auto record = [&](std::size_t region, bool inside) {
        if (!inside) return;
        hit = true;
        if (!represented[region]) {
          representatives.insert(filtered.size());
          represented[region] = true;
        }
      };
      for (std::size_t i = 0; i < boxes.size(); ++i) record(i, pointInsideBox(point, boxes[i]));
      if (profile.routeEnabled) {
        record(boxes.size(), pointInsideRouteBox(point, route, route_origin,
            profile.routeStop, profile.startOffset));
        record(boxes.size() + 1U, pointInsideRouteBox(point, route, route_origin,
            profile.routeDecel, profile.startOffset + profile.routeStop.length));
      }
      if (hit) filtered.push_back(point);
    }
    // 区域命中先于体素处理；代表点不会因同体素另一框或预算丢失。
    // Classify first; preserve every hit region despite shared voxels or point budgets.
    pcl::PointCloud<pcl::PointXYZ> sampled;
    if (!samplePointCloudForDisplay(filtered, leaf_size, max_points,
                                    representatives, &sampled, error)) return false;
    pcl::toROSMsg(sampled, *output);
    output->header = header;
    output->height = 1U;
    error->clear();
    return true;
  } catch (const std::exception& exception) {
    *error = exception.what();
    return false;
  }
}

inline bool filterIntrusionPointCloud(
    const sensor_msgs::PointCloud2& input, const Profile& profile,
    const VehicleModel& vehicle_model,
    const std::vector<IntrusionRoutePoint>& route, double route_origin,
    sensor_msgs::PointCloud2* output, std::string* error,
    std::size_t max_points = 0U, double leaf_size = 0.10) {
  if (!output || !error) return false;
  if (input.header.frame_id != "base_link") {
    *error = "DISPLAY_POINTCLOUD_FRAME_INVALID";
    return false;
  }
  try {
    pcl::PointCloud<pcl::PointXYZ> source;
    if (!decodePointCloudForDisplay(input, &source, error)) return false;
    return filterIntrusionPointCloud(source, input.header, profile,
                                     vehicle_model, route, route_origin,
                                     output, error, max_points, leaf_size);
  } catch (const std::exception& exception) {
    *error = exception.what();
    return false;
  }
}

}  // namespace forklift_perception_console
