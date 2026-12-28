#include "forklift_nav_deploy/ui/signal_config_validation.h"

#include <QRegularExpression>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <string>

namespace forklift_nav {
namespace {

void require(bool condition, const std::string& message) {
  if (!condition) throw std::runtime_error(message);
}

std::set<std::string> keys(const YAML::Node& node, const std::string& path) {
  require(node.IsMap(), path + " must be a map");
  std::set<std::string> result;
  for (const auto& entry : node) {
    const auto key = entry.first.as<std::string>();
    require(result.insert(key).second, path + ": duplicate field " + key);
  }
  return result;
}

void fields(const YAML::Node& node, const std::string& path,
            const std::set<std::string>& required,
            const std::set<std::string>& optional = {}) {
  const auto found = keys(node, path);
  for (const auto& key : found)
    require(required.count(key) || optional.count(key), path + ": unknown field " + key);
  for (const auto& key : required)
    require(found.count(key), path + ": missing field " + key);
}

long long integer(const YAML::Node& node, const std::string& path,
                  long long minimum, long long maximum) {
  const auto value = node.as<long long>();
  require(value >= minimum && value <= maximum, path + ": integer outside allowed range");
  return value;
}

long long milliseconds(const YAML::Node& node, const std::string& path, bool positive = false) {
  return integer(node, path, positive ? 1 : 0, std::numeric_limits<uint32_t>::max());
}

double number(const YAML::Node& node, const std::string& path) {
  const double value = node.as<double>();
  require(std::isfinite(value) && value >= 0, path + ": expected a finite nonnegative number");
  return value;
}

void description(const YAML::Node& node, const std::string& path) {
  require(node.IsScalar(), path + ": description must be a string scalar");
  const auto text = node.Scalar();
  require(node.Tag() != "?" || (text != "~" && text != "null" && text != "Null" && text != "NULL"),
          path + ": description must not be null");
  require(!QString::fromStdString(node.as<std::string>()).trimmed().isEmpty(),
          path + ": description must not be empty");
}

void codeFormat(const std::string& code, const std::string& path) {
  static const QRegularExpression pattern(QStringLiteral(
      "^(?:C(?:1[1-9]|2[1-79])|R[1-3][129]|D[1-3][1-49])[0-2][01][0-9]{3}$"));
  require(pattern.match(QString::fromStdString(code)).hasMatch(), path + ": invalid status code " + code);
}

std::set<int> dictionary(const YAML::Node& node, const std::string& path, int maximum, int minimum = 0) {
  keys(node, path);
  std::set<int> result;
  for (const auto& entry : node) {
    const int id = integer(entry.first, path, minimum, maximum);
    require(result.insert(id).second, path + ": duplicate numeric id");
    description(entry.second, path + "." + std::to_string(id));
  }
  return result;
}

struct LightRange {
  const char* model;
  int minimum;
  int maximum;
};

LightRange lightRange(const YAML::Node& light) {
  const std::string model = light["model"].as<std::string>();
  require(model == "light_strip" || model == "ruibote",
          "hardware.light.model must be light_strip or ruibote");
  return model == "ruibote" ? LightRange{"ruibote", 1, 6} : LightRange{"light_strip", 0, 16};
}

std::set<std::string> checkOutputs(const YAML::Node& root) {
  fields(root, "signal", {"schema_version", "transport", "idle", "audio", "light_modes",
                          "horn_sounds", "hardware", "outputs"});
  integer(root["schema_version"], "signal.schema_version", 1, 1);
  const auto transport = root["transport"];
  fields(transport, "transport", {"command_repeat_period_ms", "snapshot_stale_timeout_ms"});
  const auto repeat = integer(transport["command_repeat_period_ms"], "command_repeat_period_ms", 100, 1000);
  const auto stale = integer(transport["snapshot_stale_timeout_ms"], "snapshot_stale_timeout_ms", 1000, 60000);
  require(stale > repeat, "snapshot_stale_timeout_ms must exceed command_repeat_period_ms");

  const auto hardware = root["hardware"];
  fields(hardware, "hardware", {"light", "horn"});
  const auto light = hardware["light"];
  fields(light, "hardware.light", {"model"}, {"enabled", "serial_port", "baud_rate", "device_address"});
  const LightRange range = lightRange(light);
  const bool enabled = light["enabled"] ? light["enabled"].as<bool>() : false;
  require(!(std::string(range.model) == "ruibote" && enabled),
          "hardware.light: ruibote requires enabled=false (ROS topic output only)");
  const std::string port = light["serial_port"] ? light["serial_port"].as<std::string>() : "";
  require(!enabled || !port.empty(), "hardware.light: enabled serial port must not be empty");
  const auto baud = light["baud_rate"] ? integer(light["baud_rate"], "baud_rate", 57600, 115200) : 115200;
  require(baud == 57600 || baud == 115200, "hardware.light.baud_rate must be 57600 or 115200");
  if (light["device_address"]) integer(light["device_address"], "device_address", 0, 255);

  const auto lights = dictionary(root["light_modes"], "light_modes", range.maximum, range.minimum);
  require(lights.size() == static_cast<std::size_t>(range.maximum - range.minimum + 1),
          std::string("light_modes must define every id from ") + std::to_string(range.minimum) +
              " to " + std::to_string(range.maximum));
  const auto sounds = dictionary(root["horn_sounds"], "horn_sounds", 254);
  require(sounds.count(0) && sounds.count(253), "horn_sounds must define 0 and 253");
  fields(root["idle"], "idle", {"light_mode"});
  const int idle = integer(root["idle"]["light_mode"], "idle.light_mode", range.minimum, range.maximum);
  require(lights.count(idle), "idle.light_mode: undefined light_modes id");
  fields(root["audio"], "audio", {"default_horn_sound"});
  const auto defaults = root["audio"]["default_horn_sound"];
  fields(defaults, "audio.default_horn_sound", {"manual", "auto"});
  for (const std::string mode : {"manual", "auto"}) {
    const int id = integer(defaults[mode], "default_horn_sound." + mode, mode == "manual" ? 0 : 1, 254);
    require(id != 253 && sounds.count(id), "default_horn_sound." + mode + ": invalid or undefined sound");
  }

  fields(hardware["horn"], "hardware.horn", {"startup_volume_percent"}, {"enabled"});
  if (hardware["horn"]["enabled"]) hardware["horn"]["enabled"].as<bool>();
  integer(hardware["horn"]["startup_volume_percent"], "startup_volume_percent", 0, 100);

  const auto codes = keys(root["outputs"], "outputs");
  require(!codes.empty(), "outputs must not be empty");
  std::set<long long> ranks;
  for (const auto& entry : root["outputs"]) {
    const auto code = entry.first.as<std::string>();
    const auto path = "outputs." + code;
    codeFormat(code, path);
    const auto output = entry.second;
    fields(output, path, {"rank", "light_mode", "horn_sound", "description"}, {"voice_once"});
    const auto rank = integer(output["rank"], path + ".rank", 0, 1000000);
    require(ranks.insert(rank).second, path + ": duplicate rank " + std::to_string(rank));
    integer(output["light_mode"], path + ".light_mode", range.minimum, range.maximum);
    require(lights.count(output["light_mode"].as<int>()), path + ": undefined light_modes id");
    const int sound = integer(output["horn_sound"], path + ".horn_sound", 0, 254);
    require(sounds.count(sound), path + ": undefined horn_sounds id");
    description(output["description"], path);
    if (output["voice_once"]) output["voice_once"].as<bool>();
  }
  return codes;
}

std::set<std::string> checkConstraints(const YAML::Node& root) {
  fields(root, "constraints", {"schema_version", "phase", "global", "topics", "states"});
  integer(root["schema_version"], "constraints.schema_version", 3, 3);
  require(root["phase"].as<std::string>() == "legacy_retained", "phase must be legacy_retained");
  const std::set<std::string> timers{
      "evaluation_period_ms", "active_snapshot_period_ms", "complete_status_stale_timeout_ms",
      "lqr_state_stale_timeout_ms", "execution_status_stale_timeout_ms", "safety_input_stale_timeout_ms",
      "safety_input_startup_grace_ms", "can_info_stale_timeout_ms", "fork_status_stale_timeout_ms"};
  const std::set<std::string> thresholds{
      "stationary_speed_kmh", "moving_speed_kmh", "turn_angle_min_rad", "spot_turn_angle_min_rad",
      "low_soc_percent", "fork_motion_min_delta_mm", "localization_lost_input_value"};
  auto globalKeys = timers;
  globalKeys.insert(thresholds.begin(), thresholds.end());
  const auto global = root["global"];
  // 车体新配置把三维防护反馈字段改名为安全输入字段；旧名给出明确的迁移提示。
  if (global.IsMap()) {
    static const std::map<std::string, std::string> renamed{
        {"protection_feedback_stale_timeout_ms", "safety_input_stale_timeout_ms"},
        {"protection_feedback_startup_grace_ms", "safety_input_startup_grace_ms"}};
    for (const auto& entry : renamed) {
      if (global[entry.first])
        throw std::runtime_error("global." + entry.first + " 已更名为 " + entry.second +
                                 "（请更新车体 legacy_state_constraints.yaml）");
    }
  }
  fields(global, "global", globalKeys);
  for (const auto& key : timers)
    milliseconds(global[key], "global." + key, key != "safety_input_startup_grace_ms");
  for (const auto& key : thresholds)
    if (key != "localization_lost_input_value") number(global[key], "global." + key);
  require(global["moving_speed_kmh"].as<double>() > global["stationary_speed_kmh"].as<double>(),
          "moving_speed_kmh must exceed stationary_speed_kmh");
  require(global["spot_turn_angle_min_rad"].as<double>() >= global["turn_angle_min_rad"].as<double>(),
          "spot_turn_angle_min_rad must be at least turn_angle_min_rad");
  require(global["low_soc_percent"].as<double>() <= 100, "low_soc_percent must be 0..100");
  require(global["fork_motion_min_delta_mm"].as<double>() > 0, "fork_motion_min_delta_mm must be positive");
  global["localization_lost_input_value"].as<bool>();

  require(!keys(root["topics"], "topics").empty(), "topics must not be empty");
  for (const auto& entry : root["topics"]) {
    const auto path = "topics." + entry.first.as<std::string>();
    const auto topic = entry.second;
    fields(topic, path, {"behavior"}, {"non_continuous_hold_ms"});
    const auto behavior = topic["behavior"].as<std::string>();
    require(behavior == "CONTINUOUS" || behavior == "ERROR_ONLY" || behavior == "ERROR_AND_NORMAL",
            path + ": invalid behavior");
    if (behavior == "CONTINUOUS")
      require(!topic["non_continuous_hold_ms"], path + ": CONTINUOUS forbids non_continuous_hold_ms");
    else
      milliseconds(topic["non_continuous_hold_ms"], path + ".non_continuous_hold_ms", true);
  }

  const auto codes = keys(root["states"], "states");
  require(!codes.empty(), "states must not be empty");
  for (const auto& entry : root["states"]) {
    const auto code = entry.first.as<std::string>();
    const auto path = "states." + code;
    codeFormat(code, path);
    const auto state = entry.second;
    fields(state, path, {"required_consecutive_samples", "min_active_ms", "mode_filter"},
           {"sample_window_size", "sample_window_clear_threshold", "enabled"});
    const auto samples = milliseconds(state["required_consecutive_samples"], path + ".required_consecutive_samples", true);
    const auto window = state["sample_window_size"] ? milliseconds(state["sample_window_size"], path + ".sample_window_size") : 0;
    const auto clear = state["sample_window_clear_threshold"] ? milliseconds(state["sample_window_clear_threshold"], path + ".sample_window_clear_threshold") : 0;
    require(window == 0 || window >= samples, path + ": sample window smaller than required samples");
    require(clear == 0 || (window > 0 && clear < samples), path + ": invalid sample_window_clear_threshold");
    const auto hold = milliseconds(state["min_active_ms"], path + ".min_active_ms");
    if (code == "C2500007" || code == "C2500008" || code == "C2500012")
      require(hold > 0, path + ": event min_active_ms must be positive");
    const auto mode = state["mode_filter"].as<std::string>();
    require(mode == "MANUAL_ONLY" || mode == "AUTO_NO_TASK" || mode == "AUTO_WITH_TASK" || mode == "ANY",
            path + ": invalid mode_filter (allowed: MANUAL_ONLY, AUTO_NO_TASK, AUTO_WITH_TASK, ANY)");
    if (state["enabled"]) state["enabled"].as<bool>();
  }
  return codes;
}

}  // namespace

bool validateSignalOutputs(const YAML::Node& signal, QString* error) {
  error->clear();
  try {
    const YAML::Node outputs = signal ? signal["outputs"] : YAML::Node();
    const YAML::Node states = signal ? signal["states"] : YAML::Node();
    if (!outputs && states && states.IsMap())
      throw std::runtime_error("该文件是业务状态约束配置（含 states 段），不是声光输出配置");
    checkOutputs(signal);
    return true;
  } catch (const std::exception& exception) {
    *error = QString::fromUtf8(exception.what());
    return false;
  }
}

bool validateSignalConfiguration(const YAML::Node& signal, const YAML::Node& constraints, QString* error) {
  error->clear();
  try {
    const auto outputs = checkOutputs(signal);
    const auto states = checkConstraints(constraints);
    require(outputs == states, "outputs and states must define the same status codes");
    if (signal["transport"]["snapshot_stale_timeout_ms"].as<long long>() <=
        constraints["global"]["active_snapshot_period_ms"].as<long long>()) {
      *error = QStringLiteral("声光快照超时必须大于业务快照发布周期");
      return false;
    }
    return true;
  } catch (const std::exception& exception) {
    *error = QString::fromUtf8(exception.what());
    return false;
  }
}

}  // namespace forklift_nav
