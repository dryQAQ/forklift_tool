/**
 * @file json_util.h
 * @brief 与 ROS 无关的 JSON 工具（客户端与测试共用）
 */
#ifndef FORKLIFT_NAV_DEPLOY_BUS_JSON_UTIL_H
#define FORKLIFT_NAV_DEPLOY_BUS_JSON_UTIL_H

#include <QJsonObject>

#include <string>

namespace forklift_nav {
namespace bus {

/** @brief 序列化为无空白的 UTF-8 JSON。 */
std::string toCompactJson(const QJsonObject& object);

}  // namespace bus
}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_BUS_JSON_UTIL_H
