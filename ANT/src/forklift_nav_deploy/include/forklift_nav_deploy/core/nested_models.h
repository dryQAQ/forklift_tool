/**
 * @file nested_models.h
 * @brief 嵌套数据结构定义
 */
#ifndef NESTED_MODELS_H
#define NESTED_MODELS_H

#include <string>
#include <vector>
#include <memory>
#include "forklift_nav_deploy/core/enums.h"

namespace forklift_nav {

/**
 * @brief 单条路线
 */
struct OutgoingPath {
    int toStationId;          // 目标站点ID
    EPathType type;           // 路线类型
    double speed;             // 限速 (km/h)
    int sourceOrder;          // initpaths.txt 中的原始行序；新建路径为 -1

    OutgoingPath() : toStationId(-1), type(EPathType::NORMAL), speed(20.0), sourceOrder(-1) {}
    OutgoingPath(int toId, EPathType t, double spd)
        : toStationId(toId), type(t), speed(spd), sourceOrder(-1) {}

    bool operator==(const OutgoingPath& other) const {
        return toStationId == other.toStationId
            && type == other.type
            && speed == other.speed
            && sourceOrder == other.sourceOrder;
    }
    bool operator!=(const OutgoingPath& other) const { return !(*this == other); }
};

/**
 * @brief 单个动作
 */
struct ActionItem {
    EActionType type;         // 动作类型
    double param;              // 动作参数

    ActionItem() : type(EActionType::LIFT), param(0.0) {}
    ActionItem(EActionType t, double p) : type(t), param(p) {}

    bool operator==(const ActionItem& other) const {
        return type == other.type && param == other.param;
    }
    bool operator!=(const ActionItem& other) const { return !(*this == other); }
};

/**
 * @brief 库位配置
 */
struct CarportConfig {
    std::string name;          // 库位名称
    std::string code;          // 库位编码（TXT carports.txt 第 1 列）
    std::vector<ActionItem> actions; // 动作序列
    double width;              // 通道宽度 (0.0为标准库位，无动作)

    CarportConfig() : width(0.0) {}
    explicit CarportConfig(const std::string& n) : name(n), code(n), width(0.0) {}

    bool operator==(const CarportConfig& other) const {
        return name == other.name && code == other.code
            && actions == other.actions && width == other.width;
    }
    bool operator!=(const CarportConfig& other) const { return !(*this == other); }
};

/**
 * @brief 充电配置
 */
struct ChargeConfig {
    std::string chargerIp;             // 充电桩IP
    std::vector<std::string> vehicleIps; // 绑定车辆IP列表

    ChargeConfig() {}

    bool operator==(const ChargeConfig& other) const {
        return chargerIp == other.chargerIp && vehicleIps == other.vehicleIps;
    }
    bool operator!=(const ChargeConfig& other) const { return !(*this == other); }
};

/**
 * @brief 模块绑定项
 */
struct ModuleBind {
    std::string code;          // 模块编码
    int type;                  // 类型

    ModuleBind() : type(0) {}
    ModuleBind(const std::string& c, int t) : code(c), type(t) {}

    bool operator==(const ModuleBind& other) const {
        return code == other.code && type == other.type;
    }
    bool operator!=(const ModuleBind& other) const { return !(*this == other); }
};

/**
 * @brief 识别点配置
 */
struct DetectConfig {
    std::vector<ModuleBind> modules;  // 绑定的模块列表
    int request;              // 请求 (0开启, 1关闭)
    int actionType;           // 动作类型
    int cmd;                  // 动作指令

    DetectConfig() : request(0), actionType(0), cmd(0) {}

    bool operator==(const DetectConfig& other) const {
        return modules == other.modules && request == other.request
            && actionType == other.actionType && cmd == other.cmd;
    }
    bool operator!=(const DetectConfig& other) const { return !(*this == other); }
};

/**
 * @brief 对接点配置
 */
struct ConnectConfig {
    std::vector<ModuleBind> modules;  // 绑定的模块列表
    int request;              // 请求 (0开启, 1关闭)
    int actionType;           // 动作类型
    int cmd;                  // 动作指令

    ConnectConfig() : request(0), actionType(0), cmd(0) {}

    bool operator==(const ConnectConfig& other) const {
        return modules == other.modules && request == other.request
            && actionType == other.actionType && cmd == other.cmd;
    }
    bool operator!=(const ConnectConfig& other) const { return !(*this == other); }
};

/**
 * @brief 停止点配置
 */
struct StopConfig {
    std::vector<std::string> vehicleIps; // 绑定车辆IP列表

    StopConfig() {}

    bool operator==(const StopConfig& other) const {
        return vehicleIps == other.vehicleIps;
    }
    bool operator!=(const StopConfig& other) const { return !(*this == other); }
};

/**
 * @brief 等待点配置
 */
struct WaitConfig {
    int walkRequest;          // 行走请求

    WaitConfig() : walkRequest(0) {}
    explicit WaitConfig(int req) : walkRequest(req) {}

    bool operator==(const WaitConfig& other) const {
        return walkRequest == other.walkRequest;
    }
    bool operator!=(const WaitConfig& other) const { return !(*this == other); }
};

/**
 * @brief 库位与动作点链接
 */
struct LinkedAction {
    int actionStationId;      // 动作点ID
    int actionIndex;          // 动作序号

    LinkedAction() : actionStationId(-1), actionIndex(0) {}
    LinkedAction(int stationId, int idx) : actionStationId(stationId), actionIndex(idx) {}

    bool operator==(const LinkedAction& other) const {
        return actionStationId == other.actionStationId && actionIndex == other.actionIndex;
    }
    bool operator!=(const LinkedAction& other) const { return !(*this == other); }
};

/**
 * @brief 区域信息
 */
struct RegionInfo {
    int regionId;             // 区域ID
    std::string name;         // 区域名称
    ERegionType type;         // 区域类型 (node/zone)

    RegionInfo() : regionId(-1), type(ERegionType::NODE) {}
    RegionInfo(int id, const std::string& n, ERegionType t)
        : regionId(id), name(n), type(t) {}

    bool operator==(const RegionInfo& other) const {
        return regionId == other.regionId && name == other.name && type == other.type;
    }
    bool operator!=(const RegionInfo& other) const { return !(*this == other); }
};

} // namespace forklift_nav

#endif // NESTED_MODELS_H
