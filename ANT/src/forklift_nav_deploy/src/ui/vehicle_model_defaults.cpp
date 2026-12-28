/**
 * @file vehicle_model_defaults.cpp
 */
#include "forklift_nav_deploy/ui/vehicle_model_defaults.h"

#include <QDir>
#include <QFileInfo>
#include <QStringList>

#include <yaml-cpp/yaml.h>

namespace forklift_nav {
namespace {

void setError(QString* error, const QString& message) {
  if (error) *error = message;
}

QString scalarText(const YAML::Node& node) {
  if (!node || !node.IsScalar()) return {};
  try {
    return QString::fromStdString(node.as<std::string>()).trimmed();
  } catch (const YAML::Exception&) {
    return {};
  }
}

}  // namespace

QString vehicleIdFromGlobalParam(const QString& yamlPath, QString* error) {
  if (error) error->clear();
  if (yamlPath.trimmed().isEmpty()) {
    setError(error, QStringLiteral("未配置 GlobalParam.yaml 路径"));
    return {};
  }

  const QFileInfo config(yamlPath);
  if (!config.isFile()) {
    setError(error, QStringLiteral("找不到配置文件：%1").arg(yamlPath));
    return {};
  }

  YAML::Node root;
  try {
    root = YAML::LoadFile(config.absoluteFilePath().toStdString());
  } catch (const std::exception& failure) {
    setError(error, QStringLiteral("解析 %1 失败：%2")
                        .arg(config.absoluteFilePath(), QString::fromStdString(failure.what())));
    return {};
  }

  QString id = scalarText(root["GLOBAL"]["vehicle"]["id"]);
  if (id.isEmpty()) id = scalarText(root["id"]);
  if (id.isEmpty()) {
    setError(error, QStringLiteral("%1 中没有 GLOBAL.vehicle.id").arg(config.absoluteFilePath()));
    return {};
  }
  return id;
}

QString findVehicleModelStl(const QString& directory, const QString& vehicleId) {
  // id 按文件名处理，避免配置内容把查找范围带到 PARAM 目录之外。
  const QString id = QFileInfo(vehicleId.trimmed()).fileName();
  if (id.isEmpty() || id == QLatin1String(".") || id == QLatin1String("..")) return {};

  const QDir dir(directory);
  if (!dir.exists()) return {};

  QString stem = id;
  if (QFileInfo(id).suffix().compare(QLatin1String("stl"), Qt::CaseInsensitive) == 0) {
    stem = QFileInfo(id).completeBaseName();
  }
  if (stem.isEmpty()) return {};

  for (const QString& name : {stem + QStringLiteral(".STL"), stem + QStringLiteral(".stl")}) {
    const QFileInfo candidate(dir.filePath(name));
    if (candidate.isFile()) return candidate.absoluteFilePath();
  }

  for (const QFileInfo& entry : dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot)) {
    if (entry.suffix().compare(QLatin1String("stl"), Qt::CaseInsensitive) != 0) continue;
    if (entry.completeBaseName().compare(stem, Qt::CaseInsensitive) == 0)
      return entry.absoluteFilePath();
  }
  return {};
}

VehicleModelDefault resolveVehicleModelDefault(const QString& globalParamFile) {
  VehicleModelDefault result;
  result.configFile = QDir::cleanPath(globalParamFile.trimmed());
  result.vehicleId = vehicleIdFromGlobalParam(result.configFile, &result.error);
  if (result.vehicleId.isEmpty()) return result;

  const QString directory = QFileInfo(result.configFile).absolutePath();
  result.modelFile = findVehicleModelStl(directory, result.vehicleId);
  if (result.modelFile.isEmpty()) {
    result.error = QStringLiteral("在 %1 下找不到车辆模型 %2.STL")
                       .arg(directory, result.vehicleId);
  }
  return result;
}

}  // namespace forklift_nav
