/**
 * @file publisher.h
 * @brief 无 ROS 构建下的 ros::Publisher（进程内 Marker 转发）
 *
 * 只实现工具实际用到的能力：
 *   - advertise<T>(topic, queue, latch) → Publisher
 *   - publish(const T&)
 *   - operator bool（判断是否已 advertise）
 *   - getNumSubscribers() / shutdown()
 *
 * 对 `visualization_msgs::MarkerArray` 直接转给进程内 sink；
 * 其它类型只记一条警告（工具里没有这种用法，出现即说明设计变了）。
 */
#ifndef ANT_UI_COMPAT_ROS_PUBLISHER_H
#define ANT_UI_COMPAT_ROS_PUBLISHER_H

#include <cstdio>
#include <string>

#include <ros/marker_array_sink.h>
// 工具里有文件只 include publisher.h 就用 ROS_INFO/WARN 宏（例如 rviz_marker_publisher），
// 因此这里带上日志头（只依赖标准库，不会再形成包含环）。
#include <ros/log.h>
#include <visualization_msgs/MarkerArray.h>

namespace ros
{

class Publisher
{
public:
  Publisher() = default;
  Publisher(std::string topic, std::size_t queueSize, bool latch)
    : topic_(std::move(topic)), queueSize_(queueSize), latch_(latch), valid_(true)
  {
  }

  explicit operator bool() const { return valid_; }

  const std::string& getTopic() const { return topic_; }
  std::size_t getNumSubscribers() const { return valid_ ? 1u : 0u; }

  void publish(const visualization_msgs::MarkerArray& markers) const
  {
    if (!valid_)
    {
      return;
    }
    auto& handler = ::ant_ui::compat::markerArrayHandler();
    if (handler)
    {
      handler(topic_, markers);
    }
  }

  /**
   * @brief 其它消息类型的兜底：不丢弃也不崩，只提示一次。
   *
   * 保留模板是为了让 `advertise<T>` 对任意 T 都能编译通过；
   * 工具当前只发布 MarkerArray。
   */
  template <typename Message>
  void publish(const Message&) const
  {
    std::fprintf(stderr, "[compat] ros::Publisher::publish<%s> on '%s' 被忽略（单进程模式只转发 MarkerArray）\n",
                 "Message", topic_.c_str());
  }

  void shutdown() { valid_ = false; }

private:
  std::string topic_;
  std::size_t queueSize_{10};
  bool latch_{false};
  bool valid_{false};
};

}  // namespace ros

#endif  // ANT_UI_COMPAT_ROS_PUBLISHER_H
