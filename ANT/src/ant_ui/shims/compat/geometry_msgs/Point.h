/**
 * @file Point.h
 * @brief geometry_msgs/Point 的兼容定义（无 ROS 构建用）
 *
 * 仅提供与 ROS 官方 IDL 一致的字段布局，不含任何 ros:: 运行时。
 * 目的是让工具的地图业务层与 2D UI 在无 ROS 的构建中原样编译。
 */
#ifndef ANT_UI_COMPAT_GEOMETRY_MSGS_POINT_H
#define ANT_UI_COMPAT_GEOMETRY_MSGS_POINT_H

namespace geometry_msgs
{

struct Point
{
  double x{0.0};
  double y{0.0};
  double z{0.0};
};

}  // namespace geometry_msgs

#endif  // ANT_UI_COMPAT_GEOMETRY_MSGS_POINT_H
