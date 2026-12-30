#include "forklift_nav_deploy/ui/signal_config_paths.h"
#include "forklift_nav_deploy/utils/path_utils.h"

#include <QDir>
#include <QFileInfo>
#include <QVector>
#include <ros/node_handle.h>
#include <ros/package.h>

namespace forklift_nav {
namespace {

SignalConfigPaths sourcePaths(const QString& root) {
  return {QDir(root).absoluteFilePath("signal_controller/config/signal_outputs_light_strip.yaml"),
          QDir(root).absoluteFilePath("business_status/config/legacy_state_constraints.yaml")};
}

SignalConfigPaths isolatedPaths(const QString& prefix) {
  return {QDir(prefix).absoluteFilePath("signal_controller/share/signal_controller/config/signal_outputs_light_strip.yaml"),
          QDir(prefix).absoluteFilePath("business_status/share/business_status/config/legacy_state_constraints.yaml")};
}

bool exists(const SignalConfigPaths& paths) {
  return QFileInfo(paths.outputs).isFile() && QFileInfo(paths.constraints).isFile();
}

}  // namespace

SignalConfigPaths findDefaultSignalConfigPaths(const QString& packageDirectory, const QString& homeDirectory) {
  QVector<SignalConfigPaths> candidates;
  if (!packageDirectory.isEmpty()) {
    QDir package(packageDirectory);
    QDir ancestor(package);
    QString workspace, install;
    do {
      if (QFileInfo(ancestor.filePath(".colcon_install_layout")).isFile()) {
        install = ancestor.absolutePath();
        QDir parent(ancestor);
        parent.cdUp();
        workspace = parent.absolutePath();
        break;
      }
      if (QFileInfo(ancestor.filePath("src/forklift_nav_deploy/package.xml")).isFile() ||
          QFileInfo(ancestor.filePath(".catkin_workspace")).isFile()) {
        workspace = ancestor.absolutePath();
        install = ancestor.filePath("install");
        break;
      }
    } while (ancestor.cdUp());
    if (!workspace.isEmpty()) candidates.push_back(sourcePaths(QDir(workspace).filePath("src")));
    QDir sibling(package);
    sibling.cdUp();
    candidates.push_back(sourcePaths(sibling.absolutePath()));
    if (!install.isEmpty()) {
      candidates.push_back(sourcePaths(QDir(install).filePath("share")));
      candidates.push_back(isolatedPaths(install));
    } else {
      QDir prefix(package);
      do { candidates.push_back(isolatedPaths(prefix.absolutePath())); } while (prefix.cdUp());
    }
  }
  const auto home = sourcePaths(QDir(homeDirectory).filePath("work/signal_control_ws/src"));
  candidates.push_back(home);
  for (const auto& candidate : candidates) if (exists(candidate)) return candidate;
  return candidates.isEmpty() ? home : candidates.first();
}

SignalConfigPaths resolveSignalConfigPaths() {
  SignalConfigPaths paths = findDefaultSignalConfigPaths(
      QString::fromStdString(ros::package::getPath("forklift_nav_deploy")), QDir::homePath());
  ros::NodeHandle privateNode("~");
  std::string configured;
  if (privateNode.getParam("signal_outputs_file", configured) && !configured.empty())
    paths.outputs = expandHomePath(QString::fromStdString(configured));
  configured.clear();
  if (privateNode.getParam("state_constraints_file", configured) && !configured.empty())
    paths.constraints = expandHomePath(QString::fromStdString(configured));
  return paths;
}

}  // namespace forklift_nav
