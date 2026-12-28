#pragma once

#include <string>

namespace forklift_perception_console {

inline bool isKnownSafetyLevel(const std::string& level) {
  return level == "DISABLED" || level == "CLEAR" ||
      level == "DECELERATE" || level == "STOP" || level == "UNKNOWN";
}

inline bool isKnownHealth(const std::string& health) {
  return health == "HEALTH_OK" || health == "HEALTH_DEGRADED" ||
      health == "HEALTH_FAULT" || health == "HEALTH_UNKNOWN";
}

inline bool isKnownRequestedAction(const std::string& action) {
  return action == "ACTION_NONE" || action == "ACTION_DECELERATE" ||
      action == "ACTION_STOP";
}

inline bool isHealthyProtectionInput(const std::string& level,
                                     const std::string& health,
                                     const std::string& requested_action,
                                     bool config_consistent) {
  return config_consistent && isKnownSafetyLevel(level) &&
      isKnownHealth(health) && isKnownRequestedAction(requested_action) &&
      (health == "HEALTH_OK" || health == "HEALTH_DEGRADED");
}

inline bool isActiveRegionLevel(const std::string& level) {
  return level == "STOP" || level == "DECELERATE";
}

inline bool isAbnormalRegionLevel(const std::string& level) {
  return level == "UNKNOWN" || !isKnownSafetyLevel(level);
}

}  // namespace forklift_perception_console
