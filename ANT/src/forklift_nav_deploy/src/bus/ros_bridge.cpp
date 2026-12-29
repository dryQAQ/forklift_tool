#include "forklift_nav_deploy/bus/ros_bridge.h"

#include <QJsonObject>

#include <geometry_msgs/PoseStamped.h>
#include <ros/console.h>
#include <ros/serialization.h>
#include <std_msgs/String.h>
#include <topic_tools/shape_shifter.h>

#include <mutex>

#include "forklift_nav_deploy/bus/encoder.h"
#include "forklift_nav_deploy/bus/generic_decoder.h"
#include "forklift_nav_deploy/bus/msg_definition.h"
#include "forklift_nav_deploy/bus/projection.h"

namespace forklift_nav {
namespace bus {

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
    if (!spec.enabled) continue;
    bool ok = false;
    if (spec.type == "geometry_msgs/PoseStamped") {
      ok = subscribeTyped(spec);
    } else if (spec.type == "std_msgs/String") {
      ok = subscribeTyped(spec);
    } else {
      ok = subscribeGeneric(spec, error);
    }
    if (!ok) {
      allOk = false;
      ROS_WARN_STREAM("bus: 订阅失败，tid=" << spec.tid << " topic=" << spec.name);
    }
  }
  started_ = true;
  return allOk;
}

bool RosBridge::subscribeTyped(const TopicSpec& spec) {
  try {
    if (spec.type == "geometry_msgs/PoseStamped") {
      subscribers_.push_back(node_->subscribe<geometry_msgs::PoseStamped>(
          spec.name, 1,
          [this, spec](const geometry_msgs::PoseStamped::ConstPtr& message) {
            const QJsonObject object = poseStampedToJson(*message);
            publishTyped(spec.tid, spec, spec.type, projectFields(object, spec.fields));
          }));
    } else {
      subscribers_.push_back(node_->subscribe<std_msgs::String>(
          spec.name, 1,
          [this, spec](const std_msgs::String::ConstPtr& message) {
            const QJsonObject object = stringToJson(*message);
            publishTyped(spec.tid, spec, spec.type, projectFields(object, spec.fields));
          }));
    }
    return true;
  } catch (const std::exception& exception) {
    ROS_WARN_STREAM("bus: 订阅 " << spec.name << " 失败: " << exception.what());
    return false;
  }
}

bool RosBridge::subscribeGeneric(const TopicSpec& spec, QString* error) {
  auto state = std::make_shared<GenericState>();
  state->spec = spec;
  try {
    subscribers_.push_back(node_->subscribe<topic_tools::ShapeShifter>(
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
        }));
  } catch (const std::exception& exception) {
    if (error) {
      *error = QStringLiteral("订阅 %1 失败：%2")
                   .arg(QString::fromStdString(spec.name))
                   .arg(QString::fromUtf8(exception.what()));
    }
    return false;
  }
  generic_.push_back(state);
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
  for (auto& subscriber : subscribers_) subscriber.shutdown();
  subscribers_.clear();
  generic_.clear();
  queue_.clear();
  node_.reset();
  started_ = false;
}
bool RosBridge::declareStringPublisher(const std::string& topic) {
  if (publishers_.find(topic) != publishers_.end()) return true;
  if (!node_) return false;

  // latch=false：任务类指令不需要"新订阅者立刻收到上一条"的语义。
  auto publisher = node_->advertise<std_msgs::String>(topic, 10, false);
  if (!publisher) {
    ROS_WARN_STREAM("bus: 声明下行发布器失败: " << topic);
    return false;
  }
  publishers_.emplace(topic, publisher);
  ROS_INFO_STREAM("bus: 已声明下行发布话题 " << topic);
  return true;
}

bool RosBridge::publishString(const std::string& topic, const std::string& text) {
  const auto it = publishers_.find(topic);
  if (it == publishers_.end() || !it->second) return false;

  std_msgs::String message;
  message.data = text;
  it->second.publish(message);
  return true;
}


}  // namespace bus
}  // namespace forklift_nav
