/**
 * @file Quaternion.h
 * @brief geometry_msgs/Quaternion 的兼容定义（无 ROS 构建用）
 */
#ifndef ANT_UI_COMPAT_GEOMETRY_MSGS_QUATERNION_H
#define ANT_UI_COMPAT_GEOMETRY_MSGS_QUATERNION_H

namespace geometry_msgs
{

struct Quaternion
{
  double x{0.0};
  double y{0.0};
  double z{0.0};
  double w{1.0};
};

}  // namespace geometry_msgs

#endif  // ANT_UI_COMPAT_GEOMETRY_MSGS_QUATERNION_H
