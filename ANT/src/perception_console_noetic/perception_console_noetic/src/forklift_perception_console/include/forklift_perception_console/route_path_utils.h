#pragma once

#include <geometry_msgs/Point.h>
#include <nav_msgs/Path.h>

#include <cmath>
#include <string>
#include <vector>

namespace forklift_perception_console {

inline bool finiteRoutePathPoint(const geometry_msgs::Point& point) {
  return std::isfinite(point.x) && std::isfinite(point.y) &&
      std::isfinite(point.z);
}

inline bool extractRoutePathPoints(const nav_msgs::Path& path,
                                   std::vector<geometry_msgs::Point>* output,
                                   std::string* error) {
  if (!output || !error) return false;
  output->clear();
  if (path.poses.empty()) {
    *error = "ROUTE_UNAVAILABLE";
    return false;
  }
  for (const auto& pose : path.poses) {
    const geometry_msgs::Point& point = pose.pose.position;
    if (!finiteRoutePathPoint(point)) {
      *error = "ROUTE_GEOMETRY_INVALID";
      output->clear();
      return false;
    }
    if (!output->empty() &&
        std::hypot(point.x - output->back().x,
                   point.y - output->back().y) < 1.0e-4) {
      continue;
    }
    output->push_back(point);
  }
  if (output->size() < 2U) {
    *error = "ROUTE_GEOMETRY_INVALID";
    output->clear();
    return false;
  }
  error->clear();
  return true;
}

}  // namespace forklift_perception_console
