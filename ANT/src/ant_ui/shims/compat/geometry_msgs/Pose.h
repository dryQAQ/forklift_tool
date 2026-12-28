/**
 * @file Pose.h
 * @brief geometry_msgs/Pose 的兼容定义（无 ROS 构建用）
 *
 * 工具的 core/json/manager 层只把 geometry_msgs::Pose 当作 POD 数据成员使用，
 * 不涉及任何 ros:: 运行时调用（实测零调用）。因此在一个不含 ROS 的构建
 * （例如 Windows 版 ant_ui）里，只需提供同名的结构体即可原样编译工具的
 * 地图业务逻辑，无需修改工具源码。
 *
 * 字段与 ROS 官方定义保持一致，便于与车体侧序列化对齐。
 */
#ifndef ANT_UI_COMPAT_GEOMETRY_MSGS_POSE_H
#define ANT_UI_COMPAT_GEOMETRY_MSGS_POSE_H

#include "geometry_msgs/Point.h"
#include "geometry_msgs/Quaternion.h"

namespace geometry_msgs
{

struct Pose
{
  Point position;
  Quaternion orientation;
};

}  // namespace geometry_msgs

#endif  // ANT_UI_COMPAT_GEOMETRY_MSGS_POSE_H
