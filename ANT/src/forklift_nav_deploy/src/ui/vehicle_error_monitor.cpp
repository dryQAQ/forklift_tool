#include "forklift_nav_deploy/ui/vehicle_error_monitor.h"
#include "forklift_nav_deploy/ui/signal_config_document.h"
#include "forklift_nav_deploy/utils/path_utils.h"

#include <QDir>
#include <QFile>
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
  catalog_ = VehicleErrorCatalog();
  QFile file(configPath_);
  if (!file.open(QIODevice::ReadOnly)) {
    catalog_.configError =
        QStringLiteral("声光输出配置无效：%1").arg(file.errorString());
  } else {
    catalog_ = makeVehicleErrorCatalog(file.readAll());
  }
  configError_ = catalog_.configError;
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
  const QDateTime receivedAt = state_.receivedAt;
  state_ = resolveVehicleErrorState(connected, code, catalog_, staleTimeoutMs_);
  state_.receivedAt = receivedAt;
}

}  // namespace forklift_nav
