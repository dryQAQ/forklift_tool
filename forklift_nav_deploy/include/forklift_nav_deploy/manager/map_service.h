/**
 * @file map_service.h
 * @brief 地图服务接口
 * 
 * 定义地图管理的抽象接口，使UI层不直接依赖具体实现。
 * 提供站点、路线、动作、配置等操作的统一访问接口。
 */
#ifndef MAP_SERVICE_H
#define MAP_SERVICE_H

#include <string>
#include <vector>

namespace forklift_nav {

// 前向声明
struct Station;
struct MapData;
struct ActionItem;
struct ModuleBind;
enum class EPathType;
enum class EActionType;
enum class ERegionType;

/**
 * @brief 地图服务接口
 * 
 * 定义地图管理的抽象接口，支持站点、路线、动作、配置等操作。
 * UI层应通过此接口访问地图服务，而不是直接依赖实现类。
 * 
 * 注意：此接口不继承 QObject，因此不包含信号定义。
 * 信号通过 MapManager::instance() 访问，UI层应同时连接接口返回的指针
 * 和 MapManager::instance() 的信号。
 */
class IMapService {
public:
    virtual ~IMapService() = default;

    // ==================== 数据访问 ====================
    virtual MapData* getData() = 0;
    virtual const MapData* getData() const = 0;
    virtual Station* getStation(int id) = 0;
    virtual const Station* getStation(int id) const = 0;
    virtual std::vector<Station*> getStationsOnFloor(int floor) = 0;

    // ==================== 站点操作 ====================
    virtual int addStation(int floor, double x, double y) = 0;
    // 【修改】支持完整四元数的添加函数
    virtual int addStation(int floor, double x, double y, double z, double qx, double qy, double qz, double qw) = 0;
    virtual bool deleteStation(int id) = 0;
    virtual bool moveStation(int id, double x, double y) = 0;
    virtual bool updateStationPose(int id, double x, double y, double z,
                                    double ax, double ay, double az, double aw) = 0;
    virtual bool setStationFloor(int id, int floor) = 0;
    virtual bool setStationName(int id, const std::string& name) = 0;

    // ==================== 路线操作 ====================
    virtual bool addPath(int fromId, int toId, EPathType type, double speed) = 0;
    virtual bool removePath(int fromId, int toId) = 0;
    virtual bool updatePath(int fromId, int toId, EPathType type, double speed) = 0;

    // ==================== 动作操作 ====================
    virtual bool addAction(int stationId, EActionType type, double param) = 0;
    virtual bool removeAction(int stationId, int actionIndex) = 0;
    virtual bool updateAction(int stationId, int actionIndex, EActionType type, double param) = 0;

    // ==================== 特殊配置操作 ====================
    virtual bool setCarport(int stationId, const std::string& name,
                            const std::vector<ActionItem>& actions) = 0;
    virtual bool removeCarport(int stationId) = 0;

    virtual bool setCharge(int stationId, const std::string& chargerIp,
                           const std::vector<std::string>& vehicleIps) = 0;
    virtual bool removeCharge(int stationId) = 0;

    virtual bool setDetect(int stationId, const std::vector<ModuleBind>& modules,
                           int request, int actionType, int cmd) = 0;
    virtual bool removeDetect(int stationId) = 0;

    virtual bool setConnect(int stationId, const std::vector<ModuleBind>& modules,
                            int request, int actionType, int cmd) = 0;
    virtual bool removeConnect(int stationId) = 0;

    virtual bool setStop(int stationId, const std::vector<std::string>& vehicleIps) = 0;
    virtual bool removeStop(int stationId) = 0;

    virtual bool setWait(int stationId, int walkRequest) = 0;
    virtual bool removeWait(int stationId) = 0;

    // ==================== 区域操作 ====================
    virtual bool addRegion(int stationId, int regionId, const std::string& name, ERegionType type) = 0;
    virtual bool removeRegion(int stationId, int regionId) = 0;

    // ==================== 链接操作 ====================
    virtual bool addLinkedAction(int carportStationId, int actionStationId, int actionIndex) = 0;
    virtual bool removeLinkedAction(int carportStationId, int actionIndex) = 0;

    // ==================== 文件操作 ====================
    virtual bool loadFromDirectory(const std::string& dirPath) = 0;
    virtual bool saveToDirectory(const std::string& dirPath) = 0;

    // ==================== 通知 ====================
    virtual void notifyDataChanged() = 0;
    virtual void notifyStationPropertyChanged(int stationId) = 0;

    // ==================== 统计 ====================
    virtual int getStationCount() const = 0;
    virtual int getPathCount() const = 0;
    virtual std::vector<int> getAllFloorIds() const = 0;
};

/**
 * @brief 获取地图服务单例
 * @return 地图服务实例引用
 */
IMapService& mapService();

} // namespace forklift_nav

#endif // MAP_SERVICE_H
