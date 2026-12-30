/**
 * @file vehicle_model_defaults.cpp
 */
#include "forklift_nav_deploy/ui/vehicle_model_defaults.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>

#include <algorithm>
#include <vector>

namespace forklift_nav {

QString findDefaultVehicleModelStl(const QString& directory) {
  const QDir dir(directory);
  if (!dir.exists()) return {};

  std::vector<QFileInfo> candidates;
  for (const QFileInfo& entry : dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot, QDir::Name)) {
    if (entry.suffix().compare(QLatin1String("stl"), Qt::CaseInsensitive) != 0) continue;
    candidates.push_back(entry);
  }
  if (candidates.empty()) return {};

  std::stable_sort(candidates.begin(), candidates.end(),
                   [](const QFileInfo& left, const QFileInfo& right) {
                     if (left.lastModified() != right.lastModified())
                       return left.lastModified() > right.lastModified();
                     return left.fileName() < right.fileName();
                   });
  return candidates.front().absoluteFilePath();
}

VehicleModelDefault resolveVehicleModelDefault(const QString& directory) {
  VehicleModelDefault result;
  result.directory = QDir::cleanPath(directory.trimmed());
  if (result.directory.isEmpty()) {
    result.error = QStringLiteral("未配置车辆模型目录");
    return result;
  }

  if (!QFileInfo(result.directory).isDir()) {
    result.error = QStringLiteral("找不到车辆模型目录：%1").arg(result.directory);
    return result;
  }

  result.modelFile = findDefaultVehicleModelStl(result.directory);
  if (result.modelFile.isEmpty())
    result.error = QStringLiteral("%1 下没有 *.STL 模型文件").arg(result.directory);
  return result;
}

}  // namespace forklift_nav
