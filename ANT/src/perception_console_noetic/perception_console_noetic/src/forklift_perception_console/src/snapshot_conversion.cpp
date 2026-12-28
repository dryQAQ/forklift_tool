#include "forklift_perception_console/snapshot_conversion.h"

#include <QStringList>

#include <algorithm>

namespace forklift_perception_console {
namespace {

const QStringList& sourceOrder() {
  static const QStringList sources{QStringLiteral("fused"), QStringLiteral("main"),
                                   QStringLiteral("top"), QStringLiteral("left"),
                                   QStringLiteral("right"), QStringLiteral("bleft"),
                                   QStringLiteral("bright")};
  return sources;
}

VehiclePoint directionReference(const VehicleModel& model, const QString& direction) {
  if (direction == "front") return model.referencePoint(VehicleReference::Front);
  if (direction == "rear") return model.referencePoint(VehicleReference::Rear);
  if (direction == "left") return model.referencePoint(VehicleReference::Left);
  return model.referencePoint(VehicleReference::Right);
}

VehiclePoint resolvedReference(const forklift_perception_business::DirectionConfig& direction,
                               const VehicleModel& model) {
  // Snapshot custom points may have been authored for a different vehicle.
  // Import always uses the current vehicle geometry; absolute safety-box
  // centers are preserved by converting them relative to this point.
  return directionReference(model, QString::fromStdString(direction.direction));
}

ZoneConfig* zoneForName(Profile* profile, const QString& direction) {
  if (!profile) return nullptr;
  if (direction == "front") return &profile->front;
  if (direction == "left") return &profile->left;
  if (direction == "right") return &profile->right;
  return nullptr;
}

const ZoneConfig* zoneForName(const Profile* profile, const QString& direction) {
  return zoneForName(const_cast<Profile*>(profile), direction);
}

forklift_perception_business::DirectionConfig* directionForName(
    forklift_perception_business::Forklift3DProtectionConfigSnapshot* snapshot,
    const QString& direction) {
  if (!snapshot) return nullptr;
  for (auto& item : snapshot->directions) {
    if (item.direction == direction.toStdString()) return &item;
  }
  return nullptr;
}

NamedBox relativeBox(const forklift_perception_business::SafetyBox& source,
                     const VehiclePoint& reference, const QString& key) {
  NamedBox result;
  result.key = key;
  result.enabled = source.enabled;
  result.box.length = source.length;
  result.box.width = source.width;
  result.box.height = source.height;
  result.box.x = source.center_x - reference.x;
  result.box.y = source.center_y - reference.y;
  result.box.z = source.center_z - reference.z;
  result.box.recommendedSpeedKmh = source.recommended_speed_kmh;
  result.sourceId = QString::fromStdString(source.id);
  return result;
}

forklift_perception_business::SafetyBox absoluteBox(
    const NamedBox& source, const VehiclePoint& reference, const QString& direction) {
  forklift_perception_business::SafetyBox result;
  result.id = source.sourceId.isEmpty() ? (direction + "_" + source.key).toStdString()
                                        : source.sourceId.toStdString();
  result.enabled = source.enabled;
  result.center_x = source.box.x + reference.x;
  result.center_y = source.box.y + reference.y;
  result.center_z = source.box.z + reference.z;
  result.length = source.box.length;
  result.width = source.box.width;
  result.height = source.box.height;
  result.recommended_speed_kmh = source.box.recommendedSpeedKmh;
  return result;
}

QString normalizedKey(const std::string& id, const QString& direction,
                      const QString& category, std::size_t index) {
  QString key = QString::fromStdString(id);
  const QString prefix = direction + "_";
  if (key.startsWith(prefix)) key = key.mid(prefix.size());
  if (!key.startsWith(category)) {
    key = index == 0 ? category : QStringLiteral("%1%2").arg(category).arg(index + 1);
  }
  return key;
}

bool sameBox(const forklift_perception_business::SafetyBox& left,
             const forklift_perception_business::SafetyBox& right) {
  return left.id == right.id && left.enabled == right.enabled &&
      left.center_x == right.center_x && left.center_y == right.center_y &&
      left.center_z == right.center_z && left.length == right.length &&
      left.width == right.width && left.height == right.height &&
      left.recommended_speed_kmh == right.recommended_speed_kmh;
}

bool sameBoxes(const std::vector<forklift_perception_business::SafetyBox>& left,
               const std::vector<forklift_perception_business::SafetyBox>& right) {
  if (left.size() != right.size()) return false;
  for (std::size_t index = 0; index < left.size(); ++index) {
    if (!sameBox(left[index], right[index])) return false;
  }
  return true;
}

bool sameGeometry(const forklift_perception_business::RegionGroupConfig& left,
                  const forklift_perception_business::RegionGroupConfig& right) {
  return sameBoxes(left.decel_boxes, right.decel_boxes) &&
      sameBoxes(left.stop_boxes, right.stop_boxes);
}

void loadGroupIntoZone(const forklift_perception_business::RegionGroupConfig& group,
                       const QString& direction, const VehiclePoint& reference,
                       ZoneConfig* zone) {
  if (!zone) return;
  zone->enabled = group.enabled;
  zone->cloudSources.clear();
  if (!group.cloud_source.empty())
    zone->cloudSources.append(QString::fromStdString(group.cloud_source));
  zone->decelBoxes.clear();
  zone->stopBoxes.clear();
  for (std::size_t index = 0; index < group.decel_boxes.size(); ++index) {
    const auto& box = group.decel_boxes[index];
    zone->decelBoxes.push_back(relativeBox(
        box, reference, normalizedKey(box.id, direction, "decel", index)));
  }
  for (std::size_t index = 0; index < group.stop_boxes.size(); ++index) {
    const auto& box = group.stop_boxes[index];
    zone->stopBoxes.push_back(relativeBox(
        box, reference, normalizedKey(box.id, direction, "stop", index)));
  }
}

forklift_perception_business::RegionGroupConfig groupFromZone(
    const ZoneConfig& zone, const VehiclePoint& reference,
    const QString& direction, const QString& group_id) {
  forklift_perception_business::RegionGroupConfig group;
  group.group_id = group_id.toStdString();
  group.enabled = zone.enabled;
  group.cloud_source = zone.cloudSources.isEmpty()
      ? "fused" : zone.cloudSources.front().toStdString();
  for (const auto& box : zone.decelBoxes)
    group.decel_boxes.push_back(absoluteBox(box, reference, direction));
  for (const auto& box : zone.stopBoxes)
    group.stop_boxes.push_back(absoluteBox(box, reference, direction));
  return group;
}

}  // namespace

Profile protectionProfileFromSnapshot(
    const forklift_perception_business::Forklift3DProtectionConfigSnapshot& snapshot,
    const VehicleModel& vehicle_model, QString* compatibility_warning) {
  if (compatibility_warning) compatibility_warning->clear();
  Profile result;
  result.profileId = QString::fromStdString(snapshot.identity.profile_id);
  result.name = result.profileId;
  result.version = static_cast<int>(snapshot.identity.profile_version);
  result.vehicleId = vehicle_model.vehicleId;
  result.bodyEnabled = snapshot.body_3d.enabled;
  result.geometryMode = QStringLiteral("adjacent");
  result.routeEnabled = false;
  result.frontReferenceOffset = {};
  result.rearReferenceOffset = {};
  result.leftReferenceOffset = {};
  result.rightReferenceOffset = {};

  // 每个区域组保留独立几何、来源和开关。 / Preserve every group's geometry, source and enable state.
  for (const auto& direction : snapshot.directions) {
    DirectionGroups actual;
    actual.direction = QString::fromStdString(direction.direction);
    actual.enabled = direction.enabled;
    const VehiclePoint reference = resolvedReference(direction, vehicle_model);
    for (const auto& group : direction.groups) {
      RegionGroup item;
      item.id = QString::fromStdString(group.group_id);
      loadGroupIntoZone(group, actual.direction, reference, &item.zone);
      item.zone.referencePoint = {reference.x, reference.y, reference.z};
      actual.groups.append(item);
    }
    result.directionGroups.append(actual);
  }
  QStringList migrationWarnings;
  QStringList heterogeneous;
  for (const auto& direction : snapshot.directions) {
    const QString name = QString::fromStdString(direction.direction);
    if (name == QStringLiteral("rear")) {
      const VehiclePoint reference = resolvedReference(direction, vehicle_model);
      result.rearLeftFork.referencePoint =
          ReferencePointConfig{reference.x, reference.y, reference.z};
      result.rearRightFork.referencePoint =
          ReferencePointConfig{reference.x, reference.y, reference.z};
      const auto findGroup = [&direction](const std::string& id)
          -> const forklift_perception_business::RegionGroupConfig* {
        for (const auto& group : direction.groups)
          if (group.group_id == id) return &group;
        return nullptr;
      };
      const auto* left = findGroup("rear_left_fork");
      const auto* right = findGroup("rear_right_fork");
      const auto* legacy = findGroup("default");
      if (!left && legacy) {
        left = legacy;
        migrationWarnings.append(QStringLiteral(
            "后方 default 区域组缺少叉臂归属，已仅迁移到左叉臂；右叉臂未复制。"));
      }
      if (left) loadGroupIntoZone(*left, QStringLiteral("rear.left_fork_tip"),
                                  reference, &result.rearLeftFork);
      else {
        result.rearLeftFork.enabled = false;
        result.rearLeftFork.cloudSources.clear();
        result.rearLeftFork.decelBoxes.clear();
        result.rearLeftFork.stopBoxes.clear();
      }
      if (right) loadGroupIntoZone(*right, QStringLiteral("rear.right_fork_tip"),
                                   reference, &result.rearRightFork);
      else {
        result.rearRightFork.enabled = false;
        result.rearRightFork.cloudSources.clear();
        result.rearRightFork.decelBoxes.clear();
        result.rearRightFork.stopBoxes.clear();
      }
      result.rearEnabled = direction.enabled;
      continue;
    }
    ZoneConfig* zone = zoneForName(&result, name);
    if (!zone) continue;
    zone->enabled = direction.enabled;
    const VehiclePoint reference = resolvedReference(direction, vehicle_model);
    zone->referencePoint = ReferencePointConfig{reference.x, reference.y, reference.z};
    zone->cloudSources.clear();
    zone->decelBoxes.clear();
    zone->stopBoxes.clear();
    if (direction.groups.empty()) continue;

    std::size_t canonical = 0;
    for (std::size_t index = 0; index < direction.groups.size(); ++index) {
      if (direction.groups[index].group_id == "default") {
        canonical = index;
        break;
      }
    }
    const auto& group = direction.groups[canonical];
    for (std::size_t index = 0; index < group.decel_boxes.size(); ++index) {
      const auto& box = group.decel_boxes[index];
      zone->decelBoxes.push_back(relativeBox(box, reference,
          normalizedKey(box.id, name, "decel", index)));
    }
    for (std::size_t index = 0; index < group.stop_boxes.size(); ++index) {
      const auto& box = group.stop_boxes[index];
      zone->stopBoxes.push_back(relativeBox(box, reference,
          normalizedKey(box.id, name, "stop", index)));
    }
    for (const auto& source : sourceOrder()) {
      for (const auto& candidate : direction.groups) {
        if (candidate.enabled && candidate.cloud_source == source.toStdString()) {
          zone->cloudSources.append(source);
          break;
        }
      }
    }
    for (const auto& candidate : direction.groups) {
      if (!sameGeometry(group, candidate)) {
        heterogeneous.append(name);
        break;
      }
    }
  }
  normalizeProfileReferences(&result, vehicle_model);
  if (compatibility_warning) *compatibility_warning = migrationWarnings.join(QStringLiteral("\n"));
  return result;
}

void applyProfileToProtectionSnapshot(
    const Profile& profile, const VehicleModel& vehicle_model,
    forklift_perception_business::Forklift3DProtectionConfigSnapshot* snapshot) {
  if (!snapshot) return;
  snapshot->body_3d.enabled = profile.bodyEnabled;
  if (!profile.directionGroups.isEmpty()) {
    for (const auto& actual : profile.directionGroups) {
      auto* direction = directionForName(snapshot, actual.direction);
      if (!direction) {
        snapshot->directions.emplace_back();
        direction = &snapshot->directions.back();
        direction->direction = actual.direction.toStdString();
      }
      direction->enabled = actual.enabled;
      const VehicleReference kind = actual.direction == "front" ? VehicleReference::Front :
          actual.direction == "rear" ? VehicleReference::Rear :
          actual.direction == "left" ? VehicleReference::Left : VehicleReference::Right;
      const VehiclePoint reference = resolveProfileReference(profile, vehicle_model, kind);
      direction->reference_point_mode = "custom";
      direction->reference_point_x = reference.x;
      direction->reference_point_y = reference.y;
      direction->reference_point_z = reference.z;
      direction->groups.clear();
      for (const auto& group : actual.groups)
        direction->groups.push_back(groupFromZone(group.zone, reference, actual.direction, group.id));
    }
    snapshot->body_3d.directions = snapshot->directions;
    snapshot->body_3d.sensor_receive_timeout_ms = snapshot->sensor_receive_timeout_ms;
    snapshot->body_3d.source_timestamp_future_tolerance_ms = snapshot->source_timestamp_future_tolerance_ms;
    return;
  }
  for (const QString& name : QStringList{"front", "left", "right"}) {
    const ZoneConfig* zone = zoneForName(&profile, name);
    auto* direction = directionForName(snapshot, name);
    if (!zone || !direction) continue;
    direction->enabled = zone->enabled;
    direction->reference_point_mode = "custom";
    const VehicleReference reference_kind =
        name == QStringLiteral("front") ? VehicleReference::Front :
        (name == QStringLiteral("left") ? VehicleReference::Left : VehicleReference::Right);
    const VehiclePoint effective = resolveProfileReference(profile, vehicle_model,
                                                            reference_kind);
    direction->reference_point_x = effective.x;
    direction->reference_point_y = effective.y;
    direction->reference_point_z = effective.z;
    direction->groups.clear();
    const VehiclePoint reference = effective;
    for (const auto& source : sourceOrder()) {
      if (!zone->cloudSources.contains(source)) continue;
      forklift_perception_business::RegionGroupConfig group;
      group.group_id = (QStringLiteral("source_") + source).toStdString();
      group.enabled = true;
      group.cloud_source = source.toStdString();
      for (const auto& box : zone->decelBoxes)
        group.decel_boxes.push_back(absoluteBox(box, reference, name));
      for (const auto& box : zone->stopBoxes)
        group.stop_boxes.push_back(absoluteBox(box, reference, name));
      direction->groups.push_back(group);
    }
  }
  if (auto* rear = directionForName(snapshot, QStringLiteral("rear"))) {
    rear->enabled = profile.rearEnabled || profile.rearLeftFork.enabled ||
        profile.rearRightFork.enabled;
    rear->reference_point_mode = "custom";
    const VehiclePoint reference = resolveProfileReference(
        profile, vehicle_model, VehicleReference::Rear);
    rear->reference_point_x = reference.x;
    rear->reference_point_y = reference.y;
    rear->reference_point_z = reference.z;
    rear->groups.clear();
    rear->groups.push_back(groupFromZone(profile.rearLeftFork, reference,
                                          QStringLiteral("rear"),
                                          QStringLiteral("rear_left_fork")));
    rear->groups.push_back(groupFromZone(profile.rearRightFork, reference,
                                          QStringLiteral("rear"),
                                          QStringLiteral("rear_right_fork")));
  }
  snapshot->body_3d.directions = snapshot->directions;
  snapshot->body_3d.sensor_receive_timeout_ms = snapshot->sensor_receive_timeout_ms;
  snapshot->body_3d.source_timestamp_future_tolerance_ms =
      snapshot->source_timestamp_future_tolerance_ms;
}

void applyEvaluatorSnapshotToProfile(
    const forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot& snapshot,
    Profile* profile) {
  if (!profile) return;
  profile->routeEnabled = snapshot.enabled;
  profile->startOffset = snapshot.start_offset_m;
  profile->routeStop.length = snapshot.stop_zone.length;
  profile->routeStop.width = snapshot.stop_zone.width;
  profile->routeStop.height = snapshot.stop_zone.height;
  profile->routeStop.x = 0.0;
  profile->routeStop.y = snapshot.stop_zone.offset_y;
  profile->routeStop.z = snapshot.stop_zone.offset_z;
  profile->routeDecel.length = snapshot.decel_zone.length;
  profile->routeDecel.width = snapshot.decel_zone.width;
  profile->routeDecel.height = snapshot.decel_zone.height;
  profile->routeDecel.x = 0.0;
  profile->routeDecel.y = snapshot.decel_zone.offset_y;
  profile->routeDecel.z = snapshot.decel_zone.offset_z;
}

void applyProfileToEvaluatorSnapshot(
    const Profile& profile,
    forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot* snapshot) {
  if (!snapshot) return;
  snapshot->enabled = profile.routeEnabled;
  snapshot->start_offset_m = profile.startOffset;
  snapshot->stop_zone.length = profile.routeStop.length;
  snapshot->stop_zone.width = profile.routeStop.width;
  snapshot->stop_zone.height = profile.routeStop.height;
  snapshot->stop_zone.offset_y = profile.routeStop.y;
  snapshot->stop_zone.offset_z = profile.routeStop.z;
  snapshot->decel_zone.length = profile.routeDecel.length;
  snapshot->decel_zone.width = profile.routeDecel.width;
  snapshot->decel_zone.height = profile.routeDecel.height;
  snapshot->decel_zone.offset_y = profile.routeDecel.y;
  snapshot->decel_zone.offset_z = profile.routeDecel.z;
}

}  // namespace forklift_perception_console
