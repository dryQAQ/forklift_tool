/**
 * @file PoseStamped.h
 * @brief geometry_msgs/PoseStamped 的兼容定义（无 ROS 构建用）
 *
 * 工具编辑器订阅 `/current_pose` 只用两个字段：`pose.position/orientation`。
 * 单进程形态下这份数据由协议 v1 收帧后推给进程内 sink（见 ros/pose_sink.h），
 * 因此这里只提供 POD 定义与 `ConstPtr`（工具回调的形参类型）。
 */
#ifndef ANT_UI_COMPAT_GEOMETRY_MSGS_POSE_STAMPED_H
#define ANT_UI_COMPAT_GEOMETRY_MSGS_POSE_STAMPED_H

#include <memory>

#include "geometry_msgs/Pose.h"
#include "std_msgs/Header.h"

namespace geometry_msgs
{

struct PoseStamped
{
  std_msgs::Header header;
  Pose pose;

  using ConstPtr = std::shared_ptr<const PoseStamped>;
  using Ptr = std::shared_ptr<PoseStamped>;
};

}  // namespace geometry_msgs

#endif  // ANT_UI_COMPAT_GEOMETRY_MSGS_POSE_STAMPED_H
