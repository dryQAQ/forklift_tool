/**
 * @file map_manager.h
 * @brief 地图管理器
 * 
 * 实现 IMapService 接口，提供地图数据的统一管理。
 * 采用单例模式，全局唯一访问点。
 */
#ifndef MAP_MANAGER_H
#define MAP_MANAGER_H

#include <memory>
#include <string>
#include <QObject>
#include <QString>
#include "forklift_nav_deploy/core/map_data.h"
#include "forklift_nav_deploy/loader/txt_loader.h"
#include "forklift_nav_deploy/manager/map_service.h"
#include "forklift_nav_deploy/core/nested_models.h"

namespace forklift_nav {

/**
 * @brief 地图管理器
 * 
 * 实现 IMapService 接口，提供地图数据的统一管理。
 * 封装 MapData 和 TxtLoader，通过 Qt 信号槽通知 UI 更新。
 * 
 * @note 信号定义在此类中，UI层应连接 MapManager::instance() 的信号。
 */
class MapManager : public QObject, public IMapService {
    Q_OBJECT

public:
    static MapManager& instance();
    explicit MapManager(QObject* parent = nullptr);
    ~MapManager() override = default;

    // ==================== IMapService 接口实现 ====================

    // 数据访问
    MapData* getData() override { return &mapData_; }
    const MapData* getData() const override { return &mapData_; }

    Station* getStation(int id) override { return mapData_.getStation(id); }
    const Station* getStation(int id) const override { return mapData_.getStation(id); }

    std::vector<Station*> getStationsOnFloor(int floor) override {
        return mapData_.getStationsOnFloor(floor);
    }

    // 站点操作
    int addStation(int floor, double x, double y) override;
    // 【修改】支持完整四元数的添加函数
    int addStation(int floor, double x, double y, double z, double qx, double qy, double qz, double qw) override;
    bool deleteStation(int id) override;
    bool moveStation(int id, double x, double y) override;
    bool updateStationPose(int id, double x, double y, double z,
                          double ax, double ay, double az, double aw) override;
    bool setStationFloor(int id, int floor) override;
    bool setStationName(int id, const std::string& name) override;

    // 路线操作
    bool addPath(int fromId, int toId, EPathType type, double speed) override;
    bool removePath(int fromId, int toId) override;
    bool updatePath(int fromId, int toId, EPathType type, double speed) override;

    // 动作操作
    bool addAction(int stationId, EActionType type, double param) override;
    bool removeAction(int stationId, int actionIndex) override;
    bool updateAction(int stationId, int actionIndex, EActionType type, double param) override;

    // 特殊配置操作
    bool setCarport(int stationId, const std::string& name,
                   const std::vector<ActionItem>& actions) override;
    bool removeCarport(int stationId) override;

    bool setCharge(int stationId, const std::string& chargerIp,
                  const std::vector<std::string>& vehicleIps) override;
    bool removeCharge(int stationId) override;

    bool setDetect(int stationId, const std::vector<ModuleBind>& modules,
                  int request, int actionType, int cmd) override;
    bool removeDetect(int stationId) override;

    bool setConnect(int stationId, const std::vector<ModuleBind>& modules,
                   int request, int actionType, int cmd) override;
    bool removeConnect(int stationId) override;

    bool setStop(int stationId, const std::vector<std::string>& vehicleIps) override;
    bool removeStop(int stationId) override;

    bool setWait(int stationId, int walkRequest) override;
    bool removeWait(int stationId) override;

    // 区域操作
    bool addRegion(int stationId, int regionId, const std::string& name, ERegionType type) override;
    bool removeRegion(int stationId, int regionId) override;

    // 链接操作
    bool addLinkedAction(int carportStationId, int actionStationId, int actionIndex) override;
    bool removeLinkedAction(int carportStationId, int actionIndex) override;

    // 文件操作
    bool loadFromDirectory(const std::string& dirPath) override;
    bool saveToDirectory(const std::string& dirPath) override;
    bool saveAsTxtDirectory(const std::string& dirPath);

    // 通知
    void notifyDataChanged() override {
        mapData_.onDataChanged();
        emit dataChanged();
    }
    // 局部更新：只通知特定站点的属性变化，不触发全量刷新
    void notifyStationPropertyChanged(int stationId) override {
        emit stationPropertyChanged(stationId);
    }
    // 路径删除通知：用于局部更新，删除指定路径标记
    void notifyPathsRemoved(const std::vector<std::pair<int, int>>& paths) {
        emit pathsRemoved(paths);
    }
    // 路径添加通知：用于局部更新，添加路径标记
    void notifyPathsAdded(const std::vector<std::pair<int, int>>& paths) {
        emit pathsAdded(paths);
    }
    // 站点添加通知：用于局部更新，添加站点标记
    void notifyStationsAdded(const std::vector<int>& stationIds) {
        emit stationsAdded(stationIds);
    }

    // 统计
    int getStationCount() const override { return mapData_.getStationCount(); }
    int getPathCount() const override { return mapData_.getPathCount(); }
    std::vector<int> getAllFloorIds() const override { return mapData_.getAllFloorIds(); }

    // 获取当前地图路径
    std::string getCurrentMapPath() const { return currentMapPath_; }

signals:
    // ==================== 数据变更信号 ====================
    void dataChanged();
    void stationAdded(int stationId);
    void stationDeleted(int stationId);
    void stationMoved(int stationId);
    void stationPropertyChanged(int stationId);
    void pathAdded(int fromId, int toId);
    void pathRemoved(int fromId, int toId);
    void pathUpdated(int fromId, int toId);
    // 批量路径删除信号
    void pathsRemoved(const std::vector<std::pair<int, int>>& paths);
    // 批量路径添加信号
    void pathsAdded(const std::vector<std::pair<int, int>>& paths);
    // 批量站点添加信号
    void stationsAdded(const std::vector<int>& stationIds);
    void idChanged(int oldId, int newId);
    void loadSuccess(const QString& mapName);
    void loadFailed(const QString& error);
    void saveSuccess(const QString& path);
    void saveFailed(const QString& error);
    void stationNameDuplicateError(const QString& stationName);
    void carportNameDuplicateError(const QString& carportName);

private:
    MapManager(const MapManager&) = delete;
    MapManager& operator=(const MapManager&) = delete;

    MapData mapData_;
    TxtLoader txtLoader_;
    std::string currentMapPath_;
};

} // namespace forklift_nav

#endif // MAP_MANAGER_H
