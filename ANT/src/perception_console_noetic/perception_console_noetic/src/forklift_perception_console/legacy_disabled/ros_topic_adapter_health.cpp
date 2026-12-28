#if 0  // Legacy implementation retained intentionally; excluded from the active build.
#include "forklift_perception_console/ros_topic_adapter.h"

#include <QString>
#include <QStringList>

namespace forklift_perception_console {

namespace {

QString safetyLevel(uint8_t level) {
  switch (level) {
    case forklift_3d_protection::SafetyStatus::CLEAR: return QStringLiteral("CLEAR");
    case forklift_3d_protection::SafetyStatus::DECELERATE: return QStringLiteral("DECELERATE");
    case forklift_3d_protection::SafetyStatus::STOP: return QStringLiteral("STOP");
    case forklift_3d_protection::SafetyStatus::UNKNOWN: return QStringLiteral("UNKNOWN");
    default: return QStringLiteral("DISABLED");
  }
}

QString actionName(uint8_t action) {
  switch (action) {
    case forklift_3d_protection::SafetyStatus::ACTION_DECELERATE: return QStringLiteral("DECELERATE");
    case forklift_3d_protection::SafetyStatus::ACTION_STOP: return QStringLiteral("STOP");
    default: return QStringLiteral("NONE");
  }
}

QString identityText(const forklift_perception_business::ConfigIdentity& identity) {
  if (identity.profile_id.empty()) return QStringLiteral("等待运行配置");
  return QStringLiteral("%1 v%2 · 校准 %3 · rev %4")
      .arg(QString::fromStdString(identity.profile_id))
      .arg(static_cast<uint>(identity.profile_version))
      .arg(static_cast<uint>(identity.calibration_version))
      .arg(static_cast<qulonglong>(identity.config_revision));
}

QString identityText(const forklift_perception_filter::ConfigIdentity& identity) {
  if (identity.profile_id.empty()) return QStringLiteral("等待运行配置");
  return QStringLiteral("%1 v%2 · 校准 %3")
      .arg(QString::fromStdString(identity.profile_id))
      .arg(static_cast<uint>(identity.profile_version))
      .arg(static_cast<uint>(identity.calibration_version));
}

}  // namespace

RosTopicAdapter::RosTopicAdapter(QObject* parent) : QObject(parent) {}

void RosTopicAdapter::start() {
  preprocessSub_ = nh_.subscribe("/perception/preprocess_health", 1, &RosTopicAdapter::preprocessCallback, this);
  safetySub_ = nh_.subscribe("/forklift_perception/safety_status", 1, &RosTopicAdapter::safetyCallback, this);
  configSub_ = nh_.subscribe("/perception/config_status", 1, &RosTopicAdapter::configCallback, this);
  eventSub_ = nh_.subscribe("/perception/safety_events", 10, &RosTopicAdapter::eventCallback, this);
  runtimeSub_ = nh_.subscribe("/perception/runtime_config_status", 1, &RosTopicAdapter::runtimeCallback, this);
}

void RosTopicAdapter::preprocessCallback(const forklift_perception_filter::PreprocessHealth::ConstPtr& msg) {
  if (!msg) return;
  int enabled = 0;
  int usable = 0;
  int mismatched = 0;
  QStringList failed;
  for (const auto& sensor : msg->sensors) {
    if (sensor.enabled && sensor.profile_enabled) ++enabled;
    if (sensor.enabled && sensor.usable) ++usable;
    if (sensor.enabled && !sensor.config_match) ++mismatched;
    if (sensor.enabled && !sensor.usable)
      failed << QString::fromStdString(sensor.sensor_id);
  }
  const bool healthy = msg->approved &&
      (msg->overall_state == "READY" || msg->overall_state == "DEGRADED");
  const QString state = QString::fromStdString(msg->overall_state);
  const QString detail = failed.isEmpty() ? QStringLiteral("无失败传感器")
                                           : QStringLiteral("失败: %1").arg(failed.join(", "));
  emit radarStatusChanged(QStringLiteral("雷达 %1/%2 在线").arg(usable).arg(enabled), healthy);
  emit calibrationStatusChanged(
      QStringLiteral("标定 %1").arg((msg->approved && mismatched == 0)
          ? QStringLiteral("有效") : QStringLiteral("无效")),
      msg->approved && mismatched == 0);
  emit diagnosticsChanged(QStringLiteral("预处理: %1 · %2 · %3")
      .arg(state.isEmpty() ? QStringLiteral("UNKNOWN") : state)
      .arg(detail)
      .arg(identityText(msg->config)));
}

void RosTopicAdapter::safetyCallback(const forklift_3d_protection::SafetyStatus::ConstPtr& msg) {
  if (!msg) return;
  const bool safe = msg->level == forklift_3d_protection::SafetyStatus::CLEAR &&
                    msg->requested_action == forklift_3d_protection::SafetyStatus::ACTION_NONE &&
                    msg->config_consistent;
  QString faults;
  if (!msg->fault_codes.empty()) {
    QStringList values;
    for (const auto& code : msg->fault_codes) values << QString::fromStdString(code);
    faults = QStringLiteral(" · 故障: %1").arg(values.join(", "));
  }
  emit diagnosticsChanged(QStringLiteral("安全: %1 · 动作: %2%3")
      .arg(safetyLevel(msg->level), actionName(msg->requested_action), faults));
  emit calibrationStatusChanged(
      QStringLiteral("标定 %1").arg(msg->config_consistent
          ? QStringLiteral("有效") : QStringLiteral("无效")),
      msg->config_consistent);
  emit configStatusChanged(QStringLiteral("安全状态: %1 · 配置%2")
      .arg(safe ? QStringLiteral("CLEAR") : safetyLevel(msg->level))
      .arg(msg->config_consistent ? QStringLiteral("一致") : QStringLiteral("不一致")), safe);
}

void RosTopicAdapter::configCallback(const forklift_3d_protection::ConfigStatus::ConstPtr& msg) {
  if (!msg) return;
  const QString phase = QString::fromStdString(msg->phase);
  const QString reason = QString::fromStdString(msg->reason);
  emit diagnosticsChanged(QStringLiteral("安全配置节点: %1 · 输入版本 %2%3")
      .arg(phase)
      .arg(msg->input_versions_ready ? QStringLiteral("就绪") : QStringLiteral("未就绪"))
      .arg(reason.isEmpty() ? QString() : QStringLiteral(" · %1").arg(reason)));
}

void RosTopicAdapter::eventCallback(const forklift_3d_protection::SafetyEvent::ConstPtr& msg) {
  if (!msg) return;
  emit eventChanged(QStringLiteral("%1 · %2 · 动作 %3")
      .arg(QString::fromStdString(msg->event_code))
      .arg(safetyLevel(msg->status.level))
      .arg(actionName(msg->status.requested_action)));
}

void RosTopicAdapter::runtimeCallback(const forklift_perception_business::RuntimeConfigStatus::ConstPtr& msg) {
  if (!msg) return;
  const QString phase = QString::fromStdString(msg->phase);
  const QString message = QString::fromStdString(msg->message);
  const bool applied = phase == QStringLiteral("APPLIED") ||
                       phase == QStringLiteral("ROLLED_BACK");
  emit profileChanged(identityText(msg->target_identity));
  emit configStatusChanged(QStringLiteral("事务 %1 · %2%3")
      .arg(phase)
      .arg(identityText(msg->target_identity))
      .arg(message.isEmpty() ? QString() : QStringLiteral(" · %1").arg(message)), applied);
}

}  // namespace forklift_perception_console

#endif  // legacy implementation
