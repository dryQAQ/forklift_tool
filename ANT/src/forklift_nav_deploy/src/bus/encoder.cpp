#include "forklift_nav_deploy/bus/encoder.h"

#include <QString>

#include "forklift_nav_deploy/bus/json_util.h"

namespace forklift_nav {
namespace bus {
namespace {

bool readNumber(const QJsonObject& object, const QString& key, double* value) {
  const QJsonValue node = object.value(key);
  if (!node.isDouble()) return false;
  *value = node.toDouble();
  return true;
}

}  // namespace

QJsonObject timeToJson(const ros::Time& time) {
  QJsonObject object;
  object.insert(QStringLiteral("sec"), static_cast<double>(time.sec));
  object.insert(QStringLiteral("nsec"), static_cast<double>(time.nsec));
  return object;
}

QJsonObject poseStampedToJson(const geometry_msgs::PoseStamped& message) {
  QJsonObject header;
  header.insert(QStringLiteral("seq"), static_cast<double>(message.header.seq));
  header.insert(QStringLiteral("stamp"), timeToJson(message.header.stamp));
  header.insert(QStringLiteral("frame_id"),
                QString::fromStdString(message.header.frame_id));

  QJsonObject position;
  position.insert(QStringLiteral("x"), message.pose.position.x);
  position.insert(QStringLiteral("y"), message.pose.position.y);
  position.insert(QStringLiteral("z"), message.pose.position.z);

  QJsonObject orientation;
  orientation.insert(QStringLiteral("x"), message.pose.orientation.x);
  orientation.insert(QStringLiteral("y"), message.pose.orientation.y);
  orientation.insert(QStringLiteral("z"), message.pose.orientation.z);
  orientation.insert(QStringLiteral("w"), message.pose.orientation.w);

  QJsonObject pose;
  pose.insert(QStringLiteral("position"), position);
  pose.insert(QStringLiteral("orientation"), orientation);

  QJsonObject object;
  object.insert(QStringLiteral("header"), header);
  object.insert(QStringLiteral("pose"), pose);
  return object;
}

QJsonObject stringToJson(const std_msgs::String& message) {
  QJsonObject object;
  // 空字符串表示“无激活状态”，必须原样保留，不能省略该键。
  object.insert(QStringLiteral("data"), QString::fromStdString(message.data));
  return object;
}

bool poseStampedFromJson(const QJsonObject& object, geometry_msgs::PoseStamped* message) {
  if (message == nullptr) return false;
  const QJsonObject pose = object.value(QStringLiteral("pose")).toObject();
  if (pose.isEmpty()) return false;
  const QJsonObject position = pose.value(QStringLiteral("position")).toObject();
  const QJsonObject orientation = pose.value(QStringLiteral("orientation")).toObject();
  if (position.isEmpty() || orientation.isEmpty()) return false;

  geometry_msgs::PoseStamped parsed;
  if (!readNumber(position, QStringLiteral("x"), &parsed.pose.position.x) ||
      !readNumber(position, QStringLiteral("y"), &parsed.pose.position.y) ||
      !readNumber(position, QStringLiteral("z"), &parsed.pose.position.z) ||
      !readNumber(orientation, QStringLiteral("x"), &parsed.pose.orientation.x) ||
      !readNumber(orientation, QStringLiteral("y"), &parsed.pose.orientation.y) ||
      !readNumber(orientation, QStringLiteral("z"), &parsed.pose.orientation.z) ||
      !readNumber(orientation, QStringLiteral("w"), &parsed.pose.orientation.w)) {
    return false;
  }

  const QJsonObject header = object.value(QStringLiteral("header")).toObject();
  parsed.header.seq =
      static_cast<std::uint32_t>(header.value(QStringLiteral("seq")).toDouble(0));
  parsed.header.frame_id = header.value(QStringLiteral("frame_id")).toString().toStdString();
  const QJsonObject stamp = header.value(QStringLiteral("stamp")).toObject();
  parsed.header.stamp.sec = static_cast<std::uint32_t>(stamp.value(QStringLiteral("sec")).toDouble(0));
  parsed.header.stamp.nsec = static_cast<std::uint32_t>(stamp.value(QStringLiteral("nsec")).toDouble(0));

  *message = parsed;
  return true;
}

bool stringFromJson(const QJsonObject& object, std::string* data) {
  if (data == nullptr) return false;
  const QJsonValue node = object.value(QStringLiteral("data"));
  if (!node.isString()) return false;
  *data = node.toString().toStdString();
  return true;
}

}  // namespace bus
}  // namespace forklift_nav
