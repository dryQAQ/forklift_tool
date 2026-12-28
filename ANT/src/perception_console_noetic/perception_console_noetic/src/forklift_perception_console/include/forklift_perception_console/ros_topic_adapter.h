#pragma once

#include <QObject>
#include "forklift_perception_console/console_status.h"
#include "forklift_perception_console/task_edit_policy.h"
#include <QString>
#include <QStringList>
#include <QVector>
#include <forklift_perception_business/ApplyPerceptionConfig.h>
#include <forklift_perception_business/CreatePerceptionProfile.h>
#include <forklift_perception_business/DeletePerceptionProfile.h>
#include <forklift_perception_business/GetPerceptionTemplate.h>
#include <forklift_perception_business/GetPerceptionProfile.h>
#include <forklift_perception_business/GetBaseConfig.h>
#include <forklift_perception_business/OperatingConditionStatus.h>
#include <forklift_perception_business/ListPerceptionProfiles.h>
#include <forklift_perception_business/ListPerceptionTemplates.h>
#include <forklift_perception_business/RouteAttributeStatus.h>
#include <forklift_perception_business/SavePerceptionSuite.h>
#include <forklift_perception_business/Forklift3DProtectionConfigSnapshot.h>
#include <forklift_perception_business/ForkliftPerceptionFilterConfigSnapshot.h>
#include <forklift_perception_business/ForkliftTrajectoryEvaluatorConfigSnapshot.h>
#include <forklift_3d_protection/SafetyFeedback.h>
#include <forklift_3d_protection/SafetyStatus.h>
#include <op_trajectory_evaluator_v2/TrajectoryAvoidanceStatus.h>
#include <ros/ros.h>
#include <ros/callback_queue.h>
#include <autoware_msgs/VehicleStatus.h>

#include <atomic>
#include <cstdint>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>

namespace forklift_perception_console {

class RosTopicAdapter : public QObject {
  Q_OBJECT
 public:
  struct SuiteRef {
    QString id;
    uint32_t version{0};
    QString displayName;
    bool isTemplate{false};
    QString suiteKind;
    forklift_perception_business::PerceptionSuiteMetadata metadata;
    bool useBaseConfig{false};
  };

  explicit RosTopicAdapter(QObject* parent = nullptr);
  ~RosTopicAdapter() override;
  void start();
  void stop();
  // 线程安全的车辆空闲门控；仅新鲜空闲允许运行写入。
  // Thread-safe vehicle gate; only fresh idle status permits runtime writes.
  bool runtimeEditsAllowed(QString* reason = nullptr) const;
  uint64_t runtimeEditToken() const;
  bool runtimeEditTokenValid(uint64_t token, QString* reason = nullptr) const;
  // 通知只触发刷新，文本读取当前生命周期的状态。 / Notifications trigger refresh; read current lifecycle text.
  QString taskStateSummary() const;
  void requestListSuites(qulonglong request_id, bool includeTemplates);
  void requestLoadSuite(qulonglong request_id, const SuiteRef& suite);
  void requestApplyConfig(
      qulonglong request_id,
      const forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot& filter,
      const forklift_perception_business::Forklift3DProtectionConfigSnapshot& protection,
      const forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot& evaluator,
      uint64_t base_revision, uint64_t edit_token = 0);
  void requestCreateProfile(
      qulonglong request_id, const QString& profile_id,
      const QString& display_name,
      const forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot& filter,
      const forklift_perception_business::Forklift3DProtectionConfigSnapshot& protection,
      const forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot& evaluator,
      uint64_t edit_token = 0);
  void requestDeleteProfile(qulonglong request_id, const SuiteRef& suite,
                            uint64_t edit_token = 0);
  void requestSaveSuite(
      qulonglong request_id, const SuiteRef& suite,
      const forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot& filter,
      const forklift_perception_business::Forklift3DProtectionConfigSnapshot& protection,
      const forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot& evaluator,
      uint64_t edit_token = 0);
  bool takeSuiteList(qulonglong request_id, QVector<SuiteRef>* suites,
                     QString* error);
  bool takeLoadedSuite(
      qulonglong request_id,
      forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot* filter,
      forklift_perception_business::Forklift3DProtectionConfigSnapshot* protection,
      forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot* evaluator,
      QString* error, forklift_perception_business::PerceptionSuiteMetadata* metadata = nullptr);
  bool currentConfig(
      forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot* filter,
      forklift_perception_business::Forklift3DProtectionConfigSnapshot* protection,
      forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot* evaluator,
      QString* error) const;
  bool applyConfig(
      const forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot& filter,
      const forklift_perception_business::Forklift3DProtectionConfigSnapshot& protection,
      const forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot& evaluator,
      uint64_t base_revision, uint64_t* published_revision, QString* error,
      uint64_t edit_token = 0);
  bool listProfiles(QStringList* profile_ids, QVector<uint32_t>* versions,
                    QString* error);
  bool listSuites(QVector<SuiteRef>* suites, QString* error,
                  bool includeTemplates = true);
  bool loadSuite(
      const SuiteRef& suite,
      forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot* filter,
      forklift_perception_business::Forklift3DProtectionConfigSnapshot* protection,
      forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot* evaluator,
      QString* error, forklift_perception_business::PerceptionSuiteMetadata* metadata = nullptr);
  bool loadProfile(
      const QString& profile_id, uint32_t version,
      forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot* filter,
      forklift_perception_business::Forklift3DProtectionConfigSnapshot* protection,
      forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot* evaluator,
      QString* error);
  bool createProfile(
      const QString& profile_id, const QString& display_name,
      const forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot& filter,
      const forklift_perception_business::Forklift3DProtectionConfigSnapshot& protection,
      const forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot& evaluator,
      QString* error, uint64_t edit_token = 0);
  bool saveSuite(
      const SuiteRef& suite,
      const forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot& filter,
      const forklift_perception_business::Forklift3DProtectionConfigSnapshot& protection,
      const forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot& evaluator,
      QString* error, uint64_t edit_token = 0);
  QString appliedRevisionSummary(uint64_t target_revision) const;

 signals:
  void indicatorChanged(int index, const forklift_perception_console::IndicatorState& state);
  void effectiveConfigChanged(qulonglong revision);
  void profileChanged(const QString& value);
  void radarStatusChanged(const QString& value, bool healthy);
  void calibrationStatusChanged(const QString& value, bool valid);
  void eventChanged(const QString& value);
  void routeAvoidanceChanged(const QString& value, bool healthy);
  void routeAttributeChanged(const QString& received, const QString& accepted,
                             const QString& state, bool fault);
  void operatingConditionChanged(const QString& summary, bool fault);
  void taskStateChanged(const QString& orderId, const QString& state,
                        bool active, const QString& summary);
  void suiteListFinished(qulonglong request_id, bool success,
                         const QString& error);
  void suiteLoadFinished(qulonglong request_id, bool success,
                         const QString& error);
  void applyFinished(qulonglong request_id, bool success,
                     qulonglong published_revision, const QString& error);
  void profileCreateFinished(qulonglong request_id, bool success,
                             const QString& error);
  void suiteSaveFinished(qulonglong request_id, bool success,
                         const QString& error);
  void profileDeleteFinished(qulonglong request_id, bool success,
                             uint routeMappingsRemoved, const QString& error);

 private:
  struct Task {
    std::function<void()> run;
    std::function<void(const QString&)> cancel;
    uint64_t editToken{0};
  };
  void enqueueTask(std::function<void()> task,
                   std::function<void(const QString&)> cancel = {},
                   uint64_t edit_token = 0);
  void workerLoop();
  // 独立任务线程不受 Business 服务阻塞。 / Dedicated task loop remains live during Business calls.
  void taskStateLoop();
  void taskStateCallback(const autoware_msgs::VehicleStatus::ConstPtr& message,
                         uint64_t generation);
  void publishTaskState();
  void cancelPendingWrites(const QString& reason, uint64_t token_cutoff);
  QString taskGateReason(const TaskEditPolicy::State& state) const;
  QString formatTaskStateSummary(const TaskEditPolicy::State& state) const;
  void safetyCallback(
      const forklift_3d_protection::SafetyStatus::ConstPtr& message);
  void feedbackCallback(
      const forklift_3d_protection::SafetyFeedback::ConstPtr& message);
  void routeStatusCallback(const op_trajectory_evaluator_v2::
      TrajectoryAvoidanceStatus::ConstPtr& message);
  void routeAttributeStatusCallback(const forklift_perception_business::
      RouteAttributeStatus::ConstPtr& message);
  void operatingConditionCallback(const forklift_perception_business::OperatingConditionStatus::ConstPtr& message);
  void filterConfigCallback(const forklift_perception_business::
      ForkliftPerceptionFilterConfigSnapshot::ConstPtr& message);
  void protectionConfigCallback(const forklift_perception_business::
      Forklift3DProtectionConfigSnapshot::ConstPtr& message);
  void evaluatorConfigCallback(const forklift_perception_business::
      ForkliftTrajectoryEvaluatorConfigSnapshot::ConstPtr& message);
  void emitConfigWhenPaired();

  ros::NodeHandle nh_;
  ros::CallbackQueue callback_queue_;
  ros::NodeHandle task_state_nh_;
  ros::CallbackQueue task_state_queue_;
  ros::Subscriber task_state_sub_;
  std::atomic<bool> task_state_running_{false};
  std::thread task_state_thread_;
  mutable std::mutex task_state_mutex_;
  TaskEditPolicy task_edit_policy_;
  uint64_t transport_generation_{0};
  QString emitted_task_state_;
  ros::Subscriber safety_sub_;
  ros::Subscriber operating_condition_sub_;
  ros::Subscriber feedback_sub_;
  ros::Subscriber route_status_sub_;
  ros::Subscriber route_attribute_status_sub_;
  ros::Subscriber filter_config_sub_;
  ros::Subscriber protection_config_sub_;
  ros::Subscriber evaluator_config_sub_;
  ros::ServiceClient apply_client_;
  ros::ServiceClient get_profile_client_;
  ros::ServiceClient get_base_client_;
  ros::ServiceClient list_profiles_client_;
  ros::ServiceClient get_template_client_;
  ros::ServiceClient list_templates_client_;
  ros::ServiceClient create_profile_client_;
  ros::ServiceClient save_suite_client_;
  ros::ServiceClient delete_profile_client_;
  mutable std::mutex config_mutex_;
  forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot filter_;
  forklift_perception_business::Forklift3DProtectionConfigSnapshot protection_;
  forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot evaluator_;
  bool has_filter_{false};
  bool has_protection_{false};
  bool has_evaluator_{false};
  uint64_t emitted_revision_{0};
  std::mutex task_mutex_;
  std::condition_variable task_condition_;
  std::deque<Task> tasks_;
  bool started_{false};
  bool stop_requested_{false};
  std::thread worker_thread_;
  std::mutex result_mutex_;
  qulonglong suite_list_request_id_{0};
  QVector<SuiteRef> suite_list_result_;
  QString suite_list_error_;
  qulonglong loaded_suite_request_id_{0};
  forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot loaded_filter_;
  forklift_perception_business::Forklift3DProtectionConfigSnapshot loaded_protection_;
  forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot loaded_evaluator_;
  QString loaded_suite_error_;
  forklift_perception_business::PerceptionSuiteMetadata loaded_metadata_;
};

}  // namespace forklift_perception_console
