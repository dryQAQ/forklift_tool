/**
 * @file map_data.h
 * @brief 地图数据容器
 */
#ifndef MAP_DATA_H
#define MAP_DATA_H

#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <string>
#include <functional>
#include <algorithm>
#include <iostream>
#include "forklift_nav_deploy/core/station.h"

namespace forklift_nav {

/**
 * @brief 地图数据容器
 * 
 * 删除机制：紧邻压缩
 * - 删除站点后，后续站点ID依次递减
 * - 所有引用关系同步更新
 * - 保证ID连续紧凑（0, 1, 2, ..., N）
 */
struct MapData {
    // ==================== 元数据 ====================
    int version;
    std::string mapName;
    std::string lastModified;

    // ==================== 数据存储 ====================
    std::vector<Station> stations;

    // ==================== 索引 ====================
    std::unordered_map<int, size_t> idIndex;  // id -> index

    // ==================== 变更回调（UI更新通知） ====================
    std::function<void(int oldId, int newId)> onIdChanged;    // ID变更通知
    std::function<void(int stationId)> onStationDeleted;       // 站点删除通知
    std::function<void()> onDataChanged;                       // 数据变更通知

    MapData() : version(1), mapName("") {}

    // ==================== 完全清除 ====================

    /**
     * @brief 完全清除所有数据
     * 用于重新加载地图时，确保清除旧地图的所有记录
     * 注意：不清除回调函数，回调由 MapManager 统一管理
     */
    void clear() {
        version = 1;
        mapName.clear();
        lastModified.clear();
        stations.clear();
        idIndex.clear();
        // 不清除回调函数，由 MapManager 管理
    }

    // ==================== 索引操作 ====================
    
    /**
     * @brief 构建索引
     */
    void buildIndex() {
        idIndex.clear();
        for (size_t i = 0; i < stations.size(); ++i) {
            idIndex[stations[i].id] = i;
        }
    }

    // ==================== 查询操作 ====================
    
    Station* getStation(int id) {
        auto it = idIndex.find(id);
        return (it != idIndex.end()) ? &stations[it->second] : nullptr;
    }
    
    const Station* getStation(int id) const {
        auto it = idIndex.find(id);
        return (it != idIndex.end()) ? &stations[it->second] : nullptr;
    }
    
    std::vector<Station*> getStationsOnFloor(int floor) {
        std::vector<Station*> result;
        for (auto& s : stations) {
            if (s.floor == floor) result.push_back(&s);
        }
        return result;
    }

    std::vector<Station*> getStationsByRegion(int regionId) {
        std::vector<Station*> result;
        for (auto& s : stations) {
            if (s.belongsToRegion(regionId)) result.push_back(&s);
        }
        return result;
    }

    std::vector<Station*> getStationsByRegionType(ERegionType type) {
        std::vector<Station*> result;
        for (auto& s : stations) {
            if (s.belongsToRegionType(type)) result.push_back(&s);
        }
        return result;
    }

    // ==================== 名称查重 ====================

    /**
     * @brief 检查站点名称是否已存在（忽略空名称）
     * @param name 要检查的名称
     * @param excludeId 排除的站点ID（用于修改时排除自身）
     * @return 是否存在重复名称
     */
    bool isStationNameExists(const std::string& name, int excludeId = -1) const {
        if (name.empty()) return false;
        for (const auto& s : stations) {
            if (s.name == name && s.id != excludeId) {
                return true;
            }
        }
        return false;
    }

    /**
     * @brief 检查库位名称是否已存在（忽略空名称）
     * @param name 要检查的库位名称
     * @param excludeId 排除的站点ID（用于修改时排除自身）
     * @return 是否存在重复库位名称
     */
    bool isCarportNameExists(const std::string& name, int excludeId = -1) const {
        if (name.empty()) return false;
        for (const auto& s : stations) {
            if (s.carport && s.carport->name == name && s.id != excludeId) {
                return true;
            }
        }
        return false;
    }

    // ==================== 站点操作 ====================
    
    /**
     * @brief 添加站点
     * @param station 站点数据
     * @return 新站点的ID
     */
    int addStation(const Station& station) {
        int newId = getMaxId() + 1;
        Station s(station);  // 使用拷贝构造函数
        s.id = newId;
        stations.push_back(s);
        buildIndex();
        
        if (onDataChanged) onDataChanged();
        return newId;
    }
    
    /**
     * @brief 添加站点（移动版本）
     * @param station 站点数据
     * @return 新站点的ID
     */
    int addStation(Station&& station) {
        int newId = getMaxId() + 1;
        station.id = newId;
        stations.push_back(std::move(station));
        buildIndex();
        
        if (onDataChanged) onDataChanged();
        return newId;
    }
    
    /**
     * @brief 添加路线
     * @param fromId 起点ID
     * @param toId 终点ID
     * @param type 路线类型
     * @param speed 限速
     * @return 是否成功
     */
    bool addPath(int fromId, int toId, EPathType type, double speed) {
        Station* from = getStation(fromId);
        if (!from) {
            std::cerr << "Station " << fromId << " not found" << std::endl;
            return false;
        }
        
        // 检查路线是否已存在
        if (from->hasPathTo(toId)) {
            std::cerr << "Path from " << fromId << " to " << toId << " already exists" << std::endl;
            return false;
        }
        
        from->outgoingPaths.emplace_back(toId, type, speed);
        
        if (onDataChanged) onDataChanged();
        return true;
    }
    
    /**
     * @brief 删除路线
     * @param fromId 起点ID
     * @param toId 终点ID
     * @return 是否成功
     */
    bool removePath(int fromId, int toId) {
        Station* from = getStation(fromId);
        if (!from) return false;

        auto it = std::remove_if(from->outgoingPaths.begin(), from->outgoingPaths.end(),
                                 [toId](const OutgoingPath& path) {
                                     return path.toStationId == toId;
                                 });
        
        if (it != from->outgoingPaths.end()) {
            from->outgoingPaths.erase(it, from->outgoingPaths.end());
            if (onDataChanged) onDataChanged();
            return true;
        }
        return false;
    }
    
    /**
     * @brief 更新路线
     */
    bool updatePath(int fromId, int toId, EPathType type, double speed) {
        Station* from = getStation(fromId);
        if (!from) return false;
        
        for (auto& path : from->outgoingPaths) {
            if (path.toStationId == toId) {
                path.type = type;
                path.speed = speed;
                if (onDataChanged) onDataChanged();
                return true;
            }
        }
        return false;
    }

    /**
     * @brief 删除站点（紧邻压缩）
     * @param id 要删除的站点ID
     * @return 是否成功
     */
    bool deleteStation(int id) {
        // 1. 查找站点
        auto it = idIndex.find(id);
        if (it == idIndex.end()) {
            std::cerr << "Station " << id << " not found" << std::endl;
            return false;
        }
        
        size_t removedIdx = it->second;
        int removedId = id;
        
        // 2. 从向量中移除
        stations.erase(stations.begin() + removedIdx);
        
        // 3. 更新后续站点的ID（递减）
        for (size_t i = removedIdx; i < stations.size(); ++i) {
            int oldId = stations[i].id;
            int newId = oldId - 1;
            
            stations[i].id = newId;
            
            // 通知UI：该站点ID从 oldId 变为 newId
            if (onIdChanged) {
                onIdChanged(oldId, newId);
            }
        }
        
        // 4. 更新所有引用关系
        updateAllReferences(removedId);
        
        // 5. 重建索引
        buildIndex();
        
        // 6. 触发变更通知
        if (onStationDeleted) {
            onStationDeleted(removedId);
        }
        if (onDataChanged) {
            onDataChanged();
        }
        
        return true;
    }

    /**
     * @brief 删除站点（不改变其他站点ID，用于支持撤销功能）
     * @param id 要删除的站点ID
     * @return 是否成功
     *
     * 与 deleteStation 不同，此方法：
     * - 不改变其他站点的ID
     * - 不更新路线引用
     * - 保留删除站点的完整数据供撤销使用
     */
    bool removeStationKeepIds(int id) {
        auto it = idIndex.find(id);
        if (it == idIndex.end()) {
            return false;
        }

        stations.erase(stations.begin() + it->second);
        buildIndex();
        return true;
    }

    /**
     * @brief 恢复站点（保持原有ID，用于撤销功能）
     * @param station 要恢复的站点数据
     *
     * 将站点恢复到原始位置，保持其原有的ID不变
     */
    void restoreStation(const Station& station) {
        // 查找合适的插入位置（按ID排序）
        int insertPos = 0;
        for (size_t i = 0; i < stations.size(); ++i) {
            if (stations[i].id > station.id) {
                insertPos = i;
                break;
            }
            insertPos = i + 1;
        }
        stations.insert(stations.begin() + insertPos, station);
        buildIndex();
    }

    /**
     * @brief 更新所有引用关系
     * @param removedId 被删除的站点ID
     */
    void updateAllReferences(int removedId) {
        for (auto& station : stations) {
            // === 更新 outgoingPaths ===
            
            // 1. 移除指向已删除站点的路径
            station.outgoingPaths.erase(
                std::remove_if(station.outgoingPaths.begin(), 
                              station.outgoingPaths.end(),
                              [removedId](const OutgoingPath& path) {
                                  return path.toStationId == removedId;
                              }),
                station.outgoingPaths.end()
            );
            
            // 2. 更新指向后续站点的路径（ID递减）
            for (auto& path : station.outgoingPaths) {
                if (path.toStationId > removedId) {
                    path.toStationId--;
                }
            }
            
            // === 更新 linkedActions ===
            
            // 3. 移除引用已删除站点的链接
            station.linkedActions.erase(
                std::remove_if(station.linkedActions.begin(),
                               station.linkedActions.end(),
                               [removedId](const LinkedAction& link) {
                                   return link.actionStationId == removedId;
                               }),
                station.linkedActions.end()
            );
            
            // 4. 更新引用后续站点的链接（ID递减）
            for (auto& link : station.linkedActions) {
                if (link.actionStationId > removedId) {
                    link.actionStationId--;
                }
            }
        }

    }
    
    /**
     * @brief 获取最大站点ID
     */
    int getMaxId() const {
        if (stations.empty()) return -1;
        return std::max_element(stations.begin(), stations.end(),
                                [](const Station& a, const Station& b) {
                                    return a.id < b.id;
                                })->id;
    }

    // ==================== 统计信息 ====================
    
    int getStationCount() const { return static_cast<int>(stations.size()); }
    
    int getFloorCount() const {
        std::unordered_set<int> floors;
        for (const auto& s : stations) {
            floors.insert(s.floor);
        }
        return static_cast<int>(floors.size());
    }
    
    int getPathCount() const {
        int count = 0;
        for (const auto& s : stations) {
            count += static_cast<int>(s.outgoingPaths.size());
        }
        return count;
    }
    
    std::vector<int> getAllFloorIds() const {
        std::unordered_set<int> floors;
        for (const auto& s : stations) {
            floors.insert(s.floor);
        }
        return std::vector<int>(floors.begin(), floors.end());
    }
};

} // namespace forklift_nav

#endif // MAP_DATA_H
