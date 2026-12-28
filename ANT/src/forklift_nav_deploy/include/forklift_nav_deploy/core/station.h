/**
 * @file station.h
 * @brief 站点核心结构体
 */
#ifndef STATION_H
#define STATION_H

#include <string>
#include <vector>
#include <memory>
#include "geometry_msgs/Pose.h"
#include "forklift_nav_deploy/core/enums.h"
#include "forklift_nav_deploy/core/nested_models.h"

namespace forklift_nav {

/**
 * @brief 站点核心结构体
 */
struct Station {
    // ==================== 核心标识 ====================
    int id;                           // 唯一ID（删除后重分配）
    
    // ==================== 基本信息 ====================
    int floor;                        // 楼层
    geometry_msgs::Pose pose;         // 位置和姿态
    
    // ==================== 嵌套属性：路线 ====================
    std::vector<OutgoingPath> outgoingPaths;

    // ==================== 嵌套属性：动作 ====================
    std::vector<ActionItem> actions;

    // ==================== 嵌套属性：库位 ====================
    std::unique_ptr<CarportConfig> carport;

    // ==================== 嵌套属性：充电 ====================
    std::unique_ptr<ChargeConfig> charge;

    // ==================== 嵌套属性：识别 ====================
    std::unique_ptr<DetectConfig> detect;

    // ==================== 嵌套属性：对接 ====================
    std::unique_ptr<ConnectConfig> connect;

    // ==================== 嵌套属性：停止 ====================
    std::unique_ptr<StopConfig> stop;

    // ==================== 嵌套属性：等待 ====================
    std::unique_ptr<WaitConfig> wait;

    // ==================== 嵌套属性：库位-动作链接 ====================
    std::vector<LinkedAction> linkedActions;

    // ==================== 嵌套属性：区域 ====================
    std::vector<RegionInfo> regions;

    // ==================== 元数据 ====================
    std::string name;                 // 站点名称（可选）
    std::string description;          // 描述（可选）

    Station() : id(-1), floor(1) {}

    // ==================== 拷贝构造函数 ====================
    Station(const Station& other)
        : id(other.id)
        , floor(other.floor)
        , pose(other.pose)
        , outgoingPaths(other.outgoingPaths)
        , actions(other.actions)
        , name(other.name)
        , description(other.description)
    {
        if (other.carport) carport = std::make_unique<CarportConfig>(*other.carport);
        if (other.charge) charge = std::make_unique<ChargeConfig>(*other.charge);
        if (other.detect) detect = std::make_unique<DetectConfig>(*other.detect);
        if (other.connect) connect = std::make_unique<ConnectConfig>(*other.connect);
        if (other.stop) stop = std::make_unique<StopConfig>(*other.stop);
        if (other.wait) wait = std::make_unique<WaitConfig>(*other.wait);
        linkedActions = other.linkedActions;
        regions = other.regions;
    }

    // ==================== 移动构造函数 ====================
    Station(Station&& other) noexcept
        : id(other.id)
        , floor(other.floor)
        , pose(other.pose)
        , outgoingPaths(std::move(other.outgoingPaths))
        , actions(std::move(other.actions))
        , carport(std::move(other.carport))
        , charge(std::move(other.charge))
        , detect(std::move(other.detect))
        , connect(std::move(other.connect))
        , stop(std::move(other.stop))
        , wait(std::move(other.wait))
        , linkedActions(std::move(other.linkedActions))
        , regions(std::move(other.regions))
        , name(std::move(other.name))
        , description(std::move(other.description))
    {
        other.id = -1;
    }

    // ==================== 拷贝赋值 ====================
    Station& operator=(const Station& other) {
        if (this != &other) {
            id = other.id;
            floor = other.floor;
            pose = other.pose;
            outgoingPaths = other.outgoingPaths;
            actions = other.actions;
            name = other.name;
            description = other.description;
            
            if (other.carport) carport = std::make_unique<CarportConfig>(*other.carport);
            else carport.reset();
            if (other.charge) charge = std::make_unique<ChargeConfig>(*other.charge);
            else charge.reset();
            if (other.detect) detect = std::make_unique<DetectConfig>(*other.detect);
            else detect.reset();
            if (other.connect) connect = std::make_unique<ConnectConfig>(*other.connect);
            else connect.reset();
            if (other.stop) stop = std::make_unique<StopConfig>(*other.stop);
            else stop.reset();
            if (other.wait) wait = std::make_unique<WaitConfig>(*other.wait);
            else wait.reset();
            
            linkedActions = other.linkedActions;
            regions = other.regions;
        }
        return *this;
    }

    // ==================== 移动赋值 ====================
    Station& operator=(Station&& other) noexcept {
        if (this != &other) {
            id = other.id;
            floor = other.floor;
            pose = other.pose;
            outgoingPaths = std::move(other.outgoingPaths);
            actions = std::move(other.actions);
            carport = std::move(other.carport);
            charge = std::move(other.charge);
            detect = std::move(other.detect);
            connect = std::move(other.connect);
            stop = std::move(other.stop);
            wait = std::move(other.wait);
            linkedActions = std::move(other.linkedActions);
            regions = std::move(other.regions);
            name = std::move(other.name);
            description = std::move(other.description);
            
            other.id = -1;
        }
        return *this;
    }

    // ==================== 便捷方法 ====================
    
    /**
     * @brief 判断是否有指向某站点的路线
     */
    bool hasPathTo(int targetId) const {
        return getPathTo(targetId) != nullptr;
    }
    
    /**
     * @brief 获取指向某站点的路线
     */
    const OutgoingPath* getPathTo(int targetId) const {
        for (const auto& path : outgoingPaths) {
            if (path.toStationId == targetId) {
                return &path;
            }
        }
        return nullptr;
    }
    
    /**
     * @brief 判断是否属于某区域
     */
    bool belongsToRegion(int regionId) const {
        for (const auto& region : regions) {
            if (region.regionId == regionId) {
                return true;
            }
        }
        return false;
    }
    
    /**
     * @brief 判断是否属于某类型的区域
     */
    bool belongsToRegionType(ERegionType type) const {
        for (const auto& region : regions) {
            if (region.type == type) {
                return true;
            }
        }
        return false;
    }
    
    bool isValid() const { return id >= 0; }

    // ==================== 相等比较 ====================
    bool operator==(const Station& other) const {
        if (id != other.id) return false;
        if (floor != other.floor) return false;
        if (pose.position.x != other.pose.position.x) return false;
        if (pose.position.y != other.pose.position.y) return false;
        if (pose.position.z != other.pose.position.z) return false;
        if (pose.orientation.x != other.pose.orientation.x) return false;
        if (pose.orientation.y != other.pose.orientation.y) return false;
        if (pose.orientation.z != other.pose.orientation.z) return false;
        if (pose.orientation.w != other.pose.orientation.w) return false;
        if (name != other.name) return false;
        if (description != other.description) return false;
        if (outgoingPaths.size() != other.outgoingPaths.size()) return false;
        for (size_t i = 0; i < outgoingPaths.size(); ++i) {
            if (outgoingPaths[i] != other.outgoingPaths[i]) return false;
        }
        if (actions.size() != other.actions.size()) return false;
        for (size_t i = 0; i < actions.size(); ++i) {
            if (actions[i] != other.actions[i]) return false;
        }
        // carport
        if ((carport == nullptr) != (other.carport == nullptr)) return false;
        if (carport && *carport != *other.carport) return false;
        // charge
        if ((charge == nullptr) != (other.charge == nullptr)) return false;
        if (charge && *charge != *other.charge) return false;
        // detect
        if ((detect == nullptr) != (other.detect == nullptr)) return false;
        if (detect && *detect != *other.detect) return false;
        // connect
        if ((connect == nullptr) != (other.connect == nullptr)) return false;
        if (connect && *connect != *other.connect) return false;
        // stop
        if ((stop == nullptr) != (other.stop == nullptr)) return false;
        if (stop && *stop != *other.stop) return false;
        // wait
        if ((wait == nullptr) != (other.wait == nullptr)) return false;
        if (wait && *wait != *other.wait) return false;
        if (linkedActions.size() != other.linkedActions.size()) return false;
        for (size_t i = 0; i < linkedActions.size(); ++i) {
            if (linkedActions[i] != other.linkedActions[i]) return false;
        }
        if (regions.size() != other.regions.size()) return false;
        for (size_t i = 0; i < regions.size(); ++i) {
            if (regions[i] != other.regions[i]) return false;
        }
        return true;
    }

    bool operator!=(const Station& other) const { return !(*this == other); }
};

} // namespace forklift_nav

#endif // STATION_H
