#include "forklift_perception_console/profile_model.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QIODevice>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace forklift_perception_console {
namespace {

const QStringList& sourceOrder() {
  static const QStringList sources{QStringLiteral("fused"),
                                   QStringLiteral("main"),
                                   QStringLiteral("top"),
                                   QStringLiteral("left"),
                                   QStringLiteral("right"),
                                   QStringLiteral("bleft"),
                                   QStringLiteral("bright")};
  return sources;
}

bool matchesIndexedKey(const QString& key, const QString& base) {
  if (key == base) return true;
  if (!key.startsWith(base) || key.size() == base.size()) return false;
  bool ok = false;
  const int number = key.mid(base.size()).toInt(&ok);
  return ok && number >= 2;
}

bool validBoxKey(const QString& key, bool decel) {
  return decel ? matchesIndexedKey(key, QStringLiteral("decel"))
               : key == QStringLiteral("stop") ||
                     matchesIndexedKey(key, QStringLiteral("stop")) ||
                     matchesIndexedKey(key, QStringLiteral("top"));
}

bool validBox(const BoxConfig& box, const QString& path, QString& error) {
  if (!std::isfinite(box.length) || box.length <= 0.0) {
    error = path + ".length: 必须为有限正数";
    return false;
  }
  if (!std::isfinite(box.width) || box.width <= 0.0) {
    error = path + ".width: 必须为有限正数";
    return false;
  }
  if (!std::isfinite(box.height) || box.height <= 0.0) {
    error = path + ".height: 必须为有限正数";
    return false;
  }
  if (!std::isfinite(box.x) || !std::isfinite(box.y) || !std::isfinite(box.z)) {
    error = path + ".offset: 必须为有限数";
    return false;
  }
  if (!std::isfinite(box.recommendedSpeedKmh) || box.recommendedSpeedKmh < 0.0 ||
      box.recommendedSpeedKmh > 100.0) {
    error = path + ".recommended_speed_kmh: 必须为 0 到 100 之间的有限数";
    return false;
  }
  return true;
}

bool validBoxes(const QVector<NamedBox>& boxes, const QString& path,
                bool decel, QString& error) {
  QSet<QString> keys;
  for (const auto& item : boxes) {
    if (!validBoxKey(item.key, decel)) {
      error = path + "." + item.key + ": 框名称不合法";
      return false;
    }
    if (keys.contains(item.key)) {
      error = path + "." + item.key + ": 框名称重复";
      return false;
    }
    keys.insert(item.key);
    if (!validBox(item.box, path + "." + item.key, error)) return false;
  }
  return true;
}

bool validZone(const ZoneConfig& zone, const QString& direction, QString& error,
               bool singleSource = false) {
  if (!zone.enabled) return true;
  if (!std::isfinite(zone.referencePoint.x) ||
      !std::isfinite(zone.referencePoint.y) ||
      !std::isfinite(zone.referencePoint.z)) {
    error = direction + ".reference_point: 必须为有限数";
    return false;
  }
  if (zone.cloudSources.isEmpty()) {
    error = direction + ".cloud_sources: 至少选择一个点云来源";
    return false;
  }
  if (singleSource && zone.cloudSources.size() != 1) {
    error = direction + ".cloud_sources: 后方叉臂必须且只能选择一个点云来源";
    return false;
  }
  QSet<QString> sources;
  for (const auto& source : zone.cloudSources) {
    if (!sourceOrder().contains(source)) {
      error = direction + ".cloud_sources." + source + ": 点云来源不支持";
      return false;
    }
    if (sources.contains(source)) {
      error = direction + ".cloud_sources." + source + ": 点云来源重复";
      return false;
    }
    sources.insert(source);
  }
  return validBoxes(zone.decelBoxes, direction + ".decel", true, error) &&
      validBoxes(zone.stopBoxes, direction + ".stop", false, error);
}

bool validReferenceOffset(const ReferencePointConfig& offset,
                          const QString& direction, QString& error) {
  if (!std::isfinite(offset.x) || !std::isfinite(offset.y) ||
      !std::isfinite(offset.z)) {
    error = direction + ".reference_point_offset: 必须为有限数";
    return false;
  }
  return true;
}

NamedBox readNamedBox(const YAML::Node& node, const QString& fallback) {
  NamedBox result;
  result.key = node["id"] ? QString::fromStdString(node["id"].as<std::string>())
                          : fallback;
  result.sourceId = result.key;
  result.enabled = node["enabled"] ? node["enabled"].as<bool>() : true;
  result.box = ProfileModel::readBox(node, BoxConfig{});
  return result;
}

void readBoxes(const YAML::Node& node, const char* plural, const char* singular,
               const QString& fallback, QVector<NamedBox>* output) {
  if (node[plural]) {
    for (const auto& item : node[plural]) output->append(readNamedBox(item, fallback));
  } else if (node[singular]) {
    output->append(readNamedBox(node[singular], fallback));
  }
}

struct ParsedGroup {
  QString id;
  bool enabled{true};
  QString source;
  QVector<NamedBox> decel;
  QVector<NamedBox> stop;
};

ParsedGroup readGroup(const YAML::Node& node, const QString& id) {
  ParsedGroup group;
  group.id = id;
  group.enabled = node["enabled"] ? node["enabled"].as<bool>() : true;
  group.source = node["cloud_source"]
      ? QString::fromStdString(node["cloud_source"].as<std::string>())
      : QStringLiteral("fused");
  readBoxes(node, "decel_boxes", "decel_box", QStringLiteral("decel"), &group.decel);
  readBoxes(node, "stop_boxes", "stop_box", QStringLiteral("stop"), &group.stop);
  return group;
}

void readZone(const YAML::Node& node, ZoneConfig* zone) {
  if (!node || !node.IsMap()) return;
  if (node["enabled"]) zone->enabled = node["enabled"].as<bool>();
  if (const YAML::Node reference = node["reference_point"]) {
    if (reference["x"]) zone->referencePoint.x = reference["x"].as<double>();
    if (reference["y"]) zone->referencePoint.y = reference["y"].as<double>();
    if (reference["z"]) zone->referencePoint.z = reference["z"].as<double>();
  }
  const YAML::Node groups = node["groups"];
  if (!groups || !groups.IsMap()) return;
  QVector<ParsedGroup> parsed;
  for (const auto& item : groups) {
    parsed.append(readGroup(item.second,
                            QString::fromStdString(item.first.as<std::string>())));
  }
  if (parsed.isEmpty()) {
    zone->cloudSources.clear();
    zone->decelBoxes.clear();
    zone->stopBoxes.clear();
    return;
  }
  int canonical = 0;
  for (int index = 0; index < parsed.size(); ++index) {
    if (parsed[index].id == QStringLiteral("default")) {
      canonical = index;
      break;
    }
  }
  zone->decelBoxes = parsed[canonical].decel;
  zone->stopBoxes = parsed[canonical].stop;
  zone->cloudSources.clear();
  for (const auto& source : sourceOrder()) {
    for (const auto& group : parsed) {
      if (group.enabled && group.source == source) {
        zone->cloudSources.append(source);
        break;
      }
    }
  }
}

void writeBoxFields(YAML::Emitter& out, const BoxConfig& box, bool include_speed = false) {
  out << YAML::Key << "length" << YAML::Value << box.length
      << YAML::Key << "width" << YAML::Value << box.width
      << YAML::Key << "height" << YAML::Value << box.height
      << YAML::Key << "offset" << YAML::Value << YAML::BeginMap
      << YAML::Key << "x" << YAML::Value << box.x
      << YAML::Key << "y" << YAML::Value << box.y
      << YAML::Key << "z" << YAML::Value << box.z << YAML::EndMap;
  if (include_speed)
    out << YAML::Key << "recommended_speed_kmh" << YAML::Value
        << box.recommendedSpeedKmh;
}

void writeNamedBox(YAML::Emitter& out, const NamedBox& box, bool include_speed = false) {
  const QString id = box.sourceId.isEmpty() ? box.key : box.sourceId;
  out << YAML::BeginMap << YAML::Key << "id" << YAML::Value << id.toStdString();
  if (!box.enabled) out << YAML::Key << "enabled" << YAML::Value << false;
  writeBoxFields(out, box.box, include_speed);
  out << YAML::EndMap;
}

void writeGroup(YAML::Emitter& out, const QString& source, const ZoneConfig& zone) {
  out << YAML::Key << (QStringLiteral("source_") + source).toStdString()
      << YAML::Value << YAML::BeginMap << YAML::Key << "enabled" << YAML::Value
      << true << YAML::Key << "cloud_source" << YAML::Value << source.toStdString();
  if (zone.decelBoxes.size() == 1) {
    out << YAML::Key << "decel_box" << YAML::Value;
    writeNamedBox(out, zone.decelBoxes.front(), true);
  } else {
    out << YAML::Key << "decel_boxes" << YAML::Value << YAML::BeginSeq;
    for (const auto& box : zone.decelBoxes) writeNamedBox(out, box, true);
    out << YAML::EndSeq;
  }
  if (zone.stopBoxes.size() == 1) {
    out << YAML::Key << "stop_box" << YAML::Value;
    writeNamedBox(out, zone.stopBoxes.front());
  } else {
    out << YAML::Key << "stop_boxes" << YAML::Value << YAML::BeginSeq;
    for (const auto& box : zone.stopBoxes) writeNamedBox(out, box);
    out << YAML::EndSeq;
  }
  out << YAML::EndMap;
}

void writeZoneBody(YAML::Emitter& out, const ZoneConfig& zone) {
  out << YAML::Key << "enabled" << YAML::Value << zone.enabled
      << YAML::Key << "reference_point" << YAML::Value << YAML::BeginMap
      << YAML::Key << "mode" << YAML::Value << "custom"
      << YAML::Key << "x" << YAML::Value << zone.referencePoint.x
      << YAML::Key << "y" << YAML::Value << zone.referencePoint.y
      << YAML::Key << "z" << YAML::Value << zone.referencePoint.z
      << YAML::EndMap << YAML::Key << "groups" << YAML::Value << YAML::BeginMap;
  for (const auto& source : sourceOrder()) {
    if (zone.cloudSources.contains(source)) writeGroup(out, source, zone);
  }
  out << YAML::EndMap;
}

void writeZone(YAML::Emitter& out, const char* name, const ZoneConfig& zone) {
  out << YAML::Key << name << YAML::Value << YAML::BeginMap
      ;
  writeZoneBody(out, zone);
  out << YAML::EndMap;
}

void writeRearZone(YAML::Emitter& out, const char* name,
                   const ZoneConfig& zone) {
  out << YAML::Key << name << YAML::Value << YAML::BeginMap;
  writeZoneBody(out, zone);
  out << YAML::EndMap;
}

}  // namespace

BoxConfig ProfileModel::readBox(const YAML::Node& node, const BoxConfig& defaults) {
  BoxConfig box = defaults;
  if (!node) return box;
  if (node["length"]) box.length = node["length"].as<double>();
  if (node["width"]) box.width = node["width"].as<double>();
  if (node["height"]) box.height = node["height"].as<double>();
  const YAML::Node offset = node["offset"] ? node["offset"] : node["center"];
  if (node["recommended_speed_kmh"])
    box.recommendedSpeedKmh = node["recommended_speed_kmh"].as<double>();
  if (offset) {
    if (offset["x"]) box.x = offset["x"].as<double>();
    if (offset["y"]) box.y = offset["y"].as<double>();
    if (offset["z"]) box.z = offset["z"].as<double>();
  }
  return box;
}

bool ProfileModel::loadFile(const QString& path, Profile& profile, QString& error) {
  try {
    profile = Profile{};
    const YAML::Node root = YAML::LoadFile(path.toStdString());
    if (!root || !root.IsMap()) { error = "参数文件必须是 YAML 映射"; return false; }
    if (!root["schema_version"] || root["schema_version"].as<int>() != 2) {
      error = "参数文件必须为 schema_version: 2；请先迁移旧参数文件"; return false;
    }
    if (!root["profile_id"] || !root["name"]) { error = "参数文件缺少 profile_id 或 name"; return false; }
    profile.profileId = QString::fromStdString(root["profile_id"].as<std::string>());
    profile.name = QString::fromStdString(root["name"].as<std::string>());
    profile.suiteMetadata.suite_kind = root["suite_kind"] ? root["suite_kind"].as<std::string>() : suiteKindForId(profile.profileId).toStdString();
    profile.suiteMetadata.pickup_distance_threshold_m = 0.5;
    if (const YAML::Node condition = root["condition"]) {
      profile.suiteMetadata.condition_enabled = condition["enabled"] ? condition["enabled"].as<bool>() : false;
      if (condition["pickup_distance_threshold_m"]) profile.suiteMetadata.pickup_distance_threshold_m = condition["pickup_distance_threshold_m"].as<double>();
      if (condition["affected_directions"]) for (const auto& direction : condition["affected_directions"])
        profile.suiteMetadata.affected_directions.push_back(direction.as<std::string>());
    }
    if (root["description"]) profile.description = QString::fromStdString(root["description"].as<std::string>());
    if (root["version"]) profile.version = root["version"].as<int>();
    if (root["enabled"]) profile.enabled = root["enabled"].as<bool>();
    if (root["vehicle_id"]) profile.vehicleId = QString::fromStdString(root["vehicle_id"].as<std::string>());
    if (const YAML::Node body = root["body_3d"]) {
      if (body["enabled"]) profile.bodyEnabled = body["enabled"].as<bool>();
      if (body["geometry_mode"]) profile.geometryMode = QString::fromStdString(body["geometry_mode"].as<std::string>());
      if (const YAML::Node directions = body["directions"]) {
        for (const auto& entry : directions) {
          DirectionGroups direction; direction.direction = QString::fromStdString(entry.first.as<std::string>());
          const YAML::Node value = entry.second;
          direction.enabled = value["enabled"] ? value["enabled"].as<bool>() : true;
          const YAML::Node groups = value["groups"];
          if (groups && groups.IsMap()) for (const auto& item : groups) {
            const ParsedGroup parsed = readGroup(item.second, QString::fromStdString(item.first.as<std::string>()));
            RegionGroup group; group.id = parsed.id; group.zone.enabled = parsed.enabled;
            group.zone.cloudSources = QStringList{parsed.source};
            group.zone.decelBoxes = parsed.decel; group.zone.stopBoxes = parsed.stop;
            for (int i = 0; i < group.zone.decelBoxes.size(); ++i) group.zone.decelBoxes[i].key = i == 0 ? QStringLiteral("decel") : QStringLiteral("decel%1").arg(i+1);
            for (int i = 0; i < group.zone.stopBoxes.size(); ++i) group.zone.stopBoxes[i].key = i == 0 ? QStringLiteral("stop") : QStringLiteral("stop%1").arg(i+1);
            direction.groups.append(group);
          }
          profile.directionGroups.append(direction);
        }
      }
      readZone(body["front"], &profile.front); readZone(body["left"], &profile.left); readZone(body["right"], &profile.right);
      if (const YAML::Node rear = body["rear"]) {
        if (rear["enabled"]) profile.rearEnabled = rear["enabled"].as<bool>();
        if (rear["left_fork_tip"]) { readZone(rear["left_fork_tip"], &profile.rearLeftFork); readZone(rear["right_fork_tip"], &profile.rearRightFork); }
        else {
          // Legacy rear/default has no fork identity. Keep it on the left only;
          // never duplicate an ambiguous sensor assignment to the right fork.
          readZone(rear, &profile.rearLeftFork);
          profile.rearRightFork = RearForkConfig{};
          profile.rearRightFork.enabled = false;
          profile.rearRightFork.cloudSources.clear();
          profile.rearRightFork.decelBoxes.clear();
          profile.rearRightFork.stopBoxes.clear();
        }
      }
    }
    if (const YAML::Node route = root["route_work"]) {
      if (route["enabled"]) profile.routeEnabled = route["enabled"].as<bool>();
      if (route["start_offset"]) profile.startOffset = route["start_offset"].as<double>();
      profile.routeStop = readBox(route["stop"], profile.routeStop);
      profile.routeDecel = readBox(route["decel"], profile.routeDecel);
    }
    return validate(profile, error);
  } catch (const std::exception& ex) { error = QString::fromUtf8(ex.what()); return false; }
}

void ProfileModel::writeBox(YAML::Emitter& out, const BoxConfig& box) { writeBoxFields(out, box); }

bool ProfileModel::saveFile(const QString& path, const Profile& profile, QString& error) {
  if (!validate(profile, error)) return false;
  try {
    YAML::Emitter out;
    out << YAML::BeginMap << YAML::Key << "schema_version" << YAML::Value << profile.schemaVersion
        << YAML::Key << "profile_id" << YAML::Value << profile.profileId.toStdString()
        << YAML::Key << "name" << YAML::Value << profile.name.toStdString()
        << YAML::Key << "description" << YAML::Value << profile.description.toStdString()
        << YAML::Key << "version" << YAML::Value << profile.version
        << YAML::Key << "vehicle_id" << YAML::Value << profile.vehicleId.toStdString()
        << YAML::Key << "enabled" << YAML::Value << profile.enabled
        << YAML::Key << "body_3d" << YAML::Value << YAML::BeginMap
        << YAML::Key << "enabled" << YAML::Value << profile.bodyEnabled
        << YAML::Key << "geometry_mode" << YAML::Value << profile.geometryMode.toStdString();
    if (!profile.directionGroups.isEmpty()) {
      out << YAML::Key << "directions" << YAML::Value << YAML::BeginMap;
      for (const auto& direction : profile.directionGroups) {
        out << YAML::Key << direction.direction.toStdString() << YAML::Value << YAML::BeginMap
            << YAML::Key << "enabled" << YAML::Value << direction.enabled
            << YAML::Key << "groups" << YAML::Value << YAML::BeginMap;
        for (const auto& group : direction.groups) {
          out << YAML::Key << group.id.toStdString() << YAML::Value << YAML::BeginMap
              << YAML::Key << "enabled" << YAML::Value << group.zone.enabled
              << YAML::Key << "cloud_source" << YAML::Value << (group.zone.cloudSources.isEmpty() ? std::string() : group.zone.cloudSources.first().toStdString())
              << YAML::Key << "decel_boxes" << YAML::Value << YAML::BeginSeq;
          for (const auto& box : group.zone.decelBoxes) writeNamedBox(out, box, true);
          out << YAML::EndSeq << YAML::Key << "stop_boxes" << YAML::Value << YAML::BeginSeq;
          for (const auto& box : group.zone.stopBoxes) writeNamedBox(out, box);
          out << YAML::EndSeq << YAML::EndMap;
        }
        out << YAML::EndMap << YAML::EndMap;
      }
      out << YAML::EndMap;
    }
    writeZone(out, "front", profile.front);
    out << YAML::Key << "rear" << YAML::Value << YAML::BeginMap
        << YAML::Key << "enabled" << YAML::Value
        << (profile.rearLeftFork.enabled || profile.rearRightFork.enabled);
    writeRearZone(out, "left_fork_tip", profile.rearLeftFork);
    writeRearZone(out, "right_fork_tip", profile.rearRightFork);
    out << YAML::EndMap;
    writeZone(out, "left", profile.left); writeZone(out, "right", profile.right);
    out << YAML::EndMap << YAML::Key << "route_work" << YAML::Value << YAML::BeginMap
        << YAML::Key << "enabled" << YAML::Value << profile.routeEnabled
        << YAML::Key << "start_offset" << YAML::Value << profile.startOffset
        << YAML::Key << "stop" << YAML::Value << YAML::BeginMap;
    writeBoxFields(out, profile.routeStop);
    out << YAML::EndMap << YAML::Key << "decel" << YAML::Value << YAML::BeginMap;
    writeBoxFields(out, profile.routeDecel);
    out << YAML::EndMap << YAML::EndMap
        << YAML::Key << "suite_kind" << YAML::Value << (profile.suiteMetadata.suite_kind.empty() ? suiteKindForId(profile.profileId).toStdString() : profile.suiteMetadata.suite_kind)
        << YAML::Key << "condition" << YAML::Value << YAML::BeginMap
        << YAML::Key << "enabled" << YAML::Value << static_cast<bool>(profile.suiteMetadata.condition_enabled)
        << YAML::Key << "pickup_distance_threshold_m" << YAML::Value << profile.suiteMetadata.pickup_distance_threshold_m
        << YAML::Key << "affected_directions" << YAML::Value << YAML::BeginSeq;
    for (const auto& direction : profile.suiteMetadata.affected_directions) out << direction;
    out << YAML::EndSeq << YAML::EndMap << YAML::EndMap;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) { error = file.errorString(); return false; }
    file.write(out.c_str());
    return true;
  } catch (const std::exception& ex) { error = QString::fromUtf8(ex.what()); return false; }
}

bool ProfileModel::validate(const Profile& profile, QString& error) {
  if (profile.schemaVersion != 2) { error = "参数文件必须使用 schema_version: 2"; return false; }
  if (profile.profileId.trimmed().isEmpty() || profile.name.trimmed().isEmpty()) { error = "Profile ID和名称不能为空"; return false; }
  if (profile.version < 1) { error = "Profile版本必须为正整数"; return false; }
  if (profile.geometryMode != "nested" && profile.geometryMode != "adjacent") { error = "geometry_mode只能是nested或adjacent"; return false; }
  if (!profile.directionGroups.isEmpty()) {
    for (const auto& direction : profile.directionGroups) {
      QSet<QString> ids;
      for (const auto& group : direction.groups) {
        if (group.id.isEmpty() || ids.contains(group.id)) { error = "区域组 ID 为空或重复"; return false; }
        ids.insert(group.id);
        if (!validZone(group.zone, direction.direction + "/" + group.id, error)) return false;
      }
    }
    if (!std::isfinite(profile.suiteMetadata.pickup_distance_threshold_m) ||
        profile.suiteMetadata.pickup_distance_threshold_m < 0.0) {
      error = "取货距离阈值必须为非负有限数"; return false;
    }
    if (profile.profileId == "special_unloading" && profile.suiteMetadata.condition_enabled) {
      error = "卸货防护仍为预留工况，不能自动启用"; return false;
    }
    if (profile.suiteMetadata.condition_enabled) {
      if (!isOperatingConditionSuite(profile.profileId) || !profile.bodyEnabled ||
          profile.suiteMetadata.affected_directions.empty()) {
        error = "启用工况需要有效工况身份、3D 防护和至少一个作用方向"; return false;
      }
      QSet<QString> affected;
      for (const auto& source : profile.suiteMetadata.affected_directions) {
        const QString name = QString::fromStdString(source);
        if (affected.contains(name) || !QStringList{"front", "rear", "left", "right"}.contains(name)) {
          error = "工况作用方向无效或重复"; return false;
        }
        affected.insert(name);
        bool hasBox = false;
        for (const auto& direction : profile.directionGroups) if (direction.direction == name && direction.enabled)
          for (const auto& group : direction.groups) if (group.zone.enabled)
            for (const auto* boxes : {&group.zone.stopBoxes, &group.zone.decelBoxes})
              for (const auto& box : *boxes) hasBox = hasBox || box.enabled;
        if (!hasBox) { error = name + ": 工况方向需要启用并至少包含一个启用框"; return false; }
      }
    }
    return validReferenceOffset(profile.frontReferenceOffset, "front", error) &&
        validReferenceOffset(profile.rearReferenceOffset, "rear", error) &&
        validReferenceOffset(profile.leftReferenceOffset, "left", error) &&
        validReferenceOffset(profile.rightReferenceOffset, "right", error) &&
        validBox(profile.routeStop, "route_work.stop", error) &&
        validBox(profile.routeDecel, "route_work.decel", error) && std::isfinite(profile.startOffset);
  }
  if (!validReferenceOffset(profile.frontReferenceOffset, QStringLiteral("front"), error) ||
      !validReferenceOffset(profile.rearReferenceOffset, QStringLiteral("rear"), error) ||
      !validReferenceOffset(profile.leftReferenceOffset, QStringLiteral("left"), error) ||
      !validReferenceOffset(profile.rightReferenceOffset, QStringLiteral("right"), error) ||
      !validZone(profile.front, QStringLiteral("front"), error) ||
      !validZone(profile.rearLeftFork, QStringLiteral("rear.left_fork_tip"), error, true) ||
      !validZone(profile.rearRightFork, QStringLiteral("rear.right_fork_tip"), error, true) ||
      !validZone(profile.left, QStringLiteral("left"), error) ||
      !validZone(profile.right, QStringLiteral("right"), error) ||
      !validBox(profile.routeStop, QStringLiteral("route_work.stop"), error) ||
      !validBox(profile.routeDecel, QStringLiteral("route_work.decel"), error)) return false;
  if (!std::isfinite(profile.startOffset)) { error = "route_work.start_offset: 必须为有限数"; return false; }
  return true;
}

QStringList ProfileModel::missingSafetyBoxWarnings(const Profile& profile) {
  QStringList warnings;
  if (!profile.bodyEnabled) return warnings;
  const auto append = [&warnings](const ZoneConfig& zone, const QString& direction) {
    if (!zone.enabled) return;
    QStringList missing;
    const auto enabled = [](const NamedBox& box) { return box.enabled; };
    if (!std::any_of(zone.decelBoxes.cbegin(), zone.decelBoxes.cend(), enabled)) missing.append(QStringLiteral("减速框"));
    if (!std::any_of(zone.stopBoxes.cbegin(), zone.stopBoxes.cend(), enabled)) missing.append(QStringLiteral("停车框"));
    if (!missing.isEmpty()) warnings.append(QStringLiteral("%1：缺少启用的%2").arg(direction, missing.join(QStringLiteral("、"))));
  };
  if (!profile.directionGroups.isEmpty()) {
    for (const auto& direction : profile.directionGroups) if (direction.enabled)
      for (const auto& group : direction.groups) append(group.zone, direction.direction + "/" + group.id);
    return warnings;
  }
  append(profile.front, QStringLiteral("front"));
  append(profile.rearLeftFork, QStringLiteral("rear.left_fork_tip"));
  append(profile.rearRightFork, QStringLiteral("rear.right_fork_tip"));
  append(profile.left, QStringLiteral("left")); append(profile.right, QStringLiteral("right"));
  return warnings;
}

QStringList ProfileModel::rearForkInputWarnings(const Profile& profile) {
  QStringList warnings;
  if (!profile.directionGroups.isEmpty()) return warnings;
  if (!profile.rearLeftFork.enabled || !profile.rearRightFork.enabled) return warnings;
  if (profile.rearLeftFork.cloudSources.size() != 1 ||
      profile.rearRightFork.cloudSources.size() != 1) return warnings;
  const QString left = profile.rearLeftFork.cloudSources.front();
  const QString right = profile.rearRightFork.cloudSources.front();
  if (left == right) {
    warnings.append(QStringLiteral(
        "后方左右叉臂共用点云来源 %1，输入未隔离，单侧噪点可能影响另一侧。")
                        .arg(left));
  }
  if (left == QStringLiteral("fused") || right == QStringLiteral("fused")) {
    warnings.append(QStringLiteral(
        "后方叉臂使用融合点云，无法提供物理传感器级输入隔离。"));
  }
  return warnings;
}

QStringList ProfileModel::findProfileFiles(const QString& directory) {
  QStringList files;
  QDirIterator iterator(directory, QStringList() << "*.yaml" << "*.yml", QDir::Files, QDirIterator::Subdirectories);
  const QDir root(directory);
  while (iterator.hasNext()) files << root.relativeFilePath(iterator.next());
  files.sort(Qt::CaseInsensitive);
  return files;
}

}  // namespace forklift_perception_console
