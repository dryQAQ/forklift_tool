#include "forklift_nav_deploy/ui/vehicle_error_monitor.h"
#include "forklift_nav_deploy/ui/signal_config_document.h"
#include "forklift_nav_deploy/ui/signal_config_validation.h"
#include "forklift_nav_deploy/utils/path_utils.h"

#include <QDir>
#include <QFileInfo>
#include <QTimer>
#include <boost/bind/bind.hpp>
#include <ros/subscribe_options.h>
#include <stdexcept>
#include <algorithm>
#include <limits>

namespace forklift_nav {
namespace {

constexpr int kCallbackIntervalMs = 50;
constexpr const char* kActiveCodeTopic = "/signal_controller/active_code";

}  // namespace

VehicleErrorMonitor::VehicleErrorMonitor(const QString& configPath, QObject* parent, const QString& constraintsPath)
    : QObject(parent),
      configPath_(configPath.isEmpty() ? SignalConfigDocument::resolveSignalPath() : expandHomePath(configPath)),
      constraintsPath_(constraintsPath.isEmpty() ? SignalConfigDocument::resolveConstraintsPath()
                                               : expandHomePath(constraintsPath)),
      callbackTimer_(new QTimer(this)) {
  const QString sibling = QFileInfo(configPath_).dir().filePath("legacy_state_constraints.yaml");
  if (constraintsPath.isEmpty() && !configPath.isEmpty() && QFileInfo(sibling).isFile()) constraintsPath_ = sibling;
  reloadConfig();
  nodeHandle_.setCallbackQueue(&callbackQueue_);
  ros::SubscribeOptions options = ros::SubscribeOptions::create<std_msgs::String>(
      kActiveCodeTopic, 10,
      boost::bind(&VehicleErrorMonitor::onActiveCode, this, boost::placeholders::_1),
      ros::VoidPtr(), &callbackQueue_);
  activeCodeSubscriber_ = nodeHandle_.subscribe(options);
  callbackTimer_->setInterval(kCallbackIntervalMs);
  connect(callbackTimer_, &QTimer::timeout, this, &VehicleErrorMonitor::processRosCallbacks);
  callbackTimer_->start();
}

VehicleErrorMonitor::~VehicleErrorMonitor() {
  activeCodeSubscriber_.shutdown();
  callbackQueue_.clear();
}

void VehicleErrorMonitor::setConfigPath(const QString& configPath) {
  setConfigPaths(configPath, constraintsPath_);
}

void VehicleErrorMonitor::setConfigPaths(const QString& configPath, const QString& constraintsPath) {
  const QString signal = expandHomePath(configPath), constraints = expandHomePath(constraintsPath);
  if (configPath_ == signal && constraintsPath_ == constraints) return;
  configPath_ = signal;
  constraintsPath_ = constraints;
  reloadConfig();
}

void VehicleErrorMonitor::reloadTiming() {
  staleTimeoutMs_ = 2000;
  timingWarning_.clear();
  ros::NodeHandle privateNode("~");
  if (privateNode.hasParam("active_code_timeout_ms")) {
    int timeout = 0;
    if (privateNode.getParam("active_code_timeout_ms", timeout) && timeout > 0) {
      staleTimeoutMs_ = timeout;
      return;
    }
    timingWarning_ = QStringLiteral("active_code_timeout_ms 无效，使用 2000 ms 默认监视超时");
  } else {
    try {
      const YAML::Node constraints = YAML::LoadFile(constraintsPath_.toStdString());
      const auto period = constraints["global"]["active_snapshot_period_ms"].as<long long>();
      if (period <= 0 || period > std::numeric_limits<uint32_t>::max()) throw std::runtime_error("invalid heartbeat period");
      staleTimeoutMs_ = std::max<qint64>(2000, 2 * period);
      return;
    } catch (const std::exception& exception) {
      timingWarning_ = QStringLiteral("无法读取业务发布周期，使用 2000 ms 默认监视超时：%1（%2）")
          .arg(constraintsPath_, QString::fromUtf8(exception.what()));
    }
  }
  ROS_WARN_STREAM(timingWarning_.toStdString());
}

void VehicleErrorMonitor::reloadConfig() {
  definitions_.clear();
  configError_.clear();
  try {
    const YAML::Node config = YAML::LoadFile(configPath_.toStdString());
    if (!validateSignalOutputs(config, &configError_)) throw std::runtime_error(configError_.toStdString());
    for (const auto& entry : config["outputs"]) {
      const QString code = QString::fromStdString(entry.first.as<std::string>());
      const QString description = QString::fromStdString(entry.second["description"].as<std::string>());
      // The fourth code character encodes severity; it does not determine rank.
      const QString level = code[3] == QLatin1Char('2') ? QStringLiteral("ERROR")
          : code[3] == QLatin1Char('1') ? QStringLiteral("WARNING") : QStringLiteral("NORMAL");
      definitions_.insert(code, {level, description, description, QStringLiteral("outputs.%1").arg(code)});
    }
  } catch (const std::exception& exception) {
    configError_ = QStringLiteral("声光输出配置无效：%1").arg(QString::fromUtf8(exception.what()));
  }
  reloadTiming();
  updateState(state_.code, state_.connected);
  emit stateChanged();
}

void VehicleErrorMonitor::processRosCallbacks() {
  if (ros::ok()) callbackQueue_.callAvailable(ros::WallDuration(0.0));
  if (state_.connected && lastMessageTimer_.isValid() &&
      lastMessageTimer_.elapsed() > staleTimeoutMs_) {
    updateState(state_.code, false);
    emit stateChanged();
  }
}

void VehicleErrorMonitor::onActiveCode(const std_msgs::String::ConstPtr& message) {
  lastMessageTimer_.restart();
  state_.receivedAt = QDateTime::currentDateTime();
  updateState(QString::fromStdString(message->data), true);
  emit stateChanged();
}

void VehicleErrorMonitor::updateState(const QString& code, bool connected) {
  state_.connected = connected;
  state_.code = connected ? code : QString();
  state_.source.clear();
  if (!connected) {
    state_.level = VehicleErrorLevel::Disconnected;
    state_.alertLevel = QStringLiteral("DISCONNECTED");
    state_.name = QStringLiteral("声光状态未连接");
    state_.description = QStringLiteral("%1 毫秒内未收到 %2").arg(staleTimeoutMs_).arg(QString::fromLatin1(kActiveCodeTopic));
    return;
  }
  if (!configError_.isEmpty()) {
    state_.level = VehicleErrorLevel::Unknown;
    state_.alertLevel = QStringLiteral("UNKNOWN");
    state_.name = QStringLiteral("声光配置错误");
    state_.description = configError_;
    return;
  }
  if (code.isEmpty()) {
    state_.level = VehicleErrorLevel::Normal;
    state_.alertLevel = QStringLiteral("NORMAL");
    state_.name = QStringLiteral("无激活状态");
    state_.description = state_.name;
    return;
  }
  const auto definition = definitions_.constFind(code);
  if (definition == definitions_.constEnd()) {
    state_.level = VehicleErrorLevel::Unknown;
    state_.alertLevel = QStringLiteral("UNKNOWN");
    state_.name = QStringLiteral("未登记状态：%1").arg(code);
    state_.description = state_.name;
    return;
  }
  state_.alertLevel = definition->alertLevel;
  state_.level = state_.alertLevel == "ERROR" ? VehicleErrorLevel::Error
      : state_.alertLevel == "WARNING" ? VehicleErrorLevel::Warning : VehicleErrorLevel::Normal;
  state_.name = definition->name;
  state_.description = definition->description;
  state_.source = definition->source;
}

}  // namespace forklift_nav
