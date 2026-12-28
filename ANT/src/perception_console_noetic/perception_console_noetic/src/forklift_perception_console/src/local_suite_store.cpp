#include "forklift_perception_console/local_suite_store.h"

#include "forklift_perception_console/snapshot_conversion.h"
#include <forklift_perception_business/protection_validation.hpp>

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <exception>

namespace forklift_perception_console {
namespace {
const QStringList kFiles{QStringLiteral("profile.yaml"),
                         QStringLiteral("forklift_perception_filter.yaml"),
                         QStringLiteral("forklift_3d_protection.yaml"),
                         QStringLiteral("op_trajectory_evaluator_v2.yaml")};

template <typename T> T value(const YAML::Node& node, const char* key, const T& fallback) {
  try { return node && node[key] ? node[key].as<T>() : fallback; }
  catch (...) { return fallback; }
}

YAML::Node required(const YAML::Node& node, const char* key) {
  if (!node || !node[key]) throw std::runtime_error(QStringLiteral("缺少 YAML 字段 %1").arg(key).toStdString());
  return node[key];
}

QByteArray digestFile(const QString& path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) return {};
  return QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256);
}

void identityFrom(const YAML::Node& metadata, const YAML::Node& filter,
                  const YAML::Node& protection, const YAML::Node& evaluator,
                  const QString& id, uint32_t version,
                  forklift_perception_business::ConfigIdentity* identity) {
  if (!identity) return;
  identity->profile_id = id.toStdString();
  identity->profile_version = version;
  identity->calibration_version = value<uint32_t>(metadata, "calibration_version", 1);
  identity->effective_sha256 = "local-training";
  identity->config_revision = 0;
  Q_UNUSED(filter); Q_UNUSED(protection); Q_UNUSED(evaluator);
}

forklift_perception_business::SafetyBox parseBox(const YAML::Node& node,
                                                 const QString& fallback) {
  forklift_perception_business::SafetyBox box;
  box.id = value<std::string>(node, "id", fallback.toStdString());
  box.enabled = value<bool>(node, "enabled", true);
  const YAML::Node center = node["center"];
  box.center_x = value<double>(center, "x", 0.0);
  box.center_y = value<double>(center, "y", 0.0);
  box.center_z = value<double>(center, "z", 0.0);
  box.length = value<double>(node, "length", 0.0);
  box.width = value<double>(node, "width", 0.0);
  box.height = value<double>(node, "height", 0.0);
  box.recommended_speed_kmh = value<double>(node, "recommended_speed_kmh", 1.0);
  return box;
}

void parseBoxes(const YAML::Node& node, const char* plural, const char* singular,
                std::vector<forklift_perception_business::SafetyBox>* out,
                const QString& fallback) {
  if (!out) return;
  if (node[plural] && node[plural].IsSequence()) {
    for (const auto& item : node[plural]) out->push_back(parseBox(item, fallback));
  } else if (node[singular]) {
    out->push_back(parseBox(node[singular], fallback));
  }
}

void parseFilter(const YAML::Node& root, const YAML::Node& calibration,
                 const QString& id, uint32_t version,
                 forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot* out) {
  if (!out) return;
  out->base_frame = value<std::string>(root, "base_frame", "base_link");
  const YAML::Node common = root["common"];
  const YAML::Node fusion = root["fusion"];
  out->sensor_receive_timeout_ms = value<uint32_t>(common, "receive_timeout_ms", 2000);
  // This tolerance is owned by runtime.yaml, which is outside a local suite.
  out->source_timestamp_future_tolerance_ms = 50;
  out->preserve_source_stamp = value<bool>(common, "preserve_source_stamp", true);
  out->fusion_topic = value<std::string>(fusion, "topic", "/forklift_perception/points_fused");
  out->fusion_rate_hz = value<double>(fusion, "rate_hz", 10.0);
  out->fusion_freshness_timeout_ms = value<uint32_t>(fusion, "freshness_timeout_ms", 2000);
  const YAML::Node multiline = root["multiline"];
  const YAML::Node single = root["single_line"];
  const YAML::Node calibrationSensors = calibration["sensors"];
  const YAML::Node extrinsics = calibration["extrinsics"];
  if (calibrationSensors && calibrationSensors.IsMap()) {
    for (const auto& item : calibrationSensors) {
      const QString sensorId = QString::fromStdString(item.first.as<std::string>());
      const YAML::Node sensor = item.second;
      const QString kind = QString::fromStdString(value<std::string>(sensor, "kind", "single_line"));
      const YAML::Node settings = kind == QStringLiteral("multiline_3d")
          ? multiline[sensorId.toStdString()] : single[sensorId.toStdString()];
      forklift_perception_business::SensorConfig config;
      config.sensor_id = sensorId.toStdString(); config.kind = kind.toStdString();
      config.enabled = value<bool>(settings, "enabled", true);
      config.fusion_enabled = value<bool>(settings, "fusion_enabled", true);
      config.input_topic = value<std::string>(sensor, "topic", "");
      config.output_topic = "/forklift_perception/" + config.sensor_id + "/filtered";
      config.debug_topic = "/forklift_perception/debug/" + config.sensor_id + "/calibration";
      config.source_frame = value<std::string>(sensor, "source_frame", value<std::string>(sensor, "frame", ""));
      const YAML::Node transform = extrinsics[config.sensor_id];
      const YAML::Node translation = transform["translation"];
      const YAML::Node rotation = transform["rotation_rpy"];
      config.translation_x = value<double>(translation, "x", 0.0);
      config.translation_y = value<double>(translation, "y", 0.0);
      config.translation_z = value<double>(translation, "z", 0.0);
      config.roll = value<double>(rotation, "roll", 0.0);
      config.pitch = value<double>(rotation, "pitch", 0.0);
      config.yaw = value<double>(rotation, "yaw", 0.0);
      out->sensors.push_back(config);
      if (kind == QStringLiteral("multiline_3d")) {
        forklift_perception_business::MultilineSensorConfig module;
        module.sensor_id = config.sensor_id; module.enabled = config.enabled;
        module.fusion_enabled = config.fusion_enabled;
        module.voxel_leaf_m = value<double>(settings, "voxel_leaf_m", 0.1);
        module.minimum_points_per_voxel = value<uint32_t>(settings, "minimum_points_per_voxel", 1);
        const YAML::Node height = settings["height_clip"] ? settings["height_clip"] : multiline["height_clip"];
        const YAML::Node range = settings["range_clip"] ? settings["range_clip"] : multiline["range_clip"];
        module.height_clip_enabled = value<bool>(height, "enabled", false);
        module.height_min_m = value<double>(height, "min_m", -3.0);
        module.height_max_m = value<double>(height, "max_m", 3.0);
        module.range_clip_enabled = value<bool>(range, "enabled", false);
        module.range_min_x = value<double>(range, "min_x", -10.0);
        module.range_max_x = value<double>(range, "max_x", 10.0);
        module.range_min_y = value<double>(range, "min_y", -10.0);
        module.range_max_y = value<double>(range, "max_y", 10.0);
        out->multiline.sensors.push_back(module);
      } else {
        forklift_perception_business::SingleLineConfig module;
        module.sensor_id = config.sensor_id; module.enabled = config.enabled;
        module.fusion_enabled = config.fusion_enabled; out->single_line.push_back(module);
      }
    }
  }
  const YAML::Node ground = multiline["ground_filter"];
  const YAML::Node seed = ground["seed_roi"];
  out->multiline.ground_filter_enabled = value<bool>(ground, "enabled", true);
  out->multiline.ground_filter_fallback = value<std::string>(ground, "fallback", "retain_ground_stage_input");
  out->multiline.ground_seed_min_x = value<double>(seed, "min_x", -2.0);
  out->multiline.ground_seed_max_x = value<double>(seed, "max_x", 2.0);
  out->multiline.ground_seed_min_y = value<double>(seed, "min_y", -2.0);
  out->multiline.ground_seed_max_y = value<double>(seed, "max_y", 2.0);
  out->multiline.ground_seed_max_z_m = value<double>(seed, "seed_max_z_m", 0.3);
  out->multiline.ground_min_seed_points = value<uint32_t>(ground, "min_seed_points", 3);
  out->multiline.ground_max_tilt_deg = value<double>(ground, "max_tilt_deg", 15.0);
  out->multiline.ground_distance_threshold_m = value<double>(ground, "distance_threshold_m", 0.05);
  out->multiline.ground_removal_distance_m = value<double>(ground, "removal_distance_m", 0.1);
  out->multiline.ground_max_iterations = value<uint32_t>(ground, "max_iterations", 50);
  identityFrom(YAML::Node(), root, YAML::Node(), YAML::Node(), id, version, &out->identity);
}

void parseProtection(const YAML::Node& root, const QString& id, uint32_t version,
                    forklift_perception_business::Forklift3DProtectionConfigSnapshot* out) {
  if (!out) return;
  out->base_frame = value<std::string>(root, "base_frame", "base_link");
  const YAML::Node body = root["body_3d"];
  const YAML::Node detection = body["detection"];
  const YAML::Node fault = body["sensor_fault"];
  out->sensor_receive_timeout_ms = value<uint32_t>(detection, "sensor_receive_timeout_ms", 2000);
  out->source_timestamp_future_tolerance_ms = value<uint32_t>(detection, "source_timestamp_future_tolerance_ms", 50);
  out->body_3d.enabled = value<bool>(body, "enabled", true);
  out->body_3d.layout = value<std::string>(body, "layout", "parallel_touching");
  out->body_3d.hit_policy = value<std::string>(detection, "hit_policy", "any_valid_point");
  out->body_3d.boundary = value<std::string>(detection, "boundary", "inclusive");
  out->body_3d.sensor_receive_timeout_ms = out->sensor_receive_timeout_ms;
  out->body_3d.source_timestamp_future_tolerance_ms = out->source_timestamp_future_tolerance_ms;
  out->body_3d.clear_ms = value<uint32_t>(detection, "clear_ms", 200);
  out->body_3d.requested_action = value<std::string>(fault, "requested_action", "STOP");
  out->body_3d.report_failed_topics = value<bool>(fault, "report_failed_topics", true);
  out->body_3d.route_work_enabled = value<bool>(root["route_work"], "enabled", false);
  const YAML::Node directions = body["directions"];
  if (directions && directions.IsMap()) for (const auto& item : directions) {
    forklift_perception_business::DirectionConfig direction;
    direction.direction = item.first.as<std::string>();
    const YAML::Node node = item.second;
    direction.enabled = value<bool>(node, "enabled", true);
    const YAML::Node ref = node["reference_point"];
    direction.reference_point_mode = value<std::string>(ref, "mode", "vehicle_model");
    direction.reference_point_x = value<double>(ref, "x", 0.0);
    direction.reference_point_y = value<double>(ref, "y", 0.0);
    direction.reference_point_z = value<double>(ref, "z", 0.0);
    const YAML::Node sensors = node["sensors"];
    if (sensors && sensors.IsMap()) for (const auto& s : sensors) {
      forklift_perception_business::SensorBinding binding;
      binding.sensor_id = s.first.as<std::string>(); binding.enabled = value<bool>(s.second, "enabled", true);
      binding.required = value<bool>(s.second, "required", false); direction.sensors.push_back(binding);
    }
    const YAML::Node groups = node["groups"];
    if (groups && groups.IsMap()) for (const auto& g : groups) {
      forklift_perception_business::RegionGroupConfig group;
      group.group_id = g.first.as<std::string>(); group.enabled = value<bool>(g.second, "enabled", true);
      group.cloud_source = value<std::string>(g.second, "cloud_source", "fused");
      parseBoxes(g.second, "decel_boxes", "decel_box", &group.decel_boxes,
                 QString::fromStdString(group.group_id) + QStringLiteral("_decel"));
      parseBoxes(g.second, "stop_boxes", "stop_box", &group.stop_boxes,
                 QString::fromStdString(group.group_id) + QStringLiteral("_stop"));
      direction.groups.push_back(group);
    }
    out->directions.push_back(direction);
  }
  out->body_3d.directions = out->directions;
  identityFrom(YAML::Node(), YAML::Node(), root, YAML::Node(), id, version, &out->identity);
}

void parseEvaluator(const YAML::Node& root, const QString& id, uint32_t version,
                    forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot* out) {
  if (!out) return;
  out->enabled = value<bool>(root, "enabled", true);
  out->base_frame = value<std::string>(root, "base_frame", "base_link");
  const YAML::Node route = root["route_work"];
  out->input_timeout_ms = value<uint32_t>(route, "input_timeout_ms", 2000);
  out->vehicle_status_timeout_ms = value<uint32_t>(route, "vehicle_status_timeout_ms", 2000);
  out->source_timestamp_future_tolerance_ms = value<uint32_t>(route, "source_timestamp_future_tolerance_ms", 50);
  out->clear_ms = value<uint32_t>(route, "clear_ms", 200);
  out->start_offset_m = value<double>(route, "start_offset_m", 0.0);
  auto parseZone = [](const YAML::Node& node, forklift_perception_business::RouteZoneConfig* z) {
    z->length = value<double>(node, "length", 0.0); z->width = value<double>(node, "width", 0.0);
    z->height = value<double>(node, "height", 0.0); const YAML::Node offset = node["offset"];
    z->offset_y = value<double>(offset, "y", 0.0); z->offset_z = value<double>(offset, "z", 0.0);
  };
  parseZone(route["stop_zone"], &out->stop_zone); parseZone(route["decel_zone"], &out->decel_zone);
  identityFrom(YAML::Node(), YAML::Node(), YAML::Node(), root, id, version, &out->identity);
}

void setBoxNode(YAML::Node node, const forklift_perception_business::SafetyBox& box) {
  node["id"] = box.id; node["enabled"] = static_cast<bool>(box.enabled);
  node["center"]["x"] = box.center_x; node["center"]["y"] = box.center_y; node["center"]["z"] = box.center_z;
  node["length"] = box.length; node["width"] = box.width; node["height"] = box.height;
  node["recommended_speed_kmh"] = box.recommended_speed_kmh;
}

void updateBoxNodes(YAML::Node group,
                    const char* plural,
                    const char* singular,
                    const std::vector<forklift_perception_business::SafetyBox>& boxes) {
  const YAML::Node existingSequence = group[plural];
  const YAML::Node existingSingular = group[singular];
  const bool keepSequence = existingSequence && existingSequence.IsSequence();
  if (!keepSequence && boxes.size() == 1U && existingSingular) {
    YAML::Node item = existingSingular;
    setBoxNode(item, boxes.front());
    group.remove(plural);
    group[singular] = item;
    return;
  }

  YAML::Node updated(YAML::NodeType::Sequence);
  for (std::size_t index = 0; index < boxes.size(); ++index) {
    YAML::Node item;
    if (keepSequence && index < existingSequence.size()) {
      item = existingSequence[index];
    } else if (!keepSequence && index == 0U && existingSingular) {
      item = existingSingular;
    } else {
      item = YAML::Node(YAML::NodeType::Map);
    }
    setBoxNode(item, boxes[index]);
    updated.push_back(item);
  }
  group.remove(singular);
  group[plural] = updated;
}

void updateProtectionNode(YAML::Node root,
                          const forklift_perception_business::Forklift3DProtectionConfigSnapshot& snapshot,
                          const Profile& profile) {
  root["body_3d"]["enabled"] = static_cast<bool>(snapshot.body_3d.enabled);
  YAML::Node directions = root["body_3d"]["directions"];
  for (const auto& direction : snapshot.directions) {
    YAML::Node node = directions[direction.direction];
    node["enabled"] = static_cast<bool>(direction.enabled);
    node["reference_point"]["mode"] = direction.reference_point_mode.empty() ? "custom" : direction.reference_point_mode;
    node["reference_point"]["x"] = direction.reference_point_x;
    node["reference_point"]["y"] = direction.reference_point_y;
    node["reference_point"]["z"] = direction.reference_point_z;
    const ReferencePointConfig* offset = direction.direction == "front" ? &profile.frontReferenceOffset
        : (direction.direction == "rear" ? &profile.rearReferenceOffset
           : (direction.direction == "left" ? &profile.leftReferenceOffset : &profile.rightReferenceOffset));
    node["reference_point_offset"]["x"] = offset->x;
    node["reference_point_offset"]["y"] = offset->y;
    node["reference_point_offset"]["z"] = offset->z;
    YAML::Node groups = node["groups"];
    QStringList retained;
    for (const auto& group : direction.groups) retained.append(QString::fromStdString(group.group_id));
    std::vector<std::string> removed;
    if (groups && groups.IsMap()) for (const auto& existing : groups)
      if (!retained.contains(QString::fromStdString(existing.first.as<std::string>()))) removed.push_back(existing.first.as<std::string>());
    for (const auto& id : removed) groups.remove(id);
    for (const auto& group : direction.groups) {
      YAML::Node g = groups[group.group_id]; g["enabled"] = static_cast<bool>(group.enabled); g["cloud_source"] = group.cloud_source;
      updateBoxNodes(g, "decel_boxes", "decel_box", group.decel_boxes);
      updateBoxNodes(g, "stop_boxes", "stop_box", group.stop_boxes);
    }
  }
}

}  // namespace

LocalSuiteStore::LocalSuiteStore(const QString& root) : root_(root) {}
void LocalSuiteStore::setRoot(const QString& root) { root_ = root; clearLoaded(); }
QString LocalSuiteStore::suitePath(const Suite& suite) const {
  return QDir(root_).filePath((suite.isTemplate ? QStringLiteral("templates/") + suite.id
                                               : QStringLiteral("profiles/") + suite.id + QStringLiteral("_v%1").arg(suite.version)));
}

QVector<LocalSuiteStore::Suite> LocalSuiteStore::list(QString* error) const {
  QVector<Suite> result;
  if (error) error->clear();
  for (const bool templates : {false, true}) {
    const QDir parent(QDir(root_).filePath(templates ? QStringLiteral("templates") : QStringLiteral("profiles")));
    const QFileInfoList dirs = parent.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo& entry : dirs) {
      const QString metaPath = QDir(entry.filePath()).filePath(QStringLiteral("profile.yaml"));
      if (!QFileInfo::exists(metaPath)) continue;
      try {
        const YAML::Node meta = YAML::LoadFile(metaPath.toStdString());
        Suite suite;
        suite.id = QString::fromStdString(value<std::string>(meta, "profile_id", entry.fileName().toStdString()));
        suite.version = value<uint32_t>(meta, "version", 2);
        suite.displayName = QString::fromStdString(value<std::string>(meta, "display_name", suite.id.toStdString()));
        suite.suiteKind = QString::fromStdString(value<std::string>(meta, "suite_kind", suiteKindForId(suite.id).toStdString()));
        suite.path = entry.filePath(); suite.isTemplate = templates; result.push_back(suite);
      } catch (const std::exception& ex) { if (error && error->isEmpty()) *error = QString::fromUtf8(ex.what()); }
    }
  }
  std::sort(result.begin(), result.end(), [](const Suite& a, const Suite& b) {
    if (a.isTemplate != b.isTemplate) return !a.isTemplate;
    return a.id < b.id;
  });
  return result;
}

bool LocalSuiteStore::load(const Suite& suite,
    forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot* filter,
    forklift_perception_business::Forklift3DProtectionConfigSnapshot* protection,
    forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot* evaluator,
    Profile* profile, QString* error) {
  if (!filter || !protection || !evaluator || !profile) return false;
  try {
    const QString path = suitePath(suite);
    const YAML::Node metadata = YAML::LoadFile(QDir(path).filePath("profile.yaml").toStdString());
    // GUI 载入请求只有身份字段；名称以磁盘元数据为准，再回退到描述符和 ID。
    // GUI requests carry identity only; prefer on-disk names before descriptor/ID fallbacks.
    QString displayName = QString::fromStdString(
        value<std::string>(metadata, "display_name", ""));
    if (displayName.trimmed().isEmpty()) {
      displayName = QString::fromStdString(value<std::string>(metadata, "name", ""));
    }
    if (displayName.trimmed().isEmpty()) displayName = suite.displayName;
    if (displayName.trimmed().isEmpty()) displayName = suite.id;
    const YAML::Node filterNode = YAML::LoadFile(QDir(path).filePath(kFiles[1]).toStdString());
    const YAML::Node protectionNode = YAML::LoadFile(QDir(path).filePath(kFiles[2]).toStdString());
    const YAML::Node evaluatorNode = YAML::LoadFile(QDir(path).filePath(kFiles[3]).toStdString());
    const QString calibrationPath = QDir(root_).filePath("calibration/sensors.yaml");
    const YAML::Node calibration = YAML::LoadFile(calibrationPath.toStdString());
    filter->sensors.clear(); filter->multiline.sensors.clear(); filter->single_line.clear();
    protection->directions.clear(); protection->body_3d.directions.clear();
    parseFilter(filterNode, calibration, suite.id, suite.version, filter);
    parseProtection(protectionNode, suite.id, suite.version, protection);
    parseEvaluator(evaluatorNode, suite.id, suite.version, evaluator);
    QString warning;
    *profile = protectionProfileFromSnapshot(*protection, VehicleModel{}, &warning);
    profile->profileId = suite.id;
    profile->name = displayName;
    profile->version = static_cast<int>(suite.version);
    profile->description = QString::fromStdString(value<std::string>(metadata, "description", ""));
    profile->suiteMetadata.suite_kind = value<std::string>(metadata, "suite_kind", suiteKindForId(suite.id).toStdString());
    const YAML::Node condition = metadata["condition"];
    profile->suiteMetadata.condition_enabled = value<bool>(condition, "enabled", false);
    profile->suiteMetadata.pickup_distance_threshold_m = value<double>(condition, "pickup_distance_threshold_m", 0.5);
    profile->suiteMetadata.affected_directions.clear();
    if (condition && condition["affected_directions"] && condition["affected_directions"].IsSequence()) {
      for (const auto& direction : condition["affected_directions"])
        profile->suiteMetadata.affected_directions.push_back(direction.as<std::string>());
    } else profile->suiteMetadata.affected_directions.push_back("rear");

    const YAML::Node directions = protectionNode["body_3d"]["directions"];
    const auto readOffset = [&directions](const char* name) {
      ReferencePointConfig offset;
      const YAML::Node node = directions[name]["reference_point_offset"];
      offset.x = value<double>(node, "x", 0.0);
      offset.y = value<double>(node, "y", 0.0);
      offset.z = value<double>(node, "z", 0.0);
      return offset;
    };
    profile->frontReferenceOffset = readOffset("front");
    profile->rearReferenceOffset = readOffset("rear");
    profile->leftReferenceOffset = readOffset("left");
    profile->rightReferenceOffset = readOffset("right");
    // Vehicle-specific reference normalization is performed by MainWindow
    // after loading, because LocalSuiteStore deliberately has no hardware state.
    loadedPath_ = path; loadedDigests_.clear();
    for (const QString& file : kFiles) loadedDigests_.insert(file, digestFile(QDir(path).filePath(file)));
    if (error) error->clear(); return true;
  } catch (const std::exception& ex) { if (error) *error = QString::fromUtf8(ex.what()); return false; }
}

bool LocalSuiteStore::save(const Suite& suite, const Profile& profile,
    const forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot& filter,
    const forklift_perception_business::Forklift3DProtectionConfigSnapshot& protection,
    const forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot& evaluator,
    QString* error) {
  QString stagingPath;
  try {
    if (profile.suiteMetadata.condition_enabled) {
      QString metadataError;
      if (!ProfileModel::validate(profile, metadataError)) { if (error) *error = metadataError; return false; }
    }
    if (suite.id == "special_unloading" && profile.suiteMetadata.condition_enabled) {
      if (error) *error = QStringLiteral("卸货防护暂不允许自动启用"); return false;
    }
    for (const auto& direction : protection.directions) for (const auto& group : direction.groups)
      if (group.group_id.find("rotation__") == 0) { if (error) *error = QStringLiteral("不能持久化运行合成区域组"); return false; }
    std::string protectionError;
    if (!forklift_perception_business::protection_validation::validate(
            protection, &protectionError)) {
      if (error) *error = QStringLiteral("防护配置校验失败：%1")
          .arg(QString::fromStdString(protectionError));
      return false;
    }
    const QString path = suitePath(suite);
    if (path != loadedPath_) { if (error) *error = QStringLiteral("套件未加载或已切换"); return false; }
    for (const QString& file : kFiles) if (digestFile(QDir(path).filePath(file)) != loadedDigests_.value(file)) {
      if (error) *error = QStringLiteral("检测到外部修改：%1，已拒绝覆盖").arg(file); return false;
    }
    YAML::Node metadata = YAML::LoadFile(QDir(path).filePath(kFiles[0]).toStdString());
    YAML::Node filterNode = YAML::LoadFile(QDir(path).filePath(kFiles[1]).toStdString());
    YAML::Node protectionNode = YAML::LoadFile(QDir(path).filePath(kFiles[2]).toStdString());
    YAML::Node evaluatorNode = YAML::LoadFile(QDir(path).filePath(kFiles[3]).toStdString());
    metadata["description"] = profile.description.toStdString();
    metadata["display_name"] = profile.name.toStdString();
    metadata["suite_kind"] = profile.suiteMetadata.suite_kind.empty()
        ? suiteKindForId(suite.id).toStdString() : profile.suiteMetadata.suite_kind;
    metadata["condition"]["enabled"] = static_cast<bool>(profile.suiteMetadata.condition_enabled);
    metadata["condition"]["pickup_distance_threshold_m"] = profile.suiteMetadata.pickup_distance_threshold_m;
    YAML::Node affected(YAML::NodeType::Sequence);
    if (metadata["condition"]["affected_directions"]) affected.SetStyle(metadata["condition"]["affected_directions"].Style());
    for (const auto& direction : profile.suiteMetadata.affected_directions) affected.push_back(direction);
    metadata["condition"]["affected_directions"] = affected;
    filterNode["common"]["receive_timeout_ms"] = filter.sensor_receive_timeout_ms;
    filterNode["common"]["preserve_source_stamp"] = static_cast<bool>(filter.preserve_source_stamp);
    filterNode["fusion"]["topic"] = filter.fusion_topic;
    filterNode["fusion"]["rate_hz"] = filter.fusion_rate_hz;
    filterNode["fusion"]["freshness_timeout_ms"] = filter.fusion_freshness_timeout_ms;
    YAML::Node ground = filterNode["multiline"]["ground_filter"];
    ground["enabled"] = static_cast<bool>(filter.multiline.ground_filter_enabled);
    ground["fallback"] = filter.multiline.ground_filter_fallback;
    ground["seed_roi"]["min_x"] = filter.multiline.ground_seed_min_x; ground["seed_roi"]["max_x"] = filter.multiline.ground_seed_max_x;
    ground["seed_roi"]["min_y"] = filter.multiline.ground_seed_min_y; ground["seed_roi"]["max_y"] = filter.multiline.ground_seed_max_y; ground["seed_roi"]["seed_max_z_m"] = filter.multiline.ground_seed_max_z_m;
    ground["min_seed_points"] = filter.multiline.ground_min_seed_points; ground["max_tilt_deg"] = filter.multiline.ground_max_tilt_deg; ground["distance_threshold_m"] = filter.multiline.ground_distance_threshold_m; ground["removal_distance_m"] = filter.multiline.ground_removal_distance_m; ground["max_iterations"] = filter.multiline.ground_max_iterations;
    for (const auto& sensor : filter.multiline.sensors) {
      YAML::Node n = filterNode["multiline"][sensor.sensor_id];
      n["enabled"] = static_cast<bool>(sensor.enabled);
      n["fusion_enabled"] = static_cast<bool>(sensor.fusion_enabled);
      n["voxel_leaf_m"] = sensor.voxel_leaf_m;
      n["minimum_points_per_voxel"] = sensor.minimum_points_per_voxel;
      n["height_clip"]["enabled"] = static_cast<bool>(sensor.height_clip_enabled);
      n["height_clip"]["min_m"] = sensor.height_min_m;
      n["height_clip"]["max_m"] = sensor.height_max_m;
      n["range_clip"]["enabled"] = static_cast<bool>(sensor.range_clip_enabled);
      n["range_clip"]["min_x"] = sensor.range_min_x;
      n["range_clip"]["max_x"] = sensor.range_max_x;
      n["range_clip"]["min_y"] = sensor.range_min_y;
      n["range_clip"]["max_y"] = sensor.range_max_y;
    }
    for (const auto& sensor : filter.single_line) { YAML::Node n = filterNode["single_line"][sensor.sensor_id]; n["enabled"] = static_cast<bool>(sensor.enabled); n["fusion_enabled"] = static_cast<bool>(sensor.fusion_enabled); }
    updateProtectionNode(protectionNode, protection, profile);
    evaluatorNode["enabled"] = static_cast<bool>(evaluator.enabled);
    YAML::Node route = evaluatorNode["route_work"]; route["start_offset_m"] = evaluator.start_offset_m;
    auto writeZone = [](YAML::Node n, const forklift_perception_business::RouteZoneConfig& z) { n["length"] = z.length; n["width"] = z.width; n["height"] = z.height; n["offset"]["y"] = z.offset_y; n["offset"]["z"] = z.offset_z; };
    writeZone(route["stop_zone"], evaluator.stop_zone); writeZone(route["decel_zone"], evaluator.decel_zone);
    const QString staging = path + QStringLiteral(".training_staging");
    stagingPath = staging;
    QDir(staging).removeRecursively(); if (!QDir().mkpath(staging)) throw std::runtime_error("无法创建临时套件目录");
    const QVector<YAML::Node> nodes{metadata, filterNode, protectionNode, evaluatorNode};
    for (int i = 0; i < nodes.size(); ++i) {
      YAML::Emitter emitter;
      emitter << nodes[i];
      const YAML::Node parsed = YAML::Load(emitter.c_str());
      if (!parsed || !parsed.IsMap()) throw std::runtime_error("临时套件 YAML 校验失败");
      QFile out(QDir(staging).filePath(kFiles[i]));
      if (!out.open(QIODevice::WriteOnly)) throw std::runtime_error(out.errorString().toStdString());
      const QByteArray encoded = QByteArray(emitter.c_str());
      if (out.write(encoded) != encoded.size() || !out.flush())
        throw std::runtime_error(out.errorString().toStdString());
      out.close();
    }
    const QString backup = path + QStringLiteral(".training_backup"); QDir(backup).removeRecursively();
    if (!QDir().rename(path, backup) || !QDir().rename(staging, path)) { QDir().rename(backup, path); throw std::runtime_error("原子替换套件目录失败"); }
    QDir(backup).removeRecursively(); loadedDigests_.clear(); for (const QString& file : kFiles) loadedDigests_.insert(file, digestFile(QDir(path).filePath(file))); loadedPath_ = path;
    if (error) error->clear(); return true;
  } catch (const std::exception& ex) {
    if (!stagingPath.isEmpty()) QDir(stagingPath).removeRecursively();
    if (error) *error = QString::fromUtf8(ex.what());
    return false;
  }
}

void LocalSuiteStore::clearLoaded() { loadedPath_.clear(); loadedDigests_.clear(); }

}  // namespace forklift_perception_console
