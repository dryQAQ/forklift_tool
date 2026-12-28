#if 0  // Legacy implementation retained intentionally; excluded from the active build.
#pragma once

#include <QObject>
#include <QString>
#include <ros/ros.h>
#include <forklift_perception_filter/PreprocessHealth.h>
#include <forklift_perception_business/RuntimeConfigStatus.h>
#include <forklift_3d_protection/ConfigStatus.h>
#include <forklift_3d_protection/SafetyEvent.h>
#include <forklift_3d_protection/SafetyStatus.h>

namespace forklift_perception_console {

class RosTopicAdapter : public QObject {
  Q_OBJECT
public:
  explicit RosTopicAdapter(QObject* parent = nullptr);
  void start();

signals:
  void profileChanged(const QString& value);
  void radarStatusChanged(const QString& value, bool healthy);
  void calibrationStatusChanged(const QString& value, bool valid);
  void diagnosticsChanged(const QString& value);
  void eventChanged(const QString& value);
  void configStatusChanged(const QString& value, bool success);

private:
  void preprocessCallback(const forklift_perception_filter::PreprocessHealth::ConstPtr& msg);
  void safetyCallback(const forklift_3d_protection::SafetyStatus::ConstPtr& msg);
  void configCallback(const forklift_3d_protection::ConfigStatus::ConstPtr& msg);
  void eventCallback(const forklift_3d_protection::SafetyEvent::ConstPtr& msg);
  void runtimeCallback(const forklift_perception_business::RuntimeConfigStatus::ConstPtr& msg);

  ros::NodeHandle nh_;
  ros::Subscriber preprocessSub_;
  ros::Subscriber safetySub_;
  ros::Subscriber runtimeSub_;
  ros::Subscriber configSub_;
  ros::Subscriber eventSub_;
};

}  // namespace forklift_perception_console

#endif  // legacy implementation
