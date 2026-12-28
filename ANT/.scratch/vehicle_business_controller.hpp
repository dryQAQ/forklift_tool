#pragma once

#include "forklift_perception_business/operating_condition.hpp"
#include "forklift_perception_business/low_speed_route_bypass.hpp"
#include "forklift_perception_business/configuration_switch_guard.hpp"
#include <forklift_perception_in_msgs/FilterReadiness.h>
#include <forklift_perception_in_msgs/OperatingConditionStatus.h>
#include <forklift_perception_in_msgs/RouteAttributeStatus.h>
#include <autoware_msgs/VehicleStatus.h>
#include <autoware_can_msgs/CANInfo.h>
#include <warehouse_msgs/LqrExecutionStatus.h>
#include <warehouse_msgs/OrderChargeConfig.h>
#include <std_msgs/Float32.h>
#include "forklift_perception_business/weather_policy.hpp"
#include <warehouse_msgs/NavigationRoute.h>
#include <ros/ros.h>
#include <ros/callback_queue.h>
#include <std_msgs/Header.h>

#include <atomic>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace forklift_perception_business {
namespace route_selection {
bool selectCurrentEdgeIndex(const warehouse_msgs::NavigationRoute& route,
                            std::size_t* edge_index, std::string* error);
}

/**
 * @brief Route and operating-condition wrapper. / 路线与工况通信外层。
 * Subscribed Topics: /task/route/local (NavigationRoute), configurable execution
 * (LqrExecutionStatus), vehicle (VehicleStatus), /can_info (CANInfo, YAML configurable),
 * forklift_perception_in_msgs::FilterReadiness, three applied snapshots.
 * Published Topics: three config_snapshot/*, route_attribute_status,
 * operating_condition_status.
 * Parameters: config_root (string); local_route_topic /task/route/local;
 * execution_status_topic /lqr_internal/execution_status;
 * vehicle_status_topic /vehicle/complete_status; condition_input_timeout_ms 3000.
 * runtime.yaml business.low_speed_route_bypass: enabled true, can_info_topic /can_info,
 * speed_threshold_kmh 2.5, input_timeout_ms 200. / 话题名仅在启动时读取。
 * TF Requirements: none. / 无 TF 依赖。
 */
class BusinessController {
 public:
  BusinessController(ros::NodeHandle nh, ros::NodeHandle pnh);
  ~BusinessController();
  bool conditionStopRequired() const {
    return switch_guard_.stopRequired(ConfigurationSwitchGuard::Clock::now());
  }
  // No input; evaluate the route-only bypass at publication time and log transitions.
  // 无输入，在报告发布时判定路线屏蔽并记录切换；返回是否屏蔽。
  bool lowSpeedRouteBypassRequired();

 private:
  void route(const warehouse_msgs::NavigationRouteConstPtr& message);
  bool publish(const SnapshotManager::RouteProfile& profile,
               const std::vector<std::string>& disabled_sensors,
               std::string* error);
  bool beginRouteSwitch(const SnapshotManager::RouteProfile&,
                        const std::vector<std::string>&, std::string*);
  bool recompose(std::string* error);
  void failConfiguration(const std::string& reason);
  void stage(SnapshotManager::SnapshotSet snapshots, operating_condition::Kind kind);
  void filterReadiness(const forklift_perception_in_msgs::FilterReadinessConstPtr&);
  void appliedFilter(const forklift_perception_in_msgs::ForkliftPerceptionFilterConfigSnapshotConstPtr&);
  void appliedProtection(const forklift_perception_in_msgs::Forklift3DProtectionConfigSnapshotConstPtr&);
  void appliedEvaluator(const forklift_perception_in_msgs::ForkliftTrajectoryEvaluatorConfigSnapshotConstPtr&);
  void maybeCommit();
  void checkSwitchTimeout(const ros::WallTimerEvent&);
  void executionStatus(const warehouse_msgs::LqrExecutionStatusConstPtr&);
  void configureWeather(weather::Policy policy);
  void evaluateWeatherLocked();
  void vehicleStatus(const autoware_msgs::VehicleStatusConstPtr&);
  // Input: shared CAN message; store speed/steady receipt time only, no output.
  // 输入 CAN 常指针引用，仅缓存速度和单调接收时间，无输出。
  void canInfo(const autoware_can_msgs::CANInfoConstPtr&);
  // No input/output; parse outside locks and retain the last valid runtime policy.
  // 无输入输出，在锁外解析运行配置，非法更新保留最后有效策略。
  void applyLowSpeedRouteBypass(low_speed_route_bypass::Config candidate);
  void conditionTick(const ros::WallTimerEvent&);
  void updateRequestedCondition();
  void updateRequestedConditionLocked();
  void watcherLoop();
  bool loadSpecialProfiles(const SnapshotManager& loader, std::map<std::string, SnapshotManager::SnapshotSet>*,
                           std::string* error) const;
  void updateConditionSettings();
  void publishConditionStatus();
  void publishRouteAttributeStatus(const std_msgs::Header&, const std::string&,
                                   const std::string&, const std::string&);

  SnapshotManager manager_;
  std::string config_root_;
  ros::Publisher filter_pub_, protection_pub_, evaluator_pub_;
  ros::Publisher route_attribute_status_pub_, condition_status_pub_;
  ros::Subscriber filter_readiness_sub_, route_sub_;
  ros::Subscriber applied_filter_sub_, applied_protection_sub_, applied_evaluator_sub_;
  ros::Subscriber execution_sub_, vehicle_sub_, can_info_sub_;
  ros::Subscriber rcs_sub_, amount_sub_;
  weather::State weather_state_;
  std::atomic<uint8_t> weather_{0};
  ros::WallTimer switch_timer_, condition_timer_;
  ros::CallbackQueue condition_queue_;
  ros::NodeHandle condition_nh_;
  std::thread condition_thread_, watcher_thread_;
  std::atomic<bool> stopping_{false};
  ConfigurationSwitchGuard switch_guard_;
  std::atomic<bool> input_changed_{false};
  std::atomic<int> requested_condition_{0};
  std::atomic<bool> rotation_enabled_{false}, pickup_enabled_{false};
  std::atomic<double> pickup_threshold_{0.5};
  double input_timeout_seconds_ = 3.0;
  std::mutex input_mutex_;
  operating_condition::State condition_inputs_;
  // Never nest this short lock with input_mutex_ or the configuration mutex_.
  // 此短锁不与工况输入锁或配置锁嵌套，CAN 输入不触发配置合成。
  std::mutex speed_mutex_;
  low_speed_route_bypass::State speed_state_;
  low_speed_route_bypass::Config speed_config_;
  bool speed_bypass_active_ = false, speed_bypass_reported_ = false;
  std::mutex mutex_;
  SnapshotManager::SnapshotSet base_snapshots_, pending_snapshots_, applied_snapshots_;
  std::map<std::string, SnapshotManager::SnapshotSet> special_profiles_;
  bool has_base_{false}, has_applied_{false};
  bool filter_ready_{false}, filter_applied_{false}, protection_applied_{false}, evaluator_applied_{false};
  bool composition_dirty_{true}, pending_switch_{false};
  bool reconcile_required_{false};
  operating_condition::Kind target_condition_{operating_condition::Kind::None};
  operating_condition::Kind applied_condition_{operating_condition::Kind::None};
  std::string condition_state_{"STARTING"}, condition_reason_, configuration_fault_reason_;
  uint64_t revision_ = 0;
  std::string stable_key_, active_key_, base_key_, accepted_route_attribute_;
  std::string stable_task_;
  SnapshotManager::RouteProfile active_profile_, base_profile_;
  std_msgs::Header last_route_header_, pending_route_header_;
  std::string last_received_route_attribute_, pending_route_name_;
  bool has_valid_route_attribute_{false};
  std::vector<std::string> base_disabled_sensors_;
  int stable_count_ = 0;
};
}  // namespace forklift_perception_business
