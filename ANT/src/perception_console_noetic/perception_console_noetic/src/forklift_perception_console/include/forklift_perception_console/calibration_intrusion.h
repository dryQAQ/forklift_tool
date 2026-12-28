#pragma once

#include "forklift_perception_console/intrusion_pointcloud.h"

#include <set>
#include <string>
#include <vector>

namespace forklift_perception_console {

// 一个订阅可对应多个传感器名；点云已在 base_link，禁止再次变换。
// One subscription may have sensor aliases; calibrated geometry is already in base_link.
struct CalibrationIntrusionFrame {
  std::set<std::string> sensor_ids;
  sensor_msgs::PointCloud2::ConstPtr cloud;
  bool body_fresh{false};
  bool route_fresh{false};
};

// 输入区域，返回是否仍有启用框；订阅规划和几何筛选共用此判断。
// Return whether a zone has any enabled box, shared by subscription planning and filtering.
inline bool calibrationIntrusionZoneHasEnabledBoxes(const ZoneConfig& zone) {
  for (const auto* list : {&zone.stopBoxes, &zone.decelBoxes})
    for (const auto& box : *list)
      if (box.enabled) return true;
  return false;
}

// 遍历有效车体区域，回调接收区域及参考方向；空来源不隐式回退为 fused。
// Visit active body zones with their reference direction; empty source lists select nothing.
template <typename Visitor>
inline void visitCalibrationIntrusionZones(const Profile& profile, Visitor visitor) {
  if (!profile.bodyEnabled) return;
  if (!profile.directionGroups.isEmpty()) {
    for (const auto& direction : profile.directionGroups) {
      if (!direction.enabled) continue;
      VehicleReference reference;
      if (direction.direction == QStringLiteral("front")) reference = VehicleReference::Front;
      else if (direction.direction == QStringLiteral("rear")) reference = VehicleReference::Rear;
      else if (direction.direction == QStringLiteral("left")) reference = VehicleReference::Left;
      else if (direction.direction == QStringLiteral("right")) reference = VehicleReference::Right;
      else continue;
      for (const auto& group : direction.groups)
        if (group.zone.enabled && calibrationIntrusionZoneHasEnabledBoxes(group.zone))
          visitor(group.zone, reference);
    }
    return;
  }
  const ZoneConfig* zones[] = {&profile.front, &profile.rearLeftFork,
      &profile.rearRightFork, &profile.left, &profile.right};
  const VehicleReference references[] = {VehicleReference::Front, VehicleReference::Rear,
      VehicleReference::Rear, VehicleReference::Left, VehicleReference::Right};
  for (std::size_t index = 0; index < 5U; ++index) {
    if ((index == 1U || index == 2U) && !profile.rearEnabled) continue;
    if (zones[index]->enabled && calibrationIntrusionZoneHasEnabledBoxes(*zones[index]))
      visitor(*zones[index], references[index]);
  }
}

// 遍历有效车体区域，按车辆几何和草稿偏移解析参考点后回调。
// Visit body zones with reference points resolved from vehicle geometry and profile offsets.
template <typename Visitor>
inline void visitCalibrationIntrusionZones(
    const Profile& profile, const VehicleModel& model, Visitor visitor) {
  visitCalibrationIntrusionZones(profile,
      [&profile, &model, &visitor](const ZoneConfig& zone, VehicleReference reference) {
        visitor(zone, resolveProfileReference(profile, model, reference));
      });
}

// 输入区域来源、消息别名和运行融合成员；返回两者是否存在交集。
// Match configured zone sources against message aliases, expanding fused to live fusion members.
inline bool calibrationIntrusionSourceMatches(
    const QStringList& sources, const std::set<std::string>& sensor_ids,
    const std::set<std::string>& fusion_members) {
  for (const auto& source : sources) {
    const std::string name = source.toStdString();
    if (name == "fused") {
      for (const auto& sensor : sensor_ids)
        if (fusion_members.count(sensor) != 0U) return true;
    } else if (sensor_ids.count(name) != 0U) {
      return true;
    }
  }
  return false;
}

// 从多路标定云按来源及区域筛选，再统一采样；坏成员独立剔除。
// Filter calibrated sources by matching region, then sample globally; invalid sources are isolated.
// 输入新鲜度由接收线程按各策略超时给出；输出总是合法 base_link 云，失败也清屏。
// Freshness is supplied by the wrapper; output is a legal base_link cloud even on failure.
inline bool filterCalibrationIntrusionPointCloud(
    const std::vector<CalibrationIntrusionFrame>& frames,
    const std::set<std::string>& fusion_members,
    const Profile& body_profile, const Profile& route_profile,
    const VehicleModel& vehicle_model,
    const std::vector<IntrusionRoutePoint>& route, double route_origin,
    sensor_msgs::PointCloud2* output, std::string* error,
    std::size_t max_points = 0U, double leaf_size = 0.10) {
  if (!output || !error) return false;
  pcl::PointCloud<pcl::PointXYZ> empty;
  pcl::toROSMsg(empty, *output);
  output->header.frame_id = "base_link";
  output->header.stamp = ros::Time(0);
  output->height = 1U;
  error->clear();
  try {
    struct SourcedBox {
      BoxConfig geometry;
      QStringList sources;
    };
    std::vector<SourcedBox> boxes;
    visitCalibrationIntrusionZones(body_profile, vehicle_model,
        [&boxes](const ZoneConfig& zone, const VehiclePoint& reference) {
          for (const auto* list : {&zone.stopBoxes, &zone.decelBoxes}) {
            for (const auto& item : *list) {
              if (!item.enabled) continue;
              BoxConfig box = item.box;
              box.x += reference.x;
              box.y += reference.y;
              box.z += reference.z;
              boxes.push_back(SourcedBox{box, zone.cloudSources});
            }
          }
        });
    std::vector<bool> represented(boxes.size() + 2U, false);
    std::set<std::size_t> representatives;
    pcl::PointCloud<pcl::PointXYZ> filtered;
    const QStringList fused_source{QStringLiteral("fused")};
    for (const auto& frame : frames) {
      if (!frame.cloud || frame.cloud->header.frame_id != "base_link") continue;
      std::vector<std::size_t> selected_boxes;
      if (frame.body_fresh) {
        for (std::size_t index = 0; index < boxes.size(); ++index)
          if (calibrationIntrusionSourceMatches(boxes[index].sources, frame.sensor_ids,
                                                fusion_members))
            selected_boxes.push_back(index);
      }
      const bool use_route = frame.route_fresh && route_profile.routeEnabled &&
          route.size() >= 2U && calibrationIntrusionSourceMatches(
              fused_source, frame.sensor_ids, fusion_members);
      if (selected_boxes.empty() && !use_route) continue;
      pcl::PointCloud<pcl::PointXYZ> source;
      std::string source_error;
      if (!decodePointCloudForDisplay(*frame.cloud, &source, &source_error)) continue;
      if (frame.cloud->header.stamp > output->header.stamp)
        output->header.stamp = frame.cloud->header.stamp;
      for (const auto& point : source) {
        // 保留近车显示边界；只移除无效点，不重复地面、车体或滤波范围裁剪。
        // Keep the near-vehicle preview bounds, without replaying upstream safety filters.
        if (!finitePoint(point) || std::fabs(point.x) > 5.0 || std::fabs(point.y) > 5.0)
          continue;
        bool hit = false;
        const auto record = [&](std::size_t region, bool inside) {
          if (!inside) return;
          hit = true;
          if (!represented[region]) {
            representatives.insert(filtered.size());
            represented[region] = true;
          }
        };
        for (const auto index : selected_boxes)
          record(index, pointInsideBox(point, boxes[index].geometry));
        if (use_route) {
          record(boxes.size(), pointInsideRouteBox(point, route, route_origin,
              route_profile.routeStop, route_profile.startOffset));
          record(boxes.size() + 1U, pointInsideRouteBox(point, route, route_origin,
              route_profile.routeDecel,
              route_profile.startOffset + route_profile.routeStop.length));
        }
        // 同一源点命中多个框仍仅输出一次。 / Append a source point once despite overlapping boxes.
        if (hit) filtered.push_back(point);
      }
    }
    pcl::PointCloud<pcl::PointXYZ> sampled;
    // 先为每个全局框选真实代表点，再共享体素和总预算；代表点优先于预算。
    // Protect one real point per global region before shared voxel and budget selection.
    if (!samplePointCloudForDisplay(filtered, leaf_size, max_points,
                                    representatives, &sampled, error)) return false;
    const std_msgs::Header header = output->header;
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

}  // namespace forklift_perception_console
