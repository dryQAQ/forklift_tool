#include "windows_bus_gateway/ros_perception_backend.h"

#include <QCoreApplication>
#include <QDataStream>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QUuid>

#include <ros/ros.h>
#include <ros/package.h>
#include <ros/callback_queue.h>

#include <autoware_msgs/VehicleStatus.h>
#include <forklift_perception_business/Forklift3DProtectionConfigSnapshot.h>
#include <forklift_perception_business/ForkliftPerceptionFilterConfigSnapshot.h>
#include <forklift_perception_business/ForkliftTrajectoryEvaluatorConfigSnapshot.h>
#include <forklift_perception_business/GetPerceptionProfile.h>
#include <forklift_perception_business/GetPerceptionTemplate.h>
#include <forklift_perception_business/DeletePerceptionProfile.h>
#include <forklift_perception_business/ApplyPerceptionConfig.h>
#include <forklift_perception_business/PerceptionSuiteMetadata.h>
#include <forklift_perception_business/SavePerceptionSuite.h>
#include <forklift_3d_protection/SafetyFeedback.h>
#include <forklift_3d_protection/SafetyStatus.h>
#include <op_trajectory_evaluator_v2/TrajectoryAvoidanceStatus.h>
#include <forklift_perception_business/ListPerceptionProfiles.h>
#include <forklift_perception_business/ListPerceptionTemplates.h>
#include <std_msgs/Header.h>
#include <sensor_msgs/PointCloud2.h>
#include <sensor_msgs/point_cloud2_iterator.h>

#include <ros/master.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

namespace busgw {
namespace {

using FilterSnapshot =
    forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot;
using ProtectionSnapshot =
    forklift_perception_business::Forklift3DProtectionConfigSnapshot;
using EvaluatorSnapshot =
    forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot;
using VehicleStatus = autoware_msgs::VehicleStatus;
using SensorConfig = forklift_perception_business::SensorConfig;

QString text(const std::string& value) { return QString::fromStdString(value); }

QString revisionText(std::uint64_t revision) { return QString::number(revision); }

QString directionLabel(const QString& id)
{
  if (id == QStringLiteral("front")) return QStringLiteral("前方");
  if (id == QStringLiteral("rear")) return QStringLiteral("后方");
  if (id == QStringLiteral("left")) return QStringLiteral("左侧");
  if (id == QStringLiteral("right")) return QStringLiteral("右侧");
  return id;
}

QString fallbackId(const QString& direction, const QString& group, const QString& kind,
                   std::size_t index, const std::string& raw)
{
  if (!raw.empty()) return text(raw);
  return QStringLiteral("%1_%2_%3_%4").arg(direction, group, kind).arg(index);
}

QJsonObject boxJson(const forklift_perception_business::SafetyBox& box,
                    const QString& direction, const QString& group, const QString& kind,
                    std::size_t index)
{
  QJsonObject object;
  object.insert(QStringLiteral("id"),
                fallbackId(direction, group, kind, index, box.id));
  object.insert(QStringLiteral("enabled"), static_cast<bool>(box.enabled));
  object.insert(QStringLiteral("center_x"), box.center_x);
  object.insert(QStringLiteral("center_y"), box.center_y);
  object.insert(QStringLiteral("center_z"), box.center_z);
  object.insert(QStringLiteral("length"), box.length);
  object.insert(QStringLiteral("width"), box.width);
  object.insert(QStringLiteral("height"), box.height);
  object.insert(QStringLiteral("recommended_speed_kmh"), box.recommended_speed_kmh);
  return object;
}

QJsonObject routeZoneJson(const forklift_perception_business::RouteZoneConfig& zone,
                          const QString& id)
{
  QJsonObject box;
  box.insert(QStringLiteral("id"), id);
  box.insert(QStringLiteral("enabled"), true);
  box.insert(QStringLiteral("center_x"), 0.0);
  box.insert(QStringLiteral("center_y"), zone.offset_y);
  box.insert(QStringLiteral("center_z"), zone.offset_z);
  box.insert(QStringLiteral("length"), zone.length);
  box.insert(QStringLiteral("width"), zone.width);
  box.insert(QStringLiteral("height"), zone.height);
  box.insert(QStringLiteral("recommended_speed_kmh"), 1.0);

  QJsonObject result;
  result.insert(QStringLiteral("enabled"), true);
  result.insert(QStringLiteral("cloud_source"), QStringLiteral("fused"));
  result.insert(QStringLiteral("boxes"), QJsonArray() << box);
  return result;
}

QJsonObject suiteJson(const FilterSnapshot& filter, const QString& suiteKind,
                      const QString& displayName, bool isTemplate)
{
  QJsonObject suite;
  suite.insert(QStringLiteral("id"), text(filter.identity.profile_id));
  suite.insert(QStringLiteral("display_name"), displayName);
  suite.insert(QStringLiteral("description"), QString());
  suite.insert(QStringLiteral("version"), static_cast<double>(filter.identity.profile_version));
  suite.insert(QStringLiteral("revision"), revisionText(filter.config_revision));
  suite.insert(QStringLiteral("suite_kind"), suiteKind.isEmpty() ? QStringLiteral("base")
                                                                 : suiteKind);
  suite.insert(QStringLiteral("is_template"), isTemplate);
  return suite;
}

/**
 * @brief 将三份源快照投影成 ANT 的编辑视图。
 *
 * 此处只复制规范化模型实际承载的字段；其它字段保留在源快照中，未来实现
 * 写路径时必须从原始快照做无损合并，不能用这个投影倒推完整消息。
 */
QJsonObject configJson(const FilterSnapshot& filter, const ProtectionSnapshot& protection,
                       const EvaluatorSnapshot& evaluator, const QString& suiteKind,
                       const QString& displayName, bool isTemplate)
{
  QJsonObject config;
  config.insert(QStringLiteral("schema_version"), 2);
  config.insert(QStringLiteral("config_revision"), revisionText(filter.config_revision));
  config.insert(QStringLiteral("suite"),
                suiteJson(filter, suiteKind, displayName, isTemplate));

  QJsonArray sensors;
  for (const auto& sensor : filter.sensors)
  {
    QJsonObject item;
    item.insert(QStringLiteral("sensor_id"), text(sensor.sensor_id));
    item.insert(QStringLiteral("label"), text(sensor.sensor_id));
    item.insert(QStringLiteral("enabled"), static_cast<bool>(sensor.enabled));
    item.insert(QStringLiteral("fusion_enabled"), static_cast<bool>(sensor.fusion_enabled));
    const QString input = !sensor.input_topic.empty()
                              ? text(sensor.input_topic)
                              : text(sensor.output_topic);
    const QString output = !sensor.output_topic.empty()
                               ? text(sensor.output_topic)
                               : input;
    item.insert(QStringLiteral("input_topic"), input);
    item.insert(QStringLiteral("output_topic"), output);
    sensors.append(item);
  }
  config.insert(QStringLiteral("sensors"), sensors);

  QJsonArray directions;
  for (const auto& direction : protection.directions)
  {
    const QString directionId = text(direction.direction);
    QJsonObject directionJson;
    directionJson.insert(QStringLiteral("direction"), directionId);
    directionJson.insert(QStringLiteral("label"), directionLabel(directionId));
    directionJson.insert(QStringLiteral("enabled"), static_cast<bool>(direction.enabled));
    QJsonArray groups;
    for (const auto& group : direction.groups)
    {
      QJsonObject groupJson;
      const QString groupId = text(group.group_id);
      groupJson.insert(QStringLiteral("group_id"), groupId);
      groupJson.insert(QStringLiteral("enabled"), static_cast<bool>(group.enabled));
      groupJson.insert(QStringLiteral("cloud_source"),
                       group.cloud_source.empty() ? QStringLiteral("fused")
                                                  : text(group.cloud_source));
      QJsonArray decel;
      for (std::size_t i = 0; i < group.decel_boxes.size(); ++i)
        decel.append(boxJson(group.decel_boxes[i], directionId, groupId,
                             QStringLiteral("decel"), i));
      QJsonArray stop;
      for (std::size_t i = 0; i < group.stop_boxes.size(); ++i)
        stop.append(boxJson(group.stop_boxes[i], directionId, groupId,
                            QStringLiteral("stop"), i));
      groupJson.insert(QStringLiteral("decel_boxes"), decel);
      groupJson.insert(QStringLiteral("stop_boxes"), stop);
      groups.append(groupJson);
    }
    directionJson.insert(QStringLiteral("groups"), groups);
    directions.append(directionJson);
  }
  config.insert(QStringLiteral("directions"), directions);

  QJsonObject route;
  route.insert(QStringLiteral("enabled"), static_cast<bool>(evaluator.enabled));
  route.insert(QStringLiteral("start_offset_m"), evaluator.start_offset_m);
  route.insert(QStringLiteral("stop_zone"),
               routeZoneJson(evaluator.stop_zone, QStringLiteral("route_stop")));
  route.insert(QStringLiteral("decel_zone"),
               routeZoneJson(evaluator.decel_zone, QStringLiteral("route_decel")));
  config.insert(QStringLiteral("route"), route);
  return config;
}

bool revisionsAligned(const FilterSnapshot& filter, const ProtectionSnapshot& protection,
                      const EvaluatorSnapshot& evaluator)
{
  return filter.config_revision == protection.config_revision &&
         filter.config_revision == evaluator.config_revision;
}

bool isKnownSafetyLevel(const std::string& level)
{
  return level == "DISABLED" || level == "CLEAR" || level == "DECELERATE" ||
         level == "STOP" || level == "UNKNOWN";
}

bool isKnownHealth(const std::string& health)
{
  return health == "HEALTH_OK" || health == "HEALTH_DEGRADED" ||
         health == "HEALTH_FAULT" || health == "HEALTH_UNKNOWN";
}

bool isKnownAction(const std::string& action)
{
  return action == "ACTION_NONE" || action == "ACTION_DECELERATE" ||
         action == "ACTION_STOP";
}

bool isHealthyProtection(const std::string& level, const std::string& health,
                         const std::string& action, bool consistent)
{
  return consistent && isKnownSafetyLevel(level) && isKnownHealth(health) &&
         isKnownAction(action) &&
         (health == "HEALTH_OK" || health == "HEALTH_DEGRADED");
}

QString levelChinese(const std::string& level)
{
  if (level == "CLEAR") return QStringLiteral("正常");
  if (level == "DISABLED") return QStringLiteral("未启用");
  if (level == "STOP") return QStringLiteral("停车区域触发");
  if (level == "DECELERATE") return QStringLiteral("减速区域触发");
  return QStringLiteral("状态未知");
}

QString levelKey(int color)
{
  if (color == 1) return QStringLiteral("normal");
  if (color == 2) return QStringLiteral("warning");
  if (color == 3) return QStringLiteral("stop");
  return QStringLiteral("disabled");
}

void safetyIndicator(const std::string& level, const std::string& health,
                     const std::string& action, bool consistent, int* color, QString* detail)
{
  if (!isHealthyProtection(level, health, action, consistent))
  {
    *color = 3;
    *detail = QStringLiteral("状态异常、输入无效或配置不一致");
    return;
  }
  if (level == "DISABLED")
  {
    *color = 0;
    *detail = levelChinese(level);
  }
  else if (level == "STOP" || level == "UNKNOWN" || action == "ACTION_STOP")
  {
    *color = 3;
    *detail = levelChinese(level);
  }
  else if (level == "DECELERATE" || action == "ACTION_DECELERATE")
  {
    *color = 2;
    *detail = levelChinese(level);
  }
  else
  {
    *color = 1;
    *detail = levelChinese(level);
  }
}

bool jsonBox(const QJsonObject& object, forklift_perception_business::SafetyBox* box,
             QString* error)
{
  if (box == nullptr) return false;
  box->id = object.value(QStringLiteral("id")).toString().toStdString();
  box->enabled = object.value(QStringLiteral("enabled")).toBool(true);
  box->center_x = object.value(QStringLiteral("center_x")).toDouble();
  box->center_y = object.value(QStringLiteral("center_y")).toDouble();
  box->center_z = object.value(QStringLiteral("center_z")).toDouble();
  box->length = object.value(QStringLiteral("length")).toDouble();
  box->width = object.value(QStringLiteral("width")).toDouble();
  box->height = object.value(QStringLiteral("height")).toDouble();
  box->recommended_speed_kmh =
      object.value(QStringLiteral("recommended_speed_kmh")).toDouble(1.0);
  if (box->id.empty() || box->length <= 0.0 || box->width <= 0.0 || box->height <= 0.0)
  {
    if (error != nullptr) *error = QStringLiteral("提交的框几何无效");
    return false;
  }
  return true;
}

bool overlayFilter(FilterSnapshot* filter, const QJsonObject& config, QString* error)
{
  const QJsonArray sensors = config.value(QStringLiteral("sensors")).toArray();
  if (sensors.size() != static_cast<int>(filter->sensors.size()))
  {
    *error = QStringLiteral("雷达列表与当前完整快照不一致；本版本只允许修改启停和融合开关");
    return false;
  }
  for (const QJsonValue& value : sensors)
    {
      const QJsonObject item = value.toObject();
      const std::string id = item.value(QStringLiteral("sensor_id")).toString().toStdString();
      bool found = false;
      for (auto& sensor : filter->sensors)
      {
        if (sensor.sensor_id != id) continue;
        sensor.enabled = item.value(QStringLiteral("enabled")).toBool();
        sensor.fusion_enabled = item.value(QStringLiteral("fusion_enabled")).toBool();
        found = true;
        break;
      }
      if (!found)
      {
        *error = QStringLiteral("提交了当前快照不存在的雷达");
        return false;
      }
      for (auto& sensor : filter->multiline.sensors)
      {
        if (sensor.sensor_id != id) continue;
        sensor.enabled = item.value(QStringLiteral("enabled")).toBool();
        sensor.fusion_enabled = item.value(QStringLiteral("fusion_enabled")).toBool();
      }
    }
  return true;
}

bool overlayProtection(ProtectionSnapshot* protection, const QJsonObject& config,
                       QString* error)
{
  const QJsonArray directions = config.value(QStringLiteral("directions")).toArray();
  if (directions.size() != static_cast<int>(protection->directions.size()))
  {
    *error = QStringLiteral("方向列表与当前完整快照不一致；拒绝删除/新增快照外的方向");
    return false;
  }
  for (const QJsonValue& directionValue : directions)
  {
    const QJsonObject normalizedDirection = directionValue.toObject();
    const std::string directionId =
        normalizedDirection.value(QStringLiteral("direction")).toString().toStdString();
    auto direction = protection->directions.end();
    for (auto it = protection->directions.begin(); it != protection->directions.end(); ++it)
      if (it->direction == directionId) { direction = it; break; }
    if (direction == protection->directions.end())
    {
      *error = QStringLiteral("提交了当前快照不存在的方向");
      return false;
    }
    direction->enabled = normalizedDirection.value(QStringLiteral("enabled")).toBool();
    const QJsonArray groups = normalizedDirection.value(QStringLiteral("groups")).toArray();
    if (groups.size() != static_cast<int>(direction->groups.size()))
    {
      *error = QStringLiteral("区域组列表与当前完整快照不一致");
      return false;
    }
    for (const QJsonValue& groupValue : groups)
    {
      const QJsonObject normalizedGroup = groupValue.toObject();
      const std::string groupId =
          normalizedGroup.value(QStringLiteral("group_id")).toString().toStdString();
      auto group = direction->groups.end();
      for (auto it = direction->groups.begin(); it != direction->groups.end(); ++it)
        if (it->group_id == groupId) { group = it; break; }
      if (group == direction->groups.end())
      {
        *error = QStringLiteral("提交了当前快照不存在的区域组");
        return false;
      }
      group->enabled = normalizedGroup.value(QStringLiteral("enabled")).toBool();
      group->cloud_source =
          normalizedGroup.value(QStringLiteral("cloud_source")).toString().toStdString();
      group->decel_boxes.clear();
      group->stop_boxes.clear();
      for (const QJsonValue& boxValue :
           normalizedGroup.value(QStringLiteral("decel_boxes")).toArray())
      {
        forklift_perception_business::SafetyBox box;
        if (!jsonBox(boxValue.toObject(), &box, error)) return false;
        group->decel_boxes.push_back(box);
      }
      for (const QJsonValue& boxValue :
           normalizedGroup.value(QStringLiteral("stop_boxes")).toArray())
      {
        forklift_perception_business::SafetyBox box;
        if (!jsonBox(boxValue.toObject(), &box, error)) return false;
        group->stop_boxes.push_back(box);
      }
    }
  }
  // 与源控制台写回口径一致：运行时 body_3d 也使用本次编辑后的方向组。
  protection->body_3d.directions = protection->directions;
  protection->body_3d.sensor_receive_timeout_ms = protection->sensor_receive_timeout_ms;
  protection->body_3d.source_timestamp_future_tolerance_ms =
      protection->source_timestamp_future_tolerance_ms;
  return true;
}

bool overlayEvaluator(EvaluatorSnapshot* evaluator, const QJsonObject& config,
                      QString* error)
{
  const QJsonObject route = config.value(QStringLiteral("route")).toObject();
  const QJsonArray stopBoxes =
      route.value(QStringLiteral("stop_zone")).toObject()
          .value(QStringLiteral("boxes")).toArray();
  const QJsonArray decelBoxes =
      route.value(QStringLiteral("decel_zone")).toObject()
          .value(QStringLiteral("boxes")).toArray();
  if (stopBoxes.size() != 1 || decelBoxes.size() != 1)
  {
    *error = QStringLiteral("运行路线区只支持一个停车框和一个减速框，不能丢失多余框");
    return false;
  }
  const QJsonObject stop = stopBoxes.at(0).toObject();
  const QJsonObject decel = decelBoxes.at(0).toObject();
  evaluator->enabled = route.value(QStringLiteral("enabled")).toBool();
  evaluator->start_offset_m = route.value(QStringLiteral("start_offset_m")).toDouble();
  evaluator->stop_zone.length = stop.value(QStringLiteral("length")).toDouble();
  evaluator->stop_zone.width = stop.value(QStringLiteral("width")).toDouble();
  evaluator->stop_zone.height = stop.value(QStringLiteral("height")).toDouble();
  evaluator->stop_zone.offset_y = stop.value(QStringLiteral("center_y")).toDouble();
  evaluator->stop_zone.offset_z = stop.value(QStringLiteral("center_z")).toDouble();
  evaluator->decel_zone.length = decel.value(QStringLiteral("length")).toDouble();
  evaluator->decel_zone.width = decel.value(QStringLiteral("width")).toDouble();
  evaluator->decel_zone.height = decel.value(QStringLiteral("height")).toDouble();
  evaluator->decel_zone.offset_y = decel.value(QStringLiteral("center_y")).toDouble();
  evaluator->decel_zone.offset_z = decel.value(QStringLiteral("center_z")).toDouble();
  return true;
}

struct DisplayPoint
{
  float x{0.0f};
  float y{0.0f};
  float z{0.0f};
};

struct DisplayBox
{
  double cx{0.0};
  double cy{0.0};
  double cz{0.0};
  double halfLength{0.0};
  double halfWidth{0.0};
  double halfHeight{0.0};
};

QVector<DisplayPoint> voxelSample(const QVector<DisplayPoint>& input, double leaf, int budget)
{
  const double step = leaf > 0.02 ? leaf : 0.02;
  std::unordered_set<quint64> seen;
  seen.reserve(static_cast<std::size_t>(budget * 2));
  QVector<DisplayPoint> result;
  result.reserve(qMin(input.size(), budget));
  for (const DisplayPoint& point : input)
  {
    const qint64 ix = static_cast<qint64>(std::floor(point.x / step)) & 0x1FFFFF;
    const qint64 iy = static_cast<qint64>(std::floor(point.y / step)) & 0x1FFFFF;
    const qint64 iz = static_cast<qint64>(std::floor(point.z / step)) & 0x1FFFFF;
    const quint64 key = (static_cast<quint64>(ix) << 42) |
                        (static_cast<quint64>(iy) << 21) | static_cast<quint64>(iz);
    if (!seen.insert(key).second) continue;
    result.append(point);
    if (result.size() >= budget) break;
  }
  return result;
}

QByteArray makeCloudBody(const QString& sessionId, const QString& generation,
                         const QString& configRevision, int kind, quint64 seq, int validForMs,
                         const QVector<DisplayPoint>& points)
{
  QJsonObject meta;
  meta.insert(QStringLiteral("session_id"), sessionId);
  meta.insert(QStringLiteral("display_generation"), generation);
  meta.insert(QStringLiteral("config_revision"), configRevision);
  meta.insert(QStringLiteral("valid_for_ms"), validForMs);
  const QByteArray metaBytes = QJsonDocument(meta).toJson(QJsonDocument::Compact);
  static const char magic[8] = {'A', 'N', 'T', 'P', 'C', '1', '\r', '\n'};
  QByteArray body;
  body.resize(32 + metaBytes.size() + points.size() * 12);
  QDataStream stream(&body, QIODevice::WriteOnly);
  stream.setByteOrder(QDataStream::LittleEndian);
  stream.writeRawData(magic, 8);
  stream << static_cast<quint16>(1) << static_cast<quint16>(kind)
         << static_cast<quint32>(points.size()) << seq
         << static_cast<quint32>(metaBytes.size()) << static_cast<quint32>(0);
  stream.writeRawData(metaBytes.constData(), metaBytes.size());
  for (const DisplayPoint& point : points)
  {
    const float values[] = {point.x, point.y, point.z};
    for (float value : values)
    {
      quint32 bits = 0;
      std::memcpy(&bits, &value, sizeof(bits));
      stream << bits;
    }
  }
  return body;
}

}  // namespace

struct RosPerceptionBackend::Impl
{
  struct Baseline
  {
    FilterSnapshot filter;
    ProtectionSnapshot protection;
    EvaluatorSnapshot evaluator;
    forklift_perception_business::PerceptionSuiteMetadata metadata;
    QString displayName;
    QString suiteKind;
    bool isTemplate{false};
  };

  std::string startupError;
  std::atomic<bool> stopping{false};
  std::atomic<PerceptionBridge*> bridge{nullptr};
  // 只有原 Business 的读写服务都在线时，桥接才能对外宣告 perception-console。
  // 车体没装/没启动感知节点时 pong 不能带能力位，否则 ant_ui 会发送感知请求并
  // 得到一条让现场难以理解的“服务不可用: /forklift_perception/list_profiles”。
  std::atomic<bool> servicesAvailable{false};
  /** @brief 0=严格全部；1=任一服务在线；2=不检查（调试）。构造后只读。 */
  int serviceCheckMode{0};
  std::mutex serviceWatchMutex;
  std::condition_variable serviceWatchCv;
  std::thread serviceWatchThread;

  ros::CallbackQueue callbackQueue;
  ros::NodeHandle node;
  std::vector<ros::Subscriber> coreSubscribers;
  std::unique_ptr<ros::AsyncSpinner> spinner;

  std::mutex snapshotsMutex;
  bool hasFilter{false};
  bool hasProtection{false};
  bool hasEvaluator{false};
  FilterSnapshot filter;
  ProtectionSnapshot protection;
  EvaluatorSnapshot evaluator;
  QString lastSnapshotEventKey;
  bool haveSnapshotEventKey{false};

  std::mutex vehicleMutex;
  bool vehicleReceived{false};
  bool vehicleIdle{false};
  std::chrono::steady_clock::time_point vehicleAt;
  std::string vehicleText;
  std::chrono::steady_clock::time_point lastGateEventAt;
  bool gateEventSent{false};
  bool gateEventIdle{false};

  std::mutex bundlesMutex;
  QHash<quint64, Baseline> bundles;

  struct AdminGrant
  {
    QString token;
    std::chrono::steady_clock::time_point expiresAt;
  };
  std::mutex adminMutex;
  QHash<quint64, AdminGrant> adminGrants;
  std::string adminPassword;

  struct DisplayCache
  {
    QVector<DisplayPoint> points;
    std::chrono::steady_clock::time_point at;
  };
  struct DisplayState
  {
    quint64 connId{0};
    QString sessionId;
    QString generation;
    QString configRevision;
    bool intrusion{false};
    bool calibration{false};
    int timeoutMs{800};
    QHash<QString, QVector<DisplayBox>> boxes;
    QHash<QString, DisplayCache> caches;
    DisplayCache calibrationCache;
    bool dirty{false};
    std::chrono::steady_clock::time_point lastSent;
    quint64 seq{0};
    std::vector<ros::Subscriber> subscribers;
  };
  std::mutex displayMutex;
  QHash<quint64, std::shared_ptr<DisplayState>> displays;
  QTimer displayTimer;

  std::mutex indicatorsMutex;
  QJsonArray indicators;

  std::mutex threadsMutex;
  std::vector<std::thread> threads;

  static const std::vector<std::string>& requiredServices()
  {
    static const std::vector<std::string> services = {
        "/forklift_perception/list_profiles",
        "/forklift_perception/list_templates",
        "/forklift_perception/get_profile",
        "/forklift_perception/get_template",
        "/forklift_perception/apply_config",
        "/forklift_perception/save_suite",
        "/forklift_perception/delete_profile",
    };
    return services;
  }

  // 车体感知栈已迁到 forklift_perception_in_msgs：旧 Business 的七个套件服务
  // （list_profiles 等）在新 business 节点里已经不再提供。新节点发布
  // operating_condition_status 作为运行状态回执，用它作为“新感知栈在线”的信号。
  // 没有它时仍按旧的七个 Business 服务判断（兼容旧车体）。
  static bool newPerceptionStackAlive()
  {
    ros::master::V_TopicInfo infos;
    if (!ros::master::getTopics(infos)) return false;
    for (const auto& info : infos)
    {
      if (info.name == "/forklift_perception/operating_condition_status" &&
          info.datatype == "forklift_perception_in_msgs/OperatingConditionStatus")
      {
        return true;
      }
    }
    return false;
  }

  void watchPerceptionServices()
  {
    while (!stopping.load())
    {
      bool available = true;
      if (serviceCheckMode == 1)
      {
        // 宽松模式：七个 Business 服务里任意一个在线即可宣告能力位。
        available = false;
        for (const std::string& service : requiredServices())
        {
          if (stopping.load()) return;
          if (ros::service::exists(service, false))
          {
            available = true;
            break;
          }
        }
      }
      else if (serviceCheckMode != 2)
      {
        // 严格模式（默认）：七个服务必须全部在线。
        for (const std::string& service : requiredServices())
        {
          if (stopping.load()) return;
          if (!ros::service::exists(service, false))
          {
            available = false;
            break;
          }
        }
      }
      // 新感知栈不再有旧 Business 服务：operating_condition_status 话题在线即算
      // 感知服务在线，否则已连车体也永远得不到 perception-console 能力位。
      if (!available && newPerceptionStackAlive()) available = true;
      // mode 2 故意不探测服务：调试时即使没有感知程序也宣告能力位，
      // 让客户端能走到 hello / service-unavailable 的真实路径。
      const bool changed = servicesAvailable.exchange(available) != available;
      if (changed)
      {
        if (available)
          ROS_INFO("windows_bus_gateway: 感知服务在线（校验模式 %d），开始声明 "
                   "perception-console 能力", serviceCheckMode);
        else
          ROS_WARN("windows_bus_gateway: 未检测到感知服务（旧 Business 服务与 "
                   "forklift_perception_in_msgs 状态话题均不在线），暂不声明 "
                   "perception-console 能力");
      }
      std::unique_lock<std::mutex> lock(serviceWatchMutex);
      serviceWatchCv.wait_for(lock, std::chrono::milliseconds(3000),
                              [this]() { return stopping.load(); });
    }
  }

  explicit Impl(int perceptionServiceCheckMode = 0)
  {
    serviceCheckMode =
        perceptionServiceCheckMode >= 0 && perceptionServiceCheckMode <= 2
            ? perceptionServiceCheckMode
            : 0;
    if (serviceCheckMode == 2)
    {
      servicesAvailable.store(true);
      ROS_WARN("windows_bus_gateway: perception_service_check_mode=2：不检查感知 Business "
               "服务是否在线（仅调试用）");
    }
    if (!ros::isInitialized())
    {
      startupError = "ROS 尚未初始化";
      return;
    }
    ros::NodeHandle privateNode("~");
    privateNode.param<std::string>("perception_admin_password", adminPassword, "");
    node.setCallbackQueue(&callbackQueue);
    try
    {
      initIndicators();
      coreSubscribers.push_back(node.subscribe<FilterSnapshot>(
          "/forklift_perception/applied_config/filter", 1,
          [this](const FilterSnapshot::ConstPtr& message) {
            std::lock_guard<std::mutex> lock(snapshotsMutex);
            filter = *message;
            hasFilter = true;
            broadcastEffectiveLocked();
          }));
      coreSubscribers.push_back(node.subscribe<ProtectionSnapshot>(
          "/forklift_perception/applied_config/protection", 1,
          [this](const ProtectionSnapshot::ConstPtr& message) {
            std::lock_guard<std::mutex> lock(snapshotsMutex);
            protection = *message;
            hasProtection = true;
            broadcastEffectiveLocked();
          }));
      coreSubscribers.push_back(node.subscribe<EvaluatorSnapshot>(
          "/forklift_perception/applied_config/trajectory_evaluator", 1,
          [this](const EvaluatorSnapshot::ConstPtr& message) {
            std::lock_guard<std::mutex> lock(snapshotsMutex);
            evaluator = *message;
            hasEvaluator = true;
            broadcastEffectiveLocked();
          }));
      coreSubscribers.push_back(node.subscribe<VehicleStatus>(
          "/vehicle/complete_status", 1,
          [this](const VehicleStatus::ConstPtr& message) {
            std::lock_guard<std::mutex> lock(vehicleMutex);
            vehicleReceived = true;
            vehicleIdle = message->Vehicle.vehicle_state == 1;
            vehicleText = "vehicle_state=" +
                          std::to_string(static_cast<int>(message->Vehicle.vehicle_state));
            vehicleAt = std::chrono::steady_clock::now();
            broadcastGateLocked();
          }));
      coreSubscribers.push_back(node.subscribe<forklift_3d_protection::SafetyStatus>(
          "/forklift_perception/safety_status", 1,
          [this](const forklift_3d_protection::SafetyStatus::ConstPtr& message) {
            if (message) updateSafetyStatus(*message);
          }));
      coreSubscribers.push_back(node.subscribe<forklift_3d_protection::SafetyFeedback>(
          "/forklift_perception/safety_feedback", 1,
          [this](const forklift_3d_protection::SafetyFeedback::ConstPtr& message) {
            if (message) updateFeedback(*message);
          }));
      coreSubscribers.push_back(
          node.subscribe<op_trajectory_evaluator_v2::TrajectoryAvoidanceStatus>(
          "/forklift_perception/trajectory_avoidance_status", 1,
          [this](const op_trajectory_evaluator_v2::TrajectoryAvoidanceStatus::ConstPtr& message) {
            if (message) updateRouteStatus(*message);
          }));
      spinner = std::make_unique<ros::AsyncSpinner>(1, &callbackQueue);
      spinner->start();
      displayTimer.setInterval(200);
      QObject::connect(&displayTimer, &QTimer::timeout, [this]() { flushDisplay(); });
      displayTimer.start();
      serviceWatchThread = std::thread([this]() { watchPerceptionServices(); });
    }
    catch (const std::exception& exception)
    {
      startupError = std::string("订阅失败: ") + exception.what();
    }
  }

  ~Impl() { shutdown(); }

  void shutdown()
  {
    stopping.store(true);
    serviceWatchCv.notify_all();
    if (serviceWatchThread.joinable()) serviceWatchThread.join();
    displayTimer.stop();
    {
      std::lock_guard<std::mutex> lock(displayMutex);
      closeAllDisplaysLocked();
    }
    if (spinner) spinner->stop();
    std::vector<std::thread> pending;
    {
      std::lock_guard<std::mutex> lock(threadsMutex);
      pending.swap(threads);
    }
    for (auto& thread : pending)
    {
      if (thread.joinable()) thread.join();
    }
    spinner.reset();
    node.shutdown();
  }

  void postComplete(const PerceptionRequest& request, const QJsonObject& result)
  {
    if (stopping.load()) return;
    PerceptionBridge* target = bridge.load();
    if (target == nullptr) return;
    if (QCoreApplication::instance() == nullptr) return;
    QMetaObject::invokeMethod(
        QCoreApplication::instance(),
        [target, request, result]() {
          target->complete(request.connId, request.id, result);
        },
        Qt::QueuedConnection);
  }

  void postFail(const PerceptionRequest& request, const QString& code,
                const QString& message)
  {
    if (stopping.load()) return;
    PerceptionBridge* target = bridge.load();
    if (target == nullptr) return;
    if (QCoreApplication::instance() == nullptr) return;
    QMetaObject::invokeMethod(
        QCoreApplication::instance(),
        [target, request, code, message]() {
          target->fail(request.connId, request.id, code, message);
        },
        Qt::QueuedConnection);
  }

  void initIndicators()
  {
    const char* ids[] = {"input", "cloud", "route", "safety", "front", "rear", "left", "right"};
    const char* labels[] = {"防护输入", "点云坐标", "路线", "安全状态",
                            "前方", "后方", "左方", "右方"};
    std::lock_guard<std::mutex> lock(indicatorsMutex);
    indicators = QJsonArray();
    for (int i = 0; i < 8; ++i)
    {
      QJsonObject item;
      item.insert(QStringLiteral("id"), QString::fromLatin1(ids[i]));
      item.insert(QStringLiteral("label"), QString::fromUtf8(labels[i]));
      item.insert(QStringLiteral("level"), QStringLiteral("unknown"));
      item.insert(QStringLiteral("tooltip"), QStringLiteral("等待数据"));
      indicators.append(item);
    }
  }

  QJsonArray indicatorSnapshot()
  {
    std::lock_guard<std::mutex> lock(indicatorsMutex);
    return indicators;
  }

  void setIndicator(int index, const QString& level, const QString& tooltip)
  {
    if (index < 0 || index >= 8) return;
    QJsonArray snapshot;
    {
      std::lock_guard<std::mutex> lock(indicatorsMutex);
      QJsonObject item = indicators.at(index).toObject();
      if (item.value(QStringLiteral("level")).toString() == level &&
          item.value(QStringLiteral("tooltip")).toString() == tooltip)
        return;
      item.insert(QStringLiteral("level"), level);
      item.insert(QStringLiteral("tooltip"), tooltip);
      indicators.replace(index, item);
      snapshot = indicators;
    }
    QJsonObject event;
    event.insert(QStringLiteral("type"), QStringLiteral("indicators"));
    event.insert(QStringLiteral("items"), snapshot);
    broadcastEvent(event);
  }

  void updateSafetyStatus(const forklift_3d_protection::SafetyStatus& message)
  {
    const bool healthy = isHealthyProtection(message.level, message.health,
                                              message.requested_action,
                                              message.config_consistent);
    const QString inputDetail =
        healthy ? QStringLiteral("防护输入及点云有效")
                : QStringLiteral("防护输入、点云时效或配置异常；当前消息不能进一步区分原因");
    const QString inputLevel = healthy ? (message.level == "DISABLED"
                                               ? QStringLiteral("disabled")
                                               : QStringLiteral("normal"))
                                        : QStringLiteral("stop");
    setIndicator(0, inputLevel, inputDetail);
    setIndicator(1, inputLevel, inputDetail);
    int safetyColor = 0;
    QString safetyDetail;
    safetyIndicator(message.level, message.health, message.requested_action,
                    message.config_consistent, &safetyColor, &safetyDetail);
    setIndicator(3, levelKey(safetyColor), safetyDetail);
  }

  void updateRouteStatus(
      const op_trajectory_evaluator_v2::TrajectoryAvoidanceStatus& message)
  {
    int color = 0;
    QString detail;
    safetyIndicator(message.level, message.health, message.requested_action,
                    message.config_consistent, &color, &detail);
    setIndicator(2, levelKey(color), detail);
  }

  void updateFeedback(const forklift_3d_protection::SafetyFeedback& message)
  {
    const char* names[] = {"front", "rear", "left", "right"};
    for (int directionIndex = 0; directionIndex < 4; ++directionIndex)
    {
      const std::string direction = names[directionIndex];
      bool found = false;
      int worstColor = 0;
      QStringList details;
      for (const auto& region : message.regions)
      {
        if (region.direction != direction) continue;
        found = true;
        if (!region.enabled) continue;
        const bool abnormal = !isKnownSafetyLevel(region.level) || region.level == "UNKNOWN";
        const bool fault = !region.data_valid || abnormal || region.level == "STOP";
        const int color = fault ? 3 : (region.level == "DECELERATE" ? 2 : 1);
        worstColor = qMax(worstColor, color);
        details.append(text(region.group_id) + QStringLiteral("：") +
                       (!region.data_valid ? QStringLiteral("点云无效或超时")
                                           : levelChinese(region.level)));
      }
      const QString detail =
          details.isEmpty()
              ? (found ? QStringLiteral("未启用") : QStringLiteral("等待数据"))
              : details.join(QStringLiteral("；"));
      setIndicator(4 + directionIndex,
                   !found ? QStringLiteral("unknown") : levelKey(worstColor), detail);
    }
  }

  void broadcastEvent(const QJsonObject& event)
  {
    if (stopping.load()) return;
    PerceptionBridge* target = bridge.load();
    if (target == nullptr || QCoreApplication::instance() == nullptr) return;
    QMetaObject::invokeMethod(
        QCoreApplication::instance(),
        [target, event]() { target->broadcastEvent(event); },
        Qt::QueuedConnection);
  }

  void broadcastEffectiveLocked()
  {
    // 调用方持有 snapshotsMutex。
    QJsonObject content;
    QString key;
    const bool complete = hasFilter && hasProtection && hasEvaluator &&
                          revisionsAligned(filter, protection, evaluator);
    if (complete)
    {
      key = QStringLiteral("complete:%1").arg(filter.config_revision);
      content.insert(QStringLiteral("complete"), true);
      content.insert(QStringLiteral("config"),
                     configJson(filter, protection, evaluator, QStringLiteral("base"),
                                text(filter.identity.profile_id), false));
      content.insert(QStringLiteral("config_revision"),
                     revisionText(filter.config_revision));
    }
    else
    {
      key = QStringLiteral("incomplete:%1:%2:%3").arg(hasFilter ? 1 : 0)
                .arg(hasProtection ? 1 : 0).arg(hasEvaluator ? 1 : 0);
      if (hasFilter) key += QStringLiteral(":%1").arg(filter.config_revision);
      if (hasProtection) key += QStringLiteral(":%1").arg(protection.config_revision);
      if (hasEvaluator) key += QStringLiteral(":%1").arg(evaluator.config_revision);
      content.insert(QStringLiteral("complete"), false);
      content.insert(QStringLiteral("reason"),
                     hasFilter && hasProtection && hasEvaluator
                         ? QStringLiteral("三个运行节点尚未回显同一 config_revision")
                         : QStringLiteral("三路已应用快照尚未全部到达"));
    }
    if (haveSnapshotEventKey && key == lastSnapshotEventKey) return;
    lastSnapshotEventKey = key;
    haveSnapshotEventKey = true;
    content.insert(QStringLiteral("type"), QStringLiteral("effective_config"));
    broadcastEvent(content);
    if (complete)
    {
      {
        std::lock_guard<std::mutex> lock(adminMutex);
        adminGrants.clear();
      }
      QJsonObject confirmation;
      confirmation.insert(QStringLiteral("type"), QStringLiteral("apply_confirmation"));
      confirmation.insert(QStringLiteral("target_revision"),
                          revisionText(filter.config_revision));
      confirmation.insert(QStringLiteral("confirmed"), true);
      broadcastEvent(confirmation);
    }
  }

  void broadcastGateLocked()
  {
    // 调用方持有 vehicleMutex。按状态变化或最多 800ms 一次发送，客户端仍以
    // valid_for_ms=2000 判断是否新鲜，断流时不会一直保持可编辑。
    const auto now = std::chrono::steady_clock::now();
    const bool changed = !gateEventSent || gateEventIdle != vehicleIdle;
    if (!changed && now - lastGateEventAt < std::chrono::milliseconds(800)) return;
    gateEventSent = true;
    gateEventIdle = vehicleIdle;
    lastGateEventAt = now;
    if (!vehicleIdle)
    {
      std::lock_guard<std::mutex> lock(adminMutex);
      adminGrants.clear();
    }
    QJsonObject gate;
    gate.insert(QStringLiteral("received"), vehicleReceived);
    gate.insert(QStringLiteral("idle"), vehicleIdle);
    gate.insert(QStringLiteral("text"), text(vehicleText));
    gate.insert(QStringLiteral("valid_for_ms"), 2000);
    QJsonObject content;
    content.insert(QStringLiteral("type"), QStringLiteral("vehicle_gate"));
    content.insert(QStringLiteral("gate"), gate);
    broadcastEvent(content);
  }

  void runAsync(std::function<void()> work)
  {
    std::lock_guard<std::mutex> lock(threadsMutex);
    if (stopping.load()) return;
    threads.emplace_back(std::move(work));
  }

  bool callList(const char* serviceName, std::vector<std::string>* ids,
                std::vector<std::uint32_t>* versions, std::vector<std::string>* names,
                std::vector<std::string>* kinds, QString* error)
  {
    ros::NodeHandle workerNode;
    // ServiceClient 的响应必须被 spin；这里统一挂到本后端自己的回调队列，
    // 由已启动的 AsyncSpinner 处理，不能依赖网关未启动的全局回调线程。
    workerNode.setCallbackQueue(&callbackQueue);
    if (std::string(serviceName).find("template") != std::string::npos)
    {
      using Service = forklift_perception_business::ListPerceptionTemplates;
      ros::ServiceClient client = workerNode.serviceClient<Service>(serviceName);
      if (!ros::service::waitForService(serviceName, ros::Duration(1.0)))
      {
        *error = QStringLiteral("服务不可用: %1").arg(QString::fromLatin1(serviceName));
        return false;
      }
      Service service;
      if (!client.call(service))
      {
        *error = QStringLiteral("服务调用失败: %1").arg(QString::fromLatin1(serviceName));
        return false;
      }
      *ids = service.response.template_ids;
      *versions = service.response.versions;
      *names = service.response.display_names;
      kinds->clear();
      return true;
    }
    using Service = forklift_perception_business::ListPerceptionProfiles;
    ros::ServiceClient client = workerNode.serviceClient<Service>(serviceName);
    if (!ros::service::waitForService(serviceName, ros::Duration(1.0)))
    {
      *error = QStringLiteral("服务不可用: %1").arg(QString::fromLatin1(serviceName));
      return false;
    }
    Service service;
    if (!client.call(service))
    {
      *error = QStringLiteral("服务调用失败: %1").arg(QString::fromLatin1(serviceName));
      return false;
    }
    *ids = service.response.profile_ids;
    *versions = service.response.versions;
    *names = service.response.display_names;
    *kinds = service.response.suite_kinds;
    return true;
  }

  template <typename Service>
  bool callService(const QString& name, Service* service, QString* error)
  {
    ros::NodeHandle workerNode;
    workerNode.setCallbackQueue(&callbackQueue);
    ros::ServiceClient client = workerNode.serviceClient<Service>(name.toStdString());
    if (!ros::service::waitForService(name.toStdString(), ros::Duration(2.0)))
    {
      *error = QStringLiteral("服务不可用: %1").arg(name);
      return false;
    }
    if (!client.call(*service))
    {
      *error = QStringLiteral("服务调用失败: %1").arg(name);
      return false;
    }
    return true;
  }

  void listSuites(const PerceptionRequest& request)
  {
    // 新感知栈（forklift_perception_in_msgs）的 business 节点已不提供旧的
    // list_profiles / list_templates 服务。返回空目录而不是 service-unavailable：
    // 否则 ANT 握手成功后的 refresh() 会收到该错误码，立即把链路降回 Unsupported，
    // 页头又变成“感知服务不可用”。
    if (!ros::service::exists("/forklift_perception/list_profiles", false) &&
        newPerceptionStackAlive())
    {
      QJsonObject result;
      result.insert(QStringLiteral("suites"), QJsonArray());
      result.insert(QStringLiteral("templates"), QJsonArray());
      postComplete(request, result);
      return;
    }
    std::vector<std::string> profileIds, profileNames, profileKinds;
    std::vector<std::uint32_t> profileVersions;
    QString error;
    if (!callList("/forklift_perception/list_profiles", &profileIds, &profileVersions,
                  &profileNames, &profileKinds, &error))
    {
      postFail(request, QStringLiteral("service-unavailable"), error);
      return;
    }
    std::vector<std::string> templateIds, templateNames, noKinds;
    std::vector<std::uint32_t> templateVersions;
    if (!callList("/forklift_perception/list_templates", &templateIds, &templateVersions,
                  &templateNames, &noKinds, &error))
    {
      postFail(request, QStringLiteral("service-unavailable"), error);
      return;
    }
    QJsonArray suites;
    for (std::size_t i = 0; i < profileIds.size(); ++i)
    {
      QJsonObject suite;
      suite.insert(QStringLiteral("id"), text(profileIds[i]));
      suite.insert(QStringLiteral("display_name"),
                   i < profileNames.size() ? text(profileNames[i]) : text(profileIds[i]));
      suite.insert(QStringLiteral("description"), QString());
      suite.insert(QStringLiteral("version"),
                   i < profileVersions.size() ? static_cast<double>(profileVersions[i]) : 1.0);
      suite.insert(QStringLiteral("revision"), QString());
      suite.insert(QStringLiteral("suite_kind"),
                   i < profileKinds.size() ? text(profileKinds[i]) : QStringLiteral("base"));
      suite.insert(QStringLiteral("is_template"), false);
      suites.append(suite);
    }
    QJsonArray templates;
    for (std::size_t i = 0; i < templateIds.size(); ++i)
    {
      QJsonObject suite;
      suite.insert(QStringLiteral("id"), text(templateIds[i]));
      suite.insert(QStringLiteral("display_name"),
                   i < templateNames.size() ? text(templateNames[i]) : text(templateIds[i]));
      suite.insert(QStringLiteral("description"), QString());
      suite.insert(QStringLiteral("version"),
                   i < templateVersions.size()
                       ? static_cast<double>(templateVersions[i])
                       : 1.0);
      suite.insert(QStringLiteral("revision"), QString());
      suite.insert(QStringLiteral("suite_kind"), QStringLiteral("base"));
      suite.insert(QStringLiteral("is_template"), true);
      templates.append(suite);
    }
    QJsonObject result;
    result.insert(QStringLiteral("suites"), suites);
    result.insert(QStringLiteral("templates"), templates);
    postComplete(request, result);
  }

  QString lookupDisplayName(const std::string& id, bool isTemplate)
  {
    std::vector<std::string> ids, names, kinds;
    std::vector<std::uint32_t> versions;
    QString error;
    const char* service = isTemplate ? "/forklift_perception/list_templates"
                                     : "/forklift_perception/list_profiles";
    if (callList(service, &ids, &versions, &names, &kinds, &error))
    {
      for (std::size_t i = 0; i < ids.size() && i < names.size(); ++i)
      {
        if (ids[i] == id) return text(names[i]);
      }
    }
    return text(id);
  }

  void getSuite(const PerceptionRequest& request)
  {
    const std::string id = request.params.value(QStringLiteral("suite_id"))
                               .toString().toStdString();
    const std::uint32_t version =
        static_cast<std::uint32_t>(request.params.value(QStringLiteral("version")).toInt());
    const bool isTemplate =
        request.params.value(QStringLiteral("is_template")).toBool(false);
    if (id.empty())
    {
      postFail(request, QStringLiteral("missing-param"), QStringLiteral("suite_id 不能为空"));
      return;
    }
    ros::NodeHandle workerNode;
    workerNode.setCallbackQueue(&callbackQueue);
    FilterSnapshot filter;
    ProtectionSnapshot protection;
    EvaluatorSnapshot evaluator;
    std::string suiteKind = "base";
    forklift_perception_business::PerceptionSuiteMetadata metadata;
    bool hasMetadata = false;
    QString message;
    if (isTemplate)
    {
      using Service = forklift_perception_business::GetPerceptionTemplate;
      ros::ServiceClient client =
          workerNode.serviceClient<Service>("/forklift_perception/get_template");
      if (!ros::service::waitForService("/forklift_perception/get_template",
                                        ros::Duration(1.0)))
      {
        postFail(request, QStringLiteral("service-unavailable"),
                 QStringLiteral("服务不可用: get_template"));
        return;
      }
      Service service;
      service.request.template_id = id;
      service.request.version = version;
      if (!client.call(service))
      {
        postFail(request, QStringLiteral("service-call-failed"),
                 QStringLiteral("get_template 调用失败"));
        return;
      }
      if (!service.response.found)
      {
        postFail(request, QStringLiteral("suite-not-found"), text(service.response.message));
        return;
      }
      filter = service.response.filter;
      protection = service.response.protection;
      evaluator = service.response.evaluator;
      message = text(service.response.message);
    }
    else
    {
      using Service = forklift_perception_business::GetPerceptionProfile;
      ros::NodeHandle workerNode;
      workerNode.setCallbackQueue(&callbackQueue);
      ros::ServiceClient client =
          workerNode.serviceClient<Service>("/forklift_perception/get_profile");
      if (!ros::service::waitForService("/forklift_perception/get_profile",
                                        ros::Duration(1.0)))
      {
        postFail(request, QStringLiteral("service-unavailable"),
                 QStringLiteral("服务不可用: get_profile"));
        return;
      }
      Service service;
      service.request.profile_id = id;
      service.request.version = version;
      if (!client.call(service))
      {
        postFail(request, QStringLiteral("service-call-failed"),
                 QStringLiteral("get_profile 调用失败"));
        return;
      }
      if (!service.response.found)
      {
        postFail(request, QStringLiteral("suite-not-found"), text(service.response.message));
        return;
      }
      filter = service.response.filter;
      protection = service.response.protection;
      evaluator = service.response.evaluator;
      suiteKind = service.response.metadata.suite_kind.empty()
                      ? "base"
                      : service.response.metadata.suite_kind;
      metadata = service.response.metadata;
      hasMetadata = true;
      message = text(service.response.message);
    }
    if (!revisionsAligned(filter, protection, evaluator))
    {
      postFail(request, QStringLiteral("suite-revision-mismatch"),
               QStringLiteral("三份快照的 config_revision 不一致，拒绝拼接"));
      return;
    }
    const QString displayName = lookupDisplayName(id, isTemplate);
    {
      Baseline bundle;
      bundle.filter = filter;
      bundle.protection = protection;
      bundle.evaluator = evaluator;
      bundle.metadata = metadata;
      if (!hasMetadata) bundle.metadata.suite_kind = suiteKind;
      bundle.displayName = displayName;
      bundle.suiteKind = text(suiteKind);
      bundle.isTemplate = isTemplate;
      std::lock_guard<std::mutex> lock(bundlesMutex);
      bundles.insert(request.connId, bundle);
    }
    QJsonObject result;
    result.insert(QStringLiteral("config"),
                  configJson(filter, protection, evaluator, text(suiteKind),
                             displayName, isTemplate));
    postComplete(request, result);
  }

  void getEffective(const PerceptionRequest& request)
  {
    FilterSnapshot filterCopy;
    ProtectionSnapshot protectionCopy;
    EvaluatorSnapshot evaluatorCopy;
    bool complete = false;
    QString reason;
    {
      std::lock_guard<std::mutex> lock(snapshotsMutex);
      complete = hasFilter && hasProtection && hasEvaluator &&
                 revisionsAligned(filter, protection, evaluator);
      if (complete)
      {
        filterCopy = filter;
        protectionCopy = protection;
        evaluatorCopy = evaluator;
      }
      else if (!hasFilter || !hasProtection || !hasEvaluator)
      {
        reason = QStringLiteral("三路已应用快照尚未全部到达");
      }
      else
      {
        reason = QStringLiteral("三个运行节点尚未回显同一 config_revision");
      }
    }
    QJsonObject result;
    result.insert(QStringLiteral("complete"), complete);
    if (complete)
    {
      const QString id = text(filterCopy.identity.profile_id);
      result.insert(QStringLiteral("config"),
                    configJson(filterCopy, protectionCopy, evaluatorCopy,
                               QStringLiteral("base"), id, false));
      result.insert(QStringLiteral("config_revision"),
                    revisionText(filterCopy.config_revision));
    }
    else
    {
      result.insert(QStringLiteral("reason"), reason);
    }
    postComplete(request, result);
  }

  void getState(const PerceptionRequest& request)
  {
    QJsonObject gate;
    {
      std::lock_guard<std::mutex> lock(vehicleMutex);
      const bool fresh =
          vehicleReceived &&
          std::chrono::steady_clock::now() - vehicleAt <= std::chrono::milliseconds(2000);
      gate.insert(QStringLiteral("received"), fresh);
      gate.insert(QStringLiteral("idle"), fresh && vehicleIdle);
      gate.insert(QStringLiteral("text"),
                  vehicleReceived ? text(vehicleText) : QStringLiteral("尚未收到车辆状态"));
      gate.insert(QStringLiteral("valid_for_ms"), 2000);
    }
    QJsonObject result;
    result.insert(QStringLiteral("gate"), gate);
    result.insert(QStringLiteral("indicators"), indicatorSnapshot());
    postComplete(request, result);
  }

  void closeDisplayLocked(quint64 connId)
  {
    const auto it = displays.find(connId);
    if (it == displays.end()) return;
    for (auto& subscriber : it.value()->subscribers) subscriber.shutdown();
    displays.erase(it);
  }

  void closeAllDisplaysLocked()
  {
    for (auto it = displays.begin(); it != displays.end(); ++it)
    {
      for (auto& subscriber : it.value()->subscribers) subscriber.shutdown();
    }
    displays.clear();
  }

  void onDisplayCloud(const std::shared_ptr<DisplayState>& state, const QString& sourceTag,
                      const QString& cacheKey, int kind,
                      const sensor_msgs::PointCloud2::ConstPtr& message)
  {
    if (!message || QString::fromStdString(message->header.frame_id) != QStringLiteral("base_link"))
      return;
    QVector<DisplayPoint> points;
    try
    {
      sensor_msgs::PointCloud2ConstIterator<float> ix(*message, "x");
      sensor_msgs::PointCloud2ConstIterator<float> iy(*message, "y");
      sensor_msgs::PointCloud2ConstIterator<float> iz(*message, "z");
      points.reserve(message->width * message->height);
      for (; ix != ix.end(); ++ix, ++iy, ++iz)
      {
        if (!std::isfinite(*ix) || !std::isfinite(*iy) || !std::isfinite(*iz)) continue;
        DisplayPoint point;
        point.x = *ix;
        point.y = *iy;
        point.z = *iz;
        if (kind == 1)
        {
          // 与源控制台默认显示口径一致：仅侵入显示做 ±5 m 近车裁剪；
          // 全量标定不受此限制，便于检查远处标定点。
          if (std::abs(point.x) > 5.0f || std::abs(point.y) > 5.0f) continue;
          bool inside = false;
          const QVector<DisplayBox> boxes = state->boxes.value(sourceTag);
          for (const DisplayBox& box : boxes)
          {
            if (std::abs(point.x - box.cx) <= box.halfLength &&
                std::abs(point.y - box.cy) <= box.halfWidth &&
                std::abs(point.z - box.cz) <= box.halfHeight)
            {
              inside = true;
              break;
            }
          }
          if (!inside) continue;
        }
        points.append(point);
      }
    }
    catch (const std::exception&)
    {
      return;
    }
    const QVector<DisplayPoint> sampled = voxelSample(points, 0.15, 5000);
    std::lock_guard<std::mutex> lock(displayMutex);
    const auto it = displays.constFind(state->connId);
    if (it == displays.constEnd() || it.value() != state) return;
    DisplayCache& cache =
        kind == 2 ? state->calibrationCache : state->caches[cacheKey];
    cache.points = sampled;
    cache.at = std::chrono::steady_clock::now();
    state->dirty = true;
  }

  void flushDisplay()
  {
    std::lock_guard<std::mutex> lock(displayMutex);
    if (displays.isEmpty()) return;
    const auto now = std::chrono::steady_clock::now();
    PerceptionBridge* bridge = this->bridge.load();
    if (bridge == nullptr) return;
    for (auto it = displays.begin(); it != displays.end(); ++it)
    {
      const std::shared_ptr<DisplayState>& state = it.value();
      bool changed = false;
      for (auto cache = state->caches.begin(); cache != state->caches.end();)
      {
        if (now - cache.value().at > std::chrono::milliseconds(state->timeoutMs))
        {
          cache = state->caches.erase(cache);
          changed = true;
        }
        else
          ++cache;
      }
      if (state->calibration && !state->calibrationCache.points.empty() &&
          now - state->calibrationCache.at > std::chrono::milliseconds(state->timeoutMs))
      {
        state->calibrationCache.points.clear();
        changed = true;
      }
      if (changed) state->dirty = true;
      if (!state->dirty || now - state->lastSent < std::chrono::milliseconds(250)) continue;
      if (state->intrusion)
      {
        QVector<DisplayPoint> unionPoints;
        for (const DisplayCache& cache : state->caches) unionPoints += cache.points;
        const QVector<DisplayPoint> sampled = voxelSample(unionPoints, 0.15, 5000);
        const QByteArray body = makeCloudBody(state->sessionId, state->generation,
                                              state->configRevision, 1, ++state->seq,
                                              1500, sampled);
        bridge->sendCloud(state->connId, body);
      }
      if (state->calibration)
      {
        const QByteArray body = makeCloudBody(state->sessionId, state->generation,
                                              state->configRevision, 2, ++state->seq,
                                              1500, state->calibrationCache.points);
        bridge->sendCloud(state->connId, body);
      }
      state->lastSent = now;
      state->dirty = false;
    }
  }

  void startDisplay(const PerceptionRequest& request)
  {
    const QJsonObject params = request.params;
    const bool showIntrusion = params.value(QStringLiteral("show_intrusions")).toBool(false);
    const bool showCalibration = params.value(QStringLiteral("show_calibration")).toBool(false);
    const QString mode = params.value(QStringLiteral("mode")).toString();
    FilterSnapshot filterCopy;
    QJsonObject config;
    {
      std::lock_guard<std::mutex> lock(snapshotsMutex);
      if (!hasFilter)
      {
        postFail(request, QStringLiteral("display-unavailable"),
                 QStringLiteral("尚未收到运行的 Filter 快照，不能确定输入话题"));
        return;
      }
      filterCopy = filter;
      if (mode == QStringLiteral("follow"))
      {
        if (!hasProtection || !hasEvaluator ||
            !revisionsAligned(filter, protection, evaluator))
        {
          postFail(request, QStringLiteral("display-unavailable"),
                   QStringLiteral("三路运行快照尚未对齐，不能生成跟随显示"));
          return;
        }
        config = configJson(filter, protection, evaluator, QStringLiteral("base"),
                            text(filter.identity.profile_id), false);
      }
      else
      {
        config = params.value(QStringLiteral("preview")).toObject();
      }
    }
    if (mode == QStringLiteral("edit") && config.isEmpty())
    {
      postFail(request, QStringLiteral("display-unavailable"),
               QStringLiteral("编辑预览缺少 preview 几何"));
      return;
    }
    auto state = std::make_shared<DisplayState>();
    state->connId = request.connId;
    state->sessionId = params.value(QStringLiteral("session_id")).toString();
    state->generation = params.value(QStringLiteral("display_generation")).toString();
    state->configRevision = params.value(QStringLiteral("config_revision")).toString();
    state->intrusion = showIntrusion;
    state->calibration = showCalibration;
    state->timeoutMs = qBound(200, static_cast<int>(filterCopy.sensor_receive_timeout_ms), 5000);
    if (state->timeoutMs == 0) state->timeoutMs = 800;
    if (state->sessionId.isEmpty() || state->generation.isEmpty())
    {
      postFail(request, QStringLiteral("display-unavailable"),
               QStringLiteral("显示请求缺少 session_id/display_generation"));
      return;
    }
    QSet<QString> sources;
    for (const QJsonValue& directionValue : config.value(QStringLiteral("directions")).toArray())
    {
      const QJsonObject direction = directionValue.toObject();
      if (!direction.value(QStringLiteral("enabled")).toBool(true)) continue;
      for (const QJsonValue& groupValue : direction.value(QStringLiteral("groups")).toArray())
      {
        const QJsonObject group = groupValue.toObject();
        if (!group.value(QStringLiteral("enabled")).toBool(true)) continue;
        const QString source = group.value(QStringLiteral("cloud_source")).toString();
        sources.insert(source);
        QVector<DisplayBox>& boxes = state->boxes[source];
        for (const char* key : {"decel_boxes", "stop_boxes"})
        {
          for (const QJsonValue& boxValue : group.value(QString::fromLatin1(key)).toArray())
          {
            const QJsonObject box = boxValue.toObject();
            if (!box.value(QStringLiteral("enabled")).toBool(true)) continue;
            DisplayBox parsed;
            parsed.cx = box.value(QStringLiteral("center_x")).toDouble();
            parsed.cy = box.value(QStringLiteral("center_y")).toDouble();
            parsed.cz = box.value(QStringLiteral("center_z")).toDouble();
            parsed.halfLength = box.value(QStringLiteral("length")).toDouble() * 0.5;
            parsed.halfWidth = box.value(QStringLiteral("width")).toDouble() * 0.5;
            parsed.halfHeight = box.value(QStringLiteral("height")).toDouble() * 0.5;
            if (parsed.halfLength > 0.0 && parsed.halfWidth > 0.0 && parsed.halfHeight > 0.0)
              boxes.append(parsed);
          }
        }
      }
    }

    QVector<std::pair<std::string, QString>> subscriptions;
    QSet<QString> seen;
    auto addSensorSource = [&](const SensorConfig& sensor, const QString& tag) {
      const std::string topic = !sensor.output_topic.empty() ? sensor.output_topic
                                                              : sensor.input_topic;
      if (topic.empty()) return;
      const QString key = tag + QLatin1Char('|') + text(topic);
      if (seen.contains(key)) return;
      seen.insert(key);
      subscriptions.append({topic, tag});
    };
    for (const QString& source : sources)
    {
      if (source == QStringLiteral("fused"))
      {
        // 源口径：fused 展开为 enabled && fusion_enabled 的滤波来源，而不是读取
        // 已二次融合的 topic；这样逐来源超时与缓存仍然独立。
        for (const auto& sensor : filterCopy.sensors)
          if (sensor.enabled && sensor.fusion_enabled)
            addSensorSource(sensor, QStringLiteral("fused"));
        continue;
      }
      for (const auto& sensor : filterCopy.sensors)
      {
        if (text(sensor.sensor_id) == source && sensor.enabled)
        {
          addSensorSource(sensor, source);
          break;
        }
      }
    }

    std::lock_guard<std::mutex> lock(displayMutex);
    closeDisplayLocked(request.connId);
    displays.insert(request.connId, state);
    try
    {
      if (showIntrusion)
      {
        for (const auto& entry : subscriptions)
        {
          std::weak_ptr<DisplayState> weak = state;
          const QString cacheKey = entry.second + QLatin1Char('|') + text(entry.first);
          state->subscribers.push_back(node.subscribe<sensor_msgs::PointCloud2>(
              entry.first, 1,
              [this, weak, tag = entry.second, cacheKey](
                  const sensor_msgs::PointCloud2::ConstPtr& message) {
                if (auto locked = weak.lock())
                  onDisplayCloud(locked, tag, cacheKey, 1, message);
              }));
        }
      }
      if (showCalibration)
      {
        std::weak_ptr<DisplayState> weak = state;
        state->subscribers.push_back(node.subscribe<sensor_msgs::PointCloud2>(
            "/forklift_perception/debug/points_fused", 1,
            [this, weak](const sensor_msgs::PointCloud2::ConstPtr& message) {
              if (auto locked = weak.lock())
                onDisplayCloud(locked, QString(), QString(), 2, message);
            }));
      }
    }
    catch (const std::exception& exception)
    {
      closeDisplayLocked(request.connId);
      postFail(request, QStringLiteral("display-unavailable"),
               QStringLiteral("无法订阅显示点云: %1").arg(QString::fromUtf8(exception.what())));
      return;
    }
    QJsonObject result;
    result.insert(QStringLiteral("opened"), true);
    postComplete(request, result);
  }

  void stopDisplay(const PerceptionRequest& request)
  {
    {
      std::lock_guard<std::mutex> lock(displayMutex);
      const auto it = displays.constFind(request.connId);
      if (it != displays.constEnd() &&
          (request.params.value(QStringLiteral("session_id")).toString().isEmpty() ||
           it.value()->sessionId ==
               request.params.value(QStringLiteral("session_id")).toString()))
        closeDisplayLocked(request.connId);
    }
    postComplete(request, QJsonObject());
  }

  bool writeGateOpen(QString* error)
  {
    std::lock_guard<std::mutex> lock(vehicleMutex);
    const bool fresh =
        vehicleReceived &&
        std::chrono::steady_clock::now() - vehicleAt <= std::chrono::milliseconds(2000);
    if (!fresh)
    {
      *error = QStringLiteral("尚未收到新鲜的车辆状态，不能写入");
      return false;
    }
    if (!vehicleIdle)
    {
      *error = QStringLiteral("车辆不处于空闲状态，不能写入");
      return false;
    }
    return true;
  }

  bool editingAllowed(quint64 connId, const QJsonObject& params, QString* error)
  {
    if (!writeGateOpen(error)) return false;
    const QString token = params.value(QStringLiteral("admin_token")).toString();
    std::lock_guard<std::mutex> lock(adminMutex);
    const auto it = adminGrants.constFind(connId);
    if (token.isEmpty() || it == adminGrants.constEnd() || it->token != token ||
        std::chrono::steady_clock::now() >= it->expiresAt)
    {
      *error = QStringLiteral("管理员编辑会话未解锁或已过期");
      return false;
    }
    return true;
  }

  void adminUnlock(const PerceptionRequest& request)
  {
    QString gateError;
    if (!writeGateOpen(&gateError))
    {
      postFail(request, QStringLiteral("write-gated"), gateError);
      return;
    }
    const QString password =
        request.params.value(QStringLiteral("password")).toString();
    if (adminPassword.empty())
    {
      postFail(request, QStringLiteral("admin-disabled"),
               QStringLiteral("车端未配置 perception_admin_password，已禁止编辑"));
      return;
    }
    if (password != text(adminPassword))
    {
      postFail(request, QStringLiteral("admin-password-invalid"),
               QStringLiteral("管理员密码不正确"));
      return;
    }
    AdminGrant grant;
    grant.token = QUuid::createUuid().toString(QUuid::WithoutBraces);
    grant.expiresAt = std::chrono::steady_clock::now() + std::chrono::minutes(5);
    {
      std::lock_guard<std::mutex> lock(adminMutex);
      adminGrants.insert(request.connId, grant);
    }
    QJsonObject result;
    result.insert(QStringLiteral("editing_token"), grant.token);
    result.insert(QStringLiteral("valid_for_ms"), 5 * 60 * 1000);
    result.insert(QStringLiteral("permission"), QStringLiteral("manage"));
    postComplete(request, result);
  }

  void adminLock(const PerceptionRequest& request)
  {
    {
      std::lock_guard<std::mutex> lock(adminMutex);
      const auto it = adminGrants.constFind(request.connId);
      if (it != adminGrants.constEnd() &&
          it->token == request.params.value(QStringLiteral("admin_token")).toString())
        adminGrants.remove(request.connId);
    }
    postComplete(request, QJsonObject());
  }

  bool takeBaseline(quint64 connId, Baseline* baseline, QString* error)
  {
    std::lock_guard<std::mutex> lock(bundlesMutex);
    const auto it = bundles.constFind(connId);
    if (it == bundles.constEnd())
    {
      *error = QStringLiteral("当前会话没有读取过完整套件基线，请重新选择套件");
      return false;
    }
    *baseline = it.value();
    return true;
  }

  void storeBaseline(quint64 connId, const Baseline& baseline)
  {
    std::lock_guard<std::mutex> lock(bundlesMutex);
    bundles.insert(connId, baseline);
  }

  void applyConfig(const PerceptionRequest& request)
  {
    Baseline baseline;
    QString error;
    if (!takeBaseline(request.connId, &baseline, &error))
    {
      postFail(request, QStringLiteral("no-baseline"), error);
      return;
    }
    const QString baseRevision =
        request.params.value(QStringLiteral("base_revision")).toString();
    const QJsonObject config = request.params.value(QStringLiteral("config")).toObject();
    if (baseRevision.isEmpty() ||
        baseRevision.toULongLong() != baseline.filter.config_revision ||
        baseRevision != revisionText(baseline.filter.config_revision) ||
        config.value(QStringLiteral("config_revision")).toString() != baseRevision)
    {
      postFail(request, QStringLiteral("stale-revision"),
               QStringLiteral("提交基线已变化，请重新读取套件"));
      return;
    }
    if (config.value(QStringLiteral("suite")).toObject().value(QStringLiteral("id")).toString() !=
        text(baseline.filter.identity.profile_id))
    {
      postFail(request, QStringLiteral("baseline-mismatch"),
               QStringLiteral("提交的套件身份与完整基线不一致"));
      return;
    }
    if (!overlayFilter(&baseline.filter, config, &error) ||
        !overlayProtection(&baseline.protection, config, &error) ||
        !overlayEvaluator(&baseline.evaluator, config, &error))
    {
      postFail(request, QStringLiteral("projection-rejected"), error);
      return;
    }
    forklift_perception_business::ApplyPerceptionConfig service;
    service.request.request_id = request.id.toStdString();
    service.request.base_revision = baseline.filter.config_revision;
    service.request.filter = baseline.filter;
    service.request.protection = baseline.protection;
    service.request.evaluator = baseline.evaluator;
    if (!callService(QStringLiteral("/forklift_perception/apply_config"), &service, &error))
    {
      postFail(request, QStringLiteral("service-unavailable"), error);
      return;
    }
    if (!service.response.accepted)
    {
      postFail(request, QStringLiteral("apply-rejected"), text(service.response.message));
      return;
    }
    const std::uint64_t target = service.response.config_revision;
    baseline.filter.config_revision = target;
    baseline.protection.config_revision = target;
    baseline.evaluator.config_revision = target;
    storeBaseline(request.connId, baseline);
    {
      std::lock_guard<std::mutex> lock(adminMutex);
      adminGrants.remove(request.connId);
    }
    QJsonObject result;
    result.insert(QStringLiteral("accepted"), true);
    result.insert(QStringLiteral("target_revision"), revisionText(target));
    result.insert(QStringLiteral("message"), text(service.response.message));
    postComplete(request, result);
  }

  void saveSuite(const PerceptionRequest& request)
  {
    Baseline baseline;
    QString error;
    if (!takeBaseline(request.connId, &baseline, &error))
    {
      postFail(request, QStringLiteral("no-baseline"), error);
      return;
    }
    const QJsonObject suite = request.params.value(QStringLiteral("suite")).toObject();
    const QJsonObject config = request.params.value(QStringLiteral("config")).toObject();
    const QString suiteId = suite.value(QStringLiteral("id")).toString();
    const QString displayName = suite.value(QStringLiteral("display_name")).toString();
    const bool isTemplate = suite.value(QStringLiteral("is_template")).toBool(false);
    const bool create = request.params.value(QStringLiteral("create")).toBool(false);
    const int version = suite.value(QStringLiteral("version")).toInt(1);
    if (suiteId.isEmpty() || displayName.isEmpty() ||
        config.value(QStringLiteral("suite")).toObject().value(QStringLiteral("id")).toString() !=
            suiteId)
    {
      postFail(request, QStringLiteral("invalid-suite"),
               QStringLiteral("套件 id/名称无效或与提交配置不一致"));
      return;
    }
    if (!create && suiteId != text(baseline.filter.identity.profile_id))
    {
      postFail(request, QStringLiteral("baseline-mismatch"),
               QStringLiteral("覆盖保存只能写回当前编辑基线对应的套件"));
      return;
    }
    if (!overlayFilter(&baseline.filter, config, &error) ||
        !overlayProtection(&baseline.protection, config, &error) ||
        !overlayEvaluator(&baseline.evaluator, config, &error))
    {
      postFail(request, QStringLiteral("projection-rejected"), error);
      return;
    }
    forklift_perception_business::SavePerceptionSuite service;
    service.request.request_id = request.id.toStdString();
    service.request.suite_id = suiteId.toStdString();
    service.request.version = static_cast<std::uint32_t>(version < 0 ? 1 : version);
    service.request.display_name = displayName.toStdString();
    service.request.is_template = isTemplate;
    service.request.metadata = baseline.metadata;
    const QString kind = suite.value(QStringLiteral("suite_kind")).toString();
    if (!kind.isEmpty()) service.request.metadata.suite_kind = kind.toStdString();
    service.request.filter = baseline.filter;
    service.request.protection = baseline.protection;
    service.request.evaluator = baseline.evaluator;
    if (!callService(QStringLiteral("/forklift_perception/save_suite"), &service, &error))
    {
      postFail(request, QStringLiteral("service-unavailable"), error);
      return;
    }
    if (!service.response.accepted)
    {
      postFail(request, QStringLiteral("save-rejected"), text(service.response.message));
      return;
    }
    QJsonObject saved = suite;
    saved.insert(QStringLiteral("version"), static_cast<double>(service.response.version));
    // 只更新当前正在编辑套件的基线版本；另存新套件不替换原编辑基线。
    if (suiteId == text(baseline.filter.identity.profile_id))
    {
      baseline.filter.identity.profile_version = service.response.version;
      baseline.displayName = displayName;
      baseline.isTemplate = isTemplate;
      baseline.metadata = service.request.metadata;
      storeBaseline(request.connId, baseline);
    }
    QJsonObject result;
    result.insert(QStringLiteral("accepted"), true);
    result.insert(QStringLiteral("suite"), saved);
    result.insert(QStringLiteral("message"), text(service.response.message));
    postComplete(request, result);
  }

  void deleteSuite(const PerceptionRequest& request)
  {
    const QString id = request.params.value(QStringLiteral("suite_id")).toString();
    const int version = request.params.value(QStringLiteral("version")).toInt(0);
    if (id.isEmpty() || version < 0)
    {
      postFail(request, QStringLiteral("invalid-param"), QStringLiteral("suite_id/version 无效"));
      return;
    }
    forklift_perception_business::DeletePerceptionProfile service;
    service.request.request_id = request.id.toStdString();
    service.request.profile_id = id.toStdString();
    service.request.version = static_cast<std::uint32_t>(version);
    QString error;
    if (!callService(QStringLiteral("/forklift_perception/delete_profile"), &service, &error))
    {
      postFail(request, QStringLiteral("service-unavailable"), error);
      return;
    }
    QJsonObject result;
    result.insert(QStringLiteral("accepted"),
                  static_cast<bool>(service.response.accepted));
    result.insert(QStringLiteral("route_mappings_removed"),
                  static_cast<double>(service.response.route_mappings_removed));
    result.insert(QStringLiteral("message"), text(service.response.message));
    if (service.response.accepted)
    {
      std::lock_guard<std::mutex> lock(bundlesMutex);
      const auto it = bundles.find(request.connId);
      if (it != bundles.end() && text(it->filter.identity.profile_id) == id)
        bundles.erase(it);
      {
        std::lock_guard<std::mutex> lock(adminMutex);
        adminGrants.remove(request.connId);
      }
    }
    postComplete(request, result);
  }
};

RosPerceptionBackend::RosPerceptionBackend(int perceptionServiceCheckMode)
    : impl_(std::make_unique<Impl>(perceptionServiceCheckMode)) {}

RosPerceptionBackend::~RosPerceptionBackend() = default;

bool RosPerceptionBackend::ready() const
{
  // 区分“后端构造失败”与“后端已构造但车体感知服务尚未就绪”：
  // 后者应保持能力位关闭，并在服务出现后由后台探测自动恢复。
  return impl_ != nullptr && impl_->startupError.empty() &&
         impl_->servicesAvailable.load();
}

QJsonObject RosPerceptionBackend::helloResult() const
{
  QJsonObject result;
  result.insert(QStringLiteral("protocol"), 1);
  result.insert(QStringLiteral("model_schema"), 2);
  result.insert(QStringLiteral("gateway_version"), QStringLiteral("perception-bridge-2"));
  result.insert(QStringLiteral("features"),
                QJsonArray() << QStringLiteral("runtime-read")
                             << QStringLiteral("runtime-write")
                             << QStringLiteral("admin-session")
                             << QStringLiteral("cloud-preview"));
  QJsonObject display;
  display.insert(QStringLiteral("update_hz"), 4.0);
  display.insert(QStringLiteral("max_points"), 5000);
  display.insert(QStringLiteral("voxel_leaf_size_m"), 0.15);
  display.insert(QStringLiteral("crop_range_m"), 5.0);
  result.insert(QStringLiteral("display"), display);
  return result;
}

void RosPerceptionBackend::attach(PerceptionBridge* bridge)
{
  if (impl_) impl_->bridge.store(bridge);
}

void RosPerceptionBackend::request(const PerceptionRequest& request)
{
  if (!impl_ || impl_->stopping.load())
  {
    return;
  }
  if (request.method == QStringLiteral("list_suites"))
  {
    impl_->runAsync([this, request]() { impl_->listSuites(request); });
  }
  else if (request.method == QStringLiteral("get_suite"))
  {
    impl_->runAsync([this, request]() { impl_->getSuite(request); });
  }
  else if (request.method == QStringLiteral("get_effective"))
  {
    impl_->getEffective(request);
  }
  else if (request.method == QStringLiteral("get_state"))
  {
    impl_->getState(request);
  }
  else if (request.method == QStringLiteral("admin.unlock"))
  {
    impl_->adminUnlock(request);
  }
  else if (request.method == QStringLiteral("admin.lock"))
  {
    impl_->adminLock(request);
  }
  else if (request.method == QStringLiteral("display.open") ||
           request.method == QStringLiteral("display.update"))
  {
    impl_->startDisplay(request);
  }
  else if (request.method == QStringLiteral("display.close"))
  {
    impl_->stopDisplay(request);
  }
  else if (request.method == QStringLiteral("apply_config") ||
           request.method == QStringLiteral("save_suite") ||
           request.method == QStringLiteral("delete_suite"))
  {
    QString error;
    if (!impl_->editingAllowed(request.connId, request.params, &error))
    {
      PerceptionBridge* bridge = impl_->bridge.load();
      if (bridge != nullptr)
        bridge->fail(request.connId, request.id, QStringLiteral("write-gated"), error);
      return;
    }
    if (request.method == QStringLiteral("apply_config"))
      impl_->runAsync([this, request]() { impl_->applyConfig(request); });
    else if (request.method == QStringLiteral("save_suite"))
      impl_->runAsync([this, request]() { impl_->saveSuite(request); });
    else
      impl_->runAsync([this, request]() { impl_->deleteSuite(request); });
  }
  else
  {
    PerceptionBridge* bridge = impl_->bridge.load();
    if (bridge != nullptr)
      bridge->fail(request.connId, request.id, QStringLiteral("not-implemented"),
                   QStringLiteral("该能力尚未在车端后端实现"));
  }
}

void RosPerceptionBackend::connectionClosed(quint64 connId)
{
  if (!impl_) return;
  {
    std::lock_guard<std::mutex> lock(impl_->displayMutex);
    impl_->closeDisplayLocked(connId);
  }
  {
    std::lock_guard<std::mutex> lock(impl_->bundlesMutex);
    impl_->bundles.remove(connId);
  }
  {
    std::lock_guard<std::mutex> lock(impl_->adminMutex);
    impl_->adminGrants.remove(connId);
  }
}

void RosPerceptionBackend::shutdown()
{
  if (impl_) impl_->shutdown();
}

QString RosPerceptionBackend::startupError() const
{
  return impl_ ? text(impl_->startupError) : QStringLiteral("后端未创建");
}

}  // namespace busgw
