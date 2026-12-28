/**
 * @file Marker.h
 * @brief visualization_msgs/Marker 的兼容定义（无 ROS 构建用）
 *
 * 字段与常量严格对齐 ROS 官方 IDL，供工具原有 Marker 生成代码
 * （json_rviz_marker_builder）原样编译；渲染由 ant_ui 的视图层消费，
 * 不经过任何 ROS 序列化。
 */
#ifndef ANT_UI_COMPAT_VISUALIZATION_MSGS_MARKER_H
#define ANT_UI_COMPAT_VISUALIZATION_MSGS_MARKER_H

#include <cstdint>
#include <string>
#include <vector>

#include "geometry_msgs/Point.h"
#include "geometry_msgs/Pose.h"
#include "geometry_msgs/Vector3.h"
#include "ros/time.h"
#include "std_msgs/ColorRGBA.h"
#include "std_msgs/Header.h"

// Windows 的 <windows.h> 会把 DELETE / ERROR / ADD 等定义为宏
// （DELETE 是访问权限位），与 Marker 的 action 常量同名。
// ros 官方头文件也做同样的 undef，这里保持一致。
#ifdef DELETE
#undef DELETE
#endif
#ifdef ERROR
#undef ERROR
#endif
#ifdef ADD
#undef ADD
#endif

namespace visualization_msgs
{

struct Marker
{
  // 形状类型
  enum : std::int32_t
  {
    ARROW = 0,
    CUBE = 1,
    SPHERE = 2,
    CYLINDER = 3,
    LINE_STRIP = 4,
    LINE_LIST = 5,
    CUBE_LIST = 6,
    SPHERE_LIST = 7,
    POINTS = 8,
    TEXT_VIEW_FACING = 9,
    MESH_RESOURCE = 10,
    TRIANGLE_LIST = 11,
  };

  // 操作
  enum : std::int32_t
  {
    ADD = 0,
    MODIFY = 1,
    DELETE = 2,
    DELETEALL = 3,
  };

  std_msgs::Header header;
  std::string ns;
  std::int32_t id{0};
  std::int32_t type{0};
  std::int32_t action{0};

  geometry_msgs::Pose pose;
  geometry_msgs::Vector3 scale;
  std_msgs::ColorRGBA color;

  ros::Duration lifetime;
  bool frame_locked{false};

  std::vector<geometry_msgs::Point> points;
  std::vector<std_msgs::ColorRGBA> colors;

  std::string text;
  std::string mesh_resource;
  bool mesh_use_embedded_materials{false};
};

}  // namespace visualization_msgs

#endif  // ANT_UI_COMPAT_VISUALIZATION_MSGS_MARKER_H
