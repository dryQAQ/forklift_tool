#include "ant_ui/view/vehicle_model_state.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStringList>

namespace ant_ui
{
namespace view
{
namespace
{

/** @brief QSettings 键：与工具侧 `editor/vehicleModelFile` 完全分开，互不覆盖。 */
constexpr const char* kRemotePathKey = "vehicleModel/remotePath";
constexpr const char* kLocalPathKey = "vehicleModel/localPath";
constexpr const char* kDisplayNameKey = "vehicleModel/displayName";

/** @brief 车体统一布局下的模型目录；`fs_root=~/work` 时即 `~/work/PARAM`。 */
const QString kDefaultModelDirectory = QStringLiteral("PARAM");

QString settingsValue(const QSettings& settings, const char* key)
{
  return settings.value(QLatin1String(key)).toString().trimmed();
}

}  // namespace

VehicleModelRecord loadVehicleModelRecord(QSettings& settings)
{
  VehicleModelRecord record;
  record.remotePath = settingsValue(settings, kRemotePathKey);
  record.localPath = settingsValue(settings, kLocalPathKey);
  record.displayName = settingsValue(settings, kDisplayNameKey);
  if (record.displayName.isEmpty() && !record.remotePath.isEmpty())
  {
    // 旧记录/手改配置可能没有文件名：从车体路径推一个，日志里至少能认出是哪个模型。
    record.displayName = QFileInfo(record.remotePath).fileName();
  }
  return record;
}

void saveVehicleModelRecord(QSettings& settings, const VehicleModelRecord& record)
{
  settings.setValue(QLatin1String(kRemotePathKey), record.remotePath.trimmed());
  settings.setValue(QLatin1String(kLocalPathKey), record.localPath.trimmed());
  settings.setValue(QLatin1String(kDisplayNameKey), record.displayName.trimmed());
  settings.sync();
}

void clearVehicleModelRecord(QSettings& settings)
{
  settings.remove(QLatin1String(kRemotePathKey));
  settings.remove(QLatin1String(kLocalPathKey));
  settings.remove(QLatin1String(kDisplayNameKey));
  settings.sync();
}

bool isUsableVehicleModelCache(const QString& localPath)
{
  const QString path = localPath.trimmed();
  if (path.isEmpty())
  {
    return false;
  }
  const QFileInfo info(path);
  return info.isFile() && info.size() > 0;
}

QString normalizeVehicleSubdirectory(const QString& raw)
{
  const QString trimmed = raw.trimmed();
  if (trimmed.isEmpty())
  {
    return {};
  }
  // 与文件浏览器一致：反斜杠、绝对路径一律视为非法，宁可回退默认目录。
  if (trimmed.contains(QLatin1Char('\\')) || trimmed.startsWith(QLatin1Char('/')) ||
      QDir::isAbsolutePath(trimmed))
  {
    return {};
  }

  QStringList normalized;
  const QStringList parts = trimmed.split(QLatin1Char('/'), QString::SkipEmptyParts);
  normalized.reserve(parts.size());
  for (const QString& part : parts)
  {
    if (part == QStringLiteral("."))
    {
      continue;
    }
    if (part == QStringLiteral(".."))
    {
      return {};
    }
    normalized.append(part);
  }
  return normalized.join(QLatin1Char('/'));
}

QString vehicleModelInitialDirectory(const QString& rememberedDirectory)
{
  const QString normalized = normalizeVehicleSubdirectory(rememberedDirectory);
  return normalized.isEmpty() ? kDefaultModelDirectory : normalized;
}

QString vehicleModelDirectoryOf(const QString& remotePath)
{
  const QString normalized = normalizeVehicleSubdirectory(remotePath);
  if (normalized.isEmpty())
  {
    return {};
  }
  const int slash = normalized.lastIndexOf(QLatin1Char('/'));
  return slash < 0 ? QString() : normalized.left(slash);
}

}  // namespace view
}  // namespace ant_ui
