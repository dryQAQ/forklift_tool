#pragma once

#include <QString>
#include <QWidget>
#include <ros/ros.h>
#include <ros/callback_queue.h>
#include <rviz/visualization_manager.h>
#include <rviz/render_panel.h>
#include <rviz/display.h>
#include <rviz/config.h>
#include <nav_msgs/Path.h>
#include <sensor_msgs/PointCloud2.h>
#include <tf/transform_listener.h>
#include <forklift_perception_business/ForkliftPerceptionFilterConfigSnapshot.h>
#include <forklift_perception_business/Forklift3DProtectionConfigSnapshot.h>
#include <forklift_perception_business/ForkliftTrajectoryEvaluatorConfigSnapshot.h>

#include <atomic>
#include <memory>
#include <map>
#include <condition_variable>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <utility>

#include "forklift_perception_console/profile_model.h"
#include "forklift_perception_console/intrusion_pointcloud.h"
#include "forklift_perception_console/vehicle_model.h"

namespace forklift_perception_console {
class DisplayBounds;

class RvizViewPanel : public QWidget {
  Q_OBJECT
public:
  explicit RvizViewPanel(const QString& routeWaypointsTopic,
                         QWidget* parent = nullptr);
  ~RvizViewPanel() override;

  void setIntrusionPointCloudVisible(bool enabled);
  void setFullCalibrationPointCloudVisible(bool enabled);
  void setPointSize(double pixels);
  void setSafetyRegionsVisible(bool enabled);
  void setRouteRegionsVisible(bool enabled);
  void setGridVisible(bool enabled);
  void setGridResolution(double meters);
  void setViewMode(const QString& mode);
  void zoomIn();
  void zoomOut();
  void setVehicleModel(const VehicleModel& model, const QString& error);
  void setVehicleReferenceVisible(bool enabled);
  void setBodyZones(const Profile& profile);
  void setRouteProfile(const Profile& profile);
  void setRoutePreviewMode(bool enabled);
  void setRuntimeTransportEnabled(bool enabled);
  // 使用实际运行快照映射标定源，草稿不能改变订阅外参。 / Resolve sources from running configuration only.
  void setRuntimePointCloudConfig(
      const forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot& filter,
      const forklift_perception_business::Forklift3DProtectionConfigSnapshot& protection,
      const forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot& evaluator);

signals:
  void routeStatusChanged(const QString& status);
  void viewModeChanged(const QString& mode);

private:
  friend struct RvizViewPanelTestAccess;
  void zoomBy(double factor);
  void publishVehicleReferences();
  void publishBodyZones();
  void routeCallback(const nav_msgs::Path::ConstPtr& message);
  void calibrationIntrusionCloudCallback(
      const sensor_msgs::PointCloud2::ConstPtr& message,
      const std::string& topic, std::uint64_t generation);
  void rebuildIntrusionCloudSubscriptions();
  void invalidateIntrusionStateLocked();
  void fullCalibrationCloudCallback(
      const sensor_msgs::PointCloud2::ConstPtr& message, std::uint64_t generation);
  void subscribeFullCalibrationCloud();
  void publishFullCalibrationCloud(
      const sensor_msgs::PointCloud2::ConstPtr& message, std::uint64_t generation);
  void publishIntrusionCloud(std::uint64_t generation);
  void displayCallbackLoop();
  void publishRouteZones();
  std::shared_ptr<DisplayBounds> displayBounds_;
  rviz::RenderPanel* renderPanel_{nullptr};
  rviz::VisualizationManager* manager_{nullptr};
  rviz::Display* robotModel_{nullptr};
  rviz::Display* visualCloud_{nullptr};
  rviz::Display* fullCalibrationCloud_{nullptr};
  bool fullCalibrationCloudVisible_{false};
  rviz::Config boundedViewConfig_;
  QString boundedViewClassId_;
  rviz::Display* bodyZones_{nullptr};
  rviz::Display* vehicleReferences_{nullptr};
  rviz::Display* routeZones_{nullptr};
  rviz::Display* grid_{nullptr};
  VehicleModel vehicleModel_;
  QString vehicleModelError_;
  QString routeWaypointsTopic_;
  Profile bodyProfile_;
  bool bodyProfileAvailable_{false};
  ros::NodeHandle nodeHandle_;
  ros::NodeHandle displayNodeHandle_;
  ros::CallbackQueue displayCallbackQueue_;
  ros::Publisher bodyZonesPublisher_;
  ros::Publisher vehicleReferencesPublisher_;
  ros::Publisher routeZonesPublisher_;
  ros::Publisher intrusionCloudPublisher_;
  ros::Publisher fullCalibrationCloudPublisher_;
  // 订阅对象仅由 GUI 线程更新，缓存由 intrusionMutex_ 保护。 / GUI owns subscriptions; the mutex protects frames.
  std::map<std::string, ros::Subscriber> intrusionCloudSubscribers_;
  ros::Subscriber fullCalibrationCloudSubscriber_;
  ros::Subscriber routeWaypointsSubscriber_;
  tf::TransformListener transformListener_;
  nav_msgs::Path::ConstPtr latestRoutePath_;
  std::vector<IntrusionRoutePoint> cachedRoute_;
  double cachedRouteOrigin_{0.0};
  ros::Time cachedRouteStamp_;
  std::string cachedRouteFrame_;
  ros::WallTime cachedRouteBuiltAt_;
  bool routeCacheValid_{false};
  std::chrono::steady_clock::time_point lastRoutePublish_{};
  struct IntrusionSourceState {
    std::set<std::string> sensor_ids;
    sensor_msgs::PointCloud2::ConstPtr cloud;
    std::chrono::steady_clock::time_point received_at{};
    bool pending{false};
  };
  std::map<std::string, IntrusionSourceState> intrusionSources_;
  forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot runtimeFilterConfig_;
  std::set<std::string> fusionMembers_;
  bool runtimePointCloudConfigAvailable_{false};
  bool intrusionTransportActive_{false};
  std::uint64_t intrusionGeneration_{0U};
  std::uint32_t bodyReceiveTimeoutMs_{2000U};
  std::uint32_t routeReceiveTimeoutMs_{2000U};
  std::string runtimePointCloudConfigKey_;
  std::string bodyProfileKey_;
  std::string routeProfileKey_;
  std::string vehicleModelKey_;
  sensor_msgs::PointCloud2::ConstPtr latestFullCalibrationCloud_;
  bool fullCalibrationTransportActive_{false};
  std::uint64_t fullCalibrationGeneration_{0U};
  mutable std::mutex intrusionMutex_;
  std::condition_variable intrusionCondition_;
  std::atomic<std::uint64_t> intrusionDroppedFrames_{0U};
  std::atomic<bool> displayStop_{false};
  std::thread displayCallbackThread_;
  double displayVoxelLeafSize_{0.10};
  double displayUpdateHz_{4.0};
  std::size_t displayMaxPoints_{5000U};
  bool intrusionCloudVisible_{true};
  bool safetyRegionsVisible_{true};
  bool routeRegionsVisible_{true};
  bool routePreviewMode_{false};
  Profile routeProfile_;
  bool routeProfileAvailable_{false};
  bool runtimeTransportEnabled_{true};
  std::set<std::pair<std::string, int>> routeMarkerKeys_;
  mutable std::mutex previewMutex_;
};

}  // namespace forklift_perception_console
