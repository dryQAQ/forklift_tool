#include <QApplication>
#include <QEvent>
#include <QDir>
#include <QFileInfo>
#include <ros/ros.h>
#include <ros/package.h>
#include "forklift_perception_console/main_window.h"
#include "forklift_perception_console/point_cloud_topics.h"
#include "forklift_perception_console/vehicle_model.h"

namespace {
// 消费整个应用的滚轮事件，包含弹窗、下拉列表和 RViz。 / Consume wheel events application-wide.
class WheelBlocker final : public QObject {
 protected:
  bool eventFilter(QObject* receiver, QEvent* event) override {
    if (event->type() == QEvent::Wheel) {
      event->accept();
      return true;
    }
    return QObject::eventFilter(receiver, event);
  }
};
}

int main(int argc, char** argv) {
  ros::init(argc, argv, "forklift_perception_console");
  QApplication application(argc, argv);
  WheelBlocker wheelBlocker;
  application.installEventFilter(&wheelBlocker);
  ros::NodeHandle privateNode("~");
  std::string configRoot;
  std::string vehicleModelPath;
  std::string routeWaypointsTopic;
  std::string adminPassword;
  privateNode.param<std::string>("config_root", configRoot, "");
  privateNode.param<std::string>("vehicle_model_path", vehicleModelPath, "");
  privateNode.param<std::string>("route_waypoints_topic", routeWaypointsTopic,
                                 "/task/route/local/path");
  privateNode.param<std::string>("admin_password", adminPassword, "");
  forklift_perception_console::VehicleModel vehicleModel;
  QString vehicleModelError;
  QString vehicleModelFile = QString::fromStdString(vehicleModelPath).trimmed();
  if (vehicleModelFile.isEmpty()) {
    vehicleModelFile = QDir::home().filePath("work/PARAM/vehicle_model.yaml");
  } else if (QFileInfo(vehicleModelFile).isRelative()) {
    const QString packagePath = QString::fromStdString(ros::package::getPath("forklift_perception_console"));
    vehicleModelFile = packagePath.isEmpty()
        ? QString()
        : QDir(packagePath).filePath(vehicleModelFile);
  }
  if (vehicleModelFile.isEmpty()) {
    vehicleModelError = QStringLiteral("车辆参数文件路径为空，且无法解析 forklift_perception_console 包路径");
  } else if (!QFileInfo::exists(vehicleModelFile)) {
    vehicleModelError = QStringLiteral("车辆参数文件不存在：%1").arg(vehicleModelFile);
  } else if (!QFileInfo(vehicleModelFile).isReadable()) {
    vehicleModelError = QStringLiteral("车辆参数文件不可读：%1").arg(vehicleModelFile);
  } else if (!forklift_perception_console::VehicleModelLoader::loadFile(
                 vehicleModelFile, vehicleModel, vehicleModelError)) {
    vehicleModelError = QStringLiteral("无法加载 %1: %2").arg(vehicleModelFile, vehicleModelError);
  }
  forklift_perception_console::MainWindow window(
      QString::fromStdString(configRoot),
      vehicleModel, vehicleModelError,
      QString::fromStdString(routeWaypointsTopic),
      QString::fromStdString(adminPassword));
  window.showMaximized();
  return application.exec();
}
