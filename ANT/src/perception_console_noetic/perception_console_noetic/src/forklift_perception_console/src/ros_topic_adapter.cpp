#include "forklift_perception_console/ros_topic_adapter.h"
#include "forklift_perception_console/profile_model.h"
#include "forklift_perception_console/route_attribute_display.h"
#include "forklift_perception_console/status_display.h"

#include <QStringList>
#include <chrono>
#include <sstream>

namespace forklift_perception_console {

RosTopicAdapter::RosTopicAdapter(QObject* parent) : QObject(parent) {}

RosTopicAdapter::~RosTopicAdapter() {
  stop();
}

void RosTopicAdapter::stop() {
  std::deque<Task> cancelled;
  {
    std::lock_guard<std::mutex> lock(task_mutex_);
    if (!started_ && stop_requested_) return;
    stop_requested_ = true;
    // Discard requests that have not started yet.  Entering offline training
    // must not let a queued Business operation run after the transport stops.
    cancelled.swap(tasks_);
  }
  {
    std::lock_guard<std::mutex> lock(task_state_mutex_);
    task_edit_policy_.stop();
    ++transport_generation_;
  }
  task_state_running_.store(false);
  task_state_sub_.shutdown();
  task_state_queue_.disable();
  for (const Task& task : cancelled) {
    if (task.cancel) task.cancel(QStringLiteral("运行通信已停止，取消尚未发送的请求"));
  }
  operating_condition_sub_.shutdown(); get_base_client_.shutdown();
  safety_sub_.shutdown(); feedback_sub_.shutdown(); route_status_sub_.shutdown();
  route_attribute_status_sub_.shutdown(); filter_config_sub_.shutdown();
  protection_config_sub_.shutdown(); evaluator_config_sub_.shutdown();
  apply_client_.shutdown(); get_profile_client_.shutdown();
  list_profiles_client_.shutdown(); get_template_client_.shutdown();
  list_templates_client_.shutdown(); create_profile_client_.shutdown();
  save_suite_client_.shutdown(); delete_profile_client_.shutdown();
  callback_queue_.disable();
  task_condition_.notify_all();
  if (task_state_thread_.joinable()) task_state_thread_.join();
  if (worker_thread_.joinable()) worker_thread_.join();
  callback_queue_.clear();
  task_state_queue_.clear();
  {
    std::lock_guard<std::mutex> lock(config_mutex_);
    has_filter_ = false;
    has_protection_ = false;
    has_evaluator_ = false;
  }
  {
    std::lock_guard<std::mutex> lock(task_mutex_);
    started_ = false;
  }
  publishTaskState();
}

void RosTopicAdapter::start() {
  {
    std::lock_guard<std::mutex> lock(task_mutex_);
    if (started_) return;
    started_ = true;
    stop_requested_ = false;
  }
  callback_queue_.enable();
  task_state_queue_.enable();
  qRegisterMetaType<IndicatorState>("forklift_perception_console::IndicatorState");
  nh_.setCallbackQueue(&callback_queue_);
  task_state_nh_.setCallbackQueue(&task_state_queue_);
  ros::NodeHandle private_nh("~");
  std::string vehicle_status_topic;
  int vehicle_status_timeout_ms = 2000;
  private_nh.param<std::string>("vehicle_status_topic", vehicle_status_topic,
                                "/vehicle/complete_status");
  private_nh.param("vehicle_status_timeout_ms", vehicle_status_timeout_ms, 2000);
  if (vehicle_status_timeout_ms <= 0) {
    ROS_WARN("vehicle_status_timeout_ms must be positive; using 2000 ms");
    vehicle_status_timeout_ms = 2000;
  }
  uint64_t generation;
  {
    std::lock_guard<std::mutex> lock(task_state_mutex_);
    task_edit_policy_.start(std::chrono::milliseconds(vehicle_status_timeout_ms));
    generation = ++transport_generation_;
    emitted_task_state_.clear();
  }
  // 车辆状态队列独立于服务调用，使用到达时间，不受 /clock 影响。
  // Vehicle status uses an isolated queue and receipt clock, independent of service calls and /clock.
  task_state_sub_ = task_state_nh_.subscribe<autoware_msgs::VehicleStatus>(
      vehicle_status_topic, 10, [this, generation](const autoware_msgs::VehicleStatus::ConstPtr& message) {
        taskStateCallback(message, generation);
      });
  operating_condition_sub_ = nh_.subscribe(
      "/forklift_perception/operating_condition_status", 1,
      &RosTopicAdapter::operatingConditionCallback, this);
  get_base_client_ = nh_.serviceClient<forklift_perception_business::GetBaseConfig>(
      "/forklift_perception/get_base_config", false);
  safety_sub_ = nh_.subscribe(
      "/forklift_perception/safety_status", 1,
      &RosTopicAdapter::safetyCallback, this);
  feedback_sub_ = nh_.subscribe(
      "/forklift_perception/safety_feedback", 1,
      &RosTopicAdapter::feedbackCallback, this);
  route_status_sub_ = nh_.subscribe(
      "/forklift_perception/trajectory_avoidance_status", 1,
      &RosTopicAdapter::routeStatusCallback, this);
  route_attribute_status_sub_ = nh_.subscribe(
      "/forklift_perception/route_attribute_status", 1,
      &RosTopicAdapter::routeAttributeStatusCallback, this);
  filter_config_sub_ = nh_.subscribe(
      "/forklift_perception/applied_config/filter", 1,
      &RosTopicAdapter::filterConfigCallback, this);
  protection_config_sub_ = nh_.subscribe(
      "/forklift_perception/applied_config/protection", 1,
      &RosTopicAdapter::protectionConfigCallback, this);
  evaluator_config_sub_ = nh_.subscribe(
      "/forklift_perception/applied_config/trajectory_evaluator", 1,
      &RosTopicAdapter::evaluatorConfigCallback, this);
  apply_client_ = nh_.serviceClient<forklift_perception_business::
      ApplyPerceptionConfig>("/forklift_perception/apply_config", false);
  get_profile_client_ = nh_.serviceClient<forklift_perception_business::
      GetPerceptionProfile>("/forklift_perception/get_profile", false);
  list_profiles_client_ = nh_.serviceClient<forklift_perception_business::
      ListPerceptionProfiles>("/forklift_perception/list_profiles", false);
  get_template_client_ = nh_.serviceClient<forklift_perception_business::
      GetPerceptionTemplate>("/forklift_perception/get_template", false);
  list_templates_client_ = nh_.serviceClient<forklift_perception_business::
      ListPerceptionTemplates>("/forklift_perception/list_templates", false);
  create_profile_client_ = nh_.serviceClient<forklift_perception_business::
      CreatePerceptionProfile>("/forklift_perception/create_profile", false);
  save_suite_client_ = nh_.serviceClient<forklift_perception_business::
      SavePerceptionSuite>("/forklift_perception/save_suite", false);
  delete_profile_client_ = nh_.serviceClient<forklift_perception_business::
      DeletePerceptionProfile>("/forklift_perception/delete_profile", false);
  publishTaskState();
  task_state_running_.store(true);
  task_state_thread_ = std::thread(&RosTopicAdapter::taskStateLoop, this);
  worker_thread_ = std::thread(&RosTopicAdapter::workerLoop, this);
}

void RosTopicAdapter::enqueueTask(
    std::function<void()> task,
    std::function<void(const QString&)> cancel, uint64_t edit_token) {
  QString rejection;
  if (edit_token != 0 && !runtimeEditTokenValid(edit_token, &rejection)) {
    if (cancel) cancel(rejection);
    return;
  }
  {
    std::lock_guard<std::mutex> lock(task_mutex_);
    if (!started_ || stop_requested_) {
      rejection = QStringLiteral("运行通信已停止，不能发送请求");
    } else {
      tasks_.push_back(Task{std::move(task), std::move(cancel), edit_token});
    }
  }
  if (!rejection.isEmpty()) {
    if (cancel) cancel(rejection);
    return;
  }
  task_condition_.notify_one();
}

void RosTopicAdapter::workerLoop() {
  while (true) {
    Task task;
    {
      std::lock_guard<std::mutex> lock(task_mutex_);
      if (!tasks_.empty()) {
        task = std::move(tasks_.front());
        tasks_.pop_front();
      } else if (stop_requested_) {
        break;
      }
    }
    if (task.run) {
      QString error;
      if (task.editToken != 0 && !runtimeEditTokenValid(task.editToken, &error)) {
        if (task.cancel) task.cancel(error);
      } else {
        task.run();
      }
      continue;
    }
    callback_queue_.callAvailable(ros::WallDuration(0.01));
    std::unique_lock<std::mutex> lock(task_mutex_);
    if (!stop_requested_ && tasks_.empty()) {
      task_condition_.wait_for(lock, std::chrono::milliseconds(5));
    }
  }
}

// 仅新鲜空闲没有拒绝原因。 / Only fresh idle status has no denial reason.
QString RosTopicAdapter::taskGateReason(const TaskEditPolicy::State& state) const {
  if (!state.live) return QStringLiteral("运行通信已停止，不能修改运行配置");
  if (!state.received) return QStringLiteral("未收到车辆状态，禁止编辑运行配置");
  if (state.expired) return QStringLiteral("车辆状态超时，禁止编辑运行配置");
  if (!state.editable) {
    return QStringLiteral("车辆非空闲（状态 %1：%2），禁止修改或提交运行配置")
        .arg(state.vehicleState).arg(QString::fromStdString(state.description));
  }
  return QString();
}

bool RosTopicAdapter::runtimeEditsAllowed(QString* reason) const {
  std::lock_guard<std::mutex> lock(task_state_mutex_);
  const QString denial = taskGateReason(task_edit_policy_.snapshot(TaskEditPolicy::Clock::now()));
  if (reason) *reason = denial;
  return denial.isEmpty();
}

uint64_t RosTopicAdapter::runtimeEditToken() const {
  std::lock_guard<std::mutex> lock(task_state_mutex_);
  return task_edit_policy_.token();
}

bool RosTopicAdapter::runtimeEditTokenValid(uint64_t token, QString* reason) const {
  std::lock_guard<std::mutex> lock(task_state_mutex_);
  const auto now = TaskEditPolicy::Clock::now();
  const bool valid = task_edit_policy_.tokenValid(token, now);
  if (reason) {
    *reason = valid ? QString() : taskGateReason(task_edit_policy_.snapshot(now));
    if (!valid && reason->isEmpty()) {
      *reason = QStringLiteral("请求排队期间车辆状态或通信已变化，请重新操作");
    }
  }
  return valid;
}

void RosTopicAdapter::cancelPendingWrites(const QString& reason, uint64_t token_cutoff) {
  std::deque<Task> cancelled;
  {
    std::lock_guard<std::mutex> lock(task_mutex_);
    for (auto it = tasks_.begin(); it != tasks_.end();) {
      // 只取消旧代令牌，避免误取消刚恢复空闲后排入的新请求。
      // Cancel older generations only, preserving requests queued after idle recovery.
      if (it->editToken != 0 && it->editToken < token_cutoff) {
        cancelled.push_back(std::move(*it));
        it = tasks_.erase(it);
      } else {
        ++it;
      }
    }
  }
  for (const Task& task : cancelled) if (task.cancel) task.cancel(reason);
}

void RosTopicAdapter::taskStateCallback(
    const autoware_msgs::VehicleStatus::ConstPtr& message, uint64_t generation) {
  if (!message) return;
  bool invalidated;
  uint64_t token_cutoff = 0;
  QString reason;
  {
    std::lock_guard<std::mutex> lock(task_state_mutex_);
    if (generation != transport_generation_) return;
    invalidated = task_edit_policy_.observe(
        message->Vehicle.vehicle_state, message->Vehicle.vehicle_descr,
        TaskEditPolicy::Clock::now());
    token_cutoff = task_edit_policy_.token();
    reason = taskGateReason(task_edit_policy_.snapshot(TaskEditPolicy::Clock::now()));
  }
  if (invalidated) cancelPendingWrites(reason.isEmpty()
      ? QStringLiteral("车辆状态已变化，请重新操作") : reason, token_cutoff);
  publishTaskState();
}

void RosTopicAdapter::taskStateLoop() {
  while (task_state_running_.load()) {
    task_state_queue_.callAvailable(ros::WallDuration(0.02));
    publishTaskState();
  }
}

QString RosTopicAdapter::formatTaskStateSummary(const TaskEditPolicy::State& state) const {
  if (!state.live) return QStringLiteral("离线：车辆状态通信已停止");
  if (!state.editable) return taskGateReason(state);
  return QStringLiteral("车辆空闲（状态 1），允许编辑");
}

QString RosTopicAdapter::taskStateSummary() const {
  std::lock_guard<std::mutex> lock(task_state_mutex_);
  return formatTaskStateSummary(task_edit_policy_.snapshot(TaskEditPolicy::Clock::now()));
}

void RosTopicAdapter::publishTaskState() {
  TaskEditPolicy::State state;
  QString summary;
  bool invalidated = false;
  bool changed = false;
  uint64_t token_cutoff = 0;
  {
    std::lock_guard<std::mutex> lock(task_state_mutex_);
    invalidated = task_edit_policy_.refresh(TaskEditPolicy::Clock::now());
    token_cutoff = task_edit_policy_.token();
    state = task_edit_policy_.snapshot(TaskEditPolicy::Clock::now());
    summary = formatTaskStateSummary(state);
    const QString key = QString::number(state.vehicleState) + QChar(0) +
        QString::fromStdString(state.description) + QChar(0) + summary;
    changed = key != emitted_task_state_;
    if (changed) emitted_task_state_ = key;
  }
  // 超时撤销排队写入，即使 Business 工作线程仍在同步服务中阻塞。
  // Expiry cancels queued writes even while the Business worker is blocked in a service call.
  if (invalidated) cancelPendingWrites(taskGateReason(state), token_cutoff);
  if (changed) emit taskStateChanged(QString(), QString::number(state.vehicleState),
                                    !state.editable, summary);
}

void RosTopicAdapter::requestListSuites(qulonglong request_id,
                                        bool includeTemplates) {
  enqueueTask([this, request_id, includeTemplates] {
    QVector<SuiteRef> suites;
    QString error;
    const bool success = listSuites(&suites, &error, includeTemplates);
    {
      std::lock_guard<std::mutex> lock(result_mutex_);
      suite_list_request_id_ = request_id;
      suite_list_result_ = suites;
      suite_list_error_ = error;
    }
    emit suiteListFinished(request_id, success, error);
  }, [this, request_id](const QString& error) {
    emit suiteListFinished(request_id, false, error);
  });
}

void RosTopicAdapter::requestLoadSuite(qulonglong request_id,
                                       const SuiteRef& suite) {
  enqueueTask([this, request_id, suite] {
    forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot filter;
    forklift_perception_business::Forklift3DProtectionConfigSnapshot protection;
    forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot evaluator;
    QString error;
    forklift_perception_business::PerceptionSuiteMetadata metadata;
    const bool success = loadSuite(suite, &filter, &protection, &evaluator,
                                   &error, &metadata);
    {
      std::lock_guard<std::mutex> lock(result_mutex_);
      loaded_suite_request_id_ = request_id;
      loaded_filter_ = filter;
      loaded_protection_ = protection;
      loaded_evaluator_ = evaluator;
      loaded_suite_error_ = error;
      loaded_metadata_ = metadata;
    }
    emit suiteLoadFinished(request_id, success, error);
  }, [this, request_id](const QString& error) {
    emit suiteLoadFinished(request_id, false, error);
  });
}

void RosTopicAdapter::requestApplyConfig(
    qulonglong request_id,
    const forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot& filter,
    const forklift_perception_business::Forklift3DProtectionConfigSnapshot& protection,
    const forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot& evaluator,
    uint64_t base_revision, uint64_t edit_token) {
  const uint64_t token = edit_token == 0 ? runtimeEditToken() : edit_token;
  enqueueTask([this, request_id, filter, protection, evaluator, base_revision, token] {
    uint64_t published_revision = 0;
    QString error;
    const bool success = applyConfig(filter, protection, evaluator, base_revision,
                                     &published_revision, &error, token);
    emit applyFinished(request_id, success,
                       static_cast<qulonglong>(published_revision), error);
  }, [this, request_id](const QString& error) {
    emit applyFinished(request_id, false, 0, error);
  }, token);
}

void RosTopicAdapter::requestCreateProfile(
    qulonglong request_id, const QString& profile_id,
    const QString& display_name,
    const forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot& filter,
    const forklift_perception_business::Forklift3DProtectionConfigSnapshot& protection,
    const forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot& evaluator,
    uint64_t edit_token) {
  const uint64_t token = edit_token == 0 ? runtimeEditToken() : edit_token;
  enqueueTask([this, request_id, profile_id, display_name, filter, protection,
               evaluator, token] {
    QString error;
    const bool success = createProfile(profile_id, display_name, filter,
                                       protection, evaluator, &error, token);
    emit profileCreateFinished(request_id, success, error);
  }, [this, request_id](const QString& error) {
    emit profileCreateFinished(request_id, false, error);
  }, token);
}

void RosTopicAdapter::requestDeleteProfile(qulonglong request_id,
                                           const SuiteRef& suite, uint64_t edit_token) {
  const uint64_t token = edit_token == 0 ? runtimeEditToken() : edit_token;
  enqueueTask([this, request_id, suite, token] {
    QString error;
    bool success = false;
    uint route_mappings_removed = 0;
    if (suite.isTemplate || isOperatingConditionSuite(suite.id)) {
      error = QStringLiteral("模板和固定工况套件不能删除");
    } else {
      forklift_perception_business::DeletePerceptionProfile service;
      std::ostringstream request_id_text;
      request_id_text << "console-delete-profile-" << ros::WallTime::now().toNSec();
      service.request.request_id = request_id_text.str();
      service.request.profile_id = suite.id.toStdString();
      service.request.version = suite.version;
      if (!runtimeEditTokenValid(token, &error)) {
        // 任务在排队后开始时拒绝删除。 / Reject deletion when a task began after enqueue.
      } else if (!delete_profile_client_.call(service)) {
        error = QStringLiteral("无法调用 /forklift_perception/delete_profile");
      } else if (!service.response.accepted) {
        error = QString::fromStdString(service.response.message);
      } else {
        success = true;
        route_mappings_removed = service.response.route_mappings_removed;
        error = QString::fromStdString(service.response.message);
      }
    }
    emit profileDeleteFinished(request_id, success, route_mappings_removed, error);
  }, [this, request_id](const QString& error) {
    emit profileDeleteFinished(request_id, false, 0, error);
  }, token);
}

void RosTopicAdapter::requestSaveSuite(
    qulonglong request_id, const SuiteRef& suite,
    const forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot& filter,
    const forklift_perception_business::Forklift3DProtectionConfigSnapshot& protection,
    const forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot& evaluator,
    uint64_t edit_token) {
  const uint64_t token = edit_token == 0 ? runtimeEditToken() : edit_token;
  enqueueTask([this, request_id, suite, filter, protection, evaluator, token] {
    QString error;
    const bool success = saveSuite(suite, filter, protection, evaluator, &error, token);
    emit suiteSaveFinished(request_id, success, error);
  }, [this, request_id](const QString& error) {
    emit suiteSaveFinished(request_id, false, error);
  }, token);
}

bool RosTopicAdapter::takeSuiteList(qulonglong request_id,
                                    QVector<SuiteRef>* suites,
                                    QString* error) {
  if (!suites || !error) return false;
  std::lock_guard<std::mutex> lock(result_mutex_);
  if (suite_list_request_id_ != request_id) {
    *error = QStringLiteral("参数套件列表结果已过期");
    return false;
  }
  *suites = suite_list_result_;
  *error = suite_list_error_;
  return suite_list_error_.isEmpty();
}

bool RosTopicAdapter::takeLoadedSuite(
    qulonglong request_id,
    forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot* filter,
    forklift_perception_business::Forklift3DProtectionConfigSnapshot* protection,
    forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot* evaluator,
    QString* error, forklift_perception_business::PerceptionSuiteMetadata* metadata) {
  if (!filter || !protection || !evaluator || !error) return false;
  std::lock_guard<std::mutex> lock(result_mutex_);
  if (loaded_suite_request_id_ != request_id) {
    *error = QStringLiteral("参数套件加载结果已过期");
    return false;
  }
  *filter = loaded_filter_;
  *protection = loaded_protection_;
  *evaluator = loaded_evaluator_;
  *error = loaded_suite_error_;
  if (metadata) *metadata = loaded_metadata_;
  return loaded_suite_error_.isEmpty();
}

bool RosTopicAdapter::listSuites(QVector<SuiteRef>* suites, QString* error,
                                bool includeTemplates) {
  if (!suites || !error) return false;
  forklift_perception_business::ListPerceptionProfiles profiles;
  if (!list_profiles_client_.call(profiles)) {
    *error = QStringLiteral("Business 服务不可用: /forklift_perception/list_profiles");
    return false;
  }
  if (profiles.response.profile_ids.size() != profiles.response.versions.size() ||
      profiles.response.profile_ids.size() != profiles.response.display_names.size() ||
      profiles.response.profile_ids.size() != profiles.response.suite_kinds.size()) {
    *error = QStringLiteral("Business 返回的 Profile 列表长度不一致");
    return false;
  }
  forklift_perception_business::ListPerceptionTemplates templates;
  if (includeTemplates) {
    if (!list_templates_client_.call(templates)) {
      *error = QStringLiteral("无法调用 /forklift_perception/list_templates");
      return false;
    }
    if (templates.response.template_ids.size() != templates.response.versions.size() ||
        templates.response.template_ids.size() != templates.response.display_names.size()) {
      *error = QStringLiteral("Business 返回的 Template 列表长度不一致");
      return false;
    }
  }
  suites->clear();
  for (std::size_t i = 0; i < profiles.response.profile_ids.size(); ++i) {
    SuiteRef suite;
    suite.id = QString::fromStdString(profiles.response.profile_ids[i]);
    suite.version = profiles.response.versions[i];
    suite.displayName = QString::fromStdString(profiles.response.display_names[i]);
    suite.suiteKind = QString::fromStdString(profiles.response.suite_kinds[i]);
    suite.isTemplate = false;
    suites->push_back(suite);
  }
  for (std::size_t i = 0; i < templates.response.template_ids.size(); ++i) {
    SuiteRef suite;
    suite.id = QString::fromStdString(templates.response.template_ids[i]);
    suite.version = templates.response.versions[i];
    suite.displayName = QString::fromStdString(templates.response.display_names[i]);
    suite.isTemplate = true;
    suites->push_back(suite);
  }
  error->clear();
  return true;
}

bool RosTopicAdapter::loadSuite(
    const SuiteRef& suite,
    forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot* filter,
    forklift_perception_business::Forklift3DProtectionConfigSnapshot* protection,
    forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot* evaluator,
    QString* error, forklift_perception_business::PerceptionSuiteMetadata* metadata) {
  if (!filter || !protection || !evaluator || !error) return false;
  if (metadata) {
    *metadata = forklift_perception_business::PerceptionSuiteMetadata{};
    metadata->suite_kind = suiteKindForId(suite.id).toStdString();
    metadata->pickup_distance_threshold_m = 0.5;
    metadata->affected_directions.push_back("rear");
  }
  if (suite.useBaseConfig) {
    forklift_perception_business::GetBaseConfig service;
    if (!get_base_client_.call(service) || !service.response.found) {
      *error = QStringLiteral("无法读取未叠加工况的当前基础配置"); return false;
    }
    if (service.response.filter.identity.profile_id != suite.id.toStdString() ||
        service.response.filter.identity.profile_version != suite.version) {
      *error = QStringLiteral("当前基础套件已切换，请刷新列表后重新载入"); return false;
    }
    *filter = service.response.filter;
    *protection = service.response.protection;
    *evaluator = service.response.evaluator;
  } else if (suite.isTemplate) {
    forklift_perception_business::GetPerceptionTemplate service;
    service.request.template_id = suite.id.toStdString();
    service.request.version = suite.version;
    if (!get_template_client_.call(service)) {
      *error = QStringLiteral("无法调用 /forklift_perception/get_template");
      return false;
    }
    if (!service.response.found) {
      *error = QString::fromStdString(service.response.message);
      return false;
    }
    *filter = service.response.filter;
    *protection = service.response.protection;
    *evaluator = service.response.evaluator;
  } else {
    forklift_perception_business::GetPerceptionProfile service;
    service.request.profile_id = suite.id.toStdString();
    service.request.version = suite.version;
    if (!get_profile_client_.call(service)) {
      *error = QStringLiteral("Business 服务不可用: /forklift_perception/get_profile");
      return false;
    }
    if (!service.response.found) {
      *error = QStringLiteral("Profile 校验/加载失败: %1")
          .arg(QString::fromStdString(service.response.message));
      return false;
    }
    if (metadata) *metadata = service.response.metadata;
    *filter = service.response.filter;
    *protection = service.response.protection;
    *evaluator = service.response.evaluator;
  }
  error->clear();
  return true;
}

bool RosTopicAdapter::listProfiles(
    QStringList* profile_ids, QVector<uint32_t>* versions, QString* error) {
  if (!profile_ids || !versions || !error) return false;
  forklift_perception_business::ListPerceptionProfiles service;
  if (!list_profiles_client_.call(service)) {
    *error = QStringLiteral("无法调用 /forklift_perception/list_profiles");
    return false;
  }
  if (service.response.profile_ids.size() != service.response.versions.size()) {
    *error = QStringLiteral("Business 返回的模板列表长度不一致");
    return false;
  }
  profile_ids->clear();
  versions->clear();
  for (std::size_t index = 0; index < service.response.profile_ids.size(); ++index) {
    profile_ids->push_back(
        QString::fromStdString(service.response.profile_ids[index]));
    versions->push_back(service.response.versions[index]);
  }
  forklift_perception_business::ListPerceptionTemplates templates;
  if (!list_templates_client_.call(templates)) {
    *error = QStringLiteral("无法调用 /forklift_perception/list_templates");
    return false;
  }
  if (templates.response.template_ids.size() != templates.response.versions.size()) {
    *error = QStringLiteral("Business 返回的模板列表长度不一致");
    return false;
  }
  for (std::size_t index = 0; index < templates.response.template_ids.size(); ++index) {
    profile_ids->push_back(
        QString::fromStdString(templates.response.template_ids[index]));
    versions->push_back(templates.response.versions[index]);
  }
  error->clear();
  return true;
}

bool RosTopicAdapter::loadProfile(
    const QString& profile_id, uint32_t version,
    forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot* filter,
    forklift_perception_business::Forklift3DProtectionConfigSnapshot* protection,
    forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot* evaluator,
    QString* error) {
  if (!filter || !protection || !evaluator || !error) return false;
  forklift_perception_business::GetPerceptionProfile profile_service;
  profile_service.request.profile_id = profile_id.toStdString();
  profile_service.request.version = version;
  if (get_profile_client_.call(profile_service) && profile_service.response.found) {
    *filter = profile_service.response.filter;
    *protection = profile_service.response.protection;
    *evaluator = profile_service.response.evaluator;
    error->clear();
    return true;
  }
  forklift_perception_business::GetPerceptionTemplate template_service;
  template_service.request.template_id = profile_id.toStdString();
  template_service.request.version = version;
  if (!get_template_client_.call(template_service)) {
    *error = QStringLiteral("无法调用 /forklift_perception/get_template");
    return false;
  }
  if (!template_service.response.found) {
    *error = QString::fromStdString(template_service.response.message);
    return false;
  }
  *filter = template_service.response.filter;
  *protection = template_service.response.protection;
  *evaluator = template_service.response.evaluator;
  error->clear();
  return true;
}

bool RosTopicAdapter::createProfile(
    const QString& profile_id, const QString& display_name,
    const forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot& filter,
    const forklift_perception_business::Forklift3DProtectionConfigSnapshot& protection,
    const forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot& evaluator,
    QString* error, uint64_t edit_token) {
  if (!error) return false;
  if (edit_token == 0) edit_token = runtimeEditToken();
  forklift_perception_business::CreatePerceptionProfile service;
  std::ostringstream request_id;
  request_id << "console-save-" << ros::WallTime::now().toNSec();
  service.request.request_id = request_id.str();
  service.request.profile_id = profile_id.toStdString();
  service.request.display_name = display_name.toStdString();
  service.request.filter = filter;
  service.request.protection = protection;
  service.request.evaluator = evaluator;
  if (!runtimeEditTokenValid(edit_token, error)) return false;
  if (!create_profile_client_.call(service)) {
    *error = QStringLiteral("无法调用 /forklift_perception/create_profile");
    return false;
  }
  if (!service.response.accepted) {
    *error = QString::fromStdString(service.response.message);
    return false;
  }
  error->clear();
  return true;
}

bool RosTopicAdapter::saveSuite(
    const SuiteRef& suite,
    const forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot& filter,
    const forklift_perception_business::Forklift3DProtectionConfigSnapshot& protection,
    const forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot& evaluator,
    QString* error, uint64_t edit_token) {
  if (!error) return false;
  if (edit_token == 0) edit_token = runtimeEditToken();
  forklift_perception_business::SavePerceptionSuite service;
  std::ostringstream request_id;
  request_id << "console-save-suite-" << ros::WallTime::now().toNSec();
  service.request.request_id = request_id.str();
  service.request.suite_id = suite.id.toStdString();
  service.request.version = suite.version;
  service.request.display_name = suite.displayName.toStdString();
  service.request.metadata = suite.metadata;
  service.request.is_template = suite.isTemplate;
  service.request.filter = filter;
  service.request.protection = protection;
  service.request.evaluator = evaluator;
  if (!runtimeEditTokenValid(edit_token, error)) return false;
  if (!save_suite_client_.call(service)) {
    *error = QStringLiteral("无法调用 /forklift_perception/save_suite");
    return false;
  }
  if (!service.response.accepted) {
    *error = QString::fromStdString(service.response.message);
    return false;
  }
  error->clear();
  return true;
}

bool RosTopicAdapter::currentConfig(
    forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot* filter,
    forklift_perception_business::Forklift3DProtectionConfigSnapshot* protection,
    forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot* evaluator,
    QString* error) const {
  if (!filter || !protection || !evaluator || !error) return false;
  std::lock_guard<std::mutex> lock(config_mutex_);
  if (!has_filter_ || !has_protection_ || !has_evaluator_) {
    QStringList missing;
    if (!has_filter_) missing.append(QStringLiteral("Filter"));
    if (!has_protection_) missing.append(QStringLiteral("Protection"));
    if (!has_evaluator_) missing.append(QStringLiteral("Evaluator"));
    *error = QStringLiteral("生效参数回显缺失: %1").arg(missing.join(", "));
    return false;
  }
  if (filter_.config_revision != protection_.config_revision ||
      filter_.config_revision != evaluator_.config_revision) {
    *error = QStringLiteral("参数 revision 不一致: Filter=%1, Protection=%2, Evaluator=%3")
        .arg(static_cast<qulonglong>(filter_.config_revision))
        .arg(static_cast<qulonglong>(protection_.config_revision))
        .arg(static_cast<qulonglong>(evaluator_.config_revision));
    return false;
  }
  if (filter_.identity.profile_id != protection_.identity.profile_id ||
      filter_.identity.profile_version != protection_.identity.profile_version ||
      filter_.identity.calibration_version !=
          protection_.identity.calibration_version ||
      filter_.identity.effective_sha256 !=
          protection_.identity.effective_sha256 ||
      filter_.identity.profile_id != evaluator_.identity.profile_id ||
      filter_.identity.profile_version != evaluator_.identity.profile_version ||
      filter_.identity.calibration_version != evaluator_.identity.calibration_version ||
      filter_.identity.effective_sha256 != evaluator_.identity.effective_sha256) {
    *error = QStringLiteral("三个运行节点的参数身份尚未对齐");
    return false;
  }
  *filter = filter_;
  *protection = protection_;
  *evaluator = evaluator_;
  error->clear();
  return true;
}

QString RosTopicAdapter::appliedRevisionSummary(
    uint64_t target_revision) const {
  std::lock_guard<std::mutex> lock(config_mutex_);
  const QString filter = has_filter_
      ? QStringLiteral("Filter rev %1").arg(
            static_cast<qulonglong>(filter_.config_revision))
      : QStringLiteral("Filter 未回显");
  const QString protection = has_protection_
      ? QStringLiteral("Protection rev %1").arg(
            static_cast<qulonglong>(protection_.config_revision))
      : QStringLiteral("Protection 未回显");
  const QString evaluator = has_evaluator_
      ? QStringLiteral("Evaluator rev %1").arg(
            static_cast<qulonglong>(evaluator_.config_revision))
      : QStringLiteral("Evaluator 未回显");
  return QStringLiteral("目标 rev %1；%2；%3；%4")
      .arg(static_cast<qulonglong>(target_revision))
      .arg(filter, protection, evaluator);
}

bool RosTopicAdapter::applyConfig(
    const forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot& filter,
    const forklift_perception_business::Forklift3DProtectionConfigSnapshot& protection,
    const forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot& evaluator,
    uint64_t base_revision, uint64_t* published_revision, QString* error,
    uint64_t edit_token) {
  if (!published_revision || !error) return false;
  if (isOperatingConditionSuite(QString::fromStdString(filter.identity.profile_id))) {
    *error = QStringLiteral("工况套件不能作为基础套件直接提交"); return false;
  }
  for (const auto& direction : protection.directions) for (const auto& group : direction.groups)
    if (group.group_id.find("rotation__") == 0) { *error = QStringLiteral("不能提交合成后的运行框，请重新载入基础配置"); return false; }
  if (edit_token == 0) edit_token = runtimeEditToken();
  forklift_perception_business::ApplyPerceptionConfig service;
  std::ostringstream request_id;
  request_id << "console-" << ros::WallTime::now().toNSec();
  service.request.request_id = request_id.str();
  service.request.base_revision = base_revision;
  service.request.filter = filter;
  service.request.protection = protection;
  service.request.evaluator = evaluator;
  if (!runtimeEditTokenValid(edit_token, error)) return false;
  if (!apply_client_.call(service)) {
    *error = QStringLiteral("无法调用 /forklift_perception/apply_config");
    return false;
  }
  *published_revision = service.response.config_revision;
  if (!service.response.accepted) {
    *error = QString::fromStdString(service.response.message);
    return false;
  }
  error->clear();
  return true;
}

void RosTopicAdapter::filterConfigCallback(const forklift_perception_business::
    ForkliftPerceptionFilterConfigSnapshot::ConstPtr& message) {
  if (!message) return;
  {
    std::lock_guard<std::mutex> lock(config_mutex_);
    filter_ = *message;
    has_filter_ = true;
  }
  emitConfigWhenPaired();
}

void RosTopicAdapter::protectionConfigCallback(const forklift_perception_business::
    Forklift3DProtectionConfigSnapshot::ConstPtr& message) {
  if (!message) return;
  {
    std::lock_guard<std::mutex> lock(config_mutex_);
    protection_ = *message;
    has_protection_ = true;
  }
  emitConfigWhenPaired();
}

void RosTopicAdapter::evaluatorConfigCallback(const forklift_perception_business::
    ForkliftTrajectoryEvaluatorConfigSnapshot::ConstPtr& message) {
  if (!message) return;
  {
    std::lock_guard<std::mutex> lock(config_mutex_);
    evaluator_ = *message;
    has_evaluator_ = true;
  }
  emitConfigWhenPaired();
}

void RosTopicAdapter::emitConfigWhenPaired() {
  uint64_t revision = 0;
  std::string profile_id;
  uint32_t profile_version = 0;
  uint32_t calibration_version = 0;
  {
    std::lock_guard<std::mutex> lock(config_mutex_);
    if (!has_filter_ || !has_protection_ || !has_evaluator_ ||
        filter_.config_revision != protection_.config_revision ||
        filter_.config_revision != evaluator_.config_revision ||
        filter_.identity.profile_id != protection_.identity.profile_id ||
        filter_.identity.profile_version != protection_.identity.profile_version ||
        filter_.identity.calibration_version !=
            protection_.identity.calibration_version ||
        filter_.identity.effective_sha256 !=
            protection_.identity.effective_sha256 ||
        filter_.identity.profile_id != evaluator_.identity.profile_id ||
        filter_.identity.profile_version != evaluator_.identity.profile_version ||
        filter_.identity.calibration_version != evaluator_.identity.calibration_version ||
        filter_.identity.effective_sha256 != evaluator_.identity.effective_sha256)
      return;
    revision = filter_.config_revision;
    if (revision == emitted_revision_) return;
    emitted_revision_ = revision;
    profile_id = filter_.identity.profile_id;
    profile_version = filter_.identity.profile_version;
    calibration_version = filter_.identity.calibration_version;
  }
  emit profileChanged(QStringLiteral("%1 v%2 · 校准 %3 · rev %4")
      .arg(QString::fromStdString(profile_id))
      .arg(static_cast<uint>(profile_version))
      .arg(static_cast<uint>(calibration_version))
      .arg(static_cast<qulonglong>(revision)));
  emit effectiveConfigChanged(static_cast<qulonglong>(revision));
}

void RosTopicAdapter::routeStatusCallback(
    const op_trajectory_evaluator_v2::TrajectoryAvoidanceStatus::ConstPtr& message) {
  if (!message) return;
  emit indicatorChanged(2, safetyIndicator(message->level, message->health,
      message->requested_action, message->config_consistent));
  const bool healthy = message->config_consistent &&
      message->health == "HEALTH_OK" &&
      isKnownSafetyLevel(message->level) &&
      isKnownRequestedAction(message->requested_action);
  emit routeAvoidanceChanged(
      QStringLiteral("路线: %1 · %2 · %3 m")
          .arg(QString::fromStdString(message->level))
          .arg(QString::fromStdString(message->requested_action))
          .arg(message->closest_object_distance_m, 0, 'f', 2),
      healthy);
}

// 工况状态独立展示，保持运行配置只读。 / Show condition diagnostics alongside read-only runtime data.
void RosTopicAdapter::operatingConditionCallback(
    const forklift_perception_business::OperatingConditionStatus::ConstPtr& message) {
  if (!message) return;
  emit operatingConditionChanged(QStringLiteral("工况：请求 %1 / 已应用 %2 · 基础 %3 v%4 · 目标/应用 %5/%6 · %7 · %8")
      .arg(QString::fromStdString(message->requested_condition))
      .arg(QString::fromStdString(message->applied_condition))
      .arg(QString::fromStdString(message->base_profile_id)).arg(message->base_profile_version)
      .arg(message->target_revision).arg(message->applied_revision)
      .arg(QString::fromStdString(message->state)).arg(QString::fromStdString(message->reason)),
      QString::fromStdString(message->state).contains("fail", Qt::CaseInsensitive) ||
      QString::fromStdString(message->state).contains("conflict", Qt::CaseInsensitive) ||
      QString::fromStdString(message->state).contains("error", Qt::CaseInsensitive));
}

void RosTopicAdapter::routeAttributeStatusCallback(
    const forklift_perception_business::RouteAttributeStatus::ConstPtr& message) {
  if (!message) return;
  const RouteAttributeDisplay display = formatRouteAttributeStatus(*message);
  emit routeAttributeChanged(display.received, display.accepted,
                             display.state, display.fault);
}

void RosTopicAdapter::safetyCallback(
    const forklift_3d_protection::SafetyStatus::ConstPtr& message) {
  if (!message) return;
  const bool healthy = isHealthyProtectionInput(
      message->level, message->health, message->requested_action,
      message->config_consistent);
  const IndicatorState input{healthy ? (message->level == "DISABLED" ? 0 : 1) : 3, healthy
      ? QStringLiteral("防护输入及点云有效")
      : QStringLiteral("防护输入、点云时效或配置异常；当前消息不能进一步区分原因")};
  emit indicatorChanged(0, input);
  emit indicatorChanged(1, input);
  emit indicatorChanged(3, safetyIndicator(message->level, message->health,
      message->requested_action, message->config_consistent));
  QStringList faults;
  for (const auto& code : message->fault_codes)
    faults << QString::fromStdString(code);
  emit radarStatusChanged(
      healthy ? QStringLiteral("防护点云输入正常")
              : QStringLiteral("防护点云输入异常"), healthy);
  emit calibrationStatusChanged(
      healthy ? QStringLiteral("点云坐标有效")
              : QStringLiteral("点云坐标或时效无效"), healthy);
  emit eventChanged(QStringLiteral("安全: %1 · 动作: %2%3")
      .arg(QString::fromStdString(message->level))
      .arg(QString::fromStdString(message->requested_action))
      .arg(faults.isEmpty() ? QString()
                            : QStringLiteral(" · 故障: %1").arg(faults.join(", "))));
}

void RosTopicAdapter::feedbackCallback(
    const forklift_3d_protection::SafetyFeedback::ConstPtr& message) {
  if (!message) return;
  const auto directions = directionIndicators(*message);
  for (int i = 0; i < 4; ++i) emit indicatorChanged(i + 4, directions[i]);
  QStringList active;
  QStringList abnormal;
  for (const auto& region : message->regions) {
    if (isAbnormalRegionLevel(region.level)) {
      abnormal << QStringLiteral("%1:%2")
          .arg(QString::fromStdString(region.region_id))
          .arg(QString::fromStdString(region.level));
    } else if (isActiveRegionLevel(region.level)) {
      active << QStringLiteral("%1:%2")
          .arg(QString::fromStdString(region.region_id))
          .arg(QString::fromStdString(region.level));
    }
  }
  if (!abnormal.isEmpty()) {
    emit eventChanged(
        QStringLiteral("区域状态异常: %1").arg(abnormal.join(", ")));
  } else {
    emit eventChanged(active.isEmpty()
        ? QStringLiteral("区域无侵入")
        : QStringLiteral("区域侵入: %1").arg(active.join(", ")));
  }
}

}  // namespace forklift_perception_console
