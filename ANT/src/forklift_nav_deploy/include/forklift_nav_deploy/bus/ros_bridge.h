/**
 * @file ros_bridge.h
 * @brief 按话题表订阅 ROS 并在主线程编码为 JSON
 *
 * 回调通过独立 CallbackQueue 收集，由 drain()（QTimer 驱动）在主线程执行，
 * 因此下游槽表无需加锁。未知类型使用 ShapeShifter + 定义驱动解码。
 */
#ifndef FORKLIFT_NAV_DEPLOY_BUS_ROS_BRIDGE_H
#define FORKLIFT_NAV_DEPLOY_BUS_ROS_BRIDGE_H

#include <QJsonObject>
#include <QString>

#include <cstdint>
#include <map>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <ros/callback_queue.h>
#include <ros/node_handle.h>
#include <ros/publisher.h>
#include <ros/subscriber.h>

#include "forklift_nav_deploy/bus/topic_spec.h"

namespace forklift_nav {
namespace bus {

class RosBridge {
 public:
  using Sink = std::function<void(std::uint16_t tid, std::string json)>;

  RosBridge();
  ~RosBridge();

  bool start(const std::vector<TopicSpec>& specs, Sink sink, QString* error);
  void stop();
  void drain();

  /**
   * @brief 下行发布：向指定 String 话题发一条文本。
   *
   * 本期只支持 std_msgs/String（JSON→ROS 的通用反序列化没有现成实现，
   * 与其做半成品不如明确支持范围）。未声明或类型不符返回 false。
   */
  bool publishString(const std::string& topic, const std::string& text);

  /** @brief 声明一个可下行发布的 String 话题（幂等）。 */
  bool declareStringPublisher(const std::string& topic);

  std::uint64_t messageCount() const { return messageCount_; }
  std::uint64_t decodeErrorCount() const { return decodeErrorCount_; }

 private:
  struct GenericState;
  bool subscribeTyped(const TopicSpec& spec);
  bool subscribeGeneric(const TopicSpec& spec, QString* error);
  void publishTyped(std::uint16_t tid, const TopicSpec& spec,
                    const std::string& type, const QJsonObject& object);

  ros::CallbackQueue queue_;
  std::unique_ptr<ros::NodeHandle> node_;
  std::vector<ros::Subscriber> subscribers_;
  std::map<std::string, ros::Publisher> publishers_;
  std::vector<std::shared_ptr<GenericState>> generic_;
  Sink sink_;
  std::uint64_t messageCount_{0};
  std::uint64_t decodeErrorCount_{0};
  bool started_{false};
};

}  // namespace bus
}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_BUS_ROS_BRIDGE_H
