/**
 * @file projection.h
 * @brief 字段投影：只把 UI 需要的参数写进 JSON
 */
#ifndef FORKLIFT_NAV_DEPLOY_BUS_PROJECTION_H
#define FORKLIFT_NAV_DEPLOY_BUS_PROJECTION_H

#include <QJsonObject>
#include <QString>

#include <string>
#include <vector>

namespace forklift_nav {
namespace bus {

/**
 * @brief 按 fields 白名单裁剪 JSON 对象。
 *
 * - fields 为空或包含 "*" 时返回原对象；
 * - 支持点号路径（"pose.position.x"），仅沿对象下钻，不展开数组；
 * - 路径不存在时静默跳过，不产生空键。
 */
QJsonObject projectFields(const QJsonObject& source,
                          const std::vector<std::string>& fields);

}  // namespace bus
}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_BUS_PROJECTION_H
