/**
 * @file map_service.cpp
 * @brief 地图服务接口实现
 * 
 * 通过 MapManager 单例实现 IMapService 接口。
 */
#include "forklift_nav_deploy/manager/map_manager.h"

namespace forklift_nav {

/**
 * @brief 获取地图服务单例
 * 
 * 返回 MapManager 实例，实现 IMapService 接口。
 * 这是全局唯一访问点。
 */
IMapService& mapService() {
    return MapManager::instance();
}

} // namespace forklift_nav
