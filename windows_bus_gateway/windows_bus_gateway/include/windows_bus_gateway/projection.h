/**
 * @file projection.h
 * @brief 字段投影：只把 UI 需要的参数写进 JSON
 */
#ifndef WINDOWS_BUS_GATEWAY_PROJECTION_H
#define WINDOWS_BUS_GATEWAY_PROJECTION_H

#include <QJsonObject>
#include <QString>

#include <string>
#include <vector>

namespace busgw {

/**
 * @brief 按 fields 白名单裁剪 JSON 对象。
 *
 * - fields 为空或包含 "*" 时返回原对象；
 * - 支持点号路径（"pose.position.x"），仅沿对象下钻，不展开数组；
 * - 路径不存在时静默跳过，不产生空键。
 */
QJsonObject projectFields(const QJsonObject& source,
                          const std::vector<std::string>& fields);

}  // namespace busgw

#endif  // WINDOWS_BUS_GATEWAY_PROJECTION_H
