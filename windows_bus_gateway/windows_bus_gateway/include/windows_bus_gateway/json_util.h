/**
 * @file json_util.h
 * @brief 与 ROS 无关的 JSON 工具（客户端与测试共用）
 */
#ifndef WINDOWS_BUS_GATEWAY_JSON_UTIL_H
#define WINDOWS_BUS_GATEWAY_JSON_UTIL_H

#include <QJsonObject>

#include <string>

namespace busgw {

/** @brief 序列化为无空白的 UTF-8 JSON。 */
std::string toCompactJson(const QJsonObject& object);

}  // namespace busgw

#endif  // WINDOWS_BUS_GATEWAY_JSON_UTIL_H
