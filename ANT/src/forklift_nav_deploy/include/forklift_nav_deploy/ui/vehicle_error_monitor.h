#ifndef FORKLIFT_NAV_DEPLOY_VEHICLE_ERROR_MONITOR_H
#define FORKLIFT_NAV_DEPLOY_VEHICLE_ERROR_MONITOR_H

#include <QDateTime>
#include <QElapsedTimer>
#include <QObject>
#include <QString>

#include <ros/callback_queue.h>
#include <ros/node_handle.h>
#include <ros/subscriber.h>
#include <std_msgs/String.h>

#include "forklift_nav_deploy/ui/vehicle_error_state.h"

class QTimer;

namespace forklift_nav {

class VehicleErrorMonitor : public QObject {
  Q_OBJECT

public:
  explicit VehicleErrorMonitor(const QString& configPath = QString(), QObject* parent = nullptr,
                               const QString& constraintsPath = QString());
  ~VehicleErrorMonitor() override;

  const VehicleErrorState& state() const { return state_; }
  QString configPath() const { return configPath_; }
  QString configError() const { return configError_; }
  QString timingWarning() const { return timingWarning_; }
  qint64 staleTimeoutMs() const { return staleTimeoutMs_; }

  void setConfigPath(const QString& configPath);
  void setConfigPaths(const QString& configPath, const QString& constraintsPath);
  void reloadConfig();

signals:
  void stateChanged();

private slots:
  void processRosCallbacks();

private:
  void onActiveCode(const std_msgs::String::ConstPtr& message);
  void updateState(const QString& code, bool connected);
  void reloadTiming();

  QString configPath_;
  QString configError_;
  QString constraintsPath_;
  QString timingWarning_;
  qint64 staleTimeoutMs_ = 2000;
  VehicleErrorCatalog catalog_;
  VehicleErrorState state_;
  ros::NodeHandle nodeHandle_;
  ros::CallbackQueue callbackQueue_;
  ros::Subscriber activeCodeSubscriber_;
  QTimer* callbackTimer_;
  QElapsedTimer lastMessageTimer_;
};

}  // namespace forklift_nav

#endif
