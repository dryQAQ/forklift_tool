#include "ant_ui/perception/perception_profile_store.h"

#include "ant_ui/storage/remote_fs.h"

#include <QDir>
#include <QPointer>
#include <QTimer>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <QUuid>

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <exception>
#include <stdexcept>
#include <string>

namespace ant_ui
{
namespace perception
{
namespace
{

const char kProfileFile[] = "profile.yaml";
const char kFilterFile[] = "forklift_perception_filter.yaml";
const char kProtectionFile[] = "forklift_3d_protection.yaml";
const char kEvaluatorFile[] = "op_trajectory_evaluator_v2.yaml";
constexpr int kMaxSuiteFileBytes = 4 * 1024 * 1024;

bool fail(QString* error, const QString& text)
{
  if (error != nullptr)
  {
    *error = text;
  }
  return false;
}

QString joinPath(const QString& directory, const QString& name)
{
  if (directory.isEmpty())
  {
    return name;
  }
  if (directory.endsWith(QLatin1Char('/')))
  {
    return directory + name;
  }
  return directory + QLatin1Char('/') + name;
}

QString entryName(const QString& path)
{
  const QString cleaned = QDir::fromNativeSeparators(path);
  const int slash = cleaned.lastIndexOf(QLatin1Char('/'));
  return slash < 0 ? cleaned : cleaned.mid(slash + 1);
}

bool isUsableEntryName(const QString& name)
{
  return !name.isEmpty() && name != QLatin1String(".") && name != QLatin1String("..") &&
         !name.startsWith(QLatin1Char('.')) && !name.contains(QStringLiteral("复件"));
}

template <typename T>
T valueOr(const YAML::Node& node, const char* key, const T& fallback)
{
  try
  {
    if (node && node.IsMap())
    {
      const YAML::Node child = node[key];
      if (child && !child.IsNull())
      {
        return child.as<T>();
      }
    }
  }
  catch (...)
  {
  }
  return fallback;
}

QString textOr(const YAML::Node& node, const char* key, const QString& fallback)
{
  try
  {
    if (node && node.IsMap())
    {
      const YAML::Node child = node[key];
      if (child && !child.IsNull())
      {
        return QString::fromStdString(child.as<std::string>());
      }
    }
  }
  catch (...)
  {
  }
  return fallback;
}

double numberOr(const YAML::Node& node, const char* key, double fallback)
{
  return valueOr<double>(node, key, fallback);
}

bool boolOr(const YAML::Node& node, const char* key, bool fallback)
{
  return valueOr<bool>(node, key, fallback);
}

bool validSuiteId(const QString& id)
{
  static const QRegularExpression pattern(QStringLiteral("^[A-Za-z][A-Za-z0-9_-]{0,63}$"));
  return pattern.match(id).hasMatch();
}

QString directionLabel(const QString& id)
{
  if (id == QStringLiteral("front"))
  {
    return QStringLiteral("前方");
  }
  if (id == QStringLiteral("rear"))
  {
    return QStringLiteral("后方");
  }
  if (id == QStringLiteral("left"))
  {
    return QStringLiteral("左侧");
  }
  if (id == QStringLiteral("right"))
  {
    return QStringLiteral("右侧");
  }
  return id;
}

bool parseYamlMap(const QByteArray& bytes, const QString& label, YAML::Node* out, QString* error)
{
  if (bytes.size() > kMaxSuiteFileBytes)
  {
    return fail(error, QStringLiteral("%1 超过 4 MiB 上限").arg(label));
  }
  try
  {
    *out = YAML::Load(std::string(bytes.constData(), static_cast<std::size_t>(bytes.size())));
  }
  catch (const std::exception& exception)
  {
    return fail(error, QStringLiteral("%1 不是有效 YAML：%2")
                           .arg(label, QString::fromUtf8(exception.what())));
  }
  if (!*out || !out->IsMap())
  {
    return fail(error, QStringLiteral("%1 必须是 YAML 映射").arg(label));
  }
  if (error != nullptr)
  {
    error->clear();
  }
  return true;
}

QByteArray emitYaml(const YAML::Node& node, const QString& label, QString* error)
{
  YAML::Emitter emitter;
  emitter.SetIndent(2);
  emitter << node;
  if (!emitter.good())
  {
    fail(error, QStringLiteral("%1 写回 YAML 失败：%2")
                    .arg(label, QString::fromStdString(emitter.GetLastError())));
    return QByteArray();
  }
  const QByteArray bytes(emitter.c_str(), static_cast<int>(emitter.size()));
  YAML::Node parsed;
  QString verifyError;
  if (!parseYamlMap(bytes, label, &parsed, &verifyError))
  {
    fail(error, QStringLiteral("写回校验失败：%1").arg(verifyError));
    return QByteArray();
  }
  return bytes;
}

bool prepareRuntimeProfile(view::IRemoteFs* fs, const QString& path, const SuiteInfo& suite,
                           QByteArray* updated, QByteArray* expectedHash, QString* error)
{
  QString readError;
  const QByteArray original = fs->read(path, &readError);
  if (!readError.isEmpty())
  {
    return fail(error, QStringLiteral("读取 runtime.yaml 失败：%1").arg(readError));
  }

  if (original.size() > kMaxSuiteFileBytes)
  {
    return fail(error, QStringLiteral("runtime.yaml 超过 4 MiB 上限"));
  }
  const int bomSize = original.startsWith("\xef\xbb\xbf") ? 3 : 0;
  YAML::Node runtime;
  try
  {
    const auto documents = YAML::LoadAll(original.mid(bomSize).toStdString());
    if (documents.size() != 1 || !documents.front().IsMap())
    {
      return fail(error, QStringLiteral("runtime.yaml 必须包含一个 YAML 映射文档"));
    }
    runtime.reset(documents.front());
  }
  catch (const YAML::Exception& exception)
  {
    return fail(error, QStringLiteral("runtime.yaml 解析失败：%1").arg(QString::fromUtf8(exception.what())));
  }
  YAML::Node profiles = runtime;
  for (const char* key : {"business", "route_profile_selection", "profiles"})
  {
    YAML::Node child = profiles[key];
    if (!child.IsDefined() || child.IsNull())
    {
      profiles[key] = YAML::Node(YAML::NodeType::Map);
      child.reset(profiles[key]);
    }
    if (!child.IsMap())
    {
      return fail(error, QStringLiteral("runtime.yaml 的 %1 必须是 YAML 映射")
                             .arg(QString::fromLatin1(key)));
    }
    profiles.reset(child);
  }

  const std::string id = suite.id.toStdString();
  const YAML::Node existing = static_cast<const YAML::Node&>(profiles)[id];
  if (existing.IsDefined())
  {
    if (textOr(existing, "profile_id", QString()) == suite.id &&
        valueOr<quint32>(existing, "version", 0) == suite.version)
    {
      return true;
    }
    return fail(error, QStringLiteral("runtime.yaml 已有名为「%1」的其他路线映射").arg(suite.id));
  }

  YAML::Node addition;
  addition[id]["version"] = suite.version;
  addition[id]["profile_id"] = id;
  const QByteArray entry = emitYaml(addition, QStringLiteral("runtime.yaml"), error);
  if (entry.isEmpty()) return false;

  // 常规块映射直接插入新条目，保留原配置的注释、顺序和换行。
  if (profiles.size() != 0 && profiles.Style() != YAML::EmitterStyle::Flow)
  {
    const int mark = profiles.begin()->first.Mark().pos + bomSize;
    if (mark > 0 && mark < original.size())
    {
      const int lineStart = original.lastIndexOf('\n', mark - 1) + 1;
      const QByteArray indent = original.mid(lineStart, mark - lineStart);
      if (!indent.isEmpty() && indent == QByteArray(indent.size(), ' '))
      {
        const QByteArray newline = original.contains("\r\n") ? "\r\n" : "\n";
        QByteArray insertion;
        for (const QByteArray& line : entry.split('\n'))
        {
          insertion += indent + line + newline;
        }
        *updated = original;
        updated->insert(lineStart, insertion);
      }
    }
  }
  if (updated->isEmpty())
  {
    profiles[id] = addition[id];
    *updated = emitYaml(runtime, QStringLiteral("runtime.yaml"), error);
  }
  if (updated->isEmpty())
  {
    return false;
  }
  *expectedHash = view::LocalFs::sha256Of(original);
  return true;
}

/** @brief 读取可选的车端公共文件（calibration/runtime）；不存在或解析失败时返回 false。 */
bool readOptionalYaml(view::IRemoteFs* fs, const QString& path, YAML::Node* node)
{
  if (fs == nullptr)
  {
    return false;
  }
  QString readError;
  const QByteArray bytes = fs->read(path, &readError);
  if (!readError.isEmpty() || bytes.isEmpty() || bytes.size() > kMaxSuiteFileBytes)
  {
    return false;
  }
  try
  {
    *node = YAML::Load(std::string(bytes.constData(), static_cast<std::size_t>(bytes.size())));
  }
  catch (...)
  {
    return false;
  }
  return *node && node->IsMap();
}

/** @brief profile.yaml → SuiteInfo；profile_id 缺失时回退到目录名。 */
bool suiteInfoFromMetadata(const QByteArray& bytes, const QString& directoryName,
                           SuiteInfo* info, QString* error)
{
  YAML::Node metadata;
  if (!parseYamlMap(bytes, QStringLiteral("profile.yaml"), &metadata, error))
  {
    return false;
  }
  SuiteInfo parsed;
  parsed.id = textOr(metadata, "profile_id", QString()).trimmed();
  if (parsed.id.isEmpty())
  {
    parsed.id = directoryName.trimmed();
  }
  if (!validSuiteId(parsed.id))
  {
    return fail(error, QStringLiteral("profile.yaml 的 profile_id 不合法：%1").arg(parsed.id));
  }
  parsed.name = textOr(metadata, "display_name", QString()).trimmed();
  if (parsed.name.isEmpty())
  {
    parsed.name = textOr(metadata, "name", QString()).trimmed();
  }
  if (parsed.name.isEmpty())
  {
    parsed.name = parsed.id;
  }
  parsed.description = textOr(metadata, "description", QString());
  const int version = valueOr<int>(metadata, "version", 2);
  parsed.version = version > 0 ? static_cast<quint32>(version) : 2U;
  parsed.suiteKind = textOr(metadata, "suite_kind", QString()).trimmed();
  if (parsed.suiteKind.isEmpty())
  {
    parsed.suiteKind = QStringLiteral("base");
  }
  parsed.isTemplate = false;
  parsed.revision.clear();
  *info = parsed;
  if (error != nullptr)
  {
    error->clear();
  }
  return true;
}

bool isFilterSectionName(const QString& id)
{
  return id == QLatin1String("height_clip") || id == QLatin1String("range_clip") ||
         id == QLatin1String("ground_filter");
}

bool looksLikeSensorSection(const QString& id)
{
  return !id.isEmpty() && validSuiteId(id) && !isFilterSectionName(id);
}

BoxSpec boxFromNode(const YAML::Node& node, const QString& fallbackId)
{
  BoxSpec box;
  box.id = textOr(node, "id", QString()).trimmed();
  if (box.id.isEmpty())
  {
    box.id = fallbackId;
  }
  box.enabled = boolOr(node, "enabled", true);
  const YAML::Node center = node["center"];
  box.centerX = numberOr(center, "x", 0.0);
  box.centerY = numberOr(center, "y", 0.0);
  box.centerZ = numberOr(center, "z", 0.0);
  box.length = numberOr(node, "length", 0.0);
  box.width = numberOr(node, "width", 0.0);
  box.height = numberOr(node, "height", 0.0);
  box.recommendedSpeedKmh = numberOr(node, "recommended_speed_kmh", 1.0);
  return box;
}

void appendBoxes(const YAML::Node& group, const char* plural, const char* singular,
                 const QString& direction, const QString& groupId, const QString& kind,
                 QVector<BoxSpec>* out)
{
  const YAML::Node sequence = group[plural];
  int index = 0;
  auto fallbackId = [&direction, &groupId, &kind](int at) {
    return QStringLiteral("%1_%2_%3_%4").arg(direction, groupId, kind).arg(at);
  };
  if (sequence && sequence.IsSequence())
  {
    for (const YAML::Node& item : sequence)
    {
      out->append(boxFromNode(item, fallbackId(index)));
      ++index;
    }
    return;
  }
  const YAML::Node one = group[singular];
  if (one && one.IsMap())
  {
    out->append(boxFromNode(one, fallbackId(0)));
  }
}

/** @brief 将过滤 YAML 的雷达启用/融合开关与公共标定/运行话题投影到配置模型。 */
void parseFilterInto(const YAML::Node& filter, const YAML::Node& calibration,
                     const YAML::Node& runtime, PerceptionConfig* config, bool preview = false)
{
  const YAML::Node multiline = filter["multiline"];
  const YAML::Node single = filter["single_line"];
  const YAML::Node calibrationSensors = calibration["sensors"];
  const YAML::Node runtimeSensors = runtime["sensors"];

  QStringList sensorIds;
  QSet<QString> seen;
  auto addId = [&sensorIds, &seen](const QString& id) {
    if (!looksLikeSensorSection(id) || seen.contains(id))
    {
      return;
    }
    seen.insert(id);
    sensorIds.append(id);
  };
  if (!preview && calibrationSensors && calibrationSensors.IsMap())
  {
    for (const auto& item : calibrationSensors)
    {
      try
      {
        addId(QString::fromStdString(item.first.as<std::string>()));
      }
      catch (...)
      {
      }
    }
  }
  auto appendSectionIds = [&addId](const YAML::Node& section) {
    if (!section || !section.IsMap())
    {
      return;
    }
    for (const auto& item : section)
    {
      try
      {
        addId(QString::fromStdString(item.first.as<std::string>()));
      }
      catch (...)
      {
      }
    }
  };
  appendSectionIds(multiline);
  appendSectionIds(single);

  for (const QString& id : sensorIds)
  {
    SensorSpec sensor;
    sensor.id = id;
    sensor.label = id;
    std::string key = id.toStdString();
    YAML::Node settings;
    if (multiline && multiline.IsMap() && multiline[key] && multiline[key].IsMap())
    {
      settings = multiline[key];
    }
    else if (single && single.IsMap() && single[key] && single[key].IsMap())
    {
      settings = single[key];
    }
    sensor.enabled = boolOr(settings, "enabled", true);
    sensor.fusionEnabled = boolOr(settings, "fusion_enabled", true);

    QString output;
    if (runtimeSensors && runtimeSensors.IsMap())
    {
      output = textOr(runtimeSensors[key], "output_topic", QString()).trimmed();
    }
    if (!preview && output.isEmpty())
    {
      output = QStringLiteral("/forklift_perception/%1/filtered").arg(id);
    }
    QString input;
    if (calibrationSensors && calibrationSensors.IsMap() && calibrationSensors[key])
    {
      input = textOr(calibrationSensors[key], "topic", QString()).trimmed();
    }
    if (!preview && input.isEmpty())
    {
      input = output;
    }
    sensor.inputTopic = input;
    sensor.outputTopic = output;
    config->sensors.append(sensor);
  }
}

void parseProtectionInto(const YAML::Node& protection, PerceptionConfig* config)
{
  const YAML::Node body = protection["body_3d"];
  const YAML::Node directions = body["directions"];
  if (!directions || !directions.IsMap())
  {
    return;
  }
  for (const auto& item : directions)
  {
    try
    {
      DirectionSpec direction;
      direction.id = QString::fromStdString(item.first.as<std::string>());
      direction.label = directionLabel(direction.id);
      direction.enabled = boolOr(item.second, "enabled", true);
      const YAML::Node groups = item.second["groups"];
      if (groups && groups.IsMap())
      {
        for (const auto& groupItem : groups)
        {
          RegionGroupSpec group;
          group.id = QString::fromStdString(groupItem.first.as<std::string>());
          group.enabled = boolOr(groupItem.second, "enabled", true);
          group.cloudSource = textOr(groupItem.second, "cloud_source", QStringLiteral("fused"));
          appendBoxes(groupItem.second, "decel_boxes", "decel_box", direction.id, group.id,
                      QStringLiteral("decel"), &group.decelBoxes);
          appendBoxes(groupItem.second, "stop_boxes", "stop_box", direction.id, group.id,
                      QStringLiteral("stop"), &group.stopBoxes);
          direction.groups.append(group);
        }
      }
      config->directions.append(direction);
    }
    catch (const std::exception&)
    {
      continue;
    }
  }
}

void parseEvaluatorInto(const YAML::Node& evaluator, PerceptionConfig* config)
{
  RouteSpec route;
  const YAML::Node work = evaluator["route_work"];
  route.enabled = boolOr(evaluator, "enabled", true);
  route.startOffset = numberOr(work, "start_offset_m", 0.0);
  auto applyZone = [](const YAML::Node& zoneNode, const QString& id, RouteZoneSpec* zone) {
    zone->enabled = true;
    zone->cloudSource = QStringLiteral("fused");
    if (!zoneNode || !zoneNode.IsMap())
    {
      return;
    }
    BoxSpec box;
    box.id = id;
    box.enabled = true;
    box.centerX = 0.0;
    const YAML::Node offset = zoneNode["offset"];
    box.centerY = numberOr(offset, "y", 0.0);
    box.centerZ = numberOr(offset, "z", 0.0);
    box.length = numberOr(zoneNode, "length", 0.0);
    box.width = numberOr(zoneNode, "width", 0.0);
    box.height = numberOr(zoneNode, "height", 0.0);
    box.recommendedSpeedKmh = 1.0;
    zone->boxes.append(box);
  };
  applyZone(work ? work["stop_zone"] : YAML::Node(), QStringLiteral("route_stop"),
            &route.stopZone);
  applyZone(work ? work["decel_zone"] : YAML::Node(), QStringLiteral("route_decel"),
            &route.decelZone);
  config->route = route;
}

void writeBoxNode(YAML::Node node, const BoxSpec& box)
{
  node["id"] = box.id.toStdString();
  node["enabled"] = box.enabled;
  node["center"]["x"] = box.centerX;
  node["center"]["y"] = box.centerY;
  node["center"]["z"] = box.centerZ;
  node["length"] = box.length;
  node["width"] = box.width;
  node["height"] = box.height;
  node["recommended_speed_kmh"] = box.recommendedSpeedKmh;
}

void replaceBoxNodes(YAML::Node group, const char* plural, const char* singular,
                     const QVector<BoxSpec>& boxes)
{
  const YAML::Node existingSequence = group[plural];
  const YAML::Node existingSingular = group[singular];
  const bool keepSequence = existingSequence && existingSequence.IsSequence();
  if (!keepSequence && boxes.size() == 1U && existingSingular && existingSingular.IsMap())
  {
    YAML::Node item = existingSingular;
    writeBoxNode(item, boxes.front());
    group.remove(plural);
    group[singular] = item;
    return;
  }
  YAML::Node updated(YAML::NodeType::Sequence);
  for (int index = 0; index < boxes.size(); ++index)
  {
    YAML::Node item;
    if (keepSequence && index < static_cast<int>(existingSequence.size()))
    {
      item = existingSequence[index];
    }
    else if (!keepSequence && index == 0 && existingSingular && existingSingular.IsMap())
    {
      item = existingSingular;
    }
    else
    {
      item = YAML::Node(YAML::NodeType::Map);
    }
    if (!item || !item.IsMap())
    {
      item = YAML::Node(YAML::NodeType::Map);
    }
    writeBoxNode(item, boxes.at(index));
    updated.push_back(item);
  }
  group.remove(singular);
  group[plural] = updated;
}

void ensureMapNode(YAML::Node parent, const std::string& key, YAML::Node* child)
{
  YAML::Node node = parent[key];
  if (!node || !node.IsMap())
  {
    parent[key] = YAML::Node(YAML::NodeType::Map);
    node = parent[key];
  }
  *child = node;
}

void writeIdentity(YAML::Node node, const SuiteInfo& suite)
{
  if (!node || !node.IsMap())
  {
    return;
  }
  if (node["profile_id"])
  {
    node["profile_id"] = suite.id.toStdString();
  }
  if (node["version"])
  {
    node["version"] = static_cast<unsigned int>(suite.version);
  }
}

void updateMetadata(YAML::Node metadata, const SuiteInfo& suite)
{
  metadata["profile_id"] = suite.id.toStdString();
  metadata["version"] = static_cast<unsigned int>(suite.version);
  metadata["display_name"] = suite.name.toStdString();
  if (metadata["name"])
  {
    metadata["name"] = suite.name.toStdString();
  }
  metadata["description"] = suite.description.toStdString();
  metadata["suite_kind"] = (suite.suiteKind.isEmpty() ? QStringLiteral("base") : suite.suiteKind)
                               .toStdString();
}

void setSensorSwitches(YAML::Node node, const SensorSpec& sensor)
{
  node["enabled"] = sensor.enabled;
  node["fusion_enabled"] = sensor.fusionEnabled;
}

void updateFilter(YAML::Node filter, const PerceptionConfig& config)
{
  writeIdentity(filter, config.suite);
  YAML::Node multiline = filter["multiline"];
  YAML::Node single = filter["single_line"];
  for (const SensorSpec& sensor : config.sensors)
  {
    const std::string key = sensor.id.toStdString();
    // 直接改命中的 YAML 子节点。不要先赋给默认构造的 YAML::Node 再写：
    // 该 yaml-cpp 版本的 Node 赋值对单行 flow map 的子节点会变成断开连接的副本。
    bool updated = false;
    if (multiline && multiline.IsMap())
    {
      YAML::Node candidate = multiline[key];
      if (candidate && candidate.IsMap() && !isFilterSectionName(sensor.id))
      {
        setSensorSwitches(candidate, sensor);
        updated = true;
      }
    }
    if (!updated && single && single.IsMap())
    {
      YAML::Node candidate = single[key];
      if (candidate && candidate.IsMap())
      {
        setSensorSwitches(candidate, sensor);
        updated = true;
      }
    }
    if (!updated)
    {
      if (!single || !single.IsMap())
      {
        filter["single_line"] = YAML::Node(YAML::NodeType::Map);
        single = filter["single_line"];
      }
      single[key] = YAML::Node(YAML::NodeType::Map);
      YAML::Node candidate = single[key];
      setSensorSwitches(candidate, sensor);
    }
  }
}

void updateProtection(YAML::Node protection, const PerceptionConfig& config)
{
  writeIdentity(protection, config.suite);
  YAML::Node body;
  ensureMapNode(protection, "body_3d", &body);
  YAML::Node directions;
  ensureMapNode(body, "directions", &directions);
  for (const DirectionSpec& direction : config.directions)
  {
    YAML::Node directionNode;
    ensureMapNode(directions, direction.id.toStdString(), &directionNode);
    directionNode["enabled"] = direction.enabled;
    YAML::Node groups;
    ensureMapNode(directionNode, "groups", &groups);
    for (const RegionGroupSpec& group : direction.groups)
    {
      YAML::Node groupNode;
      ensureMapNode(groups, group.id.toStdString(), &groupNode);
      groupNode["enabled"] = group.enabled;
      groupNode["cloud_source"] = group.cloudSource.toStdString();
      replaceBoxNodes(groupNode, "decel_boxes", "decel_box", group.decelBoxes);
      replaceBoxNodes(groupNode, "stop_boxes", "stop_box", group.stopBoxes);
    }
  }
}

bool writeZone(YAML::Node parent, const std::string& key, const QString& zoneLabel,
               const RouteZoneSpec& zone, QString* error)
{
  if (zone.boxes.size() != 1)
  {
    return fail(error, QStringLiteral("写回失败：路线%1必须且只能有一个框（当前 %2 个），"
                                      "evaluator YAML 只有一个区域几何")
                           .arg(zoneLabel)
                           .arg(zone.boxes.size()));
  }
  YAML::Node zoneNode;
  ensureMapNode(parent, key, &zoneNode);
  const BoxSpec& box = zone.boxes.front();
  zoneNode["length"] = box.length;
  zoneNode["width"] = box.width;
  zoneNode["height"] = box.height;
  YAML::Node offset;
  ensureMapNode(zoneNode, "offset", &offset);
  offset["y"] = box.centerY;
  offset["z"] = box.centerZ;
  return true;
}

bool updateEvaluator(YAML::Node evaluator, const PerceptionConfig& config, QString* error)
{
  evaluator["enabled"] = config.route.enabled;
  YAML::Node route;
  ensureMapNode(evaluator, "route_work", &route);
  route["start_offset_m"] = config.route.startOffset;
  if (!writeZone(route, "stop_zone", QStringLiteral("停车区"), config.route.stopZone, error))
  {
    return false;
  }
  return writeZone(route, "decel_zone", QStringLiteral("减速区"), config.route.decelZone, error);
}

QHash<QString, QByteArray> synthesizedTemplates(const PerceptionConfig& config)
{
  QHash<QString, QByteArray> files;
  QByteArray bytes;
  {
    YAML::Node node(YAML::NodeType::Map);
    node["schema_version"] = 2;
    node["profile_id"] = config.suite.id.toStdString();
    node["display_name"] = config.suite.name.toStdString();
    node["version"] = static_cast<unsigned int>(config.suite.version);
    node["description"] = config.suite.description.toStdString();
    YAML::Emitter emitter;
    emitter << node;
    bytes = QByteArray(emitter.c_str(), static_cast<int>(emitter.size()));
    files.insert(QString::fromLatin1(kProfileFile), bytes);
  }
  {
    YAML::Node node(YAML::NodeType::Map);
    node["schema_version"] = 2;
    node["profile_id"] = config.suite.id.toStdString();
    node["version"] = static_cast<unsigned int>(config.suite.version);
    node["base_frame"] = "base_link";
    node["multiline"] = YAML::Node(YAML::NodeType::Map);
    node["single_line"] = YAML::Node(YAML::NodeType::Map);
    YAML::Emitter emitter;
    emitter.SetIndent(2);
    emitter << node;
    bytes = QByteArray(emitter.c_str(), static_cast<int>(emitter.size()));
    files.insert(QString::fromLatin1(kFilterFile), bytes);
  }
  {
    YAML::Node node(YAML::NodeType::Map);
    node["schema_version"] = 2;
    node["profile_id"] = config.suite.id.toStdString();
    node["version"] = static_cast<unsigned int>(config.suite.version);
    node["base_frame"] = "base_link";
    node["body_3d"] = YAML::Node(YAML::NodeType::Map);
    node["body_3d"]["directions"] = YAML::Node(YAML::NodeType::Map);
    YAML::Emitter emitter;
    emitter.SetIndent(2);
    emitter << node;
    bytes = QByteArray(emitter.c_str(), static_cast<int>(emitter.size()));
    files.insert(QString::fromLatin1(kProtectionFile), bytes);
  }
  {
    YAML::Node node(YAML::NodeType::Map);
    node["schema_version"] = 2;
    node["enabled"] = config.route.enabled;
    node["base_frame"] = "base_link";
    node["route_work"] = YAML::Node(YAML::NodeType::Map);
    YAML::Emitter emitter;
    emitter.SetIndent(2);
    emitter << node;
    bytes = QByteArray(emitter.c_str(), static_cast<int>(emitter.size()));
    files.insert(QString::fromLatin1(kEvaluatorFile), bytes);
  }
  return files;
}

}  // namespace

PerceptionProfileStore::PerceptionProfileStore(view::IRemoteFs* fs,
                                               const QString& perceptionRoot)
  : fs_(fs)
{
  QString cleaned = QDir::cleanPath(QDir::fromNativeSeparators(perceptionRoot.trimmed()));
  if (cleaned == QLatin1String("."))
  {
    cleaned.clear();
  }
  root_ = cleaned;
}

QStringList PerceptionProfileStore::fileNames()
{
  return QStringList() << QString::fromLatin1(kProfileFile)
                       << QString::fromLatin1(kFilterFile)
                       << QString::fromLatin1(kProtectionFile)
                       << QString::fromLatin1(kEvaluatorFile);
}

QString PerceptionProfileStore::profilesRoot() const
{
  return joinPath(root_, QStringLiteral("profiles"));
}

QString PerceptionProfileStore::suiteFolderName(const QString& suiteId, quint32 version)
{
  return QStringLiteral("%1_v%2").arg(suiteId).arg(version);
}

namespace
{
// A short queue avoids monopolizing the file channel while maps and models are loading.
// The owning page destroys the context on a selection, session or directory change.
struct PreviewReads : std::enable_shared_from_this<PreviewReads>
{
  view::IRemoteFs* fs{nullptr};
  QPointer<QObject> guard;
  QStringList paths;
  int next{0};
  int remaining{0};
  std::function<void(const QString&, bool, const QByteArray&, const QString&)> consume;
  std::function<void()> complete;

  void start()
  {
    remaining = paths.size();
    if (!remaining)
    {
      complete();
      return;
    }
    for (int i = 0; i < qMin(3, paths.size()); ++i)
      readNext();
  }

  void readNext()
  {
    if (!guard || next >= paths.size()) return;
    const QString path = paths.at(next++);
    auto self = shared_from_this();
    fs->readAsync(path, [self, path](bool ok, const QByteArray& data, const QString& error) {
      if (!self->guard) return;
      self->consume(path, ok, data, error);
      if (--self->remaining == 0)
        self->complete();
      else if (self->next < self->paths.size())
        QTimer::singleShot(0, self->guard, [self]() { self->readNext(); });
    });
  }
};

int indexedSuite(const YAML::Node& index, const QVector<SuiteInfo>& suites)
{
  if (index.IsMap())
  {
    for (const char* key : {"active", "default"})
    {
      const YAML::Node entry = index[key];
      const QString id = textOr(entry, "profile_id", {}).trimmed();
      const quint32 version = valueOr<quint32>(entry, "version", 0);
      for (int i = 0; i < suites.size(); ++i)
        if (suites[i].id == id && suites[i].version == version) return i;
    }
  }
  return suites.isEmpty() ? -1 : 0;
}

// Keep scalar presence and source paths separate from editable model defaults.
void collectFields(const YAML::Node& node, const QString& path, ProfilePreview::Fields* out,
                   int depth = 0)
{
  if (depth > 16 || out->size() > 10000)
    throw std::runtime_error("YAML structure too large");
  if (node.IsMap())
  {
    for (const auto& pair : node)
    {
      const QString key = QString::fromStdString(pair.first.as<std::string>());
      collectFields(pair.second, path.isEmpty() ? key : path + '.' + key, out, depth + 1);
    }
  }
  else if (node.IsSequence())
  {
    QStringList values;
    for (std::size_t i = 0; i < node.size(); ++i)
    {
      if (node[i].IsScalar())
        values << QString::fromStdString(node[i].Scalar());
      else
        collectFields(node[i], path + QStringLiteral("[%1]").arg(i), out, depth + 1);
    }
    if (!values.isEmpty()) out->insert(path, values.join(QStringLiteral("、")));
  }
  else if (node.IsScalar())
    out->insert(path, QString::fromStdString(node.Scalar()));
}
}  // namespace

void PerceptionProfileStore::listPreviewAsync(QObject* context, CatalogCallback done) const
{
  const QPointer<QObject> guard(context);
  if (!fs_ || root_.isEmpty())
    return done({}, -1, QStringLiteral("车体文件服务或感知目录不可用"));
  const QString directory = profilesRoot();
  const QString indexPath = joinPath(root_, QStringLiteral("profile_index.yaml"));
  fs_->listEntriesAsync(directory, [guard, fs = fs_, directory, indexPath, done](
      bool ok, const QList<view::FileEntry>& entries, const QString& error) {
    if (!guard) return;
    if (!ok) return done({}, -1, error.isEmpty() ? QStringLiteral("无法读取套件目录") : error);
    struct Catalog
    {
      QVector<SuiteInfo> suites;
      YAML::Node index;
      QString warning;
    };
    auto result = std::make_shared<Catalog>();
    auto reads = std::make_shared<PreviewReads>();
    reads->fs = fs;
    reads->guard = guard;
    reads->paths << indexPath;
    for (const auto& entry : entries)
    {
      const QString name = entryName(entry.path);
      if (entry.isDirectory && isUsableEntryName(name))
        reads->paths << joinPath(directory, name + QStringLiteral("/profile.yaml"));
    }
    reads->consume = [result, indexPath](const QString& path, bool ok, const QByteArray& data,
                                        const QString& error) {
      if (path == indexPath)
      {
        if (ok) parseYamlMap(data, path, &result->index, nullptr);
        return;
      }
      const QString folder = path.section('/', -2, -2);
      SuiteInfo info;
      QString why = error;
      if (!ok || !suiteInfoFromMetadata(data, folder, &info, &why))
      {
        if (result->warning.isEmpty())
          result->warning = QStringLiteral("%1/profile.yaml 读取失败 %2").arg(folder, why);
        return;
      }
      info.sourceName = folder;
      result->suites.append(info);
    };
    reads->complete = [result, done]() {
      auto& suites = result->suites;
      std::sort(suites.begin(), suites.end(), [](const SuiteInfo& a, const SuiteInfo& b) {
        return a.sourceName < b.sourceName;
      });
      if (suites.isEmpty() && result->warning.isEmpty())
        result->warning = QStringLiteral("目录中没有有效套件");
      done(suites, indexedSuite(result->index, suites), result->warning);
    };
    reads->start();
  });
}

void PerceptionProfileStore::loadPreviewAsync(QObject* context, const SuiteInfo& suite,
                                              PreviewCallback done) const
{
  const QPointer<QObject> guard(context);
  if (!fs_ || root_.isEmpty() || !isUsableEntryName(suite.sourceName) ||
      suite.sourceName != entryName(suite.sourceName))
    return done({}, QStringLiteral("套件目录不可用"));
  const QString directory = joinPath(profilesRoot(), suite.sourceName);
  fs_->listEntriesAsync(directory, [guard, fs = fs_, root = root_, directory, suite, done](
      bool ok, const QList<view::FileEntry>& entries, const QString& error) {
    if (!guard) return;
    if (!ok) return done({}, error.isEmpty() ? QStringLiteral("套件目录读取失败") : error);
    const auto names = PerceptionProfileStore::fileNames();
    QSet<QString> files;
    for (const auto& entry : entries)
      if (!entry.isDirectory) files.insert(entryName(entry.path));
    if (!files.contains(names.first()))
      return done({}, QStringLiteral("缺少 profile.yaml，请刷新套件库"));

    struct Documents
    {
      ProfilePreview preview;
      YAML::Node filter, protection, evaluator, calibration, runtime;
      QString error;
    };
    auto docs = std::make_shared<Documents>();
    auto reads = std::make_shared<PreviewReads>();
    reads->fs = fs;
    reads->guard = guard;
    for (const auto& name : names)
      if (files.contains(name)) reads->paths << joinPath(directory, name);
    if (files.contains(names[1]))
      reads->paths << joinPath(root, QStringLiteral("calibration/sensors.yaml"))
                   << joinPath(root, QStringLiteral("runtime.yaml"));

    reads->consume = [docs, suite, names](const QString& path, bool ok,
                                         const QByteArray& data, const QString& error) {
      if (!docs->error.isEmpty()) return;
      const QString name = entryName(path);
      const int index = names.indexOf(name);
      if (index < 0)
      {
        YAML::Node common;
        if (ok && parseYamlMap(data, name, &common, nullptr))
        {
          if (name == QLatin1String("runtime.yaml")) docs->runtime = common;
          else docs->calibration = common;
        }
        return;
      }
      if (!ok)
      {
        docs->error = QStringLiteral("读取 %1 失败 %2").arg(name, error);
        return;
      }
      auto& result = docs->preview;
      YAML::Node metadata;
      YAML::Node* nodes[] = {&metadata, &docs->filter, &docs->protection, &docs->evaluator};
      ProfilePreview::Fields* fields[] = {&result.metadata, &result.filter,
                                         &result.protection, &result.evaluator};
      if (!parseYamlMap(data, name, nodes[index], &docs->error)) return;
      try
      {
        collectFields(*nodes[index], {}, fields[index]);
        if (index == 0)
        {
          auto& info = result.config.suite;
          if (!suiteInfoFromMetadata(data, suite.sourceName, &info, &docs->error)) return;
          info.sourceName = suite.sourceName;
          if (info.id != suite.id || info.version != suite.version)
            docs->error = QStringLiteral("套件编号或版本已变化，请刷新套件库");
        }
      }
      catch (const std::exception& e)
      {
        docs->error = name + QStringLiteral(" 解析失败 ") + QString::fromUtf8(e.what());
      }
    };
    reads->complete = [docs, done]() {
      if (!docs->error.isEmpty()) return done({}, docs->error);
      auto& config = docs->preview.config;
      config.route.enabled = false;
      try
      {
        if (docs->filter.IsMap())
          parseFilterInto(docs->filter, docs->calibration, docs->runtime, &config, true);
        if (docs->protection.IsMap())
        {
          docs->preview.protectionEnabled = boolOr(docs->protection["body_3d"], "enabled", true);
          parseProtectionInto(docs->protection, &config);
        }
        if (docs->evaluator.IsMap())
        {
          parseEvaluatorInto(docs->evaluator, &config);
          // 静态套件没有路线采样点。沿 base_link 的 X 轴从起点依次布置停车区和减速区。
          auto& route = config.route;
          double start = route.startOffset;
          for (auto* zone : {&route.stopZone, &route.decelZone})
          {
            for (auto& box : zone->boxes)
            {
              box.centerX = start + 0.5 * box.length;
              start += box.length;
            }
          }
        }
      }
      catch (const std::exception& e)
      {
        return done({}, QStringLiteral("套件解析失败 %1").arg(QString::fromUtf8(e.what())));
      }
      done(docs->preview, {});
    };
    reads->start();
  });
}

bool PerceptionProfileStore::list(QVector<SuiteInfo>* suites, QString* error) const
{
  if (suites == nullptr)
  {
    return fail(error, QStringLiteral("内部错误：套件列表输出为空"));
  }
  suites->clear();
  if (error != nullptr)
  {
    error->clear();
  }
  if (fs_ == nullptr)
  {
    return fail(error, QStringLiteral("车体文件服务不可用（未连接车体）"));
  }
  if (root_.isEmpty())
  {
    return fail(error, QStringLiteral("感知配置目录为空，无法读取 profiles"));
  }
  if (!fs_->exists(profilesRoot()))
  {
    return true;  // 还没有 profiles 目录 = 空套件库，不当作错误。
  }
  QList<view::FileEntry> entries;
  QString listError;
  if (!fs_->listEntries(profilesRoot(), &entries, &listError))
  {
    return fail(error, QStringLiteral("读取套件目录失败（%1）：%2")
                           .arg(profilesRoot(),
                                listError.isEmpty() ? QStringLiteral("未知错误") : listError));
  }
  std::sort(entries.begin(), entries.end(),
            [](const view::FileEntry& left, const view::FileEntry& right) {
              return left.path < right.path;
            });
  QSet<QString> seenIds;
  QString firstWarning;
  for (const view::FileEntry& entry : entries)
  {
    if (!entry.isDirectory)
    {
      continue;
    }
    const QString name = entryName(entry.path);
    if (!isUsableEntryName(name))
    {
      continue;
    }
    const QString directory = joinPath(profilesRoot(), name);
    QString readError;
    const QByteArray metadata = fs_->read(joinPath(directory, QString::fromLatin1(kProfileFile)),
                                           &readError);
    if (!readError.isEmpty())
    {
      continue;  // 没有 profile.yaml 的目录不是套件目录。
    }
    SuiteInfo info;
    QString parseError;
    if (!suiteInfoFromMetadata(metadata, name, &info, &parseError))
    {
      if (firstWarning.isEmpty())
      {
        firstWarning = QStringLiteral("%1：%2").arg(name, parseError);
      }
      continue;
    }
    if (seenIds.contains(info.id))
    {
      if (firstWarning.isEmpty())
      {
        firstWarning = QStringLiteral("profiles 中存在重复的 profile_id：%1").arg(info.id);
      }
      continue;
    }
    info.sourceName = name;
    seenIds.insert(info.id);
    suites->append(info);
  }
  std::sort(suites->begin(), suites->end(),
            [](const SuiteInfo& left, const SuiteInfo& right) { return left.id < right.id; });
  if (error != nullptr && !firstWarning.isEmpty())
  {
    *error = firstWarning;
  }
  return true;
}

QString PerceptionProfileStore::suiteDirectory(const QString& suiteId) const
{
  if (fs_ == nullptr || root_.isEmpty() || suiteId.isEmpty() ||
      !fs_->exists(profilesRoot()))
  {
    return QString();
  }
  QList<view::FileEntry> entries;
  if (!fs_->listEntries(profilesRoot(), &entries, nullptr))
  {
    return QString();
  }
  for (const view::FileEntry& entry : entries)
  {
    if (!entry.isDirectory)
    {
      continue;
    }
    const QString name = entryName(entry.path);
    if (!isUsableEntryName(name))
    {
      continue;
    }
    const QString directory = joinPath(profilesRoot(), name);
    QString readError;
    const QByteArray metadata = fs_->read(joinPath(directory, QString::fromLatin1(kProfileFile)),
                                           &readError);
    if (!readError.isEmpty())
    {
      continue;
    }
    YAML::Node node;
    QString parseError;
    if (!parseYamlMap(metadata, QStringLiteral("profile.yaml"), &node, &parseError))
    {
      continue;
    }
    const QString id = textOr(node, "profile_id", name).trimmed();
    if (id == suiteId)
    {
      return directory;
    }
  }
  return QString();
}

bool PerceptionProfileStore::load(const QString& suiteId, PerceptionConfig* config,
                                  QString* error) const
{
  if (config == nullptr)
  {
    return fail(error, QStringLiteral("内部错误：套件配置输出为空"));
  }
  if (fs_ == nullptr)
  {
    return fail(error, QStringLiteral("车体文件服务不可用（未连接车体）"));
  }
  const QString directory = suiteDirectory(suiteId);
  if (directory.isEmpty())
  {
    return fail(error, QStringLiteral("perception/profiles 下没有 id 为「%1」的套件目录")
                           .arg(suiteId));
  }

  const QStringList names = fileNames();
  // profile.yaml 是套件身份的必需文件；工况套件（天气过滤、自转补充防护等）只落盘
  // 自己覆盖的组件，filter/protection/evaluator 缺席时按空组件处理，不能因此判定
  // 整个套件损坏而拒绝载入属性栏。
  QString readError;
  const QByteArray metadataBytes =
      fs_->read(joinPath(directory, names.at(0)), &readError);
  if (!readError.isEmpty())
  {
    return fail(error, QStringLiteral("读取套件 %1 的 %2 失败：%3")
                           .arg(suiteId, names.at(0), readError));
  }
  SuiteInfo info;
  QString parseError;
  if (!suiteInfoFromMetadata(metadataBytes, entryName(directory), &info, &parseError))
  {
    return fail(error, parseError);
  }
  if (info.id != suiteId)
  {
    return fail(error, QStringLiteral("套件目录 %1 的 profile_id=%2 与请求的 %3 不一致")
                           .arg(entryName(directory), info.id, suiteId));
  }

  YAML::Node filter;
  YAML::Node protection;
  YAML::Node evaluator;
  bool hasFilter = false;
  bool hasProtection = false;
  bool hasEvaluator = false;
  const auto readOptional = [this, &directory, &names, error](int index, YAML::Node* node,
                                                              bool* present) {
    *present = false;
    const QString& name = names.at(index);
    const QString path = joinPath(directory, name);
    if (!fs_->exists(path))
    {
      if (error != nullptr)
      {
        error->clear();
      }
      return true;
    }
    QString optionalError;
    const QByteArray bytes = fs_->read(path, &optionalError);
    if (!optionalError.isEmpty())
    {
      return fail(error, QStringLiteral("读取套件文件 %1 失败：%2").arg(name, optionalError));
    }
    if (!parseYamlMap(bytes, name, node, error))
    {
      return false;
    }
    *present = true;
    return true;
  };
  if (!readOptional(1, &filter, &hasFilter) ||
      !readOptional(2, &protection, &hasProtection) ||
      !readOptional(3, &evaluator, &hasEvaluator))
  {
    return false;
  }

  // calibration/runtime 是 perception 目录的公共文件，不属于单个套件。缺失时仍可
  // 读套件本身，只是话题显示退回默认值，不阻断编辑。
  YAML::Node calibration;
  YAML::Node runtime;
  readOptionalYaml(fs_, joinPath(root_, QStringLiteral("calibration/sensors.yaml")),
                   &calibration);
  readOptionalYaml(fs_, joinPath(root_, QStringLiteral("runtime.yaml")), &runtime);

  PerceptionConfig parsed;
  parsed.schemaVersion = kPerceptionModelSchema;
  parsed.suite = info;
  parsed.suite.sourceName = entryName(directory);
  parsed.configRevision.clear();
  if (hasFilter)
  {
    parseFilterInto(filter, calibration, runtime, &parsed);
  }
  if (hasProtection)
  {
    parseProtectionInto(protection, &parsed);
  }
  if (hasEvaluator)
  {
    parseEvaluatorInto(evaluator, &parsed);
  }
  else
  {
    // 没有 evaluator 文件时不能显示成“路线功能已启用、但没有框”的有效配置。
    parsed.route.enabled = false;
  }

  // 保持 YAML 文件中的 id/名称一致；metadata 是身份与说明的权威来源。
  parsed.suite.id = info.id;
  parsed.suite.name = info.name;
  parsed.suite.description = info.description;
  parsed.suite.version = info.version;
  parsed.suite.suiteKind = info.suiteKind;
  parsed.suite.isTemplate = false;
  *config = parsed;
  if (error != nullptr)
  {
    error->clear();
  }
  return true;
}

bool PerceptionProfileStore::readSuiteFiles(const QString& suiteId,
                                            QHash<QString, QByteArray>* files,
                                            QString* error) const
{
  if (files == nullptr)
  {
    return fail(error, QStringLiteral("内部错误：套件文件输出为空"));
  }
  files->clear();
  if (fs_ == nullptr)
  {
    return fail(error, QStringLiteral("车体文件服务不可用（未连接车体）"));
  }
  const QString directory = suiteDirectory(suiteId);
  if (directory.isEmpty())
  {
    return fail(error, QStringLiteral("perception/profiles 下没有 id 为「%1」的套件目录")
                           .arg(suiteId));
  }
  for (const QString& name : fileNames())
  {
    const QString path = joinPath(directory, name);
    if (!fs_->exists(path))
    {
      // 工况套件可以只落盘部分 YAML；模板只包含实际存在的文件。
      continue;
    }
    QString readError;
    const QByteArray bytes = fs_->read(path, &readError);
    if (!readError.isEmpty())
    {
      return fail(error, QStringLiteral("读取套件 %1 的 %2 失败：%3").arg(suiteId, name, readError));
    }
    files->insert(name, bytes);
  }
  if (!files->contains(QString::fromLatin1(kProfileFile)))
  {
    return fail(error, QStringLiteral("套件 %1 缺少 profile.yaml").arg(suiteId));
  }
  if (error != nullptr)
  {
    error->clear();
  }
  return true;
}

bool PerceptionProfileStore::save(const PerceptionConfig& config,
                                  const QHash<QString, QByteArray>& templateFiles,
                                  QString* error) const
{
  return saveFiles(config, templateFiles, false, error);
}

bool PerceptionProfileStore::saveAs(const PerceptionConfig& config,
                                    const QHash<QString, QByteArray>& templateFiles,
                                    QString* error) const
{
  return saveFiles(config, templateFiles, true, error);
}

bool PerceptionProfileStore::registerRuntimeProfile(const SuiteInfo& suite, QString* error) const
{
  if (!fs_ || root_.isEmpty() || !validSuiteId(suite.id) || suite.version == 0)
  {
    return fail(error, QStringLiteral("缺少有效的感知配置目录或套件编号、版本"));
  }
  const QString path = joinPath(root_, QStringLiteral("runtime.yaml"));
  QByteArray updated;
  QByteArray expectedHash;
  if (!prepareRuntimeProfile(fs_, path, suite, &updated, &expectedHash, error))
  {
    return false;
  }
  return updated.isEmpty() || fs_->writeAtomically(path, updated, expectedHash, error);
}

bool PerceptionProfileStore::saveFiles(const PerceptionConfig& config,
                                      const QHash<QString, QByteArray>& templateFiles,
                                      bool create, QString* error) const
{
  if (error != nullptr)
  {
    error->clear();
  }
  if (fs_ == nullptr)
  {
    return fail(error, QStringLiteral("车体文件服务不可用（未连接车体）"));
  }
  if (root_.isEmpty())
  {
    return fail(error, QStringLiteral("感知配置目录为空，无法写回套件"));
  }
  if (!validSuiteId(config.suite.id))
  {
    return fail(error, QStringLiteral("套件 id 不合法：%1").arg(config.suite.id));
  }
  if (config.suite.name.trimmed().isEmpty())
  {
    return fail(error, QStringLiteral("套件名称不能为空"));
  }

  const QStringList names = fileNames();
  QString directory = suiteDirectory(config.suite.id);
  const bool exists = !directory.isEmpty();
  if (create && (exists || config.suite.version == 0))
  {
    return fail(error, exists ? QStringLiteral("套件编号「%1」已存在").arg(config.suite.id)
                              : QStringLiteral("新套件版本必须大于零"));
  }
  const QString runtimePath = joinPath(root_, QStringLiteral("runtime.yaml"));
  QByteArray updatedRuntime;
  QByteArray runtimeHash;
  if (create &&
      !prepareRuntimeProfile(fs_, runtimePath, config.suite, &updatedRuntime, &runtimeHash, error))
  {
    return false;
  }
  QHash<QString, QByteArray> base;
  if (exists)
  {
    // 只读取实际存在的规范文件。工况套件没有落盘的组件不能被“补齐”，否则保存会把
    // 一份局部覆盖配置扩展成完整的默认配置。
    for (const QString& name : names)
    {
      const QString path = joinPath(directory, name);
      if (!fs_->exists(path))
      {
        continue;
      }
      QString readError;
      base.insert(name, fs_->read(path, &readError));
      if (!readError.isEmpty())
      {
        return fail(error, QStringLiteral("读取要替换的套件文件失败 %1：%2")
                               .arg(name, readError));
      }
    }
    if (!base.contains(names.at(0)))
    {
      return fail(error, QStringLiteral("要替换的套件目录缺少 profile.yaml：%1")
                             .arg(entryName(directory)));
    }
  }
  else
  {
    directory = joinPath(profilesRoot(), suiteFolderName(config.suite.id, config.suite.version));
    if (fs_->exists(directory))
    {
      return fail(error, QStringLiteral("目标套件目录已存在但不是同一套件的完整目录：%1")
                             .arg(entryName(directory)));
    }
    if (templateFiles.isEmpty())
    {
      base = synthesizedTemplates(config);
    }
    else
    {
      // 从当前套件另存时模板是实际落盘的原始 YAML（可能只有 2 份）；保留同一组
      // 组件文件，不能把缺失的 filter/protection/evaluator 重新合成出来。
      for (const QString& name : names)
      {
        if (!templateFiles.value(name).isEmpty())
        {
          base.insert(name, templateFiles.value(name));
        }
      }
      if (!base.contains(names.at(0)))
      {
        base.insert(names.at(0), synthesizedTemplates(config).value(names.at(0)));
      }
    }
  }

  QStringList presentNames;
  for (const QString& name : names)
  {
    if (!base.contains(name))
    {
      continue;
    }
    presentNames.append(name);
  }

  YAML::Node metadata;
  YAML::Node filter;
  YAML::Node protection;
  YAML::Node evaluator;
  QString parseError;
  if (!parseYamlMap(base.value(names.at(0)), names.at(0), &metadata, &parseError))
  {
    return fail(error, parseError);
  }
  const bool hasFilter = base.contains(names.at(1));
  const bool hasProtection = base.contains(names.at(2));
  const bool hasEvaluator = base.contains(names.at(3));
  if ((hasFilter && !parseYamlMap(base.value(names.at(1)), names.at(1), &filter, &parseError)) ||
      (hasProtection &&
       !parseYamlMap(base.value(names.at(2)), names.at(2), &protection, &parseError)) ||
      (hasEvaluator &&
       !parseYamlMap(base.value(names.at(3)), names.at(3), &evaluator, &parseError)))
  {
    return fail(error, parseError);
  }

  updateMetadata(metadata, config.suite);
  if (hasFilter)
  {
    updateFilter(filter, config);
  }
  if (hasProtection)
  {
    updateProtection(protection, config);
  }
  if (hasEvaluator && !updateEvaluator(evaluator, config, error))
  {
    return false;
  }

  QHash<QString, QByteArray> encoded;
  for (const QString& name : presentNames)
  {
    const YAML::Node node = name == names.at(0)   ? metadata
                            : name == names.at(1) ? filter
                            : name == names.at(2) ? protection
                                                  : evaluator;
    QByteArray bytes = emitYaml(node, name, error);
    if (bytes.isEmpty())
    {
      return false;
    }
    encoded.insert(name, bytes);
  }

  const QString suffix = QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
  const QString staging = directory + QStringLiteral(".saving-") + suffix;
  QString stageError;
  if (!fs_->makeDirectory(staging, &stageError))
  {
    return fail(error, QStringLiteral("创建套件临时目录失败：%1").arg(stageError));
  }
  auto discardStaging = [this, &staging]() { fs_->removeTree(staging, nullptr); };
  for (const QString& name : presentNames)
  {
    QString writeError;
    if (!fs_->writeAtomically(joinPath(staging, name), encoded.value(name), QByteArray(),
                              &writeError))
    {
      discardStaging();
      return fail(error, QStringLiteral("写入套件临时文件 %1 失败：%2").arg(name, writeError));
    }
  }

  if (!exists)
  {
    QString renameError;
    if (!fs_->renamePath(staging, directory, &renameError))
    {
      discardStaging();
      return fail(error, QStringLiteral("新建套件目录失败：%1").arg(renameError));
    }
    QString runtimeError;
    if (!updatedRuntime.isEmpty() &&
        !fs_->writeAtomically(runtimePath, updatedRuntime, runtimeHash, &runtimeError))
    {
      QString rollbackError;
      if (!fs_->removeTree(directory, &rollbackError))
      {
        return fail(error, QStringLiteral("更新 runtime.yaml 失败：%1；新套件目录清理失败：%2")
                               .arg(runtimeError, rollbackError));
      }
      return fail(error, QStringLiteral("更新 runtime.yaml 失败：%1").arg(runtimeError));
    }
    if (error != nullptr)
    {
      error->clear();
    }
    return true;
  }

  const QString backup = directory + QStringLiteral(".backup-") + suffix;
  QString renameError;
  if (!fs_->renamePath(directory, backup, &renameError))
  {
    discardStaging();
    return fail(error, QStringLiteral("替换套件目录失败（原目录未改动）：%1").arg(renameError));
  }
  QString moveError;
  if (!fs_->renamePath(staging, directory, &moveError))
  {
    QString rollbackError;
    fs_->renamePath(backup, directory, &rollbackError);
    discardStaging();
    return fail(error, QStringLiteral("替换套件目录失败：%1%2")
                           .arg(moveError,
                                rollbackError.isEmpty()
                                    ? QString()
                                    : QStringLiteral("；回滚失败：%1").arg(rollbackError)));
  }
  QString cleanupError;
  if (!fs_->removeTree(backup, &cleanupError))
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("套件已保存，但旧目录备份清理失败：%1（%2）")
                   .arg(entryName(backup), cleanupError);
    }
    return true;
  }
  if (error != nullptr)
  {
    error->clear();
  }
  return true;
}

bool PerceptionProfileStore::remove(const QString& suiteId, QString* error) const
{
  if (fs_ == nullptr)
  {
    return fail(error, QStringLiteral("车体文件服务不可用（未连接车体）"));
  }
  const QString directory = suiteDirectory(suiteId);
  if (directory.isEmpty())
  {
    return fail(error, QStringLiteral("perception/profiles 下没有 id 为「%1」的套件目录")
                           .arg(suiteId));
  }
  QString removeError;
  if (!fs_->removeTree(directory, &removeError))
  {
    return fail(error, QStringLiteral("删除套件目录失败：%1").arg(removeError));
  }
  if (error != nullptr)
  {
    error->clear();
  }
  return true;
}

}  // namespace perception
}  // namespace ant_ui
