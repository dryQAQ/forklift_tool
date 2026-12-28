/**
 * @file Point32.h
 * @brief geometry_msgs/Point32 的兼容定义（无 ROS 构建用）
 */
#ifndef ANT_UI_COMPAT_GEOMETRY_MSGS_POINT32_H
#define ANT_UI_COMPAT_GEOMETRY_MSGS_POINT32_H

namespace geometry_msgs
{

struct Point32
{
  float x{0.0f};
  float y{0.0f};
  float z{0.0f};
};

}  // namespace geometry_msgs

#endif  // ANT_UI_COMPAT_GEOMETRY_MSGS_POINT32_H
