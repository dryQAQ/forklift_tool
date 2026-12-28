/**
 * @file encoder.h
 * @brief 已知 ROS 类型 <-> JSON 的转换
 */
#ifndef WINDOWS_BUS_GATEWAY_ENCODER_H
#define WINDOWS_BUS_GATEWAY_ENCODER_H

#include <QJsonObject>

#include <geometry_msgs/PoseStamped.h>
#include <ros/time.h>
#include <std_msgs/String.h>

#include <string>

#include "windows_bus_gateway/json_util.h"

namespace busgw {

QJsonObject timeToJson(const ros::Time& time);
QJsonObject poseStampedToJson(const geometry_msgs::PoseStamped& message);
QJsonObject stringToJson(const std_msgs::String& message);

/** @brief 从总线 payload 还原消息；字段缺失时返回 false 且不修改输出。 */
bool poseStampedFromJson(const QJsonObject& object, geometry_msgs::PoseStamped* message);
bool stringFromJson(const QJsonObject& object, std::string* data);

}  // namespace busgw

#endif  // WINDOWS_BUS_GATEWAY_ENCODER_H
