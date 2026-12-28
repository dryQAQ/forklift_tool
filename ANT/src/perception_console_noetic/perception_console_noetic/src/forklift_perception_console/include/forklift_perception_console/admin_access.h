#pragma once

#include <QString>

namespace forklift_perception_console {

// Keep the UI access decision small and deterministic so it can be tested without ROS.
inline bool adminPasswordMatches(const QString& configuredPassword,
                                 const QString& enteredPassword) {
  return !configuredPassword.isEmpty() && configuredPassword == enteredPassword;
}

}  // namespace forklift_perception_console
