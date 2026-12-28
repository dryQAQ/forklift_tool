/**
 * @file ros.h
 * @brief 无 ROS 构建下的最小 ros/ros.h 替代（仅日志 + 时间）
 *
 * 提供的内容严格限定在三件事：
 *   1. `ros/Time`、`ros/Duration`（见 ros/time.h）
 *   2. `ROS_*` 日志宏 → 标准错误流（见 ros/log.h）
 *   3. `ros::NodeHandle` / `ros::Publisher` / `ros::Subscriber`（见 node_handle.h）
 *
 * 后者的能力**只接到两个进程内 sink**：
 *   - `advertise<MarkerArray>().publish()` → MarkerSink（marker_array_sink.h）
 *   - `subscribe<PoseStamped>("/current_pose")` → 协议位姿通道（pose_sink.h）
 * 其余 ROS 运行时（master、TF、service）仍然不提供。
 */
#ifndef ANT_UI_COMPAT_ROS_ROS_H
#define ANT_UI_COMPAT_ROS_ROS_H

#include "ros/log.h"
#include "ros/node_handle.h"
#include "ros/subscriber.h"
#include "ros/time.h"

namespace ros
{

/**
 * @brief 单进程形态下“ROS 已初始化”恒为真。
 *
 * 参数与包路径由 compat 的进程内存储提供（见 ros/marker_array_sink.h），
 * 因此工具的 `if (!ros::isInitialized()) return {}` 这类守卫不应把功能关掉。
 */
inline bool isInitialized() { return true; }
inline bool ok() { return true; }
inline void spinOnce() {}
inline void shutdown() {}
inline void init(int&, char**, const std::string& = std::string(), std::uint32_t = 0) {}

/** @brief 工具用到的 WallDuration（节流参数占位）。 */
struct WallDuration
{
  double seconds{0.0};
  explicit WallDuration(double value = 0.0) : seconds(value) {}
};

}  // namespace ros

#endif  // ANT_UI_COMPAT_ROS_ROS_H
