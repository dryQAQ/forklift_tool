#include "forklift_nav_deploy/ui/yaml_value_utils.h"

#include <QStringList>
#include <cmath>
#include <map>
#include <set>

namespace forklift_nav {
namespace {

enum class ScalarKind { Text, Integer, Boolean, Number };

ScalarKind scalarKind(YamlConfigKind kind, const QStringList& path) {
  if (path.isEmpty() || kind == YamlConfigKind::Raw) return ScalarKind::Text;
  const QString field = path.last();
  if (path.size() == 1 && field == "schema_version") return ScalarKind::Integer;
  if (kind == YamlConfigKind::SignalOutputs) {
    if (path.size() == 2 && path.first() == "transport") return ScalarKind::Integer;
    if (path == QStringList{"idle", "light_mode"}) return ScalarKind::Integer;
    if (path.size() == 3 && path.first() == "audio" && path[1] == "default_horn_sound")
      return ScalarKind::Integer;
    if (path.size() == 3 && path.first() == "hardware") {
      if (field == "enabled") return ScalarKind::Boolean;
      if (field == "startup_volume_percent" || field == "baud_rate" || field == "device_address")
        return ScalarKind::Integer;
    }
    if (path.size() == 3 && path.first() == "outputs") {
      if (field == "voice_once") return ScalarKind::Boolean;
      if (field == "rank" || field == "light_mode" || field == "horn_sound") return ScalarKind::Integer;
    }
  } else if (kind == YamlConfigKind::StateConstraints) {
    if (path.size() == 2 && path.first() == "global") {
      if (field == "localization_lost_input_value") return ScalarKind::Boolean;
      if (field.endsWith("_ms")) return ScalarKind::Integer;
      static const std::set<QString> numbers{"stationary_speed_kmh", "moving_speed_kmh", "turn_angle_min_rad",
          "spot_turn_angle_min_rad", "low_soc_percent", "fork_motion_min_delta_mm"};
      if (numbers.count(field)) return ScalarKind::Number;
    }
    if (path.size() == 3 && path.first() == "states") {
      if (field == "enabled") return ScalarKind::Boolean;
      if (field != "mode_filter") return ScalarKind::Integer;
    }
    if (path.size() == 3 && path.first() == "topics" && field == "non_continuous_hold_ms")
      return ScalarKind::Integer;
  }
  return ScalarKind::Text;
}

bool equalScalar(const YAML::Node& left, const YAML::Node& right, YamlConfigKind kind,
                 const QStringList& path) {
  if (left.Scalar() == right.Scalar()) return true;
  switch (scalarKind(kind, path)) {
    case ScalarKind::Integer: return left.as<long long>() == right.as<long long>();
    case ScalarKind::Boolean: return left.as<bool>() == right.as<bool>();
    case ScalarKind::Number: {
      const double a = left.as<double>(), b = right.as<double>();
      return std::isfinite(a) && std::isfinite(b) && a == b;
    }
    case ScalarKind::Text: return false;
  }
  return false;
}

bool equal(const YAML::Node& left, const YAML::Node& right, YamlConfigKind kind,
           const QStringList& path) {
  if (left.Type() != right.Type()) return false;
  if (left.IsScalar()) return equalScalar(left, right, kind, path);
  if (left.IsSequence()) {
    if (left.size() != right.size()) return false;
    for (std::size_t i = 0; i < left.size(); ++i)
      if (!equal(left[i], right[i], kind, path)) return false;
  } else if (left.IsMap()) {
    if (left.size() != right.size()) return false;
    std::map<std::string, YAML::Node> values;
    for (const auto& pair : right) {
      if (!pair.first.IsScalar() || !values.emplace(pair.first.Scalar(), pair.second).second) return false;
    }
    for (const auto& pair : left) {
      if (!pair.first.IsScalar()) return false;
      const auto found = values.find(pair.first.Scalar());
      if (found == values.end() || !equal(pair.second, found->second, kind,
          path + QStringList{QString::fromStdString(pair.first.Scalar())})) return false;
    }
  }
  return true;
}

YAML::Node preserve(const YAML::Node& original, const YAML::Node& edited,
                    YamlConfigKind kind, const QStringList& path) {
  if (original.IsScalar() && edited.IsScalar() && equalScalar(original, edited, kind, path))
    return YAML::Clone(original);
  YAML::Node result = YAML::Clone(edited);
  if (original.IsMap() && edited.IsMap()) {
    std::map<std::string, YAML::Node> originals;
    for (const auto& pair : original) if (pair.first.IsScalar()) originals.emplace(pair.first.Scalar(), pair.second);
    for (const auto& pair : edited) {
      if (!pair.first.IsScalar()) continue;
      const auto found = originals.find(pair.first.Scalar());
      if (found != originals.end()) result[pair.first.Scalar()] = preserve(found->second, pair.second, kind,
          path + QStringList{QString::fromStdString(pair.first.Scalar())});
    }
  } else if (original.IsSequence() && edited.IsSequence() && original.size() == edited.size()) {
    for (std::size_t i = 0; i < edited.size(); ++i) result[i] = preserve(original[i], edited[i], kind, path);
  }
  return result;
}

}  // namespace

bool yamlValuesEqual(const YAML::Node& left, const YAML::Node& right, YamlConfigKind kind) noexcept {
  try {
    return equal(left, right, kind, {});
  } catch (const std::exception&) {
    return false;
  }
}

YAML::Node preserveUnchangedYamlScalars(const YAML::Node& original, const YAML::Node& edited,
                                       YamlConfigKind kind) {
  return preserve(original, edited, kind, {});
}

}  // namespace forklift_nav
