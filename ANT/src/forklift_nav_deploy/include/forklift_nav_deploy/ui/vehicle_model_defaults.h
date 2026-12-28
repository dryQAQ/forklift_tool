/**
 * @file vehicle_model_defaults.h
 * @brief 生产环境车体模型默认值：GlobalParam.yaml 的车辆 id → 同级目录 xx.STL。
 */
#ifndef FORKLIFT_NAV_DEPLOY_VEHICLE_MODEL_DEFAULTS_H
#define FORKLIFT_NAV_DEPLOY_VEHICLE_MODEL_DEFAULTS_H

#include <QString>

namespace forklift_nav {

/** 生产环境默认模型解析结果；modelFile 为空表示不可用。 */
struct VehicleModelDefault {
  QString configFile;  ///< 实际尝试读取的 GlobalParam.yaml
  QString vehicleId;   ///< 从配置中读到的车辆 id
  QString modelFile;   ///< 解析到的 STL 绝对路径
  QString error;       ///< 失败原因（中文），成功时为空
};

/**
 * @brief 读取 GlobalParam.yaml 中的车辆 id。
 *
 * 优先读取 GLOBAL.vehicle.id，兼容顶层 id。文件缺失、解析失败或没有 id 时
 * 返回空字符串，并通过 error 返回原因。
 */
QString vehicleIdFromGlobalParam(const QString& yamlPath, QString* error = nullptr);

/**
 * @brief 在 directory 下查找 vehicleId 对应的 STL 模型。
 *
 * vehicleId 可带 .STL/.stl 扩展名；查找顺序为 <id>.STL、<id>.stl，
 * 最后按扩展名忽略大小写扫描目录。只接受普通文件（可跟随软链接）。
 * 未找到时返回空字符串。
 */
QString findVehicleModelStl(const QString& directory, const QString& vehicleId);

/** @brief 解析 GlobalParam.yaml 并查找同级目录下的车辆模型。 */
VehicleModelDefault resolveVehicleModelDefault(const QString& globalParamFile);

}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_VEHICLE_MODEL_DEFAULTS_H
