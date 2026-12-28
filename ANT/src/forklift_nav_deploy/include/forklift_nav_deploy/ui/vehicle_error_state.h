#ifndef FORKLIFT_NAV_DEPLOY_VEHICLE_ERROR_STATE_H
#define FORKLIFT_NAV_DEPLOY_VEHICLE_ERROR_STATE_H

#include <QByteArray>
#include <QDateTime>
#include <QHash>
#include <QString>

namespace forklift_nav {

enum class VehicleErrorLevel { Disconnected, Normal, Warning, Error, Unknown };

struct VehicleErrorState {
  bool connected = false;
  QString code;
  VehicleErrorLevel level = VehicleErrorLevel::Disconnected;
  QString alertLevel;
  QString name;
  QString description;
  QString source;
  QDateTime receivedAt;
};

/** @brief 声光输出配置里的一个状态定义（不含 ROS 依赖）。 */
struct VehicleErrorDefinition {
  QString alertLevel;
  QString name;
  QString description;
  QString source;
};

/** @brief 从 YAML 解析出的定义表；configError 非空表示整份配置不可用。 */
struct VehicleErrorCatalog {
  QHash<QString, VehicleErrorDefinition> definitions;
  QString configError;
};

/**
 * @brief 解析声光输出配置字节。
 *
 * 解析与校验规则与车体工具一致：`outputs.<code>.description` 是状态名和错误
 * 信息，报警等级由 code 第 4 个字符决定（2=ERROR、1=WARNING、其他=NORMAL）。
 * 解析/校验失败时 definitions 为空，configError 给出可直接显示的中文原因。
 */
VehicleErrorCatalog makeVehicleErrorCatalog(const QByteArray& yamlBytes);

/**
 * @brief 按当前连接状态、code 和定义表解析界面显示字段。
 *
 * 规则与 VehicleErrorMonitor 相同：未连接/超时清空 code；空 code 为正常
 * “无激活状态”；配置不可用为“声光配置错误”；未登记 code 为 UNKNOWN。
 * receivedAt 由调用方维护，本函数不修改它。
 */
VehicleErrorState resolveVehicleErrorState(bool connected, const QString& code,
                                          const VehicleErrorCatalog& catalog,
                                          qint64 staleTimeoutMs = 2000);

}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_VEHICLE_ERROR_STATE_H
