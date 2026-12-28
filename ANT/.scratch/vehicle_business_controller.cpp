#include "forklift_perception_business/business_controller.hpp"
#include "forklift_perception_business/route_attribute_status.hpp"

#include "forklift_perception_business/config_file_watcher.hpp"
#include <algorithm>
#include <boost/filesystem.hpp>
#include <cmath>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <vector>

#include <openssl/sha.h>
#include <ros/serialization.h>
#include <ros/names.h>
#include <yaml-cpp/yaml.h>

namespace forklift_perception_business {
namespace route_selection {

bool selectCurrentEdgeIndex(const warehouse_msgs::NavigationRoute& route,
                            std::size_t* edge_index, std::string* error) {
  if (!edge_index || !error) return false;
  if (route.current_segment < 0 ||
      static_cast<std::size_t>(route.current_segment) >= route.edges.size()) {
    *error = "ROUTE_SEGMENT_INVALID";
    return false;
  }
  *edge_index = static_cast<std::size_t>(route.current_segment);
  error->clear();
  return true;
}

}  // namespace route_selection

namespace {

using Suites = std::map<std::string, SnapshotManager::SnapshotSet>;

bool composeTarget(const SnapshotManager::SnapshotSet& base, const Suites& suites,
                   const weather::Policy& policy, const weather::Selection& selection,
                   const std::vector<std::string>& disabled, operating_condition::Kind kind,
                   SnapshotManager::SnapshotSet* target, std::string* error) {
  auto candidate = base;
  weather::apply(policy, selection, candidate.filter, disabled);
  if (!weather::validate(candidate.filter, error)) return false;
  const SnapshotManager::SnapshotSet* overlay = nullptr;
  if (kind == operating_condition::Kind::Rotation) overlay = &suites.at("special_rotation");
  if (kind == operating_condition::Kind::Pickup) overlay = &suites.at("special_pickup_approach");
  return operating_condition::compose(candidate, overlay, kind, target, error) &&
      operating_condition::validateSources(*target, error);
}

bool validateCombinations(const SnapshotManager::SnapshotSet& base, const Suites& suites,
                          const weather::Policy& policy, const std::vector<std::string>& disabled,
                          std::string* error) {
  using Kind = operating_condition::Kind;
  using Pipeline = forklift_perception_in_msgs::WeatherPipelineConfig;
  std::vector<Kind> kinds{Kind::None};
  if (suites.at("special_rotation").metadata.condition_enabled) kinds.push_back(Kind::Rotation);
  if (suites.at("special_pickup_approach").metadata.condition_enabled) kinds.push_back(Kind::Pickup);
  std::vector<weather::Selection> selections{{}, {weather::Source::Rcs, Pipeline::RAIN, {}}};
  for (const auto& level : policy.levels)
    selections.push_back({weather::Source::Sensor, Pipeline::RAIN, level.name});
  for (auto selection : selections) {
    for (int pass = 0; pass < 2; ++pass) {
      for (const auto kind : kinds) {
        SnapshotManager::SnapshotSet target;
        if (!composeTarget(base, suites, policy, selection, disabled, kind, &target, error)) {
          *error += " mode=" + std::to_string(selection.mode) + " level=" + selection.level +
              " condition=" + operating_condition::name(kind);
          return false;
        }
      }
      selection.mode |= Pipeline::SNOW;
    }
  }
  return true;
}

// Input: config directory; output: validated candidate/error, return load success.
// 输入配置目录，输出校验后的候选配置及错误，返回是否成功；无共享锁或 ROS 句柄。
bool loadLowSpeedRouteBypass(const std::string& root,
                            low_speed_route_bypass::Config* result,
                            std::string* error) {
  try {
    const auto runtime = YAML::LoadFile(root + "/runtime.yaml");
    if (!runtime.IsMap()) throw std::runtime_error("runtime.yaml must be a map");
    low_speed_route_bypass::Config candidate;
    const auto business = runtime["business"];
    if (business) {
      if (!business.IsMap()) throw std::runtime_error("business must be a map");
      const auto node = business["low_speed_route_bypass"];
      if (node) {
        if (!node.IsMap()) throw std::runtime_error("low_speed_route_bypass must be a map");
        if (node["enabled"]) candidate.enabled = node["enabled"].as<bool>();
        if (node["can_info_topic"]) {
          if (!node["can_info_topic"].IsScalar())
            throw std::runtime_error("can_info_topic must be a string");
          candidate.can_info_topic = node["can_info_topic"].as<std::string>();
        }
        if (node["speed_threshold_kmh"]) candidate.speed_threshold_kmh = node["speed_threshold_kmh"].as<double>();
        if (node["input_timeout_ms"]) candidate.input_timeout_ms = node["input_timeout_ms"].as<int>();
      }
    }
    if (!candidate.valid())
      throw std::runtime_error("threshold must be finite/nonnegative, timeout positive, topic nonempty");
    std::string topic_error;
    if (candidate.can_info_topic.front() == '~' ||
        !ros::names::validate(candidate.can_info_topic, topic_error))
      throw std::runtime_error("invalid can_info_topic: " + candidate.can_info_topic + " " + topic_error);
    *result = std::move(candidate);
    error->clear();
    return true;
  } catch (const std::exception& exception) {
    *error = exception.what();
    return false;
  }
}

std::string routeKey(const SnapshotManager::RouteProfile& profile,
                     std::vector<std::string> disabled_sensors) {
  std::sort(disabled_sensors.begin(), disabled_sensors.end());
  disabled_sensors.erase(
      std::unique(disabled_sensors.begin(), disabled_sensors.end()),
      disabled_sensors.end());
  std::ostringstream stream;
  stream << profile.profile_id << ':' << profile.version;
  for (const auto& sensor : disabled_sensors) stream << ':' << sensor;
  return stream.str();
}

std::string runtimeHash(
    forklift_perception_in_msgs::ForkliftPerceptionFilterConfigSnapshot filter,
    forklift_perception_in_msgs::Forklift3DProtectionConfigSnapshot protection,
    forklift_perception_in_msgs::ForkliftTrajectoryEvaluatorConfigSnapshot evaluator) {
  // Exclude the previous digest so identical effective parameters hash equally.
  // 排除旧摘要，确保相同的实际参数始终得到相同摘要。
  filter.header = std_msgs::Header();
  protection.header = std_msgs::Header();
  evaluator.header = std_msgs::Header();
  filter.config_revision = 0;
  protection.config_revision = 0;
  protection.transaction_id.clear();
  protection.apply_state.clear();
  evaluator.config_revision = 0;
  filter.identity.config_revision = 0;
  protection.identity.config_revision = 0;
  evaluator.identity.config_revision = 0;
  filter.identity.effective_sha256.clear();
  protection.identity.effective_sha256.clear();
  evaluator.identity.effective_sha256.clear();
  const uint32_t filter_size = ros::serialization::serializationLength(filter);
  const uint32_t protection_size =
      ros::serialization::serializationLength(protection);
  const uint32_t evaluator_size =
      ros::serialization::serializationLength(evaluator);
  std::vector<uint8_t> bytes(filter_size + protection_size + evaluator_size);
  ros::serialization::OStream stream(bytes.data(), bytes.size());
  ros::serialization::serialize(stream, filter);
  ros::serialization::serialize(stream, protection);
  ros::serialization::serialize(stream, evaluator);

  unsigned char digest[SHA256_DIGEST_LENGTH];
  SHA256(bytes.data(), bytes.size(), digest);
  std::ostringstream output;
  output << std::hex << std::setfill('0');
  for (const auto byte : digest)
    output << std::setw(2) << static_cast<unsigned int>(byte);
  return output.str();
}

}  // namespace

BusinessController::BusinessController(ros::NodeHandle nh, ros::NodeHandle pnh)
    : manager_([&pnh]() {
        std::string root;
        pnh.param<std::string>("config_root", root,
                               "/home/autoware/work/workspace/config/perception");
        return root;
      }()), condition_nh_(nh) {
  pnh.param<std::string>("config_root", config_root_,
                         "/home/autoware/work/workspace/config/perception");
  int input_timeout_ms = 3000;
  pnh.param("condition_input_timeout_ms", input_timeout_ms, 3000);
  input_timeout_seconds_ = input_timeout_ms / 1000.0;
  if (!std::isfinite(input_timeout_seconds_) || input_timeout_seconds_ <= 0.0)
    throw std::runtime_error("condition_input_timeout_ms must be positive");
  condition_inputs_ = operating_condition::State(input_timeout_seconds_);
  std::string error;
  if (!loadLowSpeedRouteBypass(config_root_, &speed_config_, &error))
    throw std::runtime_error("low_speed_route_bypass: " + error);
  if (!manager_.load(&error)) throw std::runtime_error(error);
  switch_guard_.setTimeout(manager_.switchTimeoutSeconds());
  if (!loadSpecialProfiles(manager_, &special_profiles_, &error))
    throw std::runtime_error(error);
  updateConditionSettings();
  condition_nh_.setCallbackQueue(&condition_queue_);
  const auto weather_file = config_root_ + "/weather.yaml";
  if (boost::filesystem::exists(weather_file)) configureWeather(weather::load(weather_file));
  else {
    ROS_WARN("Missing weather.yaml, using RCS-first defaults");
    configureWeather(weather::Policy{});
  }
  filter_pub_ = nh.advertise<forklift_perception_in_msgs::ForkliftPerceptionFilterConfigSnapshot>(
      "/forklift_perception/config_snapshot/filter", 1, true);
  protection_pub_ = nh.advertise<forklift_perception_in_msgs::Forklift3DProtectionConfigSnapshot>(
      "/forklift_perception/config_snapshot/protection", 1, true);
  evaluator_pub_ = nh.advertise<forklift_perception_in_msgs::ForkliftTrajectoryEvaluatorConfigSnapshot>(
      "/forklift_perception/config_snapshot/trajectory_evaluator", 1, true);
  route_attribute_status_pub_ = nh.advertise<forklift_perception_in_msgs::RouteAttributeStatus>(
      "/forklift_perception/route_attribute_status", 1, true);
  condition_status_pub_ = nh.advertise<forklift_perception_in_msgs::OperatingConditionStatus>(
      "/forklift_perception/operating_condition_status", 1, true);
  filter_readiness_sub_ = nh.subscribe("/forklift_perception/filter_readiness", 1,
      &BusinessController::filterReadiness, this);
  applied_filter_sub_ = nh.subscribe("/forklift_perception/applied_config/filter", 1,
      &BusinessController::appliedFilter, this);
  applied_protection_sub_ = nh.subscribe("/forklift_perception/applied_config/protection", 1,
      &BusinessController::appliedProtection, this);
  applied_evaluator_sub_ = nh.subscribe("/forklift_perception/applied_config/trajectory_evaluator", 1,
      &BusinessController::appliedEvaluator, this);
  std::string local_route_topic;
  pnh.param<std::string>("local_route_topic", local_route_topic, "/task/route/local");
  route_sub_ = nh.subscribe(local_route_topic, 1, &BusinessController::route, this);
  switch_timer_ = nh.createWallTimer(ros::WallDuration(0.1), &BusinessController::checkSwitchTimeout, this);
  if (!publish(manager_.defaultProfile(), {}, &error)) throw std::runtime_error(error);
  publishRouteAttributeStatus(std_msgs::Header(), "", route_attribute::kWaitingRoute, "");

  // Inputs never share the file/service queue. / 状态输入与文件和服务队列隔离。
  std::string execution_topic, vehicle_topic;
  pnh.param<std::string>("execution_status_topic", execution_topic, "/lqr_internal/execution_status");
  pnh.param<std::string>("vehicle_status_topic", vehicle_topic, "/vehicle/complete_status");
  execution_sub_ = condition_nh_.subscribe(execution_topic, 1, &BusinessController::executionStatus, this);
  vehicle_sub_ = condition_nh_.subscribe(vehicle_topic, 1, &BusinessController::vehicleStatus, this);
  can_info_sub_ = condition_nh_.subscribe(speed_config_.can_info_topic, 1,
                                        &BusinessController::canInfo, this);
  ROS_INFO_STREAM("Low-speed route bypass: enabled=" << speed_config_.enabled
      << " topic=" << speed_config_.can_info_topic
      << " threshold_kmh=" << speed_config_.speed_threshold_kmh
      << " timeout_ms=" << speed_config_.input_timeout_ms);
  condition_timer_ = condition_nh_.createWallTimer(ros::WallDuration(0.05), &BusinessController::conditionTick, this);
  condition_thread_ = std::thread([this]() {
    while (!stopping_.load() && ros::ok()) condition_queue_.callAvailable(ros::WallDuration(0.05));
  });
  watcher_thread_ = std::thread(&BusinessController::watcherLoop, this);
}

BusinessController::~BusinessController() {
  stopping_.store(true);
  condition_timer_.stop();
  condition_queue_.disable();
  if (condition_thread_.joinable()) condition_thread_.join();
  if (watcher_thread_.joinable()) watcher_thread_.join();
}

void BusinessController::canInfo(const autoware_can_msgs::CANInfoConstPtr& message) {
  if (!message) return;
  const auto received = low_speed_route_bypass::State::Clock::now();
  std::lock_guard<std::mutex> lock(speed_mutex_);
  speed_state_.receive(message->speed, received);
}

bool BusinessController::lowSpeedRouteBypassRequired() {
  low_speed_route_bypass::Reason reason;
  bool active, changed;
  double speed, threshold;
  int timeout;
  {
    std::lock_guard<std::mutex> lock(speed_mutex_);
    reason = speed_state_.evaluate(speed_config_, low_speed_route_bypass::State::Clock::now());
    active = reason == low_speed_route_bypass::Reason::LowSpeed;
    changed = !speed_bypass_reported_ || active != speed_bypass_active_;
    speed_bypass_reported_ = true;
    speed_bypass_active_ = active;
    speed = speed_state_.speedKmh();
    threshold = speed_config_.speed_threshold_kmh;
    timeout = speed_config_.input_timeout_ms;
  }
  if (changed)
    ROS_INFO_STREAM("Low-speed route bypass " << (active ? "ENTER" : "EXIT")
        << " reason=" << low_speed_route_bypass::reasonName(reason)
        << " speed_kmh=" << speed << " threshold_kmh=" << threshold
        << " timeout_ms=" << timeout);
  return active;
}

void BusinessController::applyLowSpeedRouteBypass(low_speed_route_bypass::Config candidate) {
  bool topic_changed, changed;
  {
    std::lock_guard<std::mutex> lock(speed_mutex_);
    topic_changed = candidate.can_info_topic != speed_config_.can_info_topic;
    // Transport is startup-only; other valid fields still support hot reload.
    // 通信话题仅启动时生效，其余合法字段仍可热更新。
    candidate.can_info_topic = speed_config_.can_info_topic;
    changed = candidate.enabled != speed_config_.enabled ||
        candidate.speed_threshold_kmh != speed_config_.speed_threshold_kmh ||
        candidate.input_timeout_ms != speed_config_.input_timeout_ms;
    speed_config_ = candidate;
  }
  if (topic_changed)
    ROS_WARN("Low-speed route bypass can_info_topic change requires restart; keeping subscribed topic");
  if (changed)
    ROS_INFO_STREAM("Reloaded low-speed route bypass: enabled=" << candidate.enabled
        << " threshold_kmh=" << candidate.speed_threshold_kmh
        << " timeout_ms=" << candidate.input_timeout_ms);
}

bool BusinessController::publish(const SnapshotManager::RouteProfile& profile,
    const std::vector<std::string>& disabled_sensors, std::string* error) {
  return beginRouteSwitch(profile, disabled_sensors, error);
}

bool BusinessController::beginRouteSwitch(const SnapshotManager::RouteProfile& profile,
    const std::vector<std::string>& disabled_sensors, std::string* error) {
  if (isSpecialSuiteId(profile.profile_id)) { *error = "SPECIAL_SUITE_CANNOT_BE_BASE"; return false; }
  switch_guard_.begin(ConfigurationSwitchGuard::Clock::now());
  SnapshotManager::SnapshotSet snapshots;
  if (!manager_.build(profile, disabled_sensors, 0, &snapshots, error)) {
    failConfiguration(*error);
    return false;
  }
  std::lock_guard<std::mutex> input_lock(input_mutex_);
  const auto kind = static_cast<operating_condition::Kind>(requested_condition_.load());
  SnapshotManager::SnapshotSet preview;
  if (!validateCombinations(snapshots, special_profiles_, weather_state_.policy(), disabled_sensors, error) ||
      !composeTarget(snapshots, special_profiles_, weather_state_.policy(), weather_state_.selected(),
                     disabled_sensors, kind, &preview, error)) {
    failConfiguration(*error);
    return false;
  }
  if (revision_ == std::numeric_limits<uint64_t>::max()) {
    *error = "REVISION_EXHAUSTED";
    failConfiguration(*error);
    return false;
  }
  base_snapshots_ = std::move(snapshots);
  base_profile_ = profile;
  base_disabled_sensors_ = disabled_sensors;
  base_key_ = routeKey(profile, disabled_sensors);
  has_base_ = true;
  composition_dirty_ = true;
  return recompose(error);
}

bool BusinessController::recompose(std::string* error) {
  switch_guard_.begin(ConfigurationSwitchGuard::Clock::now());
  if (!has_base_) {
    *error = "BASE_CONFIGURATION_MISSING";
    failConfiguration(*error);
    return false;
  }
  const auto kind = static_cast<operating_condition::Kind>(requested_condition_.load());
  SnapshotManager::SnapshotSet target;
  if (!composeTarget(base_snapshots_, special_profiles_, weather_state_.policy(), weather_state_.selected(),
                     base_disabled_sensors_, kind, &target, error)) {
    // A cancelled target may already be partially installed downstream.
    // 被取消的目标可能已经在部分下游生效，恢复时必须完整重发确认。
    reconcile_required_ = reconcile_required_ || pending_switch_;
    pending_switch_ = false;
    composition_dirty_ = false;
    failConfiguration(*error);
    return false;
  }
  if (!target.protection.business_heartbeat_timeout_ms)
    target.protection.business_heartbeat_timeout_ms = 500;
  const std::string hash = runtimeHash(target.filter, target.protection, target.evaluator);
  composition_dirty_ = false;
  if (hash == pending_snapshots_.filter.identity.effective_sha256 && pending_switch_) {
    target_condition_ = kind;
    maybeCommit();
    return true;
  }
  if (!pending_switch_ && !reconcile_required_ && has_applied_ && hash == applied_snapshots_.filter.identity.effective_sha256) {
    target_condition_ = kind;
    applied_condition_ = kind;
    active_profile_ = base_profile_;
    active_key_ = base_key_;
    condition_state_ = "APPLIED";
    condition_reason_.clear();
    switch_guard_.complete();
    configuration_fault_reason_.clear();
    publishConditionStatus();
    return true;
  }
  if (revision_ == std::numeric_limits<uint64_t>::max()) {
    *error = "REVISION_EXHAUSTED";
    failConfiguration(*error);
    return false;
  }
  stage(std::move(target), kind);
  error->clear();
  return true;
}

void BusinessController::failConfiguration(const std::string& reason) {
  reconcile_required_ = reconcile_required_ || pending_switch_;
  pending_switch_ = false;
  composition_dirty_ = false;
  switch_guard_.fail();
  configuration_fault_reason_ = reason;
  publishConditionStatus();
}

void BusinessController::stage(SnapshotManager::SnapshotSet snapshots, operating_condition::Kind kind) {
  ++revision_;
  const auto stamp = ros::Time::now();
  snapshots.filter.header.stamp = snapshots.protection.header.stamp = snapshots.evaluator.header.stamp = stamp;
  snapshots.filter.config_revision = snapshots.protection.config_revision = snapshots.evaluator.config_revision = revision_;
  snapshots.filter.identity.config_revision = snapshots.protection.identity.config_revision = snapshots.evaluator.identity.config_revision = revision_;
  snapshots.protection.transaction_id = "runtime:" + std::to_string(revision_);
  snapshots.protection.apply_state = "COMMITTED";
  const auto hash = runtimeHash(snapshots.filter, snapshots.protection, snapshots.evaluator);
  snapshots.filter.identity.effective_sha256 = snapshots.protection.identity.effective_sha256 = snapshots.evaluator.identity.effective_sha256 = hash;
  pending_snapshots_ = std::move(snapshots);
  target_condition_ = kind;
  pending_switch_ = true;
  filter_ready_ = filter_applied_ = protection_applied_ = evaluator_applied_ = false;
  condition_state_ = "WAITING_FILTER_READY";
  condition_reason_ = "WAITING_FOR_FILTER_READY";
  filter_pub_.publish(pending_snapshots_.filter);
  publishConditionStatus();
}

void BusinessController::filterReadiness(const forklift_perception_in_msgs::FilterReadinessConstPtr& message) {
  if (!message) return;
  std::lock_guard<std::mutex> lock(mutex_);
  std::lock_guard<std::mutex> input_lock(input_mutex_);
  // An input transition can arrive before the main timer; rebuild before
  // allowing readiness to forward a superseded Protection configuration.
  // 输入变化可能先于主定时器，必须先重建，避免旧 readiness 下发过期防护。
  if (input_changed_.exchange(false) || composition_dirty_ ||
      requested_condition_.load() != static_cast<int>(target_condition_)) {
    std::string error;
    recompose(&error);
  }
  const auto& identity = pending_snapshots_.filter.identity;
  if (!pending_switch_ || message->profile_id != identity.profile_id ||
      message->profile_version != identity.profile_version ||
      message->config_revision != pending_snapshots_.filter.config_revision) return;
  if (!message->ready || !message->fusion_ready) {
    filter_ready_ = false;
    condition_state_ = "WAITING_FILTER_READY";
    condition_reason_ = message->reason.empty() ? "FILTER_NOT_READY" : message->reason;
    publishConditionStatus();
    return;
  }
  if (!filter_ready_) {
    filter_ready_ = true;
    protection_pub_.publish(pending_snapshots_.protection);
    evaluator_pub_.publish(pending_snapshots_.evaluator);
  }
  condition_state_ = "WAITING_APPLIED";
  condition_reason_ = "WAITING_FOR_APPLIED_CONFIG";
  maybeCommit();
}

void BusinessController::appliedFilter(const forklift_perception_in_msgs::ForkliftPerceptionFilterConfigSnapshotConstPtr& message) {
  if (!message) return;
  std::lock_guard<std::mutex> lock(mutex_);
  std::lock_guard<std::mutex> input_lock(input_mutex_);
  if (!pending_switch_ || !operating_condition::matches(pending_snapshots_.filter.identity,
      revision_, message->identity, message->config_revision)) return;
  filter_applied_ = true;
  maybeCommit();
}
void BusinessController::appliedProtection(const forklift_perception_in_msgs::Forklift3DProtectionConfigSnapshotConstPtr& message) {
  if (!message) return;
  std::lock_guard<std::mutex> lock(mutex_);
  std::lock_guard<std::mutex> input_lock(input_mutex_);
  if (!pending_switch_ || !operating_condition::matches(pending_snapshots_.protection.identity,
      revision_, message->identity, message->config_revision)) return;
  protection_applied_ = true;
  maybeCommit();
}
void BusinessController::appliedEvaluator(const forklift_perception_in_msgs::ForkliftTrajectoryEvaluatorConfigSnapshotConstPtr& message) {
  if (!message) return;
  std::lock_guard<std::mutex> lock(mutex_);
  std::lock_guard<std::mutex> input_lock(input_mutex_);
  if (!pending_switch_ || !operating_condition::matches(pending_snapshots_.evaluator.identity,
      revision_, message->identity, message->config_revision)) return;
  evaluator_applied_ = true;
  maybeCommit();
}
void BusinessController::maybeCommit() {
  // Inputs can change while configuration callbacks are queued; reject old targets.
  // 状态可能先于配置回调变化，旧目标不得在此间隙提交。
  if (composition_dirty_ || input_changed_.load() ||
      static_cast<operating_condition::Kind>(requested_condition_.load()) != target_condition_) {
    composition_dirty_ = true;
    switch_guard_.begin(ConfigurationSwitchGuard::Clock::now());
    publishConditionStatus();
    return;
  }
  if (!pending_switch_ || !filter_ready_ || !filter_applied_ || !protection_applied_ || !evaluator_applied_) {
    publishConditionStatus();
    return;
  }
  applied_snapshots_ = pending_snapshots_;
  reconcile_required_ = false;
  has_applied_ = true;
  applied_condition_ = target_condition_;
  active_profile_ = base_profile_;
  active_key_ = base_key_;
  accepted_route_attribute_ = pending_route_name_;
  pending_switch_ = false;
  condition_state_ = "APPLIED";
  condition_reason_.clear();
  switch_guard_.complete();
  configuration_fault_reason_.clear();
  publishRouteAttributeStatus(pending_route_header_, pending_route_name_, route_attribute::kApplied, "");
  publishConditionStatus();
}

void BusinessController::checkSwitchTimeout(const ros::WallTimerEvent&) {
  std::lock_guard<std::mutex> lock(mutex_);
  std::lock_guard<std::mutex> input_lock(input_mutex_);
  const auto requested = static_cast<operating_condition::Kind>(requested_condition_.load());
  if (input_changed_.exchange(false) || composition_dirty_ || requested != target_condition_) {
    std::string error;
    recompose(&error);
  }
  publishConditionStatus();
}

void BusinessController::configureWeather(weather::Policy policy) {
  const auto rcs = condition_nh_.resolveName(policy.rcs_topic);
  const auto sensor = condition_nh_.resolveName(policy.sensor_topic);
  if (rcs == sensor) throw std::runtime_error("weather topics must be distinct");
  ros::Subscriber next_rcs, next_amount;
  std::lock_guard<std::mutex> lock(input_mutex_);
  if (policy.rcs_enabled) {
    if (rcs_sub_ && rcs_sub_.getTopic() == rcs) next_rcs = rcs_sub_;
    else next_rcs = condition_nh_.subscribe<warehouse_msgs::OrderChargeConfig>(policy.rcs_topic, 1,
        [this, rcs](const warehouse_msgs::OrderChargeConfigConstPtr& message) {
          std::lock_guard<std::mutex> lock(input_mutex_);
          if (rcs_sub_.getTopic() != rcs) return;
          weather_state_.rcs(message->weather);
          evaluateWeatherLocked();
        });
    if (!next_rcs) throw std::runtime_error("cannot subscribe to " + rcs);
  }
  if (policy.sensor_enabled) {
    if (amount_sub_ && amount_sub_.getTopic() == sensor) next_amount = amount_sub_;
    else next_amount = condition_nh_.subscribe<std_msgs::Float32>(policy.sensor_topic, 10,
        [this, sensor](const std_msgs::Float32ConstPtr& message) {
          std::lock_guard<std::mutex> lock(input_mutex_);
          if (amount_sub_.getTopic() != sensor) return;
          weather_state_.amount(message->data, weather::Clock::now());
          evaluateWeatherLocked();
        });
    if (!next_amount) throw std::runtime_error("cannot subscribe to " + sensor);
  }
  std::swap(rcs_sub_, next_rcs);
  std::swap(amount_sub_, next_amount);
  weather_state_.configure(std::move(policy));
  evaluateWeatherLocked();
}

void BusinessController::evaluateWeatherLocked() {
  if (!weather_state_.evaluate(weather::Clock::now())) return;
  const auto& selected = weather_state_.selected();
  weather_ = selected.mode;
  const char* source = selected.source == weather::Source::Rcs ? "rcs" :
      selected.source == weather::Source::Sensor ? "rain_sensor" : "none";
  ROS_INFO_STREAM("Weather source=" << source << " level="
      << (selected.level.empty() ? "none" : selected.level) << " mode=" << unsigned(selected.mode));
  input_changed_.store(true);
}

void BusinessController::executionStatus(const warehouse_msgs::LqrExecutionStatusConstPtr& message) {
  if (!message) return;
  if (!message->header.stamp.isZero() && !ros::Time::now().isZero()) {
    const double age = (ros::Time::now() - message->header.stamp).toSec();
    if (age > input_timeout_seconds_ || age < -input_timeout_seconds_) return;
  }
  { std::lock_guard<std::mutex> lock(input_mutex_);
    condition_inputs_.execution(message->phase == warehouse_msgs::LqrExecutionStatus::ALIGN_YAW,
                                ros::WallTime::now().toSec());
    updateRequestedConditionLocked(); }
}
void BusinessController::vehicleStatus(const autoware_msgs::VehicleStatusConstPtr& message) {
  if (!message) return;
  if (!message->header.stamp.isZero() && !ros::Time::now().isZero()) {
    const double age = (ros::Time::now() - message->header.stamp).toSec();
    if (age > input_timeout_seconds_ || age < -input_timeout_seconds_) return;
  }
  { std::lock_guard<std::mutex> lock(input_mutex_);
    condition_inputs_.vehicle(message->Vehicle.vehicle_state, message->Software.nav_curredis,
                              ros::WallTime::now().toSec());
    updateRequestedConditionLocked(); }
}
void BusinessController::conditionTick(const ros::WallTimerEvent&) { updateRequestedCondition(); }
void BusinessController::updateRequestedCondition() {
  std::lock_guard<std::mutex> lock(input_mutex_);
  evaluateWeatherLocked();
  updateRequestedConditionLocked();
}
void BusinessController::updateRequestedConditionLocked() {
  const auto kind = condition_inputs_.evaluate(ros::WallTime::now().toSec(), rotation_enabled_.load(),
                                               pickup_enabled_.load(), pickup_threshold_.load());
  const int previous = requested_condition_.exchange(static_cast<int>(kind));
  if (previous != static_cast<int>(kind)) {
    switch_guard_.begin(ConfigurationSwitchGuard::Clock::now());
    input_changed_.store(true);
  }
  if (kind == operating_condition::Kind::Conflict) switch_guard_.fail();
}

void BusinessController::publishConditionStatus() {
  const auto state = switch_guard_.state(ConfigurationSwitchGuard::Clock::now());
  if (state == ConfigurationSwitchGuard::State::Fault) {
    condition_state_ = requested_condition_.load() == static_cast<int>(operating_condition::Kind::Conflict)
        ? "CONFLICT" : "FAILED";
    condition_reason_ = configuration_fault_reason_.empty() ? "CONDITION_CONFLICT" : configuration_fault_reason_;
  } else if (state == ConfigurationSwitchGuard::State::TimedOut) {
    condition_state_ = "FAILED";
    condition_reason_ = filter_ready_ ? "APPLIED_CONFIG_TIMEOUT" : "FILTER_READY_TIMEOUT";
    publishRouteAttributeStatus(pending_route_header_, pending_route_name_, route_attribute::kPublishFailed, condition_reason_);
  } else if (!has_applied_ && pending_switch_) {
    condition_state_ = "INITIALIZING";
  }
  forklift_perception_in_msgs::OperatingConditionStatus message;
  message.header.stamp = ros::Time::now();
  message.requested_condition = operating_condition::name(static_cast<operating_condition::Kind>(requested_condition_.load()));
  message.applied_condition = has_applied_ ? operating_condition::name(applied_condition_) : "none";
  message.base_profile_id = base_profile_.profile_id;
  message.base_profile_version = base_profile_.version;
  message.target_revision = revision_;
  message.applied_revision = has_applied_ ? applied_snapshots_.filter.config_revision : 0;
  message.state = condition_state_;
  message.weather = weather_;
  for (const auto& sensor : applied_snapshots_.filter.multiline.sensors) {
    if (sensor.sensor_id == "main") message.main_applied_mode = sensor.pipeline.mode;
    if (sensor.sensor_id == "top") message.top_applied_mode = sensor.pipeline.mode;
  }
  message.reason = condition_reason_;
  condition_status_pub_.publish(message);
}

void BusinessController::publishRouteAttributeStatus(const std_msgs::Header& header,
    const std::string& received_name, const std::string& state, const std::string& reason) {
  std_msgs::Header status_header = header;
  if (status_header.stamp.isZero()) status_header.stamp = ros::Time::now();
  route_attribute::State status;
  status.received_name = received_name;
  status.accepted_name = accepted_route_attribute_;
  status.active_profile_id = active_profile_.profile_id;
  status.active_profile_version = active_profile_.version;
  status.state = state;
  status.reason = reason;
  route_attribute_status_pub_.publish(route_attribute::toMessage(status_header, status));
}

void BusinessController::route(const warehouse_msgs::NavigationRouteConstPtr& message) {
  if (!message) return;
  std::lock_guard<std::mutex> lock(mutex_);
  if (message->order_id != stable_task_) {
    stable_task_ = message->order_id;
    stable_key_.clear();
    stable_count_ = 0;
  }
  if (message->edges.empty()) {
    stable_key_.clear();
    stable_count_ = 0;
    has_valid_route_attribute_ = false;
    publishRouteAttributeStatus(message->header, "", route_attribute::kWaitingRoute, "");
    return;
  }
  std::size_t index = 0;
  std::string error;
  if (!route_selection::selectCurrentEdgeIndex(*message, &index, &error)) {
    stable_key_.clear();
    stable_count_ = 0;
    has_valid_route_attribute_ = false;
    last_route_header_ = std_msgs::Header();
    last_received_route_attribute_.clear();
    publishRouteAttributeStatus(message->header, "", route_attribute::kRouteInvalid, error);
    return;
  }
  const auto& edge = message->edges[index];
  const auto& perception = edge.perception;
  has_valid_route_attribute_ = true;
  last_route_header_ = message->header;
  last_received_route_attribute_ = perception.name;
  SnapshotManager::RouteProfile profile;
  if (!manager_.resolveRoute(perception.name, &profile, &error) || isSpecialSuiteId(profile.profile_id)) {
    stable_key_.clear();
    stable_count_ = 0;
    publishRouteAttributeStatus(message->header, perception.name, route_attribute::kUnmapped,
                                error.empty() ? "SPECIAL_SUITE_CANNOT_BE_BASE" : error);
    return;
  }
  const std::string key = routeKey(profile, perception.disabled_sensors);
  std::ostringstream context;
  context << message->order_id << ':' << edge.edge_id << ':'
          << edge.from_node_id << ':' << edge.to_node_id << ':'
          << perception.name << ':' << key;
  if (context.str() == stable_key_)
    stable_count_ = std::min(stable_count_ + 1, manager_.stableSamples());
  else { stable_key_ = context.str(); stable_count_ = 1; }
  if (stable_count_ < manager_.stableSamples()) {
    publishRouteAttributeStatus(message->header, perception.name, route_attribute::kWaitingStable, "");
    return;
  }
  pending_route_header_ = message->header;
  pending_route_name_ = perception.name;
  if (key == base_key_) {
    if (pending_switch_) {
      publishRouteAttributeStatus(message->header, perception.name, route_attribute::kWaitingStable, condition_reason_);
    } else {
      accepted_route_attribute_ = perception.name;
      publishRouteAttributeStatus(message->header, perception.name, route_attribute::kUnchanged, "");
    }
    return;
  }
  if (!beginRouteSwitch(profile, perception.disabled_sensors, &error)) {
    publishRouteAttributeStatus(message->header, perception.name, route_attribute::kPublishFailed, error);
    return;
  }
  publishRouteAttributeStatus(message->header, perception.name,
      pending_switch_ ? route_attribute::kWaitingStable : route_attribute::kUnchanged, condition_reason_);
}

bool BusinessController::loadSpecialProfiles(
    const SnapshotManager& loader,
    std::map<std::string, SnapshotManager::SnapshotSet>* profiles, std::string* error) const {
  std::map<std::string, SnapshotManager::SnapshotSet> candidate;
  for (const auto* id : {"special_rotation", "special_pickup_approach", "special_unloading"}) {
    SnapshotManager::RouteProfile profile;
    profile.profile_id = id;
    profile.version = 2;
    SnapshotManager::SnapshotSet snapshots;
    if (!loader.build(profile, {}, 0, &snapshots, error)) return false;
    candidate[id] = std::move(snapshots);
  }
  *profiles = std::move(candidate);
  return true;
}
void BusinessController::updateConditionSettings() {
  rotation_enabled_.store(special_profiles_.at("special_rotation").metadata.condition_enabled);
  const auto& pickup = special_profiles_.at("special_pickup_approach").metadata;
  pickup_enabled_.store(pickup.condition_enabled);
  pickup_threshold_.store(pickup.pickup_distance_threshold_m);
}

void BusinessController::watcherLoop() {
  ConfigFileWatcher watcher(config_root_);
  while (!stopping_.load() && ros::ok()) {
    if (!watcher.ready()) continue;
    SnapshotManager::RouteProfile profile;
    std::vector<std::string> disabled;
    std::string original_key;
    bool follows_default;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      profile = base_profile_;
      disabled = base_disabled_sensors_;
      original_key = base_key_;
      follows_default = pending_route_name_.empty() &&
          routeKey(manager_.defaultProfile(), disabled) == original_key;
    }
    std::string error;
    low_speed_route_bypass::Config speed;
    if (!loadLowSpeedRouteBypass(config_root_, &speed, &error)) {
      ROS_WARN_STREAM("Keeping last valid low-speed route bypass configuration: " << error);
      continue;
    }
    SnapshotManager candidate(config_root_);
    SnapshotManager::SnapshotSet base;
    std::map<std::string, SnapshotManager::SnapshotSet> overlays;
    if (!candidate.load(&error)) {
      ROS_WARN_STREAM("Keeping last valid perception configuration: " << error);
      continue;
    }
    if (follows_default) profile = candidate.defaultProfile();
    if (!candidate.build(profile, disabled, 0, &base, &error) ||
        !loadSpecialProfiles(candidate, &overlays, &error)) {
      ROS_WARN_STREAM("Keeping last valid perception configuration: " << error);
      continue;
    }
    auto policy = weather_state_.policy();
    try {
      const auto path = config_root_ + "/weather.yaml";
      if (boost::filesystem::exists(path)) policy = weather::load(path);
      else ROS_WARN_THROTTLE(5, "Missing weather.yaml, retaining previous weather policy");
      if (!validateCombinations(base, overlays, policy, disabled, &error)) throw std::runtime_error(error);
    } catch (const std::exception& exception) {
      ROS_WARN_STREAM("Keeping last valid configuration: weather.yaml: " << exception.what());
      continue;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (watcher.changed()) continue;
    if (original_key != base_key_) {
      watcher.retry();
      continue;
    }
    try {
      configureWeather(std::move(policy));
    } catch (const std::exception& exception) {
      ROS_WARN_STREAM("Keeping previous weather subscriptions: " << exception.what());
      continue;
    }
    manager_ = std::move(candidate);
    switch_guard_.setTimeout(manager_.switchTimeoutSeconds());
    applyLowSpeedRouteBypass(speed);
    base_snapshots_ = std::move(base);
    base_profile_ = profile;
    base_key_ = routeKey(profile, disabled);
    special_profiles_.swap(overlays);
    updateConditionSettings();
    updateRequestedCondition();
    composition_dirty_ = true;
  }
}

}
