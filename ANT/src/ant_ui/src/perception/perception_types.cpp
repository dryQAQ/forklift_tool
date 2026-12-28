#include "ant_ui/perception/perception_types.h"

#include <QDebug>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QRegularExpression>
#include <QSet>

#include <cmath>
#include <limits>

namespace ant_ui
{
namespace perception
{
namespace
{

QString fieldPath(const QString& parent, const QString& key)
{
  return parent.isEmpty() ? key : parent + QLatin1Char('.') + key;
}

bool fail(QString* error, const QString& path, const QString& message)
{
  if (error != nullptr)
  {
    *error = path.isEmpty() ? message : QStringLiteral("%1：%2").arg(path, message);
  }
  return false;
}

bool requireObject(const QJsonValue& value, const QString& path, QJsonObject* object,
                   QString* error)
{
  if (!value.isObject())
  {
    return fail(error, path, QStringLiteral("必须是 object"));
  }
  *object = value.toObject();
  return true;
}

bool readString(const QJsonObject& object, const QString& key, const QString& path,
                QString* out, QString* error, bool required = true)
{
  const QJsonValue value = object.value(key);
  if (value.isUndefined() || value.isNull())
  {
    if (required)
    {
      return fail(error, fieldPath(path, key), QStringLiteral("缺少字符串字段"));
    }
    out->clear();
    return true;
  }
  if (!value.isString())
  {
    return fail(error, fieldPath(path, key), QStringLiteral("必须是字符串"));
  }
  *out = value.toString();
  return true;
}

bool readBool(const QJsonObject& object, const QString& key, const QString& path,
              bool fallback, bool* out, QString* error)
{
  const QJsonValue value = object.value(key);
  if (value.isUndefined() || value.isNull())
  {
    *out = fallback;
    return true;
  }
  if (!value.isBool())
  {
    return fail(error, fieldPath(path, key), QStringLiteral("必须是布尔值"));
  }
  *out = value.toBool();
  return true;
}

bool readNumber(const QJsonObject& object, const QString& key, const QString& path,
                double fallback, double* out, QString* error, bool required = false)
{
  const QJsonValue value = object.value(key);
  if (value.isUndefined() || value.isNull())
  {
    if (required)
    {
      return fail(error, fieldPath(path, key), QStringLiteral("缺少数值字段"));
    }
    *out = fallback;
    return true;
  }
  if (!value.isDouble())
  {
    return fail(error, fieldPath(path, key), QStringLiteral("必须是数字"));
  }
  const double number = value.toDouble();
  if (!std::isfinite(number))
  {
    return fail(error, fieldPath(path, key), QStringLiteral("必须是有限数值"));
  }
  *out = number;
  return true;
}

bool readUnsigned(const QJsonObject& object, const QString& key, const QString& path,
                  quint32 fallback, quint32* out, QString* error)
{
  const QJsonValue value = object.value(key);
  if (value.isUndefined() || value.isNull())
  {
    *out = fallback;
    return true;
  }
  if (!value.isDouble())
  {
    return fail(error, fieldPath(path, key), QStringLiteral("必须是非负整数"));
  }
  const double number = value.toDouble();
  if (!std::isfinite(number) || number < 0.0 || number > 4294967295.0 ||
      std::floor(number) != number)
  {
    return fail(error, fieldPath(path, key), QStringLiteral("必须是非负 32 位整数"));
  }
  *out = static_cast<quint32>(number);
  return true;
}

bool readBoxArray(const QJsonObject& object, const QString& key, const QString& path,
                  QVector<BoxSpec>* boxes, QString* error)
{
  boxes->clear();
  const QJsonValue value = object.value(key);
  if (value.isUndefined() || value.isNull())
  {
    return true;
  }
  if (!value.isArray())
  {
    return fail(error, fieldPath(path, key), QStringLiteral("必须是数组"));
  }
  const QJsonArray array = value.toArray();
  boxes->reserve(array.size());
  for (int i = 0; i < array.size(); ++i)
  {
    BoxSpec box;
    if (!boxFromJson(array.at(i), &box, error))
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("%1[%2]：%3").arg(fieldPath(path, key)).arg(i).arg(*error);
      }
      return false;
    }
    boxes->append(box);
  }
  return true;
}

QJsonArray boxesToJson(const QVector<BoxSpec>& boxes)
{
  QJsonArray array;
  for (const BoxSpec& box : boxes)
  {
    array.append(boxToJson(box));
  }
  return array;
}

bool readRouteZone(const QJsonObject& object, const QString& key, const QString& path,
                   RouteZoneSpec* zone, QString* error)
{
  QJsonObject value;
  if (!requireObject(object.value(key), fieldPath(path, key), &value, error))
  {
    return false;
  }
  zone->enabled = true;
  zone->cloudSource = QStringLiteral("fused");
  if (!readBool(value, QStringLiteral("enabled"), fieldPath(path, key), true, &zone->enabled,
                error) ||
      !readString(value, QStringLiteral("cloud_source"), fieldPath(path, key),
                  &zone->cloudSource, error, false) ||
      !readBoxArray(value, QStringLiteral("boxes"), fieldPath(path, key), &zone->boxes, error))
  {
    return false;
  }
  if (zone->cloudSource.isEmpty())
  {
    zone->cloudSource = QStringLiteral("fused");
  }
  return true;
}

QJsonObject routeZoneToJson(const RouteZoneSpec& zone)
{
  QJsonObject object;
  object.insert(QStringLiteral("enabled"), zone.enabled);
  object.insert(QStringLiteral("cloud_source"), zone.cloudSource);
  object.insert(QStringLiteral("boxes"), boxesToJson(zone.boxes));
  return object;
}

bool validIdentifier(const QString& id)
{
  static const QRegularExpression pattern(QStringLiteral("^[A-Za-z][A-Za-z0-9_-]{0,63}$"));
  return pattern.match(id).hasMatch();
}

bool finite(double value)
{
  return std::isfinite(value);
}

bool validateBox(const BoxSpec& box, const QString& path, QString* error)
{
  if (box.id.trimmed().isEmpty())
  {
    return fail(error, path, QStringLiteral("框 id 不能为空"));
  }
  if (!finite(box.centerX) || !finite(box.centerY) || !finite(box.centerZ) ||
      !finite(box.length) || !finite(box.width) || !finite(box.height) ||
      !finite(box.recommendedSpeedKmh))
  {
    return fail(error, path, QStringLiteral("框参数必须是有限数值"));
  }
  if (box.length <= 0.0 || box.width <= 0.0 || box.height <= 0.0)
  {
    return fail(error, path, QStringLiteral("框的长、宽、高必须大于 0"));
  }
  if (box.recommendedSpeedKmh < 0.0 || box.recommendedSpeedKmh > 30.0)
  {
    return fail(error, path, QStringLiteral("建议速度超出 0–30 km/h 的可编辑范围"));
  }
  return true;
}

bool validateBoxes(const QVector<BoxSpec>& boxes, const QString& path, QString* error)
{
  QSet<QString> ids;
  for (int i = 0; i < boxes.size(); ++i)
  {
    const QString boxPath = QStringLiteral("%1[%2]").arg(path).arg(i);
    if (!validateBox(boxes.at(i), boxPath, error))
    {
      return false;
    }
    if (ids.contains(boxes.at(i).id))
    {
      return fail(error, boxPath, QStringLiteral("框 id 在同一列表内重复"));
    }
    ids.insert(boxes.at(i).id);
  }
  return true;
}

bool sourceExists(const PerceptionConfig& config, const QString& source)
{
  if (source == QStringLiteral("fused"))
  {
    return true;
  }
  for (const SensorSpec& sensor : config.sensors)
  {
    if (sensor.id == source)
    {
      return true;
    }
  }
  return false;
}

}  // namespace

QString consoleModeKey(ConsoleMode mode)
{
  switch (mode)
  {
    case ConsoleMode::FollowRuntime:
      return QStringLiteral("follow");
    case ConsoleMode::Edit:
      return QStringLiteral("edit");
    case ConsoleMode::Training:
      return QStringLiteral("training");
  }
  return QString();
}

QString linkStateText(LinkState state)
{
  switch (state)
  {
    case LinkState::Disconnected:
      return QStringLiteral("未连接车体");
    case LinkState::Unsupported:
      return QStringLiteral("感知服务不可用");
    case LinkState::Handshaking:
      return QStringLiteral("正在建立感知会话");
    case LinkState::Ready:
      return QStringLiteral("感知服务已连接");
    case LinkState::Stale:
      return QStringLiteral("感知数据已过期");
  }
  return QString();
}

QString indicatorLevelText(IndicatorLevel level)
{
  switch (level)
  {
    case IndicatorLevel::Unknown:
      return QStringLiteral("等待数据");
    case IndicatorLevel::Normal:
      return QStringLiteral("正常");
    case IndicatorLevel::Warning:
      return QStringLiteral("减速触发");
    case IndicatorLevel::Stop:
      return QStringLiteral("停车触发或异常");
    case IndicatorLevel::Disabled:
      return QStringLiteral("已禁用");
  }
  return QString();
}

qint64 monotonicNowMs()
{
  static QElapsedTimer timer;
  if (!timer.isValid())
  {
    timer.start();
  }
  return timer.elapsed();
}

bool vehicleGateFresh(const VehicleGate& gate, qint64 nowMs)
{
  if (!gate.received || gate.receivedMonotonicMs < 0 || gate.validForMs <= 0)
  {
    return false;
  }
  if (nowMs < 0)
  {
    nowMs = monotonicNowMs();
  }
  const qint64 age = nowMs - gate.receivedMonotonicMs;
  return age >= 0 && age <= gate.validForMs;
}

bool boxFromJson(const QJsonValue& value, BoxSpec* box, QString* error)
{
  if (box == nullptr)
  {
    return fail(error, QString(), QStringLiteral("内部错误：框输出为空"));
  }
  QJsonObject object;
  const QString path = QStringLiteral("box");
  if (!requireObject(value, path, &object, error))
  {
    return false;
  }
  BoxSpec parsed;
  if (!readString(object, QStringLiteral("id"), path, &parsed.id, error) ||
      !readBool(object, QStringLiteral("enabled"), path, true, &parsed.enabled, error) ||
      !readNumber(object, QStringLiteral("center_x"), path, 0.0, &parsed.centerX, error) ||
      !readNumber(object, QStringLiteral("center_y"), path, 0.0, &parsed.centerY, error) ||
      !readNumber(object, QStringLiteral("center_z"), path, 0.0, &parsed.centerZ, error) ||
      !readNumber(object, QStringLiteral("length"), path, 1.0, &parsed.length, error) ||
      !readNumber(object, QStringLiteral("width"), path, 1.0, &parsed.width, error) ||
      !readNumber(object, QStringLiteral("height"), path, 1.0, &parsed.height, error) ||
      !readNumber(object, QStringLiteral("recommended_speed_kmh"), path, 1.0,
                  &parsed.recommendedSpeedKmh, error))
  {
    return false;
  }
  *box = parsed;
  return true;
}

QJsonObject boxToJson(const BoxSpec& box)
{
  QJsonObject object;
  object.insert(QStringLiteral("id"), box.id);
  object.insert(QStringLiteral("enabled"), box.enabled);
  object.insert(QStringLiteral("center_x"), box.centerX);
  object.insert(QStringLiteral("center_y"), box.centerY);
  object.insert(QStringLiteral("center_z"), box.centerZ);
  object.insert(QStringLiteral("length"), box.length);
  object.insert(QStringLiteral("width"), box.width);
  object.insert(QStringLiteral("height"), box.height);
  object.insert(QStringLiteral("recommended_speed_kmh"), box.recommendedSpeedKmh);
  return object;
}

bool regionGroupFromJson(const QJsonValue& value, RegionGroupSpec* group, QString* error)
{
  if (group == nullptr)
  {
    return fail(error, QString(), QStringLiteral("内部错误：区域组输出为空"));
  }
  QJsonObject object;
  const QString path = QStringLiteral("region_group");
  if (!requireObject(value, path, &object, error))
  {
    return false;
  }
  RegionGroupSpec parsed;
  if (!readString(object, QStringLiteral("group_id"), path, &parsed.id, error) ||
      !readBool(object, QStringLiteral("enabled"), path, true, &parsed.enabled, error) ||
      !readString(object, QStringLiteral("cloud_source"), path, &parsed.cloudSource, error,
                  false) ||
      !readBoxArray(object, QStringLiteral("decel_boxes"), path, &parsed.decelBoxes, error) ||
      !readBoxArray(object, QStringLiteral("stop_boxes"), path, &parsed.stopBoxes, error))
  {
    return false;
  }
  if (parsed.cloudSource.isEmpty())
  {
    parsed.cloudSource = QStringLiteral("fused");
  }
  *group = parsed;
  return true;
}

QJsonObject regionGroupToJson(const RegionGroupSpec& group)
{
  QJsonObject object;
  object.insert(QStringLiteral("group_id"), group.id);
  object.insert(QStringLiteral("enabled"), group.enabled);
  object.insert(QStringLiteral("cloud_source"), group.cloudSource);
  object.insert(QStringLiteral("decel_boxes"), boxesToJson(group.decelBoxes));
  object.insert(QStringLiteral("stop_boxes"), boxesToJson(group.stopBoxes));
  return object;
}

bool directionFromJson(const QJsonValue& value, DirectionSpec* direction, QString* error)
{
  if (direction == nullptr)
  {
    return fail(error, QString(), QStringLiteral("内部错误：方向输出为空"));
  }
  QJsonObject object;
  const QString path = QStringLiteral("direction");
  if (!requireObject(value, path, &object, error))
  {
    return false;
  }
  DirectionSpec parsed;
  if (!readString(object, QStringLiteral("direction"), path, &parsed.id, error) ||
      !readBool(object, QStringLiteral("enabled"), path, true, &parsed.enabled, error) ||
      !readString(object, QStringLiteral("label"), path, &parsed.label, error, false))
  {
    return false;
  }
  if (parsed.label.isEmpty())
  {
    parsed.label = parsed.id;
  }
  const QJsonValue groupsValue = object.value(QStringLiteral("groups"));
  if (!groupsValue.isUndefined() && !groupsValue.isNull())
  {
    if (!groupsValue.isArray())
    {
      return fail(error, fieldPath(path, QStringLiteral("groups")), QStringLiteral("必须是数组"));
    }
    const QJsonArray groups = groupsValue.toArray();
    parsed.groups.reserve(groups.size());
    for (int i = 0; i < groups.size(); ++i)
    {
      RegionGroupSpec group;
      QString groupError;
      if (!regionGroupFromJson(groups.at(i), &group, &groupError))
      {
        if (error != nullptr)
        {
          *error = QStringLiteral("%1.groups[%2]：%3").arg(path).arg(i).arg(groupError);
        }
        return false;
      }
      parsed.groups.append(group);
    }
  }
  *direction = parsed;
  return true;
}

QJsonObject directionToJson(const DirectionSpec& direction)
{
  QJsonArray groups;
  for (const RegionGroupSpec& group : direction.groups)
  {
    groups.append(regionGroupToJson(group));
  }
  QJsonObject object;
  object.insert(QStringLiteral("direction"), direction.id);
  object.insert(QStringLiteral("label"), direction.label);
  object.insert(QStringLiteral("enabled"), direction.enabled);
  object.insert(QStringLiteral("groups"), groups);
  return object;
}

bool sensorFromJson(const QJsonValue& value, SensorSpec* sensor, QString* error)
{
  if (sensor == nullptr)
  {
    return fail(error, QString(), QStringLiteral("内部错误：雷达输出为空"));
  }
  QJsonObject object;
  const QString path = QStringLiteral("sensor");
  if (!requireObject(value, path, &object, error))
  {
    return false;
  }
  SensorSpec parsed;
  if (!readString(object, QStringLiteral("sensor_id"), path, &parsed.id, error) ||
      !readString(object, QStringLiteral("label"), path, &parsed.label, error, false) ||
      !readBool(object, QStringLiteral("enabled"), path, true, &parsed.enabled, error) ||
      !readBool(object, QStringLiteral("fusion_enabled"), path, true, &parsed.fusionEnabled,
                error) ||
      !readString(object, QStringLiteral("input_topic"), path, &parsed.inputTopic, error, false) ||
      !readString(object, QStringLiteral("output_topic"), path, &parsed.outputTopic, error, false))
  {
    return false;
  }
  if (parsed.label.isEmpty())
  {
    parsed.label = parsed.id;
  }
  *sensor = parsed;
  return true;
}

QJsonObject sensorToJson(const SensorSpec& sensor)
{
  QJsonObject object;
  object.insert(QStringLiteral("sensor_id"), sensor.id);
  object.insert(QStringLiteral("label"), sensor.label);
  object.insert(QStringLiteral("enabled"), sensor.enabled);
  object.insert(QStringLiteral("fusion_enabled"), sensor.fusionEnabled);
  object.insert(QStringLiteral("input_topic"), sensor.inputTopic);
  object.insert(QStringLiteral("output_topic"), sensor.outputTopic);
  return object;
}

bool suiteInfoFromJson(const QJsonValue& value, SuiteInfo* info, QString* error)
{
  if (info == nullptr)
  {
    return fail(error, QString(), QStringLiteral("内部错误：套件信息输出为空"));
  }
  QJsonObject object;
  const QString path = QStringLiteral("suite");
  if (!requireObject(value, path, &object, error))
  {
    return false;
  }
  SuiteInfo parsed;
  if (!readString(object, QStringLiteral("id"), path, &parsed.id, error) ||
      !readString(object, QStringLiteral("display_name"), path, &parsed.name, error) ||
      !readString(object, QStringLiteral("description"), path, &parsed.description, error, false) ||
      !readUnsigned(object, QStringLiteral("version"), path, 1, &parsed.version, error) ||
      !readString(object, QStringLiteral("revision"), path, &parsed.revision, error, false) ||
      !readString(object, QStringLiteral("suite_kind"), path, &parsed.suiteKind, error, false) ||
      !readBool(object, QStringLiteral("is_template"), path, false, &parsed.isTemplate, error))
  {
    return false;
  }
  if (parsed.suiteKind.isEmpty())
  {
    parsed.suiteKind = QStringLiteral("base");
  }
  *info = parsed;
  return true;
}

QJsonObject suiteInfoToJson(const SuiteInfo& info)
{
  QJsonObject object;
  object.insert(QStringLiteral("id"), info.id);
  object.insert(QStringLiteral("display_name"), info.name);
  object.insert(QStringLiteral("description"), info.description);
  object.insert(QStringLiteral("version"), static_cast<double>(info.version));
  object.insert(QStringLiteral("revision"), info.revision);
  object.insert(QStringLiteral("suite_kind"), info.suiteKind);
  object.insert(QStringLiteral("is_template"), info.isTemplate);
  return object;
}

bool configFromJson(const QJsonValue& value, PerceptionConfig* config, QString* error)
{
  if (config == nullptr)
  {
    return fail(error, QString(), QStringLiteral("内部错误：配置输出为空"));
  }
  QJsonObject object;
  const QString path = QStringLiteral("config");
  if (!requireObject(value, path, &object, error))
  {
    return false;
  }
  PerceptionConfig parsed;
  const QJsonValue schemaValue = object.value(QStringLiteral("schema_version"));
  if (!schemaValue.isDouble() ||
      schemaValue.toDouble() != static_cast<double>(kPerceptionModelSchema))
  {
    return fail(error, fieldPath(path, QStringLiteral("schema_version")),
                QStringLiteral("不支持的配置 schema，本客户端只接受 %1")
                    .arg(kPerceptionModelSchema));
  }
  parsed.schemaVersion = kPerceptionModelSchema;
  if (!readString(object, QStringLiteral("config_revision"), path, &parsed.configRevision,
                  error, false) ||
      !suiteInfoFromJson(object.value(QStringLiteral("suite")), &parsed.suite, error))
  {
    return false;
  }

  const QJsonValue sensorsValue = object.value(QStringLiteral("sensors"));
  if (!sensorsValue.isUndefined() && !sensorsValue.isNull())
  {
    if (!sensorsValue.isArray())
    {
      return fail(error, fieldPath(path, QStringLiteral("sensors")), QStringLiteral("必须是数组"));
    }
    const QJsonArray sensors = sensorsValue.toArray();
    parsed.sensors.reserve(sensors.size());
    for (int i = 0; i < sensors.size(); ++i)
    {
      SensorSpec sensor;
      QString sensorError;
      if (!sensorFromJson(sensors.at(i), &sensor, &sensorError))
      {
        if (error != nullptr)
        {
          *error = QStringLiteral("%1.sensors[%2]：%3").arg(path).arg(i).arg(sensorError);
        }
        return false;
      }
      parsed.sensors.append(sensor);
    }
  }

  const QJsonValue directionsValue = object.value(QStringLiteral("directions"));
  if (!directionsValue.isUndefined() && !directionsValue.isNull())
  {
    if (!directionsValue.isArray())
    {
      return fail(error, fieldPath(path, QStringLiteral("directions")),
                  QStringLiteral("必须是数组"));
    }
    const QJsonArray directions = directionsValue.toArray();
    parsed.directions.reserve(directions.size());
    for (int i = 0; i < directions.size(); ++i)
    {
      DirectionSpec direction;
      QString directionError;
      if (!directionFromJson(directions.at(i), &direction, &directionError))
      {
        if (error != nullptr)
        {
          *error = QStringLiteral("%1.directions[%2]：%3").arg(path).arg(i).arg(directionError);
        }
        return false;
      }
      parsed.directions.append(direction);
    }
  }

  const QJsonValue routeValue = object.value(QStringLiteral("route"));
  if (!routeValue.isUndefined() && !routeValue.isNull())
  {
    QJsonObject route;
    if (!requireObject(routeValue, fieldPath(path, QStringLiteral("route")), &route, error))
    {
      return false;
    }
    const QString routePath = fieldPath(path, QStringLiteral("route"));
    if (!readBool(route, QStringLiteral("enabled"), routePath, true, &parsed.route.enabled,
                  error) ||
        !readNumber(route, QStringLiteral("start_offset_m"), routePath, 0.0,
                    &parsed.route.startOffset, error))
    {
      return false;
    }
    if (route.contains(QStringLiteral("stop_zone")) &&
        !readRouteZone(route, QStringLiteral("stop_zone"), routePath, &parsed.route.stopZone,
                       error))
    {
      return false;
    }
    if (route.contains(QStringLiteral("decel_zone")) &&
        !readRouteZone(route, QStringLiteral("decel_zone"), routePath, &parsed.route.decelZone,
                       error))
    {
      return false;
    }
  }

  const QString semanticError = validateConfig(parsed);
  if (!semanticError.isEmpty())
  {
    return fail(error, path, semanticError);
  }
  *config = parsed;
  return true;
}

QJsonObject configToJson(const PerceptionConfig& config)
{
  QJsonArray sensors;
  for (const SensorSpec& sensor : config.sensors)
  {
    sensors.append(sensorToJson(sensor));
  }
  QJsonArray directions;
  for (const DirectionSpec& direction : config.directions)
  {
    directions.append(directionToJson(direction));
  }
  QJsonObject route;
  route.insert(QStringLiteral("enabled"), config.route.enabled);
  route.insert(QStringLiteral("start_offset_m"), config.route.startOffset);
  route.insert(QStringLiteral("stop_zone"), routeZoneToJson(config.route.stopZone));
  route.insert(QStringLiteral("decel_zone"), routeZoneToJson(config.route.decelZone));

  QJsonObject object;
  object.insert(QStringLiteral("schema_version"), config.schemaVersion);
  object.insert(QStringLiteral("config_revision"), config.configRevision);
  object.insert(QStringLiteral("suite"), suiteInfoToJson(config.suite));
  object.insert(QStringLiteral("sensors"), sensors);
  object.insert(QStringLiteral("directions"), directions);
  object.insert(QStringLiteral("route"), route);
  return object;
}

bool displaySettingsFromJson(const QJsonValue& value, DisplaySettings* settings, QString* error)
{
  if (settings == nullptr)
  {
    return fail(error, QString(), QStringLiteral("内部错误：显示设置输出为空"));
  }
  const QString path = QStringLiteral("display");
  QJsonObject object;
  if (!requireObject(value, path, &object, error))
  {
    return false;
  }
  DisplaySettings parsed;
  if (!readNumber(object, QStringLiteral("update_hz"), path, 4.0, &parsed.updateHz, error) ||
      !readNumber(object, QStringLiteral("voxel_leaf_size_m"), path, 0.15,
                  &parsed.voxelLeafSizeM, error) ||
      !readNumber(object, QStringLiteral("crop_range_m"), path, 5.0, &parsed.cropRangeM,
                  error))
  {
    return false;
  }
  double maxPoints = 0.0;
  if (!readNumber(object, QStringLiteral("max_points"), path, 5000.0, &maxPoints, error))
  {
    return false;
  }
  if (parsed.updateHz < 0.5 || parsed.updateHz > 30.0 || parsed.voxelLeafSizeM <= 0.0 ||
      parsed.voxelLeafSizeM > 5.0 || parsed.cropRangeM < 0.0 || parsed.cropRangeM > 100.0 ||
      maxPoints < 100.0 || maxPoints > 2000000.0 || std::floor(maxPoints) != maxPoints)
  {
    return fail(error, path, QStringLiteral("显示参数超出安全范围"));
  }
  parsed.maxPoints = static_cast<int>(maxPoints);
  *settings = parsed;
  return true;
}

QJsonObject displaySettingsToJson(const DisplaySettings& settings)
{
  QJsonObject object;
  object.insert(QStringLiteral("update_hz"), settings.updateHz);
  object.insert(QStringLiteral("max_points"), settings.maxPoints);
  object.insert(QStringLiteral("voxel_leaf_size_m"), settings.voxelLeafSizeM);
  object.insert(QStringLiteral("crop_range_m"), settings.cropRangeM);
  return object;
}

PerceptionConfig makeBlankSuite()
{
  PerceptionConfig config;
  config.schemaVersion = kPerceptionModelSchema;
  config.suite.id = QStringLiteral("local_new_suite");
  config.suite.name = QStringLiteral("新建本地套件");
  config.suite.description = QStringLiteral("离线训练草稿，不会直接下发到车辆");
  config.suite.version = 1;
  config.suite.suiteKind = QStringLiteral("base");
  config.suite.revision = QStringLiteral("local");
  config.configRevision = QStringLiteral("local");

  SensorSpec sensor;
  sensor.id = QStringLiteral("front");
  sensor.label = QStringLiteral("前雷达");
  sensor.inputTopic = QStringLiteral("/forklift_perception/front/filtered");
  sensor.outputTopic = sensor.inputTopic;
  config.sensors.append(sensor);

  const char* ids[] = {"front", "rear", "left", "right"};
  const char* labels[] = {"前方", "后方", "左侧", "右侧"};
  for (int i = 0; i < 4; ++i)
  {
    DirectionSpec direction;
    direction.id = QString::fromLatin1(ids[i]);
    direction.label = QString::fromUtf8(labels[i]);
    RegionGroupSpec group;
    group.id = QStringLiteral("%1_main").arg(direction.id);
    direction.groups.append(group);
    config.directions.append(direction);
  }
  config.route.stopZone.boxes.append(BoxSpec());
  config.route.stopZone.boxes.last().id = QStringLiteral("route_stop");
  config.route.decelZone.boxes.append(BoxSpec());
  config.route.decelZone.boxes.last().id = QStringLiteral("route_decel");
  return config;
}

PerceptionConfig makeTrainingExample()
{
  PerceptionConfig config = makeBlankSuite();
  config.suite.id = QStringLiteral("training_example");
  config.suite.name = QStringLiteral("训练示例 · 四向防护");
  config.suite.description =
      QStringLiteral("随 ANT 提供的离线示例，只用于熟悉编辑与预览；不会写回运行配置");
  config.suite.version = 2;
  config.suite.revision = QStringLiteral("local-example-2");
  config.configRevision = QStringLiteral("local-example-2");

  config.sensors.clear();
  SensorSpec frontLeft;
  frontLeft.id = QStringLiteral("front_left");
  frontLeft.label = QStringLiteral("前左雷达");
  frontLeft.inputTopic = QStringLiteral("/forklift_perception/front_left/filtered");
  frontLeft.outputTopic = frontLeft.inputTopic;
  SensorSpec rearLeft;
  rearLeft.id = QStringLiteral("rear_left");
  rearLeft.label = QStringLiteral("后左雷达");
  rearLeft.inputTopic = QStringLiteral("/forklift_perception/rear_left/filtered");
  rearLeft.outputTopic = rearLeft.inputTopic;
  SensorSpec rearRight;
  rearRight.id = QStringLiteral("rear_right");
  rearRight.label = QStringLiteral("后右雷达");
  rearRight.inputTopic = QStringLiteral("/forklift_perception/rear_right/filtered");
  rearRight.outputTopic = rearRight.inputTopic;
  config.sensors << frontLeft << rearLeft << rearRight;

  config.directions.clear();
  DirectionSpec front;
  front.id = QStringLiteral("front");
  front.label = QStringLiteral("前方");
  RegionGroupSpec frontMain;
  frontMain.id = QStringLiteral("front_main");
  frontMain.cloudSource = QStringLiteral("front_left");
  frontMain.decelBoxes.append(BoxSpec());
  frontMain.decelBoxes.last().id = QStringLiteral("front_decel");
  frontMain.decelBoxes.last().centerX = 1.6;
  frontMain.decelBoxes.last().length = 1.4;
  frontMain.decelBoxes.last().width = 2.0;
  frontMain.decelBoxes.last().height = 1.8;
  frontMain.decelBoxes.last().recommendedSpeedKmh = 1.0;
  frontMain.stopBoxes.append(BoxSpec());
  frontMain.stopBoxes.last().id = QStringLiteral("front_stop");
  frontMain.stopBoxes.last().centerX = 0.8;
  frontMain.stopBoxes.last().length = 0.8;
  frontMain.stopBoxes.last().width = 1.5;
  frontMain.stopBoxes.last().height = 1.6;
  front.groups.append(frontMain);
  config.directions.append(front);

  DirectionSpec rear;
  rear.id = QStringLiteral("rear");
  rear.label = QStringLiteral("后方");
  for (int i = 0; i < 2; ++i)
  {
    RegionGroupSpec group;
    group.id = i == 0 ? QStringLiteral("rear_left_fork") : QStringLiteral("rear_right_fork");
    group.cloudSource = i == 0 ? QStringLiteral("rear_left") : QStringLiteral("rear_right");
    group.decelBoxes.append(BoxSpec());
    group.decelBoxes.last().id = group.id + QStringLiteral("_decel");
    group.decelBoxes.last().centerX = 1.1;
    group.decelBoxes.last().centerY = i == 0 ? 0.45 : -0.45;
    group.decelBoxes.last().length = 1.0;
    group.decelBoxes.last().width = 0.7;
    group.decelBoxes.last().height = 1.5;
    group.stopBoxes.append(BoxSpec());
    group.stopBoxes.last().id = group.id + QStringLiteral("_stop");
    group.stopBoxes.last().centerX = 0.55;
    group.stopBoxes.last().centerY = group.decelBoxes.last().centerY;
    group.stopBoxes.last().length = 0.5;
    group.stopBoxes.last().width = 0.55;
    group.stopBoxes.last().height = 1.4;
    rear.groups.append(group);
  }
  config.directions.append(rear);

  for (int side = 0; side < 2; ++side)
  {
    DirectionSpec direction;
    direction.id = side == 0 ? QStringLiteral("left") : QStringLiteral("right");
    direction.label = side == 0 ? QStringLiteral("左侧") : QStringLiteral("右侧");
    RegionGroupSpec group;
    group.id = direction.id + QStringLiteral("_main");
    group.cloudSource = QStringLiteral("fused");
    group.decelBoxes.append(BoxSpec());
    group.decelBoxes.last().id = direction.id + QStringLiteral("_decel");
    group.decelBoxes.last().centerY = side == 0 ? 0.9 : -0.9;
    group.decelBoxes.last().length = 1.8;
    group.decelBoxes.last().width = 0.6;
    group.decelBoxes.last().height = 1.5;
    group.stopBoxes.append(BoxSpec());
    group.stopBoxes.last().id = direction.id + QStringLiteral("_stop");
    group.stopBoxes.last().centerY = side == 0 ? 0.5 : -0.5;
    group.stopBoxes.last().length = 1.2;
    group.stopBoxes.last().width = 0.4;
    group.stopBoxes.last().height = 1.4;
    direction.groups.append(group);
    config.directions.append(direction);
  }

  config.route.enabled = true;
  config.route.startOffset = -0.2;
  config.route.stopZone.cloudSource = QStringLiteral("fused");
  config.route.stopZone.boxes.clear();
  config.route.stopZone.boxes.append(BoxSpec());
  config.route.stopZone.boxes.last().id = QStringLiteral("route_stop");
  config.route.stopZone.boxes.last().centerX = 2.8;
  config.route.stopZone.boxes.last().centerY = 0.0;
  config.route.stopZone.boxes.last().length = 0.8;
  config.route.stopZone.boxes.last().width = 1.2;
  config.route.stopZone.boxes.last().height = 1.5;
  config.route.decelZone.cloudSource = QStringLiteral("fused");
  config.route.decelZone.boxes.clear();
  config.route.decelZone.boxes.append(BoxSpec());
  config.route.decelZone.boxes.last().id = QStringLiteral("route_decel");
  config.route.decelZone.boxes.last().centerX = 2.0;
  config.route.decelZone.boxes.last().centerY = 0.0;
  config.route.decelZone.boxes.last().length = 1.2;
  config.route.decelZone.boxes.last().width = 1.6;
  config.route.decelZone.boxes.last().height = 1.8;
  // 示例中的框按地面立起；center_x/y/z 是几何中心，z 取半高才能落在 base_link 地面上。
  auto liftToGround = [](QVector<BoxSpec>& boxes) {
    for (BoxSpec& box : boxes)
    {
      if (box.centerZ == 0.0)
      {
        box.centerZ = box.height * 0.5;
      }
    }
  };
  for (DirectionSpec& direction : config.directions)
  {
    for (RegionGroupSpec& group : direction.groups)
    {
      liftToGround(group.decelBoxes);
      liftToGround(group.stopBoxes);
    }
  }
  liftToGround(config.route.stopZone.boxes);
  liftToGround(config.route.decelZone.boxes);
  return config;
}

QString validateConfig(const PerceptionConfig& config)
{
  QString error;
  if (config.schemaVersion != kPerceptionModelSchema)
  {
    return QStringLiteral("不支持的配置 schema：%1").arg(config.schemaVersion);
  }
  if (!validIdentifier(config.suite.id))
  {
    const QString suiteName = config.suite.name.trimmed().isEmpty()
                                  ? QString()
                                  : QStringLiteral("“%1”").arg(config.suite.name);
    QString suiteId;
    QDebug(&suiteId).nospace() << config.suite.id;
    const QString idError = config.suite.id.isEmpty()
                                ? QStringLiteral("id 为空")
                                : QStringLiteral("id %1 无效").arg(suiteId);
    return QStringLiteral("套件%1不可用，%2。id 必须以字母开头，只含字母、数字、下划线和连字符，最长 64 字符")
        .arg(suiteName, idError);
  }
  if (config.suite.name.trimmed().isEmpty())
  {
    return QStringLiteral("套件名称不能为空");
  }
  QSet<QString> sensorIds;
  for (int i = 0; i < config.sensors.size(); ++i)
  {
    const SensorSpec& sensor = config.sensors.at(i);
    const QString path = QStringLiteral("雷达[%1]").arg(i);
    if (!validIdentifier(sensor.id))
    {
      return QStringLiteral("%1 的 id 格式不合法").arg(path);
    }
    if (sensorIds.contains(sensor.id))
    {
      return QStringLiteral("%1 的雷达 id 重复").arg(path);
    }
    sensorIds.insert(sensor.id);
    if (sensor.inputTopic.trimmed().isEmpty())
    {
      return QStringLiteral("%1 的输入话题不能为空").arg(path);
    }
  }

  QSet<QString> directionIds;
  for (int d = 0; d < config.directions.size(); ++d)
  {
    const DirectionSpec& direction = config.directions.at(d);
    const QString directionPath = QStringLiteral("方向[%1]").arg(d);
    // 区域组按「方向 + group_id」定位：原 perception/profiles 的 YAML 里各方向
    // 都可能有 id 为 default 的组，因此只在同一方向内要求 group_id 不重复。
    QSet<QString> groupIds;
    if (!validIdentifier(direction.id) || direction.label.trimmed().isEmpty())
    {
      return QStringLiteral("%1 的 id 或名称不合法").arg(directionPath);
    }
    if (directionIds.contains(direction.id))
    {
      return QStringLiteral("%1 的方向 id 重复").arg(directionPath);
    }
    directionIds.insert(direction.id);
    for (int g = 0; g < direction.groups.size(); ++g)
    {
      const RegionGroupSpec& group = direction.groups.at(g);
      const QString groupPath = QStringLiteral("%1 的组[%2]").arg(directionPath).arg(g);
      if (!validIdentifier(group.id))
      {
        return QStringLiteral("%1 的组 id 不合法").arg(groupPath);
      }
      if (groupIds.contains(group.id))
      {
        return QStringLiteral("%1 的组 id 与其他组重复").arg(groupPath);
      }
      groupIds.insert(group.id);
      if (group.cloudSource.trimmed().isEmpty())
      {
        return QStringLiteral("%1 的选择来源不能为空").arg(groupPath);
      }
      if (group.enabled && !sourceExists(config, group.cloudSource))
      {
        return QStringLiteral("%1 的来源「%2」未配置").arg(groupPath, group.cloudSource);
      }
      if (!validateBoxes(group.decelBoxes, groupPath + QStringLiteral("减速框"), &error) ||
          !validateBoxes(group.stopBoxes, groupPath + QStringLiteral("停车框"), &error))
      {
        return error;
      }
    }
  }

  if (!finite(config.route.startOffset))
  {
    return QStringLiteral("路线起点偏移不是有限数值");
  }
  const QStringList routeNames = {QStringLiteral("停车区"), QStringLiteral("减速区")};
  const RouteZoneSpec* routeZones[] = {&config.route.stopZone, &config.route.decelZone};
  for (int i = 0; i < 2; ++i)
  {
    const RouteZoneSpec& zone = *routeZones[i];
    if (zone.enabled && !sourceExists(config, zone.cloudSource))
    {
      return QStringLiteral("路线%1的来源「%2」未配置").arg(routeNames.at(i), zone.cloudSource);
    }
    if (!validateBoxes(zone.boxes, QStringLiteral("路线%1").arg(routeNames.at(i)), &error))
    {
      return error;
    }
  }
  return QString();
}

QStringList configWarnings(const PerceptionConfig& config)
{
  QStringList warnings;
  for (const DirectionSpec& direction : config.directions)
  {
    if (!direction.enabled)
    {
      continue;
    }
    for (const RegionGroupSpec& group : direction.groups)
    {
      if (!group.enabled)
      {
        continue;
      }
      if (group.stopBoxes.isEmpty())
      {
        warnings.append(QStringLiteral("%1 · %2：没有停车框，仍可保存但需确认")
                            .arg(direction.label, group.id));
      }
      if (group.decelBoxes.isEmpty())
      {
        warnings.append(QStringLiteral("%1 · %2：没有减速框，仍可保存但需确认")
                            .arg(direction.label, group.id));
      }
      if (group.cloudSource != QStringLiteral("fused"))
      {
        for (const SensorSpec& sensor : config.sensors)
        {
          if (sensor.id == group.cloudSource && !sensor.enabled)
          {
            warnings.append(QStringLiteral("%1 · %2：选择的雷达 %3 当前已禁用")
                                .arg(direction.label, group.id, sensor.label));
          }
        }
      }
    }
  }
  for (const DirectionSpec& direction : config.directions)
  {
    if (direction.id != QStringLiteral("rear") || direction.groups.size() < 2)
    {
      continue;
    }
    const RegionGroupSpec& left = direction.groups.at(0);
    const RegionGroupSpec& right = direction.groups.at(1);
    if (left.cloudSource == right.cloudSource)
    {
      const QString shared = left.cloudSource;
      QStringList names;
      for (const SensorSpec& sensor : config.sensors)
      {
        if (sensor.id == shared)
        {
          names.append(sensor.label);
        }
      }
      warnings.append(QStringLiteral("后方左右叉臂共用来源 %1，建议确认输入是否已隔离")
                          .arg(names.isEmpty() ? shared : names.join(QStringLiteral(" / "))));
    }
  }
  return warnings;
}

PerceptionConfig cloneConfig(const PerceptionConfig& config)
{
  PerceptionConfig copy = config;
  return copy;
}

}  // namespace perception
}  // namespace ant_ui
