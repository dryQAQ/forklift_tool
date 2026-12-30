/**
 * @file vehicle_model_defaults.h
 * @brief 生产环境车体模型默认值：直接扫描车辆参数目录下的 STL 模型。
 */
#ifndef FORKLIFT_NAV_DEPLOY_VEHICLE_MODEL_DEFAULTS_H
#define FORKLIFT_NAV_DEPLOY_VEHICLE_MODEL_DEFAULTS_H

#include <QString>

namespace forklift_nav {

/** 生产环境默认模型解析结果；modelFile 为空表示不可用。 */
struct VehicleModelDefault {
  QString directory;   ///< 实际扫描的模型目录
  QString modelFile;   ///< 选中的 STL 绝对路径
  QString error;       ///< 失败原因（中文），成功时为空
};

/**
 * @brief 在 directory 下挑选默认车体模型。
 *
 * 只扫描该目录（不递归）的 *.stl/*.STL 普通文件：
 * - 只有一个候选时直接使用；
 * - 多个候选时取最后修改时间最新的一个（时间相同按文件名排序保证结果稳定）。
 * 目录不存在或没有 STL 时返回空字符串。
 */
QString findDefaultVehicleModelStl(const QString& directory);

/** @brief 按上面的规则解析默认模型，并给出目录与失败原因。 */
VehicleModelDefault resolveVehicleModelDefault(const QString& directory);

}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_VEHICLE_MODEL_DEFAULTS_H
