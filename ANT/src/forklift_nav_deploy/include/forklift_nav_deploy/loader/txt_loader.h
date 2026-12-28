/**
 * @file txt_loader.h
 * @brief TXT 文件加载器
 */
#ifndef TXT_LOADER_H
#define TXT_LOADER_H

#include <string>
#include <vector>
#include <fstream>
#include "forklift_nav_deploy/core/map_data.h"
#include "forklift_nav_deploy/core/nested_models.h"
#include "forklift_nav_deploy/core/enums.h"

namespace forklift_nav {

/**
 * @brief TXT 文件加载器
 * 
 * 解析 11 个 TXT 文件：
 * 1. initpoints.txt - 站点位置
 * 2. initpaths.txt - 路线
 * 3. actions.txt - 动作点
 * 4. carports.txt - 库位点
 * 5. charges.txt - 充电点
 * 6. detects.txt - 识别点
 * 7. connects.txt - 对接点
 * 8. stops.txt - 停止点
 * 9. waits.txt - 等待点
 * 10. portsToact.txt - 库位与动作点链接
 * 11. association.txt - 关联区域
 */
class TxtLoader {
public:
    TxtLoader() = default;
    ~TxtLoader() = default;

    /**
     * @brief 从目录加载所有 TXT 文件
     * @param dirPath 目录路径
     * @param mapData 目标 MapData 对象
     * @return 是否成功
     */
    bool loadFromDirectory(const std::string& dirPath, MapData& mapData);

    /**
     * @brief 保存到目录
     * @param dirPath 目录路径
     * @param mapData 源 MapData 对象
     * @return 是否成功
     */
    bool saveToDirectory(const std::string& dirPath, const MapData& mapData);

private:
    // ============ 解析方法 ============
    
    /**
     * @brief 解析 initpoints.txt
     * 格式: id,x,y,z,ax,ay,az,aw,floor
     */
    bool parseInitPoints(const std::string& filePath, MapData& mapData);

    /**
     * @brief 解析 initpaths.txt
     * 格式: from_id,to_id,path_type,speed
     */
    bool parseInitPaths(const std::string& filePath, MapData& mapData);

    /**
     * @brief 解析 actions.txt
     * 格式: station_id,'type,param','type,param'
     */
    bool parseActions(const std::string& filePath, MapData& mapData);

    /**
     * @brief 解析 carports.txt
     * 格式: carport_name,station_id,action_type,param
     */
    bool parseCarports(const std::string& filePath, MapData& mapData);

    /**
     * @brief 解析 charges.txt
     * 格式: station_id,'charger_ip','vehicle_ips'
     */
    bool parseCharges(const std::string& filePath, MapData& mapData);

    /**
     * @brief 解析 detects.txt
     * 格式: station_id,'module,type','module,type',request,action_type,cmd
     */
    bool parseDetects(const std::string& filePath, MapData& mapData);

    /**
     * @brief 解析 connects.txt
     * 格式: station_id,'module,type','module,type',request,action_type,cmd
     */
    bool parseConnects(const std::string& filePath, MapData& mapData);

    /**
     * @brief 解析 stops.txt
     * 格式: station_id,'vehicle_ips'
     */
    bool parseStops(const std::string& filePath, MapData& mapData);

    /**
     * @brief 解析 waits.txt
     * 格式: station_id,walk_request
     */
    bool parseWaits(const std::string& filePath, MapData& mapData);

    /**
     * @brief 解析 portsToact.txt
     * 格式: carport_station_id,action_station_id,action_index
     */
    bool parsePortsToact(const std::string& filePath, MapData& mapData);

    /**
     * @brief 解析 association.txt
     * 格式: region_id,'region_name','region_type','member_ids'
     */
    bool parseAssociation(const std::string& filePath, MapData& mapData);

    // ============ 保存方法 ============
    
    bool saveInitPoints(const std::string& filePath, const MapData& mapData) const;
    bool saveInitPaths(const std::string& filePath, const MapData& mapData) const;
    bool saveActions(const std::string& filePath, const MapData& mapData) const;
    bool saveCarports(const std::string& filePath, const MapData& mapData) const;
    bool saveCharges(const std::string& filePath, const MapData& mapData) const;
    bool saveDetects(const std::string& filePath, const MapData& mapData) const;
    bool saveConnects(const std::string& filePath, const MapData& mapData) const;
    bool saveStops(const std::string& filePath, const MapData& mapData) const;
    bool saveWaits(const std::string& filePath, const MapData& mapData) const;
    bool savePortsToact(const std::string& filePath, const MapData& mapData) const;
    bool saveAssociation(const std::string& filePath, const MapData& mapData) const;

    // ============ 辅助方法 ============

    std::vector<std::string> split(const std::string& str, char delim) const;
    std::string trim(const std::string& str) const;
    bool safeStoi(const std::string& str, int& result) const;
    bool safeStod(const std::string& str, double& result) const;
    
    std::string join(const std::vector<std::string>& vec, const std::string& delim) const;
};

} // namespace forklift_nav

#endif // TXT_LOADER_H
