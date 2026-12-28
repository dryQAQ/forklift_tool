/**
 * @file bus_paths.h
 * @brief 数据接口配置文件路径与用户覆盖文件落盘工具。
 *
 * 这些函数不依赖 BusRuntime，GUI 设置页可在不链接服务端的情况下读写配置。
 */
#ifndef FORKLIFT_NAV_DEPLOY_BUS_PATHS_H
#define FORKLIFT_NAV_DEPLOY_BUS_PATHS_H

#include <QString>

#include <string>

namespace forklift_nav {
namespace bus {

/** @brief 用户覆盖文件：~/.config/forklift_nav_deploy/bus.yaml。 */
QString busUserConfigPath();

/** @brief 包内默认配置：<package>/config/bus.yaml。 */
QString busPackageConfigPath();

/** @brief 生效配置：用户覆盖存在时优先，否则使用包内默认。 */
QString busEffectiveConfigPath();

/**
 * @brief 校验并原子写入用户覆盖配置。
 *
 * 先通过 TopicTable 校验 YAML，再写临时文件并替换目标文件；旧文件保留为
 * <path>.bak。失败时 error 给出原因。
 */
bool saveUserBusConfig(const std::string& yamlText, QString* error);

}  // namespace bus
}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_BUS_PATHS_H
