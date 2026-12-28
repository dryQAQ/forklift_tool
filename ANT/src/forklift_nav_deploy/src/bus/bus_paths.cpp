#include "forklift_nav_deploy/bus/bus_paths.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

#include <ros/package.h>

#include <fstream>

#include "forklift_nav_deploy/bus/topic_table.h"

namespace forklift_nav {
namespace bus {

QString busUserConfigPath() {
  const QString base = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
  if (base.isEmpty()) return {};
  return base + QStringLiteral("/forklift_nav_deploy/bus.yaml");
}

QString busPackageConfigPath() {
  const std::string packagePath = ros::package::getPath("forklift_nav_deploy");
  if (packagePath.empty()) return {};
  return QString::fromStdString(packagePath) + QStringLiteral("/config/bus.yaml");
}

QString busEffectiveConfigPath() {
  const QString user = busUserConfigPath();
  if (!user.isEmpty() && QFileInfo::exists(user)) return user;
  return busPackageConfigPath();
}

bool saveUserBusConfig(const std::string& yamlText, QString* error) {
  const QString path = busUserConfigPath();
  if (path.isEmpty()) {
    if (error) *error = QStringLiteral("无法确定用户配置目录");
    return false;
  }

  // 先校验，避免把坏配置落盘导致网关下次启动失败。
  TopicTable candidate;
  QString configError;
  if (!candidate.loadFromText(yamlText, &configError)) {
    if (error) *error = configError;
    return false;
  }

  const QFileInfo info(path);
  if (!info.dir().exists() && !QDir().mkpath(info.dir().absolutePath())) {
    if (error) *error = QStringLiteral("无法创建目录 %1").arg(info.dir().absolutePath());
    return false;
  }

  const QString tempPath = path + QStringLiteral(".tmp");
  {
    std::ofstream out(tempPath.toStdString(), std::ios::trunc);
    if (!out) {
      if (error) *error = QStringLiteral("无法写入 %1").arg(tempPath);
      return false;
    }
    out << yamlText;
  }

  const QString backupPath = path + QStringLiteral(".bak");
  if (QFileInfo::exists(backupPath)) QFile::remove(backupPath);
  if (QFileInfo::exists(path) && !QFile::rename(path, backupPath)) {
    QFile::remove(tempPath);
    if (error) *error = QStringLiteral("无法备份旧配置 %1").arg(path);
    return false;
  }
  if (!QFile::rename(tempPath, path)) {
    QFile::remove(tempPath);
    if (error) *error = QStringLiteral("无法替换配置文件 %1").arg(path);
    return false;
  }
  return true;
}

}  // namespace bus
}  // namespace forklift_nav
