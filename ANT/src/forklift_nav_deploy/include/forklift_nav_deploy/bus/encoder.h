/**
 * @file encoder.h
 * @brief 已知 ROS 类型 <-> JSON 的转换
 */
#ifndef FORKLIFT_NAV_DEPLOY_BUS_ENCODER_H
#define FORKLIFT_NAV_DEPLOY_BUS_ENCODER_H

#include <QJsonObject>

#include <geometry_msgs/PoseStamped.h>
#include <ros/time.h>
#include <std_msgs/String.h>

#include <string>

#include "forklift_nav_deploy/bus/json_util.h"

namespace forklift_nav {
namespace bus {

QJsonObject timeToJson(const ros::Time& time);
QJsonObject poseStampedToJson(const geometry_msgs::PoseStamped& message);
QJsonObject stringToJson(const std_msgs::String& message);

/** @brief 从总线 payload 还原消息；字段缺失时返回 false 且不修改输出。 */
bool poseStampedFromJson(const QJsonObject& object, geometry_msgs::PoseStamped* message);
bool stringFromJson(const QJsonObject& object, std::string* data);

}  // namespace bus
}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_BUS_ENCODER_H
