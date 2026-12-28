/**
 * @file subscriber.h
 * @brief 无 ROS 构建下的 ros::Subscriber（仅车体位姿）
 *
 * 工具只订阅 `/current_pose`。这里把「订阅」实现为在进程内登记一个回调，
 * 由 `ant_ui::compat::publishPose()` 驱动（见 ros/pose_sink.h）。
 * 其它消息类型不提供 —— 一旦出现新的订阅点，编译期就会失败。
 */
#ifndef ANT_UI_COMPAT_ROS_SUBSCRIBER_H
#define ANT_UI_COMPAT_ROS_SUBSCRIBER_H

#include <cstdio>
#include <functional>
#include <memory>
#include <string>

#include <geometry_msgs/PoseStamped.h>
#include <ros/pose_sink.h>

namespace ros
{

/** @brief `ros::TransportHints` 的最小替身（单进程无需传输参数）。 */
class TransportHints
{
public:
  TransportHints tcpNoDelay(bool = true) const { return *this; }
};

class Subscriber
{
public:
  Subscriber() = default;

  explicit operator bool() const { return alive_ != nullptr; }

  /** @brief 停止接收：令牌立即失效，sink 会跳过并清理该订阅。 */
  void shutdown() { alive_.reset(); }

  bool valid() const { return alive_ != nullptr; }

private:
  friend class NodeHandle;
  /** 用 shared_ptr 的失效来表达“订阅者已销毁”，sink 侧用 weak_ptr 检测。 */
  std::shared_ptr<void> alive_;

public:
  /** @brief 由 NodeHandle::subscribe 创建。 */
  static Subscriber create(std::shared_ptr<void> alive)
  {
    Subscriber subscriber;
    subscriber.alive_ = std::move(alive);
    return subscriber;
  }
};

}  // namespace ros

#endif  // ANT_UI_COMPAT_ROS_SUBSCRIBER_H
