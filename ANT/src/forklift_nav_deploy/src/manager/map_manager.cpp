/**
 * @file map_manager.cpp
 * @brief 地图管理器实现
 */
#include "forklift_nav_deploy/manager/map_manager.h"
#include <QDebug>

namespace forklift_nav {

MapManager& MapManager::instance() {
    static MapManager instance;
    return instance;
}

MapManager::MapManager(QObject* parent) : QObject(parent) {
    // 注册回调
    mapData_.onIdChanged = [this](int oldId, int newId) {
        emit idChanged(oldId, newId);
    };
    
    mapData_.onStationDeleted = [this](int stationId) {
        emit stationDeleted(stationId);
    };
    
    mapData_.onDataChanged = [this]() {
        emit dataChanged();
    };
}

// ==================== 站点操作 ====================

int MapManager::addStation(int floor, double x, double y) {
    Station station;
    station.floor = floor;
    station.pose.position.x = x;
    station.pose.position.y = y;
    station.pose.position.z = 0.0;
    station.pose.orientation.x = 0.0;
    station.pose.orientation.y = 0.0;
    station.pose.orientation.z = 0.0;
    station.pose.orientation.w = 1.0;

    int newId = mapData_.addStation(station);
    emit stationAdded(newId);
    return newId;
}

// 【修改】支持完整四元数的添加函数
int MapManager::addStation(int floor, double x, double y, double z, double qx, double qy, double qz, double qw) {
    Station station;
    station.floor = floor;
    station.pose.position.x = x;
    station.pose.position.y = y;
    station.pose.position.z = z;
    station.pose.orientation.x = qx;
    station.pose.orientation.y = qy;
    station.pose.orientation.z = qz;
    station.pose.orientation.w = qw;

    int newId = mapData_.addStation(station);
    emit stationAdded(newId);
    return newId;
}

bool MapManager::deleteStation(int id) {
    return mapData_.deleteStation(id);
}

bool MapManager::moveStation(int id, double x, double y) {
    Station* station = mapData_.getStation(id);
    if (!station) return false;
    
    station->pose.position.x = x;
    station->pose.position.y = y;
    emit stationMoved(id);
    // 不再触发全量刷新，只触发局部更新
    return true;
}

bool MapManager::updateStationPose(int id, double x, double y, double z, 
                                   double ax, double ay, double az, double aw) {
    Station* station = mapData_.getStation(id);
    if (!station) return false;
    
    station->pose.position.x = x;
    station->pose.position.y = y;
    station->pose.position.z = z;
    station->pose.orientation.x = ax;
    station->pose.orientation.y = ay;
    station->pose.orientation.z = az;
    station->pose.orientation.w = aw;
    
    emit stationPropertyChanged(id);
    // 不再触发全量刷新，只触发局部更新
    return true;
}

bool MapManager::setStationFloor(int id, int floor) {
    Station* station = mapData_.getStation(id);
    if (!station) return false;
    
    station->floor = floor;
    emit stationPropertyChanged(id);
    // 不再触发全量刷新，只触发局部更新
    return true;
}

bool MapManager::setStationName(int id, const std::string& name) {
    Station* station = mapData_.getStation(id);
    if (!station) return false;

    // 检查名称是否与其他站点重复
    if (!name.empty() && mapData_.isStationNameExists(name, id)) {
        std::cerr << "Error: Station name '" << name << "' already exists!" << std::endl;
        emit stationNameDuplicateError(QString::fromStdString(name));
        return false;
    }

    station->name = name;
    emit stationPropertyChanged(id);
    emit dataChanged();
    return true;
}

// ==================== 路线操作 ====================

bool MapManager::addPath(int fromId, int toId, EPathType type, double speed) {
    bool success = mapData_.addPath(fromId, toId, type, speed);
    if (success) {
        emit pathAdded(fromId, toId);
    }
    return success;
}

bool MapManager::removePath(int fromId, int toId) {
    bool success = mapData_.removePath(fromId, toId);
    if (success) {
        emit pathRemoved(fromId, toId);
    }
    return success;
}

bool MapManager::updatePath(int fromId, int toId, EPathType type, double speed) {
    bool success = mapData_.updatePath(fromId, toId, type, speed);
    if (success) {
        emit pathUpdated(fromId, toId);
    }
    return success;
}

// ==================== 动作操作 ====================

bool MapManager::addAction(int stationId, EActionType type, double param) {
    Station* station = mapData_.getStation(stationId);
    if (!station) return false;
    
    station->actions.emplace_back(type, param);
    emit stationPropertyChanged(stationId);
    // 不再触发全量刷新，只触发局部更新
    return true;
}

bool MapManager::removeAction(int stationId, int actionIndex) {
    Station* station = mapData_.getStation(stationId);
    if (!station) return false;
    
    if (actionIndex < 0 || actionIndex >= static_cast<int>(station->actions.size())) {
        return false;
    }
    
    station->actions.erase(station->actions.begin() + actionIndex);
    emit stationPropertyChanged(stationId);
    // 不再触发全量刷新，只触发局部更新
    return true;
}

bool MapManager::updateAction(int stationId, int actionIndex, EActionType type, double param) {
    Station* station = mapData_.getStation(stationId);
    if (!station) return false;
    
    if (actionIndex < 0 || actionIndex >= static_cast<int>(station->actions.size())) {
        return false;
    }
    
    station->actions[actionIndex].type = type;
    station->actions[actionIndex].param = param;
    emit stationPropertyChanged(stationId);
    // 不再触发全量刷新，只触发局部更新
    return true;
}

// ==================== 特殊配置操作 ====================

bool MapManager::setCarport(int stationId, const std::string& name,
                           const std::vector<ActionItem>& actions) {
    Station* station = mapData_.getStation(stationId);
    if (!station) return false;

    // 检查库位名称是否与其他站点重复
    if (!name.empty() && mapData_.isCarportNameExists(name, stationId)) {
        std::cerr << "Error: Carport name '" << name << "' already exists!" << std::endl;
        emit carportNameDuplicateError(QString::fromStdString(name));
        return false;
    }

    station->carport = std::make_unique<CarportConfig>(name);
    station->carport->actions = actions;

    emit stationPropertyChanged(stationId);
    // 不再触发全量刷新，只触发局部更新
    return true;
}

bool MapManager::removeCarport(int stationId) {
    Station* station = mapData_.getStation(stationId);
    if (!station) return false;
    
    station->carport.reset();
    emit stationPropertyChanged(stationId);
    // 不再触发全量刷新，只触发局部更新
    return true;
}

bool MapManager::setCharge(int stationId, const std::string& chargerIp,
                          const std::vector<std::string>& vehicleIps) {
    Station* station = mapData_.getStation(stationId);
    if (!station) return false;
    
    station->charge = std::make_unique<ChargeConfig>();
    station->charge->chargerIp = chargerIp;
    station->charge->vehicleIps = vehicleIps;
    
    emit stationPropertyChanged(stationId);
    // 不再触发全量刷新，只触发局部更新
    return true;
}

bool MapManager::removeCharge(int stationId) {
    Station* station = mapData_.getStation(stationId);
    if (!station) return false;
    
    station->charge.reset();
    emit stationPropertyChanged(stationId);
    // 不再触发全量刷新，只触发局部更新
    return true;
}

bool MapManager::setDetect(int stationId, const std::vector<ModuleBind>& modules,
                           int request, int actionType, int cmd) {
    Station* station = mapData_.getStation(stationId);
    if (!station) return false;
    
    station->detect = std::make_unique<DetectConfig>();
    station->detect->modules = modules;
    station->detect->request = request;
    station->detect->actionType = actionType;
    station->detect->cmd = cmd;
    
    emit stationPropertyChanged(stationId);
    // 不再触发全量刷新，只触发局部更新
    return true;
}

bool MapManager::removeDetect(int stationId) {
    Station* station = mapData_.getStation(stationId);
    if (!station) return false;
    
    station->detect.reset();
    emit stationPropertyChanged(stationId);
    emit dataChanged();
    return true;
}

bool MapManager::setConnect(int stationId, const std::vector<ModuleBind>& modules,
                            int request, int actionType, int cmd) {
    Station* station = mapData_.getStation(stationId);
    if (!station) return false;
    
    station->connect = std::make_unique<ConnectConfig>();
    station->connect->modules = modules;
    station->connect->request = request;
    station->connect->actionType = actionType;
    station->connect->cmd = cmd;
    
    emit stationPropertyChanged(stationId);
    // 不再触发全量刷新，只触发局部更新
    return true;
}

bool MapManager::removeConnect(int stationId) {
    Station* station = mapData_.getStation(stationId);
    if (!station) return false;
    
    station->connect.reset();
    emit stationPropertyChanged(stationId);
    // 不再触发全量刷新，只触发局部更新
    return true;
}

bool MapManager::setStop(int stationId, const std::vector<std::string>& vehicleIps) {
    Station* station = mapData_.getStation(stationId);
    if (!station) return false;
    
    station->stop = std::make_unique<StopConfig>();
    station->stop->vehicleIps = vehicleIps;
    
    emit stationPropertyChanged(stationId);
    // 不再触发全量刷新，只触发局部更新
    return true;
}

bool MapManager::removeStop(int stationId) {
    Station* station = mapData_.getStation(stationId);
    if (!station) return false;
    
    station->stop.reset();
    emit stationPropertyChanged(stationId);
    // 不再触发全量刷新，只触发局部更新
    return true;
}

bool MapManager::setWait(int stationId, int walkRequest) {
    Station* station = mapData_.getStation(stationId);
    if (!station) return false;
    
    station->wait = std::make_unique<WaitConfig>(walkRequest);
    emit stationPropertyChanged(stationId);
    // 不再触发全量刷新，只触发局部更新
    return true;
}

bool MapManager::removeWait(int stationId) {
    Station* station = mapData_.getStation(stationId);
    if (!station) return false;
    
    station->wait.reset();
    emit stationPropertyChanged(stationId);
    // 不再触发全量刷新，只触发局部更新
    return true;
}

// ==================== 区域操作 ====================

bool MapManager::addRegion(int stationId, int regionId, const std::string& name, ERegionType type) {
    Station* station = mapData_.getStation(stationId);
    if (!station) return false;
    
    // 检查是否已存在
    for (const auto& region : station->regions) {
        if (region.regionId == regionId) {
            return false;
        }
    }
    
    station->regions.emplace_back(regionId, name, type);
    emit stationPropertyChanged(stationId);
    // 不再触发全量刷新，只触发局部更新
    return true;
}

bool MapManager::removeRegion(int stationId, int regionId) {
    Station* station = mapData_.getStation(stationId);
    if (!station) return false;
    
    auto it = std::remove_if(station->regions.begin(), station->regions.end(),
                             [regionId](const RegionInfo& r) { return r.regionId == regionId; });
    
    if (it != station->regions.end()) {
        station->regions.erase(it, station->regions.end());
        emit stationPropertyChanged(stationId);
        // 不再触发全量刷新，只触发局部更新
        return true;
    }
    return false;
}

// ==================== 链接操作 ====================

bool MapManager::addLinkedAction(int carportStationId, int actionStationId, int actionIndex) {
    Station* station = mapData_.getStation(carportStationId);
    if (!station) return false;
    
    station->linkedActions.emplace_back(actionStationId, actionIndex);
    emit stationPropertyChanged(carportStationId);
    // 不再触发全量刷新，只触发局部更新
    return true;
}

bool MapManager::removeLinkedAction(int carportStationId, int actionIndex) {
    Station* station = mapData_.getStation(carportStationId);
    if (!station) return false;
    
    if (actionIndex < 0 || actionIndex >= static_cast<int>(station->linkedActions.size())) {
        return false;
    }
    
    station->linkedActions.erase(station->linkedActions.begin() + actionIndex);
    emit stationPropertyChanged(carportStationId);
    // 不再触发全量刷新，只触发局部更新
    return true;
}

// ==================== 文件操作 ====================

bool MapManager::loadFromDirectory(const std::string& dirPath) {
    const bool success = txtLoader_.loadFromDirectory(dirPath, mapData_);
    if (success) {
        mapData_.buildIndex();
    }
    
    if (success) {
        currentMapPath_ = dirPath;
        if (mapData_.mapName.empty()) {
            mapData_.mapName = dirPath.substr(dirPath.find_last_of('/') + 1);
        }
        emit loadSuccess(QString::fromStdString(mapData_.mapName));
    } else {
        emit loadFailed(QString::fromStdString("Failed to load from: " + dirPath));
    }
    
    return success;
}

bool MapManager::saveToDirectory(const std::string& dirPath) {
    const bool success = txtLoader_.saveToDirectory(dirPath, mapData_);
    
    if (success) {
        emit saveSuccess(QString::fromStdString(dirPath));
    } else {
        emit saveFailed(QString::fromStdString("Failed to save to: " + dirPath));
    }
    
    return success;
}

bool MapManager::saveAsTxtDirectory(const std::string& dirPath) {
    bool success = txtLoader_.saveToDirectory(dirPath, mapData_);
    if (success) {
        emit saveSuccess(QString::fromStdString(dirPath));
    } else {
        emit saveFailed(QString::fromStdString("Failed to save TXT to: " + dirPath));
    }
    return success;
}

} // namespace forklift_nav
