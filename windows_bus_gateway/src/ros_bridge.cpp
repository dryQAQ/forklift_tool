#include "windows_bus_gateway/ros_bridge.h"

#include <QJsonObject>

#include <geometry_msgs/PoseStamped.h>
#include <geometry_msgs/TwistStamped.h>
#include <ros/advertise_options.h>
#include <ros/console.h>
#include <ros/serialization.h>
#include <ros/time.h>
#include <std_msgs/String.h>
#include <topic_tools/shape_shifter.h>

#include <mutex>
#include <utility>

#include "windows_bus_gateway/encoder.h"
#include "windows_bus_gateway/generic_decoder.h"
#include "windows_bus_gateway/keyboard_control_command.h"
#include "windows_bus_gateway/keyboard_control_message.h"
#include "windows_bus_gateway/msg_definition.h"
#include "windows_bus_gateway/projection.h"
#include "windows_bus_gateway/twist_command.h"

namespace busgw {

struct RosBridge::GenericState {
  TopicSpec spec;
  std::mutex mutex;
  std::shared_ptr<GenericDecoder> decoder;
  std::string type;
  bool failed{false};
};

RosBridge::RosBridge() = default;

RosBridge::~RosBridge() { stop(); }

bool RosBridge::start(const std::vector<TopicSpec>& specs, Sink sink,
                      QString* error) {
  if (started_) return true;
  if (!ros::isInitialized()) {
    if (error) *error = QStringLiteral("ROS 尚未初始化，无法启动话题桥");
    return false;
  }

  sink_ = std::move(sink);
  node_ = std::make_unique<ros::NodeHandle>();
  node_->setCallbackQueue(&queue_);

  bool allOk = true;
  for (const auto& spec : specs) {
    // 静态点云等到有通道 3 订阅者时才连接 ROS。
    if (!spec.enabled || spec.cloudChannel) continue;
    QString specError;
    if (!addSubscription(spec, &specError)) {
      allOk = false;
      if (error != nullptr && !specError.isEmpty()) *error = specError;
      ROS_WARN_STREAM("bus: 订阅失败，tid=" << spec.tid << " topic=" << spec.name);
    }
  }
  started_ = true;
  return allOk;
}

bool RosBridge::addSubscription(const TopicSpec& spec, QString* error) {
  if (node_ == nullptr) {
    if (error) *error = QStringLiteral("ROS 话题桥尚未启动");
    return false;
  }
  if (spec.name.empty() || spec.name.front() != '/') {
    if (error) {
      *error = QStringLiteral("非法话题名：%1").arg(QString::fromStdString(spec.name));
    }
    return false;
  }
  if (subscriptions_.find(spec.name) != subscriptions_.end()) {
    return true;  // 幂等
  }
  if (spec.type == "geometry_msgs/PoseStamped" || spec.type == "std_msgs/String") {
    return subscribeTyped(spec, error);
  }
  return subscribeGeneric(spec, error);
}

void RosBridge::removeSubscription(const std::string& topic) {
  const auto it = subscriptions_.find(topic);
  if (it == subscriptions_.end()) return;
  // 先让回调快速返回：ShapeShifter 的状态可能正在另一个线程里解码。
  if (it->second.generic) {
    std::lock_guard<std::mutex> lock(it->second.generic->mutex);
    it->second.generic->failed = true;
  }
  it->second.subscriber.shutdown();
  subscriptions_.erase(it);
}

bool RosBridge::hasSubscription(const std::string& topic) const {
  return subscriptions_.find(topic) != subscriptions_.end();
}

bool RosBridge::subscribeTyped(const TopicSpec& spec, QString* error) {
  try {
    Subscription entry;
    if (spec.type == "geometry_msgs/PoseStamped") {
      entry.subscriber = node_->subscribe<geometry_msgs::PoseStamped>(
          spec.name, 1,
          [this, spec](const geometry_msgs::PoseStamped::ConstPtr& message) {
            const QJsonObject object = poseStampedToJson(*message);
            publishTyped(spec.tid, spec, spec.type, projectFields(object, spec.fields));
          });
    } else {
      entry.subscriber = node_->subscribe<std_msgs::String>(
          spec.name, 1,
          [this, spec](const std_msgs::String::ConstPtr& message) {
            const QJsonObject object = stringToJson(*message);
            publishTyped(spec.tid, spec, spec.type, projectFields(object, spec.fields));
          });
    }
    subscriptions_.emplace(spec.name, std::move(entry));
    return true;
  } catch (const std::exception& exception) {
    if (error) {
      *error = QStringLiteral("订阅 %1 失败：%2")
                   .arg(QString::fromStdString(spec.name))
                   .arg(QString::fromUtf8(exception.what()));
    }
    ROS_WARN_STREAM("bus: 订阅 " << spec.name << " 失败: " << exception.what());
    return false;
  }
}

bool RosBridge::subscribeGeneric(const TopicSpec& spec, QString* error) {
  auto state = std::make_shared<GenericState>();
  state->spec = spec;
  try {
    Subscription entry;
    entry.generic = state;
    entry.subscriber = node_->subscribe<topic_tools::ShapeShifter>(
        spec.name, 1,
        [this, state](const topic_tools::ShapeShifter::ConstPtr& message) {
          std::lock_guard<std::mutex> lock(state->mutex);
          if (state->failed) return;

          if (state->spec.cloudChannel) {
            if (message->getDataType() != state->spec.type) {
              ++decodeErrorCount_;
              ROS_WARN_STREAM_THROTTLE(10.0, "bus: " << state->spec.name
                                                     << " 需要 sensor_msgs/PointCloud2");
              return;
            }
            // 通道 3 直接传 ROS 消息字节，保留点字段、时间戳与坐标系。
            std::string body = "ANTROS1\n" + state->spec.name;
            body.push_back('\0');
            const std::size_t headerSize = body.size();
            body.resize(headerSize + message->size());
            ros::serialization::OStream stream(
                reinterpret_cast<std::uint8_t*>(&body[headerSize]), message->size());
            message->write(stream);
            if (sink_) sink_(state->spec.tid, std::move(body));
            ++messageCount_;
            return;
          }

          if (!state->decoder) {
            MsgDefinition definition;
            std::string parseError;
            if (!MsgDefinition::parse(message->getMessageDefinition(),
                                      message->getDataType(), &definition, &parseError)) {
              state->failed = true;
              ROS_WARN_STREAM_THROTTLE(
                  10.0, "bus: " << state->spec.name
                                << " 定义解析失败，该话题不再解码: " << parseError);
              return;
            }
            state->decoder = std::make_shared<GenericDecoder>(std::move(definition));
            state->type = message->getDataType();
          }

          std::vector<std::uint8_t> buffer(message->size());
          if (!buffer.empty()) {
            ros::serialization::OStream stream(buffer.data(),
                                               static_cast<uint32_t>(buffer.size()));
            message->write(stream);
          }

          QJsonObject object;
          std::string decodeError;
          if (!state->decoder->decode(
                  state->type, reinterpret_cast<const char*>(buffer.data()),
                  buffer.size(), &object, &decodeError)) {
            ++decodeErrorCount_;
            ROS_WARN_STREAM_THROTTLE(10.0, "bus: " << state->spec.name
                                                   << " 解码失败: " << decodeError);
            return;
          }
          object.insert(QStringLiteral("_type"),
                        QString::fromStdString(state->type));
          const QJsonObject projected = projectFields(object, state->spec.fields);
          if (sink_) sink_(state->spec.tid, toCompactJson(projected));
          ++messageCount_;
        });
    subscriptions_.emplace(spec.name, std::move(entry));
  } catch (const std::exception& exception) {
    if (error) {
      *error = QStringLiteral("订阅 %1 失败：%2")
                   .arg(QString::fromStdString(spec.name))
                   .arg(QString::fromUtf8(exception.what()));
    }
    return false;
  }
  return true;
}

void RosBridge::publishTyped(std::uint16_t tid, const TopicSpec& spec,
                             const std::string& type, const QJsonObject& object) {
  QJsonObject payload = object;
  payload.insert(QStringLiteral("_type"), QString::fromStdString(type));
  if (sink_) sink_(tid, toCompactJson(payload));
  ++messageCount_;
  (void)spec;
}

void RosBridge::drain() {
  if (!ros::ok()) return;
  queue_.callAvailable(ros::WallDuration(0.0));
}

void RosBridge::stop() {
  if (!started_) return;
  for (auto& entry : subscriptions_) {
    entry.second.subscriber.shutdown();
  }
  subscriptions_.clear();
  publishers_.clear();
  queue_.clear();
  node_.reset();
  started_ = false;
}

bool RosBridge::declarePublish(const PublishSpec& spec) {
  if (publishers_.find(spec.name) != publishers_.end()) return true;
  if (!node_) return false;

  PublisherEntry entry;
  entry.type = spec.type;
  entry.frameId = spec.frameId.empty() ? "base_link" : spec.frameId;

  if (spec.type == "std_msgs/String") {
    // latch=false：任务类指令不需要"新订阅者立刻收到上一条"的语义。
    entry.stringPublisher = node_->advertise<std_msgs::String>(spec.name, 10, false);
    if (!entry.stringPublisher) {
      ROS_WARN_STREAM("bus: 声明下行 String 发布器失败: " << spec.name);
      return false;
    }
  } else if (spec.type == "geometry_msgs/TwistStamped") {
    entry.twistStampedPublisher =
        node_->advertise<geometry_msgs::TwistStamped>(spec.name, 10, false);
    if (!entry.twistStampedPublisher) {
      ROS_WARN_STREAM("bus: 声明下行 TwistStamped 发布器失败: " << spec.name);
      return false;
    }
  } else if (spec.type == "warehouse_msgs/KeyboardControl") {
    // 不依赖编译期 warehouse_msgs 头：用 ShapeShifter + 手工序列化发布，
    // 但仍以真实的类型/MD5/完整定义对外宣告，ROS 订阅端与 rostopic 无感知。
    ros::AdvertiseOptions options(spec.name, 10, kKeyboardControlMd5sum,
                                  kKeyboardControlDatatype,
                                  keyboardControlMessageDefinition());
    options.has_header = true;
    entry.keyboardPublisher = node_->advertise(options);
    if (!entry.keyboardPublisher) {
      ROS_WARN_STREAM("bus: 声明下行 KeyboardControl 发布器失败: " << spec.name);
      return false;
    }
  } else {
    ROS_WARN_STREAM("bus: 不支持的下行类型 " << spec.type << "，话题 " << spec.name);
    return false;
  }

  publishers_.emplace(spec.name, std::move(entry));
  ROS_INFO_STREAM("bus: 已声明下行发布话题 " << spec.name << " (" << spec.type << ")");
  return true;
}

bool RosBridge::publishString(const std::string& topic, const std::string& text) {
  const auto it = publishers_.find(topic);
  if (it == publishers_.end() || it->second.type != "std_msgs/String" ||
      !it->second.stringPublisher) {
    return false;
  }

  std_msgs::String message;
  message.data = text;
  it->second.stringPublisher.publish(message);
  return true;
}

bool RosBridge::publishTwistStamped(const std::string& topic,
                                    const QJsonObject& content, QString* error) {
  const auto it = publishers_.find(topic);
  if (it == publishers_.end() || it->second.type != "geometry_msgs/TwistStamped" ||
      !it->second.twistStampedPublisher) {
    if (error != nullptr) {
      *error = QStringLiteral("话题未声明为 geometry_msgs/TwistStamped");
    }
    return false;
  }

  TwistCommand command;
  if (!parseTwistStampedContent(content, it->second.frameId, &command, error)) {
    return false;
  }

  geometry_msgs::TwistStamped message;
  message.header.seq = it->second.sequence++;
  message.header.stamp = ros::Time::now();
  message.header.frame_id = command.frameId;
  message.twist.linear.x = command.linearX;
  message.twist.linear.y = command.linearY;
  message.twist.linear.z = command.linearZ;
  message.twist.angular.x = command.angularX;
  message.twist.angular.y = command.angularY;
  message.twist.angular.z = command.angularZ;
  it->second.twistStampedPublisher.publish(message);
  return true;
}

bool RosBridge::publishKeyboard(const std::string& topic,
                                   const QJsonObject& content, QString* error) {
  const auto it = publishers_.find(topic);
  if (it == publishers_.end() || it->second.type != "warehouse_msgs/KeyboardControl" ||
      !it->second.keyboardPublisher) {
    if (error != nullptr) {
      *error = QStringLiteral("话题未声明为 warehouse_msgs/KeyboardControl");
    }
    return false;
  }

  KeyboardControlCommand command;
  if (!parseKeyboardControlContent(content, it->second.frameId, &command, error)) {
    return false;
  }

  const ros::Time now = ros::Time::now();
  const std::vector<std::uint8_t> bytes = serializeKeyboardControl(
      command, it->second.sequence++, now.sec, now.nsec);

  topic_tools::ShapeShifter message;
  message.morph(kKeyboardControlMd5sum, kKeyboardControlDatatype,
                keyboardControlMessageDefinition(), "0");
  // IStream 只是借用字节缓冲区；ShapeShifter::read 会把它拷贝进内部 msgBuf。
  ros::serialization::IStream stream(const_cast<std::uint8_t*>(bytes.data()),
                                     static_cast<std::uint32_t>(bytes.size()));
  message.read(stream);
  it->second.keyboardPublisher.publish(message);
  return true;
}

}  // namespace busgw
