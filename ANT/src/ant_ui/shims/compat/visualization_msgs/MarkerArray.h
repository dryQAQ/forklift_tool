/**
 * @file MarkerArray.h
 * @brief visualization_msgs/MarkerArray 的兼容定义（无 ROS 构建用）
 */
#ifndef ANT_UI_COMPAT_VISUALIZATION_MSGS_MARKER_ARRAY_H
#define ANT_UI_COMPAT_VISUALIZATION_MSGS_MARKER_ARRAY_H

#include <vector>

#include "visualization_msgs/Marker.h"

namespace visualization_msgs
{

struct MarkerArray
{
  std::vector<Marker> markers;
};

}  // namespace visualization_msgs

#endif  // ANT_UI_COMPAT_VISUALIZATION_MSGS_MARKER_ARRAY_H
