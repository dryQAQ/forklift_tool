#pragma once

#include <forklift_perception_business/Forklift3DProtectionConfigSnapshot.h>

#include <cmath>
#include <set>
#include <string>
#include <vector>

namespace forklift_perception_business {
namespace protection_validation {

inline std::vector<std::string> rearForkWarnings(
    const Forklift3DProtectionConfigSnapshot& snapshot) {
  std::vector<std::string> warnings;
  for (const auto& direction : snapshot.directions) {
    if (direction.direction != "rear" || !direction.enabled) continue;
    const RegionGroupConfig* left = nullptr;
    const RegionGroupConfig* right = nullptr;
    bool has_legacy = false;
    for (const auto& group : direction.groups) {
      if (group.group_id == "rear_left_fork") left = &group;
      if (group.group_id == "rear_right_fork") right = &group;
      if (group.group_id == "default") has_legacy = true;
    }
    if (!left || !right) {
      if (has_legacy && !left && !right) {
        warnings.push_back(
            "rear/default has no fork identity; migrate to rear_left_fork and rear_right_fork");
      } else {
        warnings.push_back(
            "rear fork groups are incomplete; expected rear_left_fork and rear_right_fork");
      }
    }
    if (left && right && left->enabled && right->enabled &&
        left->cloud_source == right->cloud_source) {
      warnings.push_back("rear fork groups share cloud_source " + left->cloud_source +
                         "; input isolation is unavailable");
    }
    if (left && left->enabled && left->cloud_source == "fused")
      warnings.push_back("rear_left_fork uses fused cloud; sensor isolation is unavailable");
    if (right && right->enabled && right->cloud_source == "fused")
      warnings.push_back("rear_right_fork uses fused cloud; sensor isolation is unavailable");
  }
  return warnings;
}

inline bool validBox(const SafetyBox& box, std::set<std::string>* ids) {
  return !box.id.empty() && ids && ids->insert(box.id).second &&
      std::isfinite(box.center_x) && std::isfinite(box.center_y) &&
      std::isfinite(box.center_z) && std::isfinite(box.length) &&
      std::isfinite(box.width) && std::isfinite(box.height) &&
      box.length > 0.0 && box.width > 0.0 && box.height > 0.0;
}

inline bool touching(const std::string& direction, const SafetyBox& stop,
                     const SafetyBox& decel) {
  const auto close = [](double left, double right) {
    return std::fabs(left - right) <= 1e-6;
  };
  if (!close(stop.center_z, decel.center_z) ||
      !close(stop.height, decel.height)) return false;
  if (direction == "front" || direction == "rear") {
    if (!close(stop.center_y, decel.center_y) ||
        !close(stop.width, decel.width)) return false;
    return direction == "front"
        ? close(stop.center_x + stop.length / 2.0,
                decel.center_x - decel.length / 2.0)
        : close(stop.center_x - stop.length / 2.0,
                decel.center_x + decel.length / 2.0);
  }
  if (direction == "left" || direction == "right") {
    if (!close(stop.center_x, decel.center_x) ||
        !close(stop.length, decel.length)) return false;
    return direction == "left"
        ? close(stop.center_y + stop.width / 2.0,
                decel.center_y - decel.width / 2.0)
        : close(stop.center_y - stop.width / 2.0,
                decel.center_y + decel.width / 2.0);
  }
  return false;
}

inline bool validReferencePoint(const DirectionConfig& direction,
                                std::string* error) {
  const std::string mode = direction.reference_point_mode.empty()
      ? "vehicle_model" : direction.reference_point_mode;
  if (mode != "vehicle_model" && mode != "custom") {
    if (error) *error = "directions." + direction.direction +
        ".reference_point.mode: REFERENCE_POINT_MODE_INVALID";
    return false;
  }
  if (mode == "custom" &&
      (!std::isfinite(direction.reference_point_x) ||
       !std::isfinite(direction.reference_point_y) ||
       !std::isfinite(direction.reference_point_z))) {
    if (error) *error = "directions." + direction.direction +
        ".reference_point: REFERENCE_POINT_INVALID";
    return false;
  }
  return true;
}

inline std::vector<std::string> geometryWarnings(
    const Forklift3DProtectionConfigSnapshot& snapshot) {
  std::vector<std::string> warnings;
  for (const auto& direction : snapshot.directions) {
    for (const auto& group : direction.groups) {
      if (!direction.enabled || !group.enabled) continue;
      std::size_t stops = 0, decels = 0;
      for (const auto& box : group.stop_boxes) if (box.enabled) ++stops;
      for (const auto& box : group.decel_boxes) if (box.enabled) ++decels;
      if (!stops || !decels) continue;
      for (const auto& stop : group.stop_boxes) {
        if (!stop.enabled) continue;
        bool matched = false;
        for (const auto& decel : group.decel_boxes)
          matched = matched || (decel.enabled && touching(direction.direction, stop, decel));
        if (!matched) warnings.push_back("directions." + direction.direction + ".groups." + group.group_id + ".stop_boxes." + stop.id + ": BOX_GEOMETRY_INVALID");
      }
      for (const auto& decel : group.decel_boxes) {
        if (!decel.enabled) continue;
        bool matched = false;
        for (const auto& stop : group.stop_boxes)
          matched = matched || (stop.enabled && touching(direction.direction, stop, decel));
        if (!matched) warnings.push_back("directions." + direction.direction + ".groups." + group.group_id + ".decel_boxes." + decel.id + ": BOX_GEOMETRY_INVALID");
      }
    }
  }
  return warnings;
}

inline bool validate(const Forklift3DProtectionConfigSnapshot& snapshot,
                     std::string* error) {
  if (!error) return false;
  for (const auto& direction : snapshot.directions) {
    if (direction.enabled && !validReferencePoint(direction, error))
      return false;
  }
  if (snapshot.directions != snapshot.body_3d.directions) {
    *error = "body_3d.directions: DIRECTION_COPY_MISMATCH";
    return false;
  }
  const std::set<std::string> expected{"front", "rear", "left", "right"};
  const std::set<std::string> sources{"fused", "main", "top", "left",
                                       "right", "bleft", "bright"};
  std::set<std::string> seen_directions;
  for (const auto& direction : snapshot.directions) {
    if (!expected.count(direction.direction) ||
        !seen_directions.insert(direction.direction).second) {
      *error = "directions: DIRECTION_INVALID";
      return false;
    }
    if (direction.enabled && direction.groups.empty()) {
      *error = "directions." + direction.direction + ".groups: GROUPS_MISSING";
      return false;
    }
    std::set<std::string> group_ids;
    bool has_rear_fork_group = false;
    bool has_rear_left_fork = false;
    bool has_rear_right_fork = false;
    for (const auto& group : direction.groups) {
      const std::string path = "directions." + direction.direction +
          ".groups." + group.group_id;
      if (group.group_id.empty() || group.group_id.find('/') != std::string::npos ||
          !group_ids.insert(group.group_id).second) {
        *error = path + ": GROUP_INVALID";
        return false;
      }
      if (direction.direction == "rear") {
        has_rear_fork_group = has_rear_fork_group ||
            group.group_id == "rear_left_fork" || group.group_id == "rear_right_fork";
        has_rear_left_fork = has_rear_left_fork || group.group_id == "rear_left_fork";
        has_rear_right_fork = has_rear_right_fork || group.group_id == "rear_right_fork";
      }
      if (!direction.enabled) continue;
      if (!group.enabled) continue;
      if (!sources.count(group.cloud_source)) {
        *error = path + ".cloud_source: SOURCE_INVALID";
        return false;
      }
      std::set<std::string> box_ids;
      std::size_t active_stop = 0, active_decel = 0;
      for (const auto& box : group.stop_boxes) {
        if (!validBox(box, &box_ids)) {
          *error = path + ".stop_boxes." + box.id + ": BOX_INVALID";
          return false;
        }
        if (box.enabled) ++active_stop;
      }
      for (const auto& box : group.decel_boxes) {
        if (!validBox(box, &box_ids)) {
          *error = path + ".decel_boxes." + box.id + ": BOX_INVALID";
          return false;
        }
        if (box.enabled) ++active_decel;
      }
      // Empty or single-category groups are valid. / 空组和单类框组均合法。
      if (!active_stop || !active_decel) continue;
      // Geometry adjacency is an operator warning, not a contract blocker.
      // 框不对齐或不紧贴只作为警告，尺寸、来源和结构仍在上方严格校验。
    }
    if (direction.direction == "rear" && direction.enabled && has_rear_fork_group &&
        (!has_rear_left_fork || !has_rear_right_fork)) {
      *error = "directions.rear.groups: REAR_FORK_GROUPS_MISSING";
      return false;
    }
  }
  if (seen_directions != expected) {
    *error = "directions: DIRECTION_INVALID";
    return false;
  }
  error->clear();
  return true;
}

}  // namespace protection_validation
}  // namespace forklift_perception_business
