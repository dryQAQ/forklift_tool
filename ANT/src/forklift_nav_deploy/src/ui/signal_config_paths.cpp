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

/**
 * @brief 车体统一布局（v2.2.14 起）：<workspace>/config/sensor 下的两份部署配置。
 *
 * ant_ui 不经过 roslaunch，私有参数不会生效；没有其他候选时默认就落到这里，
 * 与 forklift_nav_editor.launch 和 bus.yaml 的默认值保持一致。
 */
SignalConfigPaths vehicleWorkspacePaths(const QString& workspace) {
  return {QDir(workspace).absoluteFilePath("config/sensor/signal_outputs_light_strip.yaml"),
          QDir(workspace).absoluteFilePath("config/sensor/legacy_state_constraints.yaml")};
}

bool exists(const SignalConfigPaths& paths) {
  return QFileInfo(paths.outputs).isFile() && QFileInfo(paths.constraints).isFile();
}

}  // namespace

SignalConfigPaths findDefaultSignalConfigPaths(const QString& packageDirectory, const QString& homeDirectory) {
  // 车体上运行（或本机有该目录）时优先使用车体统一布局；显式私有参数仍由
  // resolveSignalConfigPaths() 覆盖。
  const QString home = homeDirectory.isEmpty() ? QDir::homePath() : homeDirectory;
  const SignalConfigPaths vehicleHome = vehicleWorkspacePaths(QDir(home).filePath("work/workspace"));
  if (exists(vehicleHome)) return vehicleHome;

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
  // 旧布局仍兼容：~/work/signal_control_ws/src 下的一对配置。
  candidates.push_back(sourcePaths(QDir(home).filePath("work/signal_control_ws/src")));
  for (const auto& candidate : candidates) if (exists(candidate)) return candidate;
  // 都找不到时仍返回车体统一布局：对话框默认显示 ~/work/workspace/config/sensor/...，
  // 不再是包目录或构建目录旁的猜测路径。
  return vehicleHome;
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
