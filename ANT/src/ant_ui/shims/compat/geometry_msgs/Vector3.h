/**
 * @file Vector3.h
 * @brief geometry_msgs/Vector3 的兼容定义（无 ROS 构建用）
 */
#ifndef ANT_UI_COMPAT_GEOMETRY_MSGS_VECTOR3_H
#define ANT_UI_COMPAT_GEOMETRY_MSGS_VECTOR3_H

namespace geometry_msgs
{

struct Vector3
{
  double x{0.0};
  double y{0.0};
  double z{0.0};
};

}  // namespace geometry_msgs

#endif  // ANT_UI_COMPAT_GEOMETRY_MSGS_VECTOR3_H
