/**
 * @file pose_sink.h
 * @brief 无 ROS 构建下的「车体位姿」通道
 *
 * 工具编辑器通过 `ros::Subscriber` 订阅 `/current_pose`。单进程形态没有 ROS，
 * 位姿由协议 v1（`/current_pose` 帧）推入 → `publishPose()` → 订阅者回调。
 *
 * 订阅的有效性用 shared_ptr 令牌跟踪：`ros::Subscriber` 被销毁（页面析构）后
 * 令牌过期，`publishPose()` 会跳过并清理该订阅，避免回调到已销毁的对象。
 */
#ifndef ANT_UI_COMPAT_ROS_POSE_SINK_H
#define ANT_UI_COMPAT_ROS_POSE_SINK_H

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <geometry_msgs/PoseStamped.h>

namespace ant_ui
{
namespace compat
{

using PoseHandler = std::function<void(const geometry_msgs::PoseStamped&)>;

struct PoseSubscription
{
  std::string topic;
  std::weak_ptr<void> alive;
  PoseHandler handler;
};

/** @brief 订阅登记表。 */
inline std::vector<PoseSubscription>& poseSubscriptions()
{
  static std::vector<PoseSubscription> subscriptions;
  return subscriptions;
}

inline void addPoseSubscription(const std::string& topic, const std::weak_ptr<void>& alive,
                               PoseHandler handler)
{
  poseSubscriptions().push_back(PoseSubscription{topic, alive, std::move(handler)});
}

/** @brief 把一帧车体位姿推给所有仍有效的订阅者，并清理已失效的订阅。 */
inline void publishPose(const std::string& topic, const geometry_msgs::PoseStamped& message)
{
  auto& subscriptions = poseSubscriptions();
  for (auto it = subscriptions.begin(); it != subscriptions.end();)
  {
    if (it->alive.expired())
    {
      it = subscriptions.erase(it);
      continue;
    }
    if (it->handler && (it->topic.empty() || it->topic == topic))
    {
      it->handler(message);
    }
    ++it;
  }
}

inline void clearPoseHandlers()
{
  poseSubscriptions().clear();
}

}  // namespace compat
}  // namespace ant_ui

#endif  // ANT_UI_COMPAT_ROS_POSE_SINK_H
