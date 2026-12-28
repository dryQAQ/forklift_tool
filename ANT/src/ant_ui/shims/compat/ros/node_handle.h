/**
 * @file node_handle.h
 * @brief 无 ROS 构建下的 ros::NodeHandle
 *
 * 只提供工具实际用到的最小面：
 *   - advertise<T>(topic, queue, latch)
 *   - param(name, out, default)
 *   - hasParam(name) / getParam(name, out) / getParam(name, out, default)
 *   - resolveName(name)
 *
 * 参数来自进程内 paramStore（启动时由 QSettings / 配置文件装载），
 * 不再有 ROS master、不再有网络。
 */
#ifndef ANT_UI_COMPAT_ROS_NODE_HANDLE_H
#define ANT_UI_COMPAT_ROS_NODE_HANDLE_H

#include <cstdlib>
#include <memory>
#include <sstream>
#include <string>
#include <type_traits>

#include <ros/marker_array_sink.h>
#include <ros/pose_sink.h>
#include <ros/publisher.h>
#include <ros/subscriber.h>

namespace ros
{

class NodeHandle
{
public:
  NodeHandle() = default;
  explicit NodeHandle(const std::string& ns) : ns_(ns) {}

  template <typename Message>
  Publisher advertise(const std::string& topic, std::size_t queueSize, bool latch = false)
  {
    return Publisher(resolveName(topic), queueSize, latch);
  }

  std::string resolveName(const std::string& name) const
  {
    if (name.empty() || name.front() == '/')
    {
      return name;
    }
    return ns_.empty() ? name : ns_ + "/" + name;
  }

  bool hasParam(const std::string& name) const
  {
    const auto& store = ::ant_ui::compat::paramStore();
    return store.find(resolveName(name)) != store.end();
  }

  bool getParam(const std::string& name, std::string& out) const
  {
    return lookup(resolveName(name), &out);
  }

  bool getParam(const std::string& name, int& out) const
  {
    std::string text;
    if (!lookup(resolveName(name), &text))
    {
      return false;
    }
    char* end = nullptr;
    const long value = std::strtol(text.c_str(), &end, 10);
    if (end == text.c_str())
    {
      return false;
    }
    out = static_cast<int>(value);
    return true;
  }

  bool getParam(const std::string& name, double& out) const
  {
    std::string text;
    if (!lookup(resolveName(name), &text))
    {
      return false;
    }
    char* end = nullptr;
    const double value = std::strtod(text.c_str(), &end);
    if (end == text.c_str())
    {
      return false;
    }
    out = value;
    return true;
  }

  bool getParam(const std::string& name, bool& out) const
  {
    std::string text;
    if (!lookup(resolveName(name), &text))
    {
      return false;
    }
    out = (text == "1" || text == "true" || text == "True" || text == "TRUE");
    return true;
  }

  /** @brief 与 ROS 语义一致：缺参数时保留 inout 的当前值。 */
  template <typename T>
  bool param(const std::string& name, T& inout, const T& /*defaultValue*/) const
  {
    return getParam(name, inout);
  }

  /**
   * @brief 订阅车体位姿（工具唯一用到的订阅点）。
   *
   * 与 ROS 语义对齐：`callback` 是成员函数指针，`object` 是实例。
   * 数据来源是进程内 sink，由协议 v1 的 `/current_pose` 帧驱动。
   */
  template <typename Message, typename Object, typename Method>
  Subscriber subscribe(const std::string& topic, std::size_t /*queueSize*/, Method callback,
                       Object* object, const TransportHints& = TransportHints())
  {
    static_assert(std::is_same<Message, geometry_msgs::PoseStamped>::value,
                  "compat 的 ros::Subscriber 只支持 geometry_msgs::PoseStamped");
    const std::string resolved = resolveName(topic);
    std::shared_ptr<void> alive = std::make_shared<char>(0);
    ::ant_ui::compat::addPoseSubscription(
        resolved, alive, [object, callback](const geometry_msgs::PoseStamped& message) {
          (object->*callback)(geometry_msgs::PoseStamped::ConstPtr(
              new geometry_msgs::PoseStamped(message)));
        });
    return Subscriber::create(std::move(alive));
  }

  const std::string& getNamespace() const { return ns_; }

private:
  static bool lookup(const std::string& key, std::string* out)
  {
    const auto& store = ::ant_ui::compat::paramStore();
    const auto it = store.find(key);
    if (it == store.end())
    {
      return false;
    }
    *out = it->second;
    return true;
  }

  std::string ns_;
};

}  // namespace ros

#endif  // ANT_UI_COMPAT_ROS_NODE_HANDLE_H
