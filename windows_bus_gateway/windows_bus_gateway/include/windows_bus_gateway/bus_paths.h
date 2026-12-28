/**
 * @file bus_paths.h
 * @brief 配置文件查找与用户覆盖文件落盘（不依赖 BusRuntime）。
 *
 * 查找优先级（高 → 低）：
 *   1. `_bus_config` ROS 参数（由 BusRuntime 处理，见 startFromParams）
 *   2. ~/.config/windows_bus_gateway/bus.yaml      （新位置）
 *   3. ~/.config/forklift_nav_deploy/bus.yaml      （旧位置，迁移期只读兼容）
 *   4. <package>/config/bus.yaml                   （包内默认）
 *
 * 旧位置的存在是为了让现场已经改过的配置继续生效；命中有会打印一次迁移提示。
 */
#ifndef WINDOWS_BUS_GATEWAY_PATHS_H
#define WINDOWS_BUS_GATEWAY_PATHS_H

#include <QString>

#include <string>

namespace busgw {

/** @brief 新用户配置：~/.config/windows_bus_gateway/bus.yaml。 */
QString busUserConfigPath();

/** @brief 旧用户配置（只读兼容）：~/.config/forklift_nav_deploy/bus.yaml。 */
QString legacyUserConfigPath();

/** @brief 包内默认配置：<package>/config/bus.yaml。 */
QString busPackageConfigPath();

/**
 * @brief 生效配置：新用户配置 > 旧用户配置 > 包内默认。
 *
 * @param usedLegacy 非空时写入是否命中了旧路径（调用方可据此提示迁移）。
 */
QString busEffectiveConfigPath(bool* usedLegacy = nullptr);

/**
 * @brief 校验并原子写入用户覆盖配置（总是写新路径）。
 *
 * 先通过 TopicTable 校验 YAML，再写临时文件并替换目标文件；旧文件保留为
 * <path>.bak。失败时 error 给出原因。
 */
bool saveUserBusConfig(const std::string& yamlText, QString* error);

}  // namespace busgw

#endif  // WINDOWS_BUS_GATEWAY_PATHS_H
