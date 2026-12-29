/**
 * @file ros_bridge.h
 * @brief 按话题表订阅 ROS 并在主线程编码为 JSON
 *
 * 回调通过独立 CallbackQueue 收集，由 drain()（QTimer 驱动）在主线程执行，
 * 因此下游槽表无需加锁。未知类型使用 ShapeShifter + 定义驱动解码。
 *
 * 订阅可以运行期增删：自动发现（TopicRegistry）与客户端按需订阅都会调用
 * addSubscription()/removeSubscription()，不需要重建整个桥。
 */
#ifndef WINDOWS_BUS_GATEWAY_ROS_BRIDGE_H
#define WINDOWS_BUS_GATEWAY_ROS_BRIDGE_H

#include <QJsonObject>
#include <QString>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <ros/callback_queue.h>
#include <ros/node_handle.h>
#include <ros/publisher.h>
#include <ros/subscriber.h>

#include "windows_bus_gateway/topic_spec.h"

namespace busgw {

class RosBridge {
 public:
  using Sink = std::function<void(std::uint16_t tid, std::string json)>;

  RosBridge();
  ~RosBridge();

  bool start(const std::vector<TopicSpec>& specs, Sink sink, QString* error);
  void stop();
  void drain();

  /**
   * @brief 新增一个订阅（幂等）。
   *
   * 自动发现的话题与客户端点名的话题都走这里；与 start() 不同，它不重建
   * 已有订阅，因此不会打断正在推送的其他话题。
   */
  bool addSubscription(const TopicSpec& spec, QString* error = nullptr);

  /** @brief 取消一个订阅（幂等）；不存在的名字直接返回。 */
  void removeSubscription(const std::string& topic);

  bool hasSubscription(const std::string& topic) const;

  /**
   * @brief 下行发布：向已声明的 String 话题发一条文本。
   *
   * 未声明或类型不是 std_msgs/String 时返回 false。
   */
  bool publishString(const std::string& topic, const std::string& text);

  /**
   * @brief 下行发布：向已声明的 TwistStamped 话题发一条速度指令。
   *
   * content 为与 geometry_msgs/TwistStamped 同形的 JSON（header + twist）；
   * 六个分量必须为有限数值，header.stamp 由本函数填当前时间。
   * 未声明或类型不是 TwistStamped 时返回 false。
   */
  bool publishTwistStamped(const std::string& topic, const QJsonObject& content,
                           QString* error);

  /**
   * @brief 下行发布 warehouse_msgs/KeyboardControl（content.msg 结构）。
   *
   * 含 header、twist、mode、lift、tilt、lift_speed_percent、tilt_speed_percent；
   * header.stamp/seq 由本函数填。linear.x 为 km/h，angular.z 为转向角 rad。
   */
  bool publishKeyboard(const std::string& topic, const QJsonObject& content,
                          QString* error);

  /**
   * @brief 声明一条可下行发布的话题（幂等，按 PublishSpec.type 分派）。
   *
   * 支持 String、TwistStamped、KeyboardControl。
   */
  bool declarePublish(const PublishSpec& spec);

  std::uint64_t messageCount() const { return messageCount_; }
  std::uint64_t decodeErrorCount() const { return decodeErrorCount_; }

 private:
  struct GenericState;
  struct Subscription {
    ros::Subscriber subscriber;
    std::shared_ptr<GenericState> generic;
  };
  struct PublisherEntry {
    ros::Publisher stringPublisher;
    ros::Publisher twistStampedPublisher;
    ros::Publisher keyboardPublisher;
    std::string type;
    std::string frameId;
    std::uint32_t sequence{0};
  };

  bool subscribeTyped(const TopicSpec& spec, QString* error);
  bool subscribeGeneric(const TopicSpec& spec, QString* error);
  void publishTyped(std::uint16_t tid, const TopicSpec& spec,
                    const std::string& type, const QJsonObject& object);

  ros::CallbackQueue queue_;
  std::unique_ptr<ros::NodeHandle> node_;
  std::map<std::string, Subscription> subscriptions_;
  std::map<std::string, PublisherEntry> publishers_;
  Sink sink_;
  std::uint64_t messageCount_{0};
  std::uint64_t decodeErrorCount_{0};
  bool started_{false};
};

}  // namespace busgw

#endif  // WINDOWS_BUS_GATEWAY_ROS_BRIDGE_H
