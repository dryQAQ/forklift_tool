/**
 * @file enums.h
 * @brief 枚举定义
 */
#ifndef ENUMS_H
#define ENUMS_H

#include <string>

namespace forklift_nav {

/**
 * @brief 路线类型
 */
enum class EPathType : int {
    NORMAL      = 0,    // 正常
    NO_AVOID    = 1,    // 不避让
    REVERSE     = 2,    // 倒车
    RAMP        = 4     // 坡道
};

/**
 * @brief 动作类型
 */
enum class EActionType : int {
    LIFT        = 0,    // 抬升
    LOWER       = 1     // 下降
};

/**
 * @brief 关联区域类型
 */
enum class ERegionType {
    NODE        = 0,   // 关联点
    ZONE        = 1,   // 关联区域
    COMMON      = 2    // 公共区域
};

/**
 * @brief 编辑模式
 */
enum class EditMode {
    SELECT      = 0,   // 选择
    BOX_SELECT  = 1,   // 框选
    ADD_STATION = 2,   // 添加站点
    DRAW_PATH   = 3,   // 画路线
    DELETE      = 4    // 删除
};

/**
 * @brief 工具函数
 */
struct EnumHelper {
    static std::string pathTypeToString(EPathType type) {
        switch (type) {
            case EPathType::NORMAL:   return "正常";
            case EPathType::NO_AVOID: return "不避让";
            case EPathType::REVERSE:  return "倒车";
            case EPathType::RAMP:     return "坡道";
            default:                  return "未知";
        }
    }

    static EPathType stringToPathType(const std::string& str) {
        if (str == "正常" || str == "0")  return EPathType::NORMAL;
        if (str == "不避让" || str == "1") return EPathType::NO_AVOID;
        if (str == "倒车" || str == "2")  return EPathType::REVERSE;
        if (str == "坡道" || str == "4")  return EPathType::RAMP;
        return EPathType::NORMAL;
    }

    static std::string actionTypeToString(EActionType type) {
        switch (type) {
            case EActionType::LIFT:  return "抬升";
            case EActionType::LOWER: return "下降";
            default:                 return "未知";
        }
    }

    static EActionType stringToActionType(const std::string& str) {
        if (str == "抬升" || str == "0")  return EActionType::LIFT;
        if (str == "下降" || str == "1") return EActionType::LOWER;
        return EActionType::LIFT;
    }

    static std::string regionTypeToString(ERegionType type) {
        switch (type) {
            case ERegionType::NODE: return "node";
            case ERegionType::ZONE: return "zone";
            case ERegionType::COMMON: return "common";
            default:                return "unknown";
        }
    }

    static ERegionType stringToRegionType(const std::string& str) {
        if (str == "node" || str == "0") return ERegionType::NODE;
        if (str == "zone" || str == "1") return ERegionType::ZONE;
        if (str == "common" || str == "2") return ERegionType::COMMON;
        return ERegionType::NODE;
    }
};

} // namespace forklift_nav

#endif // ENUMS_H
